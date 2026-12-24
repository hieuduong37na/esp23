#pragma once
// Chinh ca nhan hoa o day, sua xong commit la GitHub tu build lai.
#include "display/colors.h"

namespace waze_hud::personal {
// === CONG TAC TINH NANG: bat tung cai de tim cai gay loi ===
constexpr bool kEnableMonitor = true;    // true = bang thong so may tinh/NAS/dien thoai (USB + WiFi)
constexpr bool kBlePairing    = false;   // true = bat ghep doi "Just Works" + luu khoa BLE
// Buoc 1: ca hai false  -> giong firmware goc ve Bluetooth. Thu ket noi Waze Mod.
// Buoc 2: kBlePairing = true. Buoc 3: kEnableMonitor = true.

constexpr char kOwnerName[]  = "HIEU DUONG";      // ten / logo tren man hinh cho
constexpr char kSlogan[]     = "Lái xe an toàn!";
constexpr int  kBuzzerGpio   = 10;                // coi chip ACTIVE 3.3V; -1 = tat
constexpr int  kNearLimitKmh = 5;                 // doi mau vang khi gan gioi han
constexpr uint16_t kSpeedOk   = colors::Green;
constexpr uint16_t kSpeedNear = colors::Amber;
constexpr uint16_t kSpeedOver = colors::Red;
constexpr char kWifiName[]   = "WazeHUD-Setup";   // ten WiFi hien tren man hinh cho
constexpr char kWifiPass[]   = "hud478876";                // dien dung mat khau WiFi do
// Vi tri cho nhiet do. De ten trong = tu doan theo IP (co the sai thanh pho).
constexpr char kWeatherPlace[] = "Biên Hòa";
constexpr double kWeatherLat   = 10.9465;
constexpr double kWeatherLon   = 106.8235;
}  // namespace waze_hud::personal
