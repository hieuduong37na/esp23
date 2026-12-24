#pragma once
// Man hinh cho kieu e-paper: thu + ngay, gio lon, am lich, thoi tiet va WiFi
#include <cmath>
#include <cstdio>
#include <ctime>

#include "assets/generated_assets.h"
#include "display/bitmap_font.h"
#include "system/lunar.h"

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
};

// ---- Dong ho lat lich ----
inline float gFlip = 1.0F;   // 0..1 = tien do lat, 1 = dung yen

// Mat na 1 chu so (bit 3 = cot 0), ve 1 lan roi co gian theo chieu doc khi lat
struct Mask { int digit = -100; uint64_t row[100] = {}; };

inline void dot(Mask &c, float x, float y) {
    const int px = static_cast<int>(x + 0.5F), py = static_cast<int>(y + 0.5F);
    for (int dy = -8; dy <= 8; ++dy) {
        if (py + dy < 0 || py + dy >= 100) continue;
        for (int dx = -8; dx <= 8; ++dx) {
            const int bit = px + dx + 3;
            if (dx * dx + dy * dy <= 68 && bit >= 0 && bit < 64) c.row[py + dy] |= 1ULL << bit;
        }
    }
}
inline void stroke(Mask &c, float x0, float y0, float x1, float y1) {
    const int n = static_cast<int>(std::fmax(std::fabs(x1 - x0), std::fabs(y1 - y0))) / 2 + 1;
    for (int i = 0; i <= n; ++i) dot(c, x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n);
}
inline void arc(Mask &c, float cx, float cy, float rx, float ry, int from, int to) {
    for (int a = from; a <= to; a += 4) dot(c, cx + rx * std::cos(a * 0.0174533F), cy + ry * std::sin(a * 0.0174533F));
}

// Chu so dam, khung 58 x 100 (goc do: 0 = phai, 90 = xuong)
inline void digit(Mask &c, int d) {
    if (c.digit == d) return;
    c = Mask{};
    c.digit = d;
    const int x = 0, y = 0;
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

constexpr int kCardW = 68, kHalfH = 54;

// Ve nua tren/duoi cua the so, ep theo chieu doc ti le s (neo tai ban le)
inline void halfCard(Canvas &c, int x, int y, const Mask &m, bool top, float s, uint16_t bg) {
    const int n = static_cast<int>(kHalfH * s + 0.5F);
    for (int i = 0; i < n; ++i) {
        const int src = i * kHalfH / n + (top ? 0 : kHalfH);
        const int dy = y + (top ? kHalfH - n : kHalfH) + i;
        const int edge = src < 5 ? 5 - src : (src > 2 * kHalfH - 6 ? src - (2 * kHalfH - 6) : 0);
        c.fillRect(x + edge, dy, kCardW - 2 * edge, 1, bg);
        const int row = src - 4;
        if (row < 0 || row >= 100) continue;
        const uint64_t bits = m.row[row];
        for (int b = 0; b < 64;) {
            if (!((bits >> b) & 1U)) { ++b; continue; }
            const int start = b;
            while (b < 64 && ((bits >> b) & 1U)) ++b;
            c.fillRect(x + 2 + start, dy, b - start, 1, colors::Black);
        }
    }
}

inline void flipCard(Canvas &c, int x, int y, int slot, int now, int before) {
    static Mask cur[4], old[4];
    const float p = now == before ? 1.0F : gFlip;
    const uint16_t bg = colors::White;
    const uint16_t flap = colors::rgb565(222, 224, 230);  // la dang lat toi hon
    digit(cur[slot], now);
    c.fillRect(x + 3, y - 2, kCardW - 6, 2 * kHalfH + 4, colors::Black);            // vien the
    c.fillRect(x - 2, y + 3, kCardW + 4, 2 * kHalfH - 6, colors::Black);
    c.fillRect(x, y + 1, kCardW, 2 * kHalfH - 2, colors::Black);
    if (p >= 1.0F) {
        halfCard(c, x, y, cur[slot], true, 1.0F, bg);
        halfCard(c, x, y, cur[slot], false, 1.0F, bg);
    } else {
        digit(old[slot], before);
        halfCard(c, x, y, cur[slot], true, 1.0F, bg);
        halfCard(c, x, y, old[slot], false, 1.0F, bg);
        if (p < 0.5F) halfCard(c, x, y, old[slot], true, 1.0F - 2.0F * p, flap);
        else halfCard(c, x, y, cur[slot], false, 2.0F * p - 1.0F, flap);
    }
    c.fillRect(x, y + kHalfH - 1, kCardW, 2, colors::rgb565(150, 150, 150));       // khe ban le
    c.fillRect(x, y + kHalfH - 5, 3, 10, colors::rgb565(150, 150, 150));            // chot trai
    c.fillRect(x + kCardW - 3, y + kHalfH - 5, 3, 10, colors::rgb565(150, 150, 150)); // chot phai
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

    const int y = 38 + oy;
    std::tm prev = t;
    if (valid && gFlip < 1.0F) {
        const time_t before = v.localNow - 60;
        gmtime_r(&before, &prev);
    }
    const int now[4] = {t.tm_hour / 10, t.tm_hour % 10, t.tm_min / 10, t.tm_min % 10};
    const int was[4] = {prev.tm_hour / 10, prev.tm_hour % 10, prev.tm_min / 10, prev.tm_min % 10};
    static constexpr int kCardX[4] = {8, 80, 172, 244};
    for (int i = 0; i < 4; ++i)
        flipCard(c, kCardX[i] + ox, y, i, valid ? now[i] : -1, valid ? was[i] : -1);
    c.fillRect(154 + ox, y + 30, 12, 12, colors::Black);
    c.fillRect(154 + ox, y + 66, 12, 12, colors::Black);

    if (v.warning) {
        c.fontText(ox, 154 + oy, v.warning, assets::kTextMedium, colors::Black, 320, true);
    } else if (valid) {
        const lunar::Date d = lunar::fromSolar(t.tm_mday, t.tm_mon + 1, t.tm_year + 1900);
        std::snprintf(text, sizeof(text), "Âm lịch: %d/%d%s - %s %s", d.day, d.month, d.leap ? " nhuận" : "",
                      lunar::can(d.year), lunar::chi(d.year));
        c.fontText(ox, 154 + oy, text, assets::kTextMedium, colors::Black, 320, true);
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
