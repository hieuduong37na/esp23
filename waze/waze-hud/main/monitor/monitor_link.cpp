#include "monitor/monitor_link.h"

#include "bluetooth/ble_transport.h"

#include "driver/usb_serial_jtag.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "nvs.h"
#include "state/hud_state_store.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace waze_hud {
namespace {
constexpr char kTag[] = "MONITOR";
constexpr int64_t kFreshMs = 5000;
constexpr int64_t kPageMs = 6000;
constexpr int kUdpPort = 4210;
constexpr int64_t kRetryMs = 60000;   // quet WiFi thua hon de nhuong song cho BLE
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;

int64_t nowMs() { return esp_timer_get_time() / 1000; }
}  // namespace

MonitorLink &MonitorLink::instance() {
    static MonitorLink link;
    return link;
}

bool MonitorLink::hudLive() const {
    const HudState state = HudStateStore::instance().snapshot();
    return state.connected && state.hasProducerState;
}

// ---------------- USB ----------------
esp_err_t MonitorLink::init() {
    loadCredentials();

    usb_serial_jtag_driver_config_t config = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    config.rx_buffer_size = 1024;
    config.tx_buffer_size = 256;
    const esp_err_t usb = usb_serial_jtag_driver_install(&config);
    if (usb != ESP_OK && usb != ESP_ERR_INVALID_STATE)
        ESP_LOGW(kTag, "USB driver install failed: %s", esp_err_to_name(usb));
    else
        xTaskCreate(usbTask, "monitor_usb", 4096, this, 2, nullptr);

    // WiFi chi duoc khoi tao khi da co mat khau WiFi (xem wifiTask), de khong anh huong BLE
    return xTaskCreate(wifiTask, "monitor_wifi", 4096, this, 2, nullptr) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

bool MonitorLink::initWifi() {
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    const esp_err_t err = esp_wifi_init(&cfg);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGW(kTag, "esp_wifi_init failed: %s", esp_err_to_name(err));
        return false;
    }
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifiEvent, this);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifiEvent, this);
    esp_wifi_set_storage(WIFI_STORAGE_RAM);
    esp_wifi_set_mode(WIFI_MODE_STA);
    ESP_LOGI(kTag, "WiFi san sang, free heap=%u", static_cast<unsigned>(esp_get_free_heap_size()));
    return true;
}

void MonitorLink::usbTask(void *arg) {
    auto *self = static_cast<MonitorLink *>(arg);
    uint8_t buffer[64];
    for (;;) {
        const int count = usb_serial_jtag_read_bytes(buffer, sizeof(buffer), pdMS_TO_TICKS(100));
        for (int i = 0; i < count; ++i) self->feed(self->usb_, static_cast<char>(buffer[i]), true);
    }
}

void MonitorLink::feed(LineBuf &buf, char byte, bool fromUsb) {
    if (byte == '\r') return;
    if (byte == '\n') {
        buf.data[buf.length] = 0;
        if (buf.length > 2) parseLine(buf.data, fromUsb);
        buf.length = 0;
        return;
    }
    if (buf.length < static_cast<int>(sizeof(buf.data)) - 1) buf.data[buf.length++] = byte;
    else buf.length = 0;   // dong qua dai: bo
}

// ---------------- Phan tich dong ----------------
void MonitorLink::parseLine(char *line, bool fromUsb) {
    if (line[0] == 'W' && line[1] == '|') {            // W|ssid|password (chi tu USB)
        if (!fromUsb) return;
        char *ssid = line + 2;
        char *sep = std::strchr(ssid, '|');
        if (!sep) return;
        *sep = 0;
        setCredentials(ssid, sep + 1);
        return;
    }
    char *save = nullptr;
    char *token = strtok_r(line, "|", &save);
    if (!token || std::strcmp(token, "M") != 0) return;
    token = strtok_r(nullptr, "|", &save);
    if (!token) return;
    int index = -1;
    if (!std::strcmp(token, "PC")) index = 0;
    else if (!std::strcmp(token, "NAS")) index = 1;
    else if (!std::strcmp(token, "AND")) index = 2;
    if (index < 0) return;

    MonitorSlot slot;
    while ((token = strtok_r(nullptr, "|", &save)) != nullptr) {
        char *eq = std::strchr(token, '=');
        if (!eq) continue;
        *eq = 0;
        const char *key = token;
        const char *value = eq + 1;
        if (!std::strcmp(key, "n")) std::snprintf(slot.label, sizeof(slot.label), "%s", value);
        else if (!std::strcmp(key, "t")) std::snprintf(slot.time, sizeof(slot.time), "%s", value);
        else if (!std::strcmp(key, "cpu")) slot.cpu = std::atoi(value);
        else if (!std::strcmp(key, "ram")) slot.ram = std::atoi(value);
        else if (!std::strcmp(key, "gpu")) slot.gpu = std::atoi(value);
        else if (!std::strcmp(key, "cput")) slot.cpuTemp = std::atoi(value);
        else if (!std::strcmp(key, "gput")) slot.gpuTemp = std::atoi(value);
        else if (!std::strcmp(key, "dsk")) slot.disk = std::atoi(value);
        else if (!std::strcmp(key, "bat")) slot.battery = std::atoi(value);
        else if (!std::strcmp(key, "batt")) slot.batteryTemp = std::atoi(value);
        else if (!std::strcmp(key, "chg")) slot.charging = std::atoi(value) != 0;
        else if (!std::strcmp(key, "ramu")) slot.ramUsedGb = std::strtof(value, nullptr);
        else if (!std::strcmp(key, "dn")) slot.down = std::strtof(value, nullptr);
        else if (!std::strcmp(key, "up")) slot.up = std::strtof(value, nullptr);
    }
    portENTER_CRITICAL(&lock);
    slots_[index] = slot;
    lastMs_[index] = nowMs();
    ++version_;
    portEXIT_CRITICAL(&lock);
}

MonitorSnapshot MonitorLink::snapshot() {
    MonitorSnapshot snap;
    int64_t last[kMonitorSlots];
    portENTER_CRITICAL(&lock);
    for (int i = 0; i < kMonitorSlots; ++i) {
        snap.slots[i] = slots_[i];
        last[i] = lastMs_[i];
    }
    snap.version = version_;
    portEXIT_CRITICAL(&lock);

    const int64_t now = nowMs();
    int fresh[kMonitorSlots];
    int count = 0;
    for (int i = 0; i < kMonitorSlots; ++i)
        if (last[i] > 0 && now - last[i] < kFreshMs) fresh[count++] = i;
    snap.fresh = count > 0;
    if (count > 0) snap.slot = fresh[(now / kPageMs) % count];
    return snap;
}

// ---------------- WiFi ----------------
void MonitorLink::loadCredentials() {
    nvs_handle_t nvs;
    if (nvs_open("hudnet", NVS_READONLY, &nvs) != ESP_OK) return;
    size_t size = sizeof(ssid_);
    if (nvs_get_str(nvs, "ssid", ssid_, &size) != ESP_OK) ssid_[0] = 0;
    size = sizeof(pass_);
    if (nvs_get_str(nvs, "pass", pass_, &size) != ESP_OK) pass_[0] = 0;
    nvs_close(nvs);
}

void MonitorLink::setCredentials(const char *ssid, const char *pass) {
    if (std::strlen(ssid) == 0 || std::strlen(ssid) > 32 || std::strlen(pass) > 63) return;
    if (!std::strcmp(ssid, ssid_) && !std::strcmp(pass, pass_)) return;   // khong doi
    std::snprintf(ssid_, sizeof(ssid_), "%s", ssid);
    std::snprintf(pass_, sizeof(pass_), "%s", pass);
    nvs_handle_t nvs;
    if (nvs_open("hudnet", NVS_READWRITE, &nvs) == ESP_OK) {
        nvs_set_str(nvs, "ssid", ssid_);
        nvs_set_str(nvs, "pass", pass_);
        nvs_commit(nvs);
        nvs_close(nvs);
    }
    restartWifi_ = true;
    ESP_LOGW(kTag, "Da luu WiFi moi: %s", ssid_);
}

void MonitorLink::wifiIp(char *out, size_t size) {
    std::snprintf(out, size, "%s", gotIp_ ? ip_ : "");
}

void MonitorLink::suspendWifi() {
    suspended_ = true;
    esp_wifi_disconnect();
}

void MonitorLink::wifiEvent(void *arg, const char *base, int32_t id, void *data) {
    auto *self = static_cast<MonitorLink *>(arg);
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        self->gotIp_ = false;
        self->connecting_ = false;
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const auto *event = static_cast<ip_event_got_ip_t *>(data);
        std::snprintf(self->ip_, sizeof(self->ip_), IPSTR, IP2STR(&event->ip_info.ip));
        self->gotIp_ = true;
        self->connecting_ = false;
    }
}

void MonitorLink::wifiTask(void *arg) {
    auto *self = static_cast<MonitorLink *>(arg);
    bool running = false;
    bool ready = false;
    int sock = -1;
    int64_t nextTry = 0;
    char buffer[300];

    for (;;) {
        // Dien thoai da noi BLE (ke ca luc dang bat tay) thi tat WiFi
        const bool want = self->ssid_[0] && !self->suspended_ && !self->hudLive() &&
                          !BleTransport::instance().connected();
        if (self->restartWifi_ && running) {
            esp_wifi_stop();
            running = false;
        }
        self->restartWifi_ = false;

        if (want && !ready) {
            if (nowMs() < 10000) {            // cho BLE khoi dong xong
                vTaskDelay(pdMS_TO_TICKS(500));
                continue;
            }
            ready = self->initWifi();
            if (!ready) {
                vTaskDelay(pdMS_TO_TICKS(30000));
                continue;
            }
        }
        if (want && !running) {
            wifi_config_t wc{};
            std::memcpy(wc.sta.ssid, self->ssid_, std::min<size_t>(std::strlen(self->ssid_), sizeof(wc.sta.ssid)));
            std::memcpy(wc.sta.password, self->pass_, std::min<size_t>(std::strlen(self->pass_), sizeof(wc.sta.password)));
            wc.sta.threshold.authmode = self->pass_[0] ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;
            esp_wifi_set_mode(WIFI_MODE_STA);
            esp_wifi_set_config(WIFI_IF_STA, &wc);
            if (esp_wifi_start() == ESP_OK) {
                running = true;
                self->connecting_ = false;
                nextTry = 0;
            }
        } else if (!want && running) {
            if (sock >= 0) { close(sock); sock = -1; }
            esp_wifi_stop();
            running = false;
            self->gotIp_ = false;
            self->connecting_ = false;
        }

        if (running && !self->gotIp_ && !self->connecting_ && nowMs() >= nextTry) {
            self->connecting_ = true;
            nextTry = nowMs() + kRetryMs;
            if (esp_wifi_connect() != ESP_OK) self->connecting_ = false;
        }

        if (running && self->gotIp_) {
            if (sock < 0) {
                sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_IP);
                if (sock >= 0) {
                    sockaddr_in addr{};
                    addr.sin_family = AF_INET;
                    addr.sin_port = htons(kUdpPort);
                    addr.sin_addr.s_addr = htonl(INADDR_ANY);
                    timeval timeout{0, 300000};
                    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
                    if (bind(sock, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0) {
                        close(sock);
                        sock = -1;
                    }
                }
            }
            if (sock >= 0) {
                const int n = recvfrom(sock, buffer, sizeof(buffer), 0, nullptr, nullptr);
                for (int i = 0; i < n; ++i) self->feed(self->udp_, buffer[i], false);
                if (n > 0) self->feed(self->udp_, '\n', false);
                continue;
            }
        } else if (sock >= 0) {
            close(sock);
            sock = -1;
        }
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

}  // namespace waze_hud
