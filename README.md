# WazeHUD cá nhân hóa (ESP32-C3 + ST7789)

Firmware nằm trong `waze/waze-hud` (ESP-IDF 6.0.2). Sửa tên, màu, còi trong `main/personal.h`.

- Android: Waze Mod, chọn `VIETMAP-HUD`.
- iPhone: VIETMAP LIVE → Cài đặt thiết bị → HUD, chọn `VIETMAP-HUD`.
- Mỗi lúc chỉ một điện thoại. Khi Bluetooth đang nối, WiFi tắt.
- WiFi bật: chỉ chạy khi chưa có điện thoại nối; khi Bluetooth nối thì giải phóng WiFi để lấy RAM.

Giấy phép: phần WazeHUD theo GPL-3.0; phần trong `main/vietmap` lấy từ VietmapHUD-C3 theo AGPL-3.0,
nên bản gộp khi chia sẻ phải kèm mã nguồn theo AGPL-3.0.
