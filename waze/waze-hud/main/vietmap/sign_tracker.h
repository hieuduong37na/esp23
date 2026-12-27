// VIETMAP chi gui MOT o dan duong: khi gan bien bao, lenh re bi thay bang bien
// ("Sap ..."). Lop nay nho khoang cach re va tru dan theo quang duong da di,
// suy ra tu khoang cach toi bien dang giam.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>

namespace waze_hud {

// Chu di kem khi o dan duong dang chua bien bao thay cho lenh re
inline bool isSignText(const uint8_t *text, std::size_t size) {
    for (const char *prefix : {"Sắp ", "Tốc độ "}) {
        const std::size_t n = std::strlen(prefix);
        if (size >= n && std::memcmp(text, prefix, n) == 0) return true;
    }
    return false;
}

class SignTracker {
public:
    void reset() { active_ = false; }
    void turnFrame() { active_ = false; }
    // turnM: khoang cach re dang hien. Tra ve khoang cach re con lai, -1 neu da qua / khong co.
    int signFrame(int signM, int turnM) {
        if (!active_ || signM > lastSign_ + 30) {  // bien moi: lay moc moi
            active_ = true;
            signStart_ = signM;
            turnStart_ = turnM;
        }
        lastSign_ = signM;
        if (turnStart_ < 0) return -1;
        int left = turnStart_ - (signStart_ - signM);
        if (left > turnStart_) left = turnStart_;
        if (left <= 0) { turnStart_ = -1; return -1; }
        return left;
    }

private:
    bool active_{false};
    int signStart_{0}, turnStart_{-1}, lastSign_{0};
};

}  // namespace waze_hud
