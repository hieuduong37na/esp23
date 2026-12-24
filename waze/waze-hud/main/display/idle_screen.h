#pragma once
// Man hinh cho kieu e-paper: thu + ngay, gio lon, am lich, thoi tiet va WiFi
#include <cmath>
#include <cstdio>
#include <ctime>

#include "assets/generated_assets.h"
#include "display/bitmap_font.h"
#if __has_include("system/lunar.h")
#include "system/lunar.h"
#define WAZE_HUD_HAS_LUNAR 1
#endif

namespace waze_hud::idle {

struct View {
    time_t localNow;          // 0 = chua co gio
    bool hasWeather;
    int temperature, code;
    bool night;
    const char *place;
    const char *wifi1;        // o WiFi: dong 1, dong 2
    const char *wifi2;
    const char *wifi3;
    const char *warning;      // thay cho dong am lich khi mat ket noi (nullptr = khong)
    int prevHour{-1};         // gio/phut truoc khi doi, de lat tu so cu
    int prevMinute{-1};
    float flip{1.0F};         // tien do lat 0..1 (1 = dung yen)
};

// Cat va ep net ve theo nua la lich: half -1 = nua tren, 1 = nua duoi, 0 = ca chu so
struct Flap { int half; float mid; float scale; };
inline Flap gFlap{0, 0.0F, 1.0F};

inline void dot(Canvas &c, float x, float y) {
    const int cx = static_cast<int>(x + 0.5F), cy = static_cast<int>(y + 0.5F);
    if (gFlap.half == 0) {
        c.fillCircle(cx, cy, 9, colors::Black);
        return;
    }
    for (int dy = -9; dy <= 9; ++dy) {
        const float row = static_cast<float>(cy + dy);
        if ((gFlap.half < 0 && row >= gFlap.mid) || (gFlap.half > 0 && row < gFlap.mid)) continue;
        const int w = static_cast<int>(std::sqrt(static_cast<float>(81 - dy * dy)));
        const int yy = static_cast<int>(gFlap.mid + (row - gFlap.mid) * gFlap.scale);
        c.fillRect(cx - w, yy, 2 * w + 1, 1, colors::Black);
    }
}
inline void stroke(Canvas &c, float x0, float y0, float x1, float y1) {
    const int n = static_cast<int>(std::fmax(std::fabs(x1 - x0), std::fabs(y1 - y0))) / 2 + 1;
    for (int i = 0; i <= n; ++i) dot(c, x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n);
}
inline void arc(Canvas &c, float cx, float cy, float rx, float ry, int from, int to) {
    for (int a = from; a <= to; a += 4) dot(c, cx + rx * std::cos(a * 0.0174533F), cy + ry * std::sin(a * 0.0174533F));
}

// Chu so dam, khung 58 x 100 (goc do: 0 = phai, 90 = xuong)
inline void digit(Canvas &c, int d, int x, int y) {
    const float l = x + 7, r = x + 51, m = x + 29, t = y + 7, b = y + 93;
    switch (d) {
    case 0: arc(c, m, t + 24, 22, 24, 180, 360); arc(c, m, b - 24, 22, 24, 0, 180);
            stroke(c, l, t + 24, l, b - 24); stroke(c, r, t + 24, r, b - 24); break;
    case 1: stroke(c, m + 8, t, m + 8, b); stroke(c, m + 8, t, l + 6, t + 18); break;
    case 2: arc(c, m, t + 23, 22, 23, 180, 395); stroke(c, m + 18, t + 36, l, b); stroke(c, l, b, r, b); break;
    case 3: arc(c, m, t + 21, 21, 21, 200, 450); arc(c, m, b - 23, 22, 23, 270, 520); break;
    case 4: stroke(c, r - 10, t, r - 10, b); stroke(c, r - 10, t, l, b - 26); stroke(c, l, b - 26, r, b - 26); break;
    case 5: stroke(c, r - 2, t, l + 4, t); stroke(c, l + 4, t, l + 1, t + 42);
            arc(c, m, b - 27, 22, 27, 220, 515); break;
    case 6: arc(c, m, b - 25, 22, 25, 0, 360); stroke(c, l, b - 25, l, t + 34); arc(c, m, t + 34, 22, 34, 180, 330); break;
    case 7: stroke(c, l, t, r, t); stroke(c, r, t, m - 6, b); break;
    case 8: arc(c, m, t + 20, 19, 20, 0, 360); arc(c, m, b - 23, 22, 23, 0, 360); break;
    case 9: arc(c, m, t + 25, 22, 25, 0, 360); stroke(c, r, t + 25, r, b - 34); arc(c, m, b - 34, 22, 34, 0, 150); break;
    default: stroke(c, l + 8, y + 50, r - 8, y + 50); break;
    }
}

inline void halfDigit(Canvas &c, int d, int x, int y, int half, float scale) {
    gFlap = {half, static_cast<float>(y + 50), scale};
    digit(c, d, x, y);
    gFlap.half = 0;
}

// Ve 1 o so kieu lat lich: nua tren cu gap xuong, roi nua duoi moi mo ra
inline void flipDigit(Canvas &c, int oldD, int newD, int x, int y, float p) {
    const int mid = y + 50;
    if (p >= 1.0F || p < 0.0F || oldD == newD || oldD < 0) {
        digit(c, newD, x, y);
    } else {
        halfDigit(c, newD, x, y, -1, 1.0F);
        halfDigit(c, oldD, x, y, 1, 1.0F);
        const bool top = p < 0.5F;
        const float scale = top ? 1.0F - 2.0F * p : 2.0F * p - 1.0F;
        const int h = static_cast<int>(52 * scale);
        c.fillRect(x - 2, top ? mid - h : mid, 62, h, colors::White);
        halfDigit(c, top ? oldD : newD, x, y, top ? -1 : 1, scale);
        c.fillRect(x - 2, top ? mid - h : mid + h, 62, 2, colors::rgb565(150, 150, 150));
    }
    c.fillRect(x - 2, mid - 1, 62, 2, colors::White);   // khe giua hai la
}

// Mau theo nhiet do: <= 24 xanh duong, 25..31 cam, >= 32 do
inline uint16_t tempColor(int temperature) {
    if (temperature <= 24) return colors::rgb565(0, 90, 220);
    if (temperature <= 31) return colors::rgb565(245, 130, 0);
    return colors::rgb565(220, 0, 0);
}

inline void weatherIcon(Canvas &c, int x, int y, int code, bool night, uint16_t color) {
    if (code <= 2) {
        c.fillCircle(x, y, 7, color);
        if (night) {
            c.fillCircle(x + 4, y - 3, 6, colors::White);
        } else {
            for (int a = 0; a < 8; ++a) {
                const float s = std::sin(a * 0.785398F), k = std::cos(a * 0.785398F);
                c.line(x + static_cast<int>(10 * k), y + static_cast<int>(10 * s),
                       x + static_cast<int>(14 * k), y + static_cast<int>(14 * s), color, 2);
            }
        }
    }
    if (code > 1) {   // may
        c.fillCircle(x - 6, y + 4, 6, color);
        c.fillCircle(x + 1, y, 9, color);
        c.fillCircle(x + 9, y + 5, 5, color);
        c.fillRect(x - 6, y + 4, 16, 7, color);
    }
    if (code >= 51) {
        for (int i = -5; i <= 7; i += 6) c.line(x + i, y + 13, x + i - 2, y + 18, color, 2);
    }
}

// ox, oy: do doi cua vung ve (-region.x, -region.y)
inline void draw(Canvas &c, int ox, int oy, const View &v) {
    static const char *const kDays[] = {"Chủ nhật", "Thứ hai", "Thứ ba", "Thứ tư", "Thứ năm", "Thứ sáu", "Thứ bảy"};
    c.clear(colors::White);
    std::tm t{};
    const bool valid = v.localNow != 0;
    if (valid) gmtime_r(&v.localNow, &t);

    char text[64];
    if (valid) {
        c.fontText(10 + ox, 6 + oy, kDays[t.tm_wday], assets::kTextLarge, colors::Black, 150, false);
        std::snprintf(text, sizeof(text), "%02d-%02d-%04d", t.tm_mday, t.tm_mon + 1, t.tm_year + 1900);
        c.fontText(160 + ox, 6 + oy, text, assets::kTextLarge, colors::Black, 150, true);
    }

    const int y = 40 + oy;
    const int hh = valid ? t.tm_hour : -1, mm = valid ? t.tm_min : -1;
    const int ph = v.prevHour >= 0 ? v.prevHour : hh, pm = v.prevMinute >= 0 ? v.prevMinute : mm;
    flipDigit(c, valid ? ph / 10 : -1, valid ? hh / 10 : -1, 14 + ox, y, v.flip);
    flipDigit(c, valid ? ph % 10 : -1, valid ? hh % 10 : -1, 80 + ox, y, v.flip);
    c.fillRect(153 + ox, y + 28, 14, 14, colors::Black);
    c.fillRect(153 + ox, y + 66, 14, 14, colors::Black);
    flipDigit(c, valid ? pm / 10 : -1, valid ? mm / 10 : -1, 182 + ox, y, v.flip);
    flipDigit(c, valid ? pm % 10 : -1, valid ? mm % 10 : -1, 248 + ox, y, v.flip);

    if (v.warning) {
        c.fontText(ox, 154 + oy, v.warning, assets::kTextMedium, colors::Black, 320, true);
#ifdef WAZE_HUD_HAS_LUNAR
    } else if (valid) {
        const lunar::Date d = lunar::fromSolar(t.tm_mday, t.tm_mon + 1, t.tm_year + 1900);
        std::snprintf(text, sizeof(text), "Âm lịch: %d/%d%s - %s %s", d.day, d.month, d.leap ? " nhuận" : "",
                      lunar::can(d.year), lunar::chi(d.year));
        c.fontText(ox, 154 + oy, text, assets::kTextMedium, colors::Black, 320, true);
#endif
    }

    c.fillRect(ox, 182 + oy, 320, 2, colors::Black);
    c.fillRect(150 + ox, 182 + oy, 2, 58, colors::Black);
    if (v.hasWeather) {
        weatherIcon(c, 22 + ox, 200 + oy, v.code, v.night, tempColor(v.temperature));
        std::snprintf(text, sizeof(text), "%d độ C", v.temperature);
        c.fontText(44 + ox, 190 + oy, text, assets::kTextLarge, colors::Black, 102, false);
        c.fontText(6 + ox, 219 + oy, v.place, assets::kTextMedium, colors::Black, 140, true);
    } else {
        c.fontText(6 + ox, 203 + oy, "Chờ thời tiết", assets::kTextSmall, colors::Black, 140, true);
    }
    const int first = v.wifi3[0] ? 187 : 193;
    const int step = v.wifi3[0] ? 17 : 23;
    c.fontText(156 + ox, first + oy, v.wifi1, assets::kTextSmall, colors::Black, 160, true);
    c.fontText(156 + ox, first + 2 * step + oy, v.wifi3, assets::kTextSmall, colors::Black, 160, true);
    c.fontText(156 + ox, first + step + oy, v.wifi2, assets::kTextSmall, colors::Black, 160, true);
}

}  // namespace waze_hud::idle
