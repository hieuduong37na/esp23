// SPDX-License-Identifier: AGPL-3.0-or-later
// VIETMAP LIVE (iOS) never sends a usable turn code: the direction byte is
// always 0xFE. The turn arrow travels as a small JPEG instead. It is reduced to
// an alpha mask here so the HUD can tint and blend it like its own icons.
#pragma once

#include <cstddef>
#include <cstdint>

namespace waze_hud {

constexpr int kArrowMaxSide = 64;

struct ArrowMask {
    bool sign{false};  // anh la bien bao (co vien do): alpha[] luu mau RGB332
    uint16_t width{0};
    uint16_t height{0};
    uint8_t alpha[kArrowMaxSide * kArrowMaxSide]{};
};

// The app flattens a transparent icon onto an opaque background before encoding.
// Opacity is therefore recovered as the distance from the corner color.
// Returns false when the picture has no visible drawing.
bool arrowMaskFromRgb(const uint8_t *rgb, int width, int height, ArrowMask &mask);

// Decodes a baseline JPEG with the decoder in the ESP32-C3 ROM.
bool arrowMaskFromJpeg(const uint8_t *jpeg, std::size_t size, ArrowMask &mask);

// Latest arrow, written by the Vietmap task and read by the UI task.
class ArrowStore {
public:
    static ArrowStore &instance();
    bool init();
    // Chi giu mot ban anh de tiet kiem RAM: giai ma va ve deu khoa truc tiep.
    bool decode(const uint8_t *jpeg, std::size_t size);
    const ArrowMask &lock() const;
    void unlock() const;

private:
    ArrowStore() = default;
    void *mutex_{nullptr};
    ArrowMask mask_{};
};

}  // namespace waze_hud
