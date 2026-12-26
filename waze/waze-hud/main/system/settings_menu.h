#pragma once
// Menu cai dat tren HUD, dieu khien bang 1 nut: bam = muc tiep, giu = doi / chon
#include <cstddef>
#include <cstdio>

#include "config/device_config.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "monitor/monitor_link.h"
#include "ota/wifi_ota_manager.h"
#include "state/hud_state_store.h"

namespace waze_hud::menu {

enum Item { kBright, kTheme, kRotate, kMirror, kIp, kOta, kExit, kCount };

inline volatile bool gOpen = false;
inline volatile bool gConfirmOta = false;
inline volatile int gIndex = 0;
inline volatile unsigned gVersion = 0;
inline volatile TickType_t gLastUse = 0;

inline bool isOpen() { return gOpen; }

inline void changed() {
    gLastUse = xTaskGetTickCount();
    gVersion = gVersion + 1;
    HudStateStore::instance().refresh();
}

inline void close() {
    gOpen = false;
    changed();
}

inline void tick() {   // tu thoat sau 10 giay khong bam
    if (gOpen && xTaskGetTickCount() - gLastUse > pdMS_TO_TICKS(10000)) close();
}

inline void next() {
    gConfirmOta = false;
    gIndex = (gIndex + 1) % kCount;
    changed();
}

inline void longPress() {
    if (!gOpen) {
        gOpen = true;
        gIndex = 0;
        gConfirmOta = false;
        changed();
        return;
    }
    MonitorLink &link = MonitorLink::instance();
    DeviceSettings s = DeviceConfig::instance().snapshot();
    switch (gIndex) {
        case kBright:   // tu dong -> 25 -> 50 -> 75 -> 100 -> tu dong
            if (!s.fixedBrightness) { s.fixedBrightness = true; s.brightness = 25; }
            else if (s.brightness < 100) s.brightness = static_cast<uint8_t>((s.brightness / 25 + 1) * 25);
            else s.fixedBrightness = false;
            (void)DeviceConfig::instance().apply(s);
            break;
        case kTheme:
            s.theme = static_cast<UiTheme>((static_cast<int>(s.theme) + 1) % 3);
            (void)DeviceConfig::instance().apply(s);
            break;
        case kRotate: (void)DeviceConfig::instance().toggleRotation(); break;
        case kMirror: (void)DeviceConfig::instance().toggleMirror(); break;
        case kOta:
            if (!gConfirmOta) { gConfirmOta = true; break; }
            gOpen = false;
            xTaskCreate([](void *) {
                WifiOtaManager::instance().start();
                vTaskDelete(nullptr);
            }, "ota_starter", 4096, nullptr, 5, nullptr);
            break;
        case kExit: gOpen = false; break;
        default: break;
    }
    changed();
}

inline void label(int item, char *out, size_t size) {
    static const char *const kThemes[] = {"Tự động", "Ngày", "Đêm"};
    const DeviceSettings s = DeviceConfig::instance().snapshot();
    MonitorLink &link = MonitorLink::instance();
    switch (item) {
        case kBright:
            if (s.fixedBrightness) std::snprintf(out, size, "Độ sáng: %u%%", static_cast<unsigned>(s.brightness));
            else std::snprintf(out, size, "Độ sáng: Tự động");
            break;
        case kTheme: std::snprintf(out, size, "Giao diện: %s", kThemes[static_cast<int>(s.theme) % 3]); break;
        case kRotate: std::snprintf(out, size, "Xoay 180: %s", s.rotateDisplay ? "Bật" : "Tắt"); break;
        case kMirror: std::snprintf(out, size, "Lật gương: %s", s.mirrorHud ? "Bật" : "Tắt"); break;
        case kIp: {
            char ip[16]{};
            link.wifiIp(ip, sizeof(ip));
            std::snprintf(out, size, "IP: %.15s", ip[0] ? ip : "chưa nối WiFi");
            break;
        }
        case kOta: std::snprintf(out, size, "%s", gConfirmOta ? "Giữ lần nữa để cập nhật" : "Cập nhật OTA"); break;
        default: std::snprintf(out, size, "Thoát"); break;
    }
}

}  // namespace waze_hud::menu
