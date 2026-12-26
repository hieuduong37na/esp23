#pragma once

#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "protocol/hlp_core.h"
#include <cstdint>

namespace waze_hud {

enum class BleEventKind : uint8_t { Connected, Disconnected, NotificationsEnabled, Data };

struct BleEvent {
    uint8_t family{0};  // 0 = Waze, 1 = Vietmap H1, 2 = Vietmap H50
    BleEventKind kind{BleEventKind::Data};
    uint16_t length{0};
    uint8_t bytes[HLP_MAX_FRAME]{};
};

class BleTransport {
public:
    static BleTransport &instance();

    esp_err_t init();
    bool receive(BleEvent &event, TickType_t timeout) const;
    esp_err_t notifyVietmap(bool h50, const uint8_t *data, std::size_t length);
    esp_err_t sendLine(const char *line);
    bool connected() const;
    bool readRssi(int8_t &rssiDbm) const;
    void stop();
};

}  // namespace waze_hud
