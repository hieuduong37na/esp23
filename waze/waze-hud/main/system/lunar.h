#pragma once
// Am lich Viet Nam (mui gio +7), theo thuat toan cua Ho Ngoc Duc
#include <cmath>

namespace waze_hud::lunar {

struct Date { int day, month, year; bool leap; };

inline long jdn(int d, int m, int y) {
    const int a = (14 - m) / 12;
    const long yy = y + 4800 - a, mm = m + 12 * a - 3;
    return d + (153 * mm + 2) / 5 + 365 * yy + yy / 4 - yy / 100 + yy / 400 - 32045;
}
constexpr double kRad = 3.14159265358979323846 / 180.0;

inline long newMoonDay(long k) {
    const double T = k / 1236.85, T2 = T * T, T3 = T2 * T;
    double jd1 = 2415020.75933 + 29.53058868 * k + 0.0001178 * T2 - 0.000000155 * T3;
    jd1 += 0.00033 * std::sin((166.56 + 132.87 * T - 0.009173 * T2) * kRad);
    const double M = (359.2242 + 29.10535608 * k - 0.0000333 * T2 - 0.00000347 * T3) * kRad;
    const double Mp = (306.0253 + 385.81691806 * k + 0.0107306 * T2 + 0.00001236 * T3) * kRad;
    const double F = (21.2964 + 390.67050646 * k - 0.0016528 * T2 - 0.00000239 * T3) * kRad;
    const double c = (0.1734 - 0.000393 * T) * std::sin(M) + 0.0021 * std::sin(2 * M) - 0.4068 * std::sin(Mp)
        + 0.0161 * std::sin(2 * Mp) - 0.0004 * std::sin(3 * Mp) + 0.0104 * std::sin(2 * F)
        - 0.0051 * std::sin(M + Mp) - 0.0074 * std::sin(M - Mp) + 0.0004 * std::sin(2 * F + M)
        - 0.0004 * std::sin(2 * F - M) - 0.0006 * std::sin(2 * F + Mp) + 0.0010 * std::sin(2 * F - Mp)
        + 0.0005 * std::sin(2 * Mp + M);
    const double deltat = T < -11 ? 0.001 + 0.000839 * T + 0.0002261 * T2 - 0.00000845 * T3 - 0.000000081 * T * T3
                                  : -0.000278 + 0.000265 * T + 0.000262 * T2;
    return static_cast<long>(std::floor(jd1 + c - deltat + 0.5 + 7.0 / 24.0));
}

inline int sunSector(long day) {   // trung khi: 0..11
    const double T = (day - 2451545.5 - 7.0 / 24.0) / 36525.0, T2 = T * T;
    const double M = (357.52910 + 35999.05030 * T - 0.0001559 * T2 - 0.00000048 * T * T2) * kRad;
    const double L0 = 280.46645 + 36000.76983 * T + 0.0003032 * T2;
    const double DL = (1.914600 - 0.004817 * T - 0.000014 * T2) * std::sin(M)
        + (0.019993 - 0.000101 * T) * std::sin(2 * M) + 0.000290 * std::sin(3 * M);
    double L = std::fmod((L0 + DL) * kRad, 360 * kRad);
    if (L < 0) L += 360 * kRad;
    return static_cast<int>(L / (30 * kRad));
}

inline long month11(int y) {
    const long off = jdn(31, 12, y) - 2415021;
    const long k = static_cast<long>(off / 29.530588853);
    long nm = newMoonDay(k);
    if (sunSector(nm) >= 9) nm = newMoonDay(k - 1);
    return nm;
}

inline Date fromSolar(int dd, int mm, int yy) {
    const long day = jdn(dd, mm, yy);
    const long k = static_cast<long>((day - 2415021.076998695) / 29.530588853);
    long start = newMoonDay(k + 1);
    if (start > day) start = newMoonDay(k);
    long a11 = month11(yy), b11 = a11;
    int year;
    if (a11 >= start) { year = yy; a11 = month11(yy - 1); }
    else { year = yy + 1; b11 = month11(yy + 1); }
    const int diff = static_cast<int>((start - a11) / 29);
    Date out{static_cast<int>(day - start + 1), diff + 11, year, false};
    if (b11 - a11 > 365) {   // nam nhuan
        const long k11 = static_cast<long>((a11 - 2415021.076998695) / 29.530588853 + 0.5);
        int i = 1;
        int arc = sunSector(newMoonDay(k11 + i));
        int last;
        do { last = arc; ++i; arc = sunSector(newMoonDay(k11 + i)); } while (arc != last && i < 14);
        const int leapOff = i - 1;
        if (diff >= leapOff) { out.month = diff + 10; out.leap = diff == leapOff; }
    }
    if (out.month > 12) out.month -= 12;
    if (out.month >= 11 && diff < 4) out.year -= 1;
    return out;
}

inline const char *can(int year) {
    static const char *const k[] = {"Canh", "Tân", "Nhâm", "Quý", "Giáp", "Ất", "Bính", "Đinh", "Mậu", "Kỷ"};
    return k[year % 10];
}
inline const char *chi(int year) {
    static const char *const k[] = {"Thân", "Dậu", "Tuất", "Hợi", "Tý", "Sửu", "Dần", "Mão", "Thìn", "Tỵ", "Ngọ", "Mùi"};
    return k[year % 12];
}

}  // namespace waze_hud::lunar
