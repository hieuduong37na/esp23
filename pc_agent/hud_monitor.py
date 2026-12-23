#!/usr/bin/env python3
"""Gui thong so may tinh Windows (va NAS qua SNMP) sang HUD ESP32-C3 qua cap USB."""
import ipaddress
import json
import os
import socket
import subprocess
import sys
import time
import urllib.request

import psutil
import serial
from serial.tools import list_ports

import snmp_lite

DEFAULTS = {
    "port": "auto",
    "interval": 1.0,
    "label": "",
    "hud_ip": "",
    "udp_port": 4210,
    "wifi": {"ssid": "", "password": ""},
    "lhm_url": "http://localhost:8085/data.json",
    "nas": {
        "enabled": False,
        "host": "192.168.1.10",
        "community": "public",
        "label": "NAS",
        "if_index": 2,
        "disk_index": 1,
        "temp_oid": "1.3.6.1.4.1.6574.1.2.0",
    },
}

NO_WINDOW = getattr(subprocess, "CREATE_NO_WINDOW", 0)


def base_dir():
    return os.path.dirname(sys.executable if getattr(sys, "frozen", False) else os.path.abspath(__file__))


def load_config():
    cfg = json.loads(json.dumps(DEFAULTS))
    path = os.path.join(base_dir(), "config.json")
    if os.path.exists(path):
        with open(path, encoding="utf-8") as f:
            user = json.load(f)
        nas = user.pop("nas", {})
        wifi = user.pop("wifi", {})
        cfg.update(user)
        cfg["nas"].update(nas)
        cfg["wifi"].update(wifi)
    else:
        with open(path, "w", encoding="utf-8") as f:
            json.dump(DEFAULTS, f, indent=2, ensure_ascii=False)
        print("Da tao", path, "- sua file nay neu muon doc them NAS.")
    return cfg


# ---------------- Windows ----------------
class RateMeter:
    def __init__(self):
        self.last = None

    def mbps(self, rx, tx):
        now = time.monotonic()
        result = (0.0, 0.0)
        if self.last:
            dt = max(now - self.last[0], 1e-3)
            result = (max(0, rx - self.last[1]) * 8 / dt / 1e6, max(0, tx - self.last[2]) * 8 / dt / 1e6)
        self.last = (now, rx, tx)
        return result


class Sensors:
    """GPU (nvidia-smi) va nhiet do (LibreHardwareMonitor neu dang chay) - lay moi 2 giay."""

    def __init__(self, lhm_url):
        self.lhm_url = lhm_url
        self.cache = {}
        self.stamp = 0.0

    def read(self):
        if time.monotonic() - self.stamp < 2.0:
            return self.cache
        self.stamp = time.monotonic()
        data = {}
        try:
            out = subprocess.run(
                ["nvidia-smi", "--query-gpu=utilization.gpu,temperature.gpu", "--format=csv,noheader,nounits"],
                capture_output=True, text=True, timeout=2, creationflags=NO_WINDOW).stdout.strip()
            gpu, temp = [int(float(x)) for x in out.splitlines()[0].split(",")]
            data["gpu"], data["gput"] = gpu, temp
        except Exception:
            pass
        try:
            with urllib.request.urlopen(self.lhm_url, timeout=1) as r:
                tree = json.load(r)
            cpu_t, gpu_load, gpu_t = [], [], []
            self._walk(tree, [], cpu_t, gpu_load, gpu_t)
            if cpu_t:
                data["cput"] = int(cpu_t[0])
            if "gpu" not in data and gpu_load:
                data["gpu"] = int(gpu_load[0])
            if "gput" not in data and gpu_t:
                data["gput"] = int(gpu_t[0])
        except Exception:
            pass
        self.cache = data
        return data

    def _walk(self, node, path, cpu_t, gpu_load, gpu_t):
        text = node.get("Text", "")
        value = node.get("Value", "")
        names = " / ".join(path + [text]).lower()
        if value and ("°C" in value or " C" in value):
            number = float(value.split()[0].replace(",", "."))
            if "cpu package" in text.lower() or "tctl" in text.lower():
                cpu_t.insert(0, number)
            elif "cpu" in names and "core" in text.lower():
                cpu_t.append(number)
            if "gpu core" in text.lower():
                gpu_t.append(number)
        elif value.endswith("%") and "gpu core" in text.lower() and "load" in names:
            gpu_load.append(float(value.split()[0].replace(",", ".")))
        for child in node.get("Children", []):
            self._walk(child, path + [text], cpu_t, gpu_load, gpu_t)


def pc_line(cfg, sensors, meter):
    vm = psutil.virtual_memory()
    drive = os.environ.get("SystemDrive", "C:") + "\\" if os.name == "nt" else "/"
    net = psutil.net_io_counters()
    down, up = meter.mbps(net.bytes_recv, net.bytes_sent)
    now = time.localtime()
    fields = {
        "n": cfg["label"][:10],
        "t": time.strftime("%H:%M", now),
        "cpu": int(psutil.cpu_percent(None)),
        "ram": int(vm.percent),
        "ramu": "%.1f" % (vm.used / 2**30),
        "dsk": int(psutil.disk_usage(drive).percent),
        "dn": "%.1f" % down,
        "up": "%.1f" % up,
    }
    fields.update(sensors.read())
    return "M|PC|" + "|".join("%s=%s" % (k, v) for k, v in fields.items() if v != "") + "\n"


# ---------------- NAS (SNMP, UCD-SNMP MIB) ----------------
class Nas:
    def __init__(self, cfg):
        self.cfg = cfg
        self.meter = RateMeter()

    def line(self):
        c = self.cfg
        i = c["if_index"]
        oids = {
            "idle": "1.3.6.1.4.1.2021.11.11.0",
            "total": "1.3.6.1.4.1.2021.4.5.0",
            "avail": "1.3.6.1.4.1.2021.4.6.0",
            "buf": "1.3.6.1.4.1.2021.4.14.0",
            "cache": "1.3.6.1.4.1.2021.4.15.0",
            "disk": "1.3.6.1.4.1.2021.9.1.9.%d" % c["disk_index"],
            "rx": "1.3.6.1.2.1.31.1.1.1.6.%d" % i,
            "tx": "1.3.6.1.2.1.31.1.1.1.10.%d" % i,
        }
        if c.get("temp_oid"):
            oids["temp"] = c["temp_oid"]
        values = snmp_lite.get(c["host"], c["community"], list(oids.values()))
        v = {name: values.get(oid) for name, oid in oids.items()}
        fields = {"n": c["label"][:10], "t": time.strftime("%H:%M")}
        if isinstance(v["idle"], (int, float)):
            fields["cpu"] = int(round(100 - v["idle"]))
        if all(isinstance(v[k], (int, float)) for k in ("total", "avail", "buf", "cache")) and v["total"]:
            used = v["total"] - v["avail"] - v["buf"] - v["cache"]
            fields["ram"] = int(round(100 * used / v["total"]))
            fields["ramu"] = "%.1f" % (used / 2**20)    # kB -> GB
        if isinstance(v["disk"], (int, float)):
            fields["dsk"] = int(v["disk"])
        if isinstance(v.get("temp"), (int, float)):
            fields["cput"] = int(v["temp"])
        if isinstance(v["rx"], (int, float)) and isinstance(v["tx"], (int, float)):
            down, up = self.meter.mbps(v["rx"], v["tx"])
            fields["dn"], fields["up"] = "%.1f" % down, "%.1f" % up
        return "M|NAS|" + "|".join("%s=%s" % kv for kv in fields.items()) + "\n"


# ---------------- Cong USB ----------------
def find_port(cfg):
    if cfg["port"] != "auto":
        return cfg["port"]
    for p in list_ports.comports():
        if p.vid == 0x303A:        # Espressif USB JTAG/serial
            return p.device
    return None


def open_port(name):
    ser = serial.Serial()
    ser.port, ser.baudrate = name, 115200
    ser.dtr = False     # tranh reset mach khi mo cong
    ser.rts = False
    ser.write_timeout = 0.3
    ser.open()
    return ser


# ---------------- WiFi (UDP) ----------------
def broadcast_targets(cfg):
    """Dia chi nhan: IP cua HUD neu da dien, neu khong thi broadcast cua cac mang LAN."""
    if cfg["hud_ip"]:
        return [cfg["hud_ip"]]
    targets = []
    for addrs in psutil.net_if_addrs().values():
        for a in addrs:
            if a.family != socket.AF_INET or not a.netmask:
                continue
            try:
                iface = ipaddress.ip_interface("%s/%s" % (a.address, a.netmask))
            except ValueError:
                continue
            if iface.ip.is_loopback or iface.ip.is_link_local or not iface.ip.is_private:
                continue
            targets.append(str(iface.network.broadcast_address))
    return targets


class UdpSender:
    def __init__(self, cfg):
        self.cfg = cfg
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
        self.targets, self.stamp = [], 0.0

    def send(self, text):
        if time.monotonic() - self.stamp > 30:      # cap nhat danh sach mang moi 30 giay
            self.targets, self.stamp = broadcast_targets(self.cfg), time.monotonic()
        for host in self.targets:
            try:
                self.sock.sendto(text.encode(), (host, self.cfg["udp_port"]))
            except OSError:
                pass


def main():
    cfg = load_config()
    sensors, meter = Sensors(cfg["lhm_url"]), RateMeter()
    nas = Nas(cfg["nas"]) if cfg["nas"]["enabled"] else None
    udp = UdpSender(cfg)
    psutil.cpu_percent(None)
    ser, next_nas, next_usb = None, 0.0, 0.0
    timeouts = 0
    wifi = cfg["wifi"]
    print("HUD Monitor dang chay (WiFi + USB). Dong cua so de dung.")
    while True:
        # --- Cong USB (khong bat buoc) ---
        if ser is None and time.monotonic() >= next_usb:
            next_usb = time.monotonic() + 5
            name = find_port(cfg)
            if name:
                try:
                    ser = open_port(name)
                    print("Da ket noi USB", name)
                    if wifi["ssid"]:        # cai WiFi cho HUD (chi qua cap USB)
                        ser.write(("W|%s|%s\n" % (wifi["ssid"], wifi["password"])).encode())
                        print("Da gui cai dat WiFi cho HUD")
                except serial.SerialException as e:
                    print("Khong mo duoc", name, "- co the chuong trinh khac (Serial Monitor, trang nap firmware...) "
                          "dang giu cong. Hay dong chung lai.", e)
                    ser = None

        lines = [pc_line(cfg, sensors, meter)]
        if nas and time.monotonic() >= next_nas:
            next_nas = time.monotonic() + 2.0
            try:
                lines.append(nas.line())
            except Exception as e:
                print("NAS khong tra loi:", e)

        for line in lines:
            udp.send(line)
            if ser is not None:
                try:
                    ser.write(line.encode())
                    timeouts = 0
                except serial.SerialTimeoutException:
                    # HUD khong doc du lieu: giu nguyen cong, khong ngat ket noi
                    timeouts += 1
                    try:
                        ser.reset_output_buffer()
                    except Exception:
                        pass
                    if timeouts == 3:
                        print("HUD khong doc du lieu USB. Hay bat kEnableMonitor = true trong personal.h, "
                              "build va nap lai firmware. (Du lieu qua WiFi van gui binh thuong.)")
                except (serial.SerialException, OSError) as e:
                    print("Mat ket noi USB:", e)
                    try:
                        ser.close()
                    except Exception:
                        pass
                    ser = None
        time.sleep(cfg["interval"])


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
