#pragma once
// Nhan thong so may tinh / NAS / dien thoai de hien thi len man hinh.
// Kenh: cap USB (USB Serial/JTAG) va WiFi nha (UDP cong 4210).
// Moi dong: M|PC|n=ten|t=21:45|cpu=23|ram=61|ramu=9.8|gpu=12|gput=48|cput=55|dsk=72|dn=1.2|up=0.1
//   Dien thoai them: bat=85|batt=31|chg=1        (slot "AND")
// Cai WiFi qua USB: W|ten_wifi|mat_khau        Hoac qua trinh duyet: http://<ip cua HUD>
#include "esp_err.h"
#include <cstddef>
#include <cstdint>

namespace waze_hud {

constexpr int kMonitorSlots = 3;   // 0 = may tinh, 1 = NAS, 2 = dien thoai

struct MonitorSlot {
    char label[12]{};
    char time[8]{};
    int cpu{-1}, ram{-1}, gpu{-1}, cpuTemp{-1}, gpuTemp{-1}, disk{-1};
    int battery{-1}, batteryTemp{-1};
    bool charging{false};
    float ramUsedGb{-1.0f}, down{-1.0f}, up{-1.0f};
};

struct MonitorSnapshot {
    bool fresh{false};     // co du lieu trong 5 giay gan nhat (theo nguon da chon)
    int slot{0};           // trang dang hien
    uint32_t version{0};   // tang moi khi co dong moi
    MonitorSlot slots[kMonitorSlots];
};

struct WebApi;

class MonitorLink {
public:
    static MonitorLink &instance();
    esp_err_t init();
    MonitorSnapshot snapshot();
    void freshness(bool out[kMonitorSlots]);
    void wifiIp(char *out, size_t size);   // chuoi rong neu chua noi WiFi
    // Thong tin hien tren man hinh cho: 0 = khong co, 1 = da noi WiFi nha, 2 = dang phat WiFi cai dat
    int netInfo(char *line1, size_t size1, char *line2, size_t size2);
    // 0 = tu dong, 1 = chi HUD lai xe, 2 = chi bang thong so
    uint8_t displayMode() const { return mode_; }
    void suspendWifi();                    // goi truoc khi bat WiFi OTA

private:
    friend struct WebApi;
    struct LineBuf {
        char data[200]{};
        int length{0};
    };
    MonitorLink() = default;
    static void usbTask(void *arg);
    static void wifiTask(void *arg);
    static void wifiEvent(void *arg, const char *base, int32_t id, void *data);
    void feed(LineBuf &buf, char byte, bool fromUsb);
    void parseLine(char *line, bool fromUsb);
    void setCredentials(const char *ssid, const char *pass);
    void clearCredentials();
    void loadSettings();
    void saveMode();
    bool initWifi();
    void teardown();
    void startWeb();
    void stopWeb();
    bool hudLive() const;

    LineBuf usb_, udp_;
    MonitorSlot slots_[kMonitorSlots];
    int64_t lastMs_[kMonitorSlots]{0, 0, 0};
    uint32_t version_{0};

    char ssid_[33]{};
    char pass_[65]{};
    uint8_t mode_{0};
    uint8_t source_{0};
    volatile bool suspended_{false};
    volatile bool tornDown_{false};
    volatile bool restartWifi_{false};
    volatile bool gotIp_{false};
    volatile bool connecting_{false};
    volatile bool apActive_{false};
    char ip_[16]{};
    void *httpd_{nullptr};
    void *staNetif_{nullptr};
    void *apNetif_{nullptr};
};

}  // namespace waze_hud
