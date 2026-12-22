# WazeHUD cá nhân hóa (ESP32-C3 + ST7789)

| Thư mục | Nội dung |
|---|---|
| `waze/` | Firmware ESP-IDF (GPLv3, dựa trên WazeHUD). Sửa tên, màu, còi trong `waze/waze-hud/main/personal.h` |
| `pc_agent/` | Chương trình Windows gửi thông số máy tính (build ra `HudMonitor.exe`) |
| `nas/` | Script cho NAS XPenology |
| `android/` | App HUD Stats gửi pin, CPU, RAM của điện thoại qua WiFi |

Chế độ hiển thị của HUD:
1. Điện thoại gửi lộ trình qua Waze Mod (BLE): HUD lái xe.
2. Không có (1) mà có dữ liệu máy tính / NAS / điện thoại: bảng thông số, đổi trang mỗi 6 giây.
3. Không có gì: màn hình chờ có tên và IP WiFi.

Khi HUD lái xe đang chạy, firmware tắt WiFi để không làm nhiễu Bluetooth.
Dữ liệu qua WiFi dùng UDP cổng 4210, không mã hóa, ai trong mạng nhà cũng gửi được. Chỉ dùng ở mạng tin cậy.
