// SPDX-License-Identifier: AGPL-3.0-or-later
#include "vietmap/arrow_image.h"

#include <algorithm>
#include <cstdlib>

namespace waze_hud {

bool arrowMaskFromRgb(const uint8_t *rgb, int width, int height, ArrowMask &mask) {
    if (!rgb || width < 8 || height < 8 || width > kArrowMaxSide || height > kArrowMaxSide) return false;
    const int count = width * height;
    // Median of the four corners, one pixel in: an arrow touching one corner
    // must not be taken for the background.
    const int corners[4] = {width + 1, 2 * width - 2, (height - 2) * width + 1, (height - 1) * width - 2};
    int background[3];
    for (int channel = 0; channel < 3; ++channel) {
        int values[4];
        for (int i = 0; i < 4; ++i) values[i] = rgb[corners[i] * 3 + channel];
        std::sort(values, values + 4);
        background[channel] = (values[1] + values[2]) / 2;
    }
    // Bien bao cam/canh bao co vien do; mui ten re thi khong.
    int red = 0;
    for (int i = 0; i < count; ++i)
        if (rgb[i * 3] >= 140 && rgb[i * 3 + 1] < 100 && rgb[i * 3 + 2] < 100) ++red;
    mask.sign = red * 100 >= count * 5;
    if (mask.sign) {
        for (int i = 0; i < count; ++i)
            mask.alpha[i] = static_cast<uint8_t>((rgb[i * 3] & 0xE0) | ((rgb[i * 3 + 1] & 0xE0) >> 3) | (rgb[i * 3 + 2] >> 6));
        mask.width = static_cast<uint16_t>(width);
        mask.height = static_cast<uint16_t>(height);
        return true;
    }
    int strongest = 0;
    for (int i = 0; i < count; ++i) {
        int distance = 0;
        for (int channel = 0; channel < 3; ++channel)
            distance = std::max(distance, std::abs(rgb[i * 3 + channel] - background[channel]));
        mask.alpha[i] = static_cast<uint8_t>(distance);
        strongest = std::max(strongest, distance);
    }
    if (strongest < 40) return false;  // a flat picture: nothing to show
    constexpr int kNoise = 20;         // JPEG ringing around the strokes
    for (int i = 0; i < count; ++i) {
        const int distance = mask.alpha[i];
        mask.alpha[i] = distance <= kNoise ? 0
            : static_cast<uint8_t>((distance - kNoise) * 255 / (strongest - kNoise));
    }
    mask.width = static_cast<uint16_t>(width);
    mask.height = static_cast<uint16_t>(height);
    return true;
}

}  // namespace waze_hud
