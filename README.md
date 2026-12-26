# WazeHUD cá nhân hóa (ESP32-C3 + ST7789)

Firmware nằm trong `waze/waze-hud` (ESP-IDF 6.0.2). Sửa tên, màu, còi trong `main/personal.h`.

- Android: Waze Mod, chọn `WazeHUD`.
- iPhone: VIETMAP LIVE → Cài đặt thiết bị → HUD, chọn `WazeHUD`.
- Mỗi lúc chỉ một điện thoại. Khi Bluetooth đang nối, WiFi tắt.
- WiFi chỉ dùng cho giờ, thời tiết, trang cài đặt và cập nhật OTA.

Giấy phép: phần WazeHUD theo GPL-3.0; phần trong `main/vietmap` lấy từ VietmapHUD-C3 theo AGPL-3.0,
nên bản gộp khi chia sẻ phải kèm mã nguồn theo AGPL-3.0.
