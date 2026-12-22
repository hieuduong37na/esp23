# HUD Monitor (Windows)

Gửi CPU, RAM, GPU, nhiệt độ, ổ đĩa, mạng và giờ sang màn hình HUD. Gửi đồng thời qua **WiFi nhà (UDP)**
và **cáp USB** (nếu đang cắm). Có thể đọc thêm NAS qua SNMP. Màn hình tự chuyển trang mỗi 6 giây.

## Thiết lập lần đầu (chỉ làm một lần)
HUD cần biết mật khẩu WiFi nhà. Vì mật khẩu không nên đưa lên GitHub, ta nạp nó **qua cáp USB**:
1. Chạy `HudMonitor.exe` (tải ở mục Releases của repo). Lần đầu nó tạo `config.json` cạnh file exe, rồi bạn tắt nó.
2. Mở `config.json`, điền `"wifi": {"ssid": "TenWifi", "password": "MatKhau"}`.
3. Cắm HUD vào máy tính bằng cáp USB-C, chạy lại `HudMonitor.exe`. Nó gửi cài đặt WiFi cho HUD, HUD lưu lại.
4. Sau đó rút cáp được. HUD tự vào WiFi và nhận dữ liệu qua mạng. IP của HUD hiện ở màn hình chờ
   (dòng "WiFi: 192.168.x.x"). Nên đặt IP cố định cho HUD trong router.

Muốn tự chạy cùng Windows: bấm Win+R, gõ `shell:startup`, thả shortcut của HudMonitor.exe vào.

`hud_ip` để trống thì chương trình broadcast trong mạng LAN. Nếu máy có nhiều card mạng hoặc VPN, điền IP của HUD vào `hud_ip`.

HUD ưu tiên hiện chế độ lái xe khi điện thoại đang gửi lộ trình. Khi không có, nó hiện thông số máy tính.

## GPU và nhiệt độ
- **GPU NVIDIA:** tự đọc bằng `nvidia-smi` (có sẵn cùng driver).
- **Nhiệt độ CPU** (và GPU AMD/Intel): cài **LibreHardwareMonitor**, mở Options → Remote Web Server → Run.
  Chương trình đọc tại `http://localhost:8085/data.json`. Nếu không chạy, các ô này hiện "--".

## NAS (SNMP)
Bật SNMP v2c trên NAS (Synology: Control Panel → Terminal & SNMP; QNAP: Network & File Services → SNMP).
Sửa `config.json`:
```json
"nas": { "enabled": true, "host": "192.168.1.10", "community": "public",
         "label": "NAS", "if_index": 2, "disk_index": 1,
         "temp_oid": "1.3.6.1.4.1.6574.1.2.0" }
```
- `if_index`: số thứ tự card mạng (thường 2 hoặc 3). `disk_index`: phân vùng dskPercent (thường 1).
- `temp_oid` mặc định là của Synology. NAS khác thì đổi OID, hoặc để trống `""` để bỏ nhiệt độ.
- Dùng OID chuẩn UCD-SNMP nên QNAP, TrueNAS, OpenMediaVault... cũng đọc được CPU/RAM/ổ đĩa nếu bật SNMP.

## Nếu mạch bị reset khi mở cổng
Chương trình đã tắt DTR/RTS khi mở cổng để tránh việc này. Nếu vẫn bị, đóng các chương trình khác đang giữ cổng COM (Arduino IDE, esptool...).
