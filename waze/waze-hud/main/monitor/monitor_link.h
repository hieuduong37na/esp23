#pragma once
// WiFi nha va trang cai dat (gio, thoi tiet). Cai WiFi qua USB: W|ten_wifi|mat_khau
#include "esp_err.h"
#include <cstddef>
#include <cstdint>

namespace waze_hud {

class MonitorLink {
public:
    static MonitorLink &instance();
    esp_err_t init();
    void wifiIp(char *out, size_t size);   // chuoi rong neu chua noi WiFi
    void suspendWifi();                    // goi truoc khi bat WiFi OTA

private:
    friend struct WebHandlers;             // trang cai dat (monitor_link.cpp)
    void startWeb();
    void stopWeb();
    void *server_{nullptr};
    struct LineBuf {
        char data[200]{};
        int length{0};
    };
    MonitorLink() = default;
    static void usbTask(void *arg);
    static void wifiTask(void *arg);
    static void wifiEvent(void *arg, const char *base, int32_t id, void *data);
    void feed(LineBuf &buf, char byte);
    LineBuf usb_;
    void parseLine(char *line);
    void setCredentials(const char *ssid, const char *pass);
    void loadCredentials();
    bool initWifi();
    bool hudLive() const;


    char ssid_[33]{};
    char pass_[65]{};
    volatile bool suspended_{false};
    volatile bool restartWifi_{false};
    volatile bool gotIp_{false};
    volatile bool connecting_{false};
    char ip_[16]{};
};

}  // namespace waze_hud
