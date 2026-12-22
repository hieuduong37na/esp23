#pragma once
// Chinh ca nhan hoa o day, sua xong commit la GitHub tu build lai.
#include "display/colors.h"

namespace waze_hud::personal {
constexpr char kOwnerName[]  = "HIEU DUONG";      // ten / logo tren man hinh cho
constexpr char kSlogan[]     = "Lái xe an toàn!";
constexpr int  kBuzzerGpio   = 10;                // coi chip ACTIVE 3.3V; -1 = tat
constexpr int  kNearLimitKmh = 5;                 // doi mau vang khi gan gioi han
constexpr uint16_t kSpeedOk   = colors::Green;
constexpr uint16_t kSpeedNear = colors::Amber;
constexpr uint16_t kSpeedOver = colors::Red;
}  // namespace waze_hud::personal
