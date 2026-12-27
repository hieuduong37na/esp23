// SPDX-License-Identifier: AGPL-3.0-or-later
// Nhan du lieu VIETMAP LIVE (iPhone), chuyen tu vietmap_session.cpp cua VietmapHUD-C3.
#pragma once
#include "vietmap/arrow_image.h"
#include "vietmap/vietmap_decoder.h"

namespace waze_hud {

class VietmapLink {
public:
    void reset();  // moi lan dien thoai noi vao
    void feed(bool h50, const uint8_t *data, std::size_t length);
    void tick();
    bool active() const { return active_; }  // dien thoai dang noi la VIETMAP LIVE

private:
    static void frameEntry(const vmhud::Frame &frame, void *context);
    VietmapDecoder decoder_{[](const uint8_t *jpeg, std::size_t size, void *) {
        if (!ArrowStore::instance().decode(jpeg, size)) return 0;
        const bool sign = ArrowStore::instance().lock().sign;
        ArrowStore::instance().unlock();
        return sign ? 2 : 1;
    }, nullptr};
    vmhud::Receiver<5120> receiver_;
    bool h50_{false};
    bool active_{false};
};

}  // namespace waze_hud
