# NAS XPenology (DSM) gửi thông số sang HUD

Cách này NAS tự gửi, **không cần bật máy tính**.

1. Mở `nas_push.sh`, sửa `HUD_IP` (IP hiện ở màn hình chờ của HUD), `IFACE` (card mạng, xem bằng `ls /sys/class/net`) và `VOLUME`.
2. Chép file lên NAS, ví dụ `/volume1/scripts/nas_push.sh`.
3. DSM: Control Panel → Task Scheduler → Create → Triggered Task → User-defined script.
   User: **root**, Event: **Boot-up**, Run command: `bash /volume1/scripts/nas_push.sh &`. Bấm Run để chạy ngay.

Script dùng `/dev/udp` của bash, nên điền IP cụ thể của HUD (không dùng địa chỉ broadcast).
Nhiệt độ lấy từ `/sys/class/thermal` hoặc `hwmon`; nếu NAS không có thì bỏ qua.

Thay cho script, bạn có thể dùng SNMP trong `pc_agent` (xem README ở đó). Chỉ chọn một trong hai để khỏi bị gửi trùng.
