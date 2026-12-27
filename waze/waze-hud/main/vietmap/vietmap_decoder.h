// SPDX-License-Identifier: AGPL-3.0-or-later
// Turns VIETMAP LIVE HUD frames into the HudState shown on the display.
// Portable: no ESP-IDF calls, so tools/host_test covers it on a PC.
#pragma once

#include "vietmap/sign_tracker.h"
#include "state/hud_state.h"
#include "vietmap/hud_codec.h"
#include <cstddef>
#include <cstdint>

namespace waze_hud {

class VietmapDecoder {
public:
    // Returns whether the picture could be turned into an arrow.
    // Tra ve 0: loi anh, 1: mui ten, 2: bien bao (co vien do)
    using ImageHandler = int (*)(const uint8_t *jpeg, std::size_t size, void *context);

    VietmapDecoder(ImageHandler handler, void *context) : imageHandler_(handler), context_(context) {}

    void connected();
    void disconnected();
    // Both return true when state() must be published.
    bool handle(const vmhud::Frame &frame, uint64_t nowMs);
    bool tick(uint64_t nowMs);

    const HudState &state() const { return state_; }

private:
    SignTracker sign_;
    void reset();
    void handleNavigation(const vmhud::Frame &frame, const vmhud::Nav &nav, uint64_t nowMs);
    void handleCameras(const uint8_t *slots, std::size_t size, uint64_t nowMs);
    void updateSpeed(uint64_t nowMs);

    struct SpeedSample {
        int kmh{0};
        uint64_t atMs{0};
        bool valid{false};
    };

    HudState state_{};
    ImageHandler imageHandler_;
    void *context_;
    bool imageUsable_{false};
    bool imageSign_{false};
    SpeedSample heartbeatSpeed_{};
    SpeedSample navigationSpeed_{};
    uint64_t lastFrameMs_{0};
    uint64_t lastNavigationMs_{0};
    uint64_t lastCameraMs_{0};
    uint64_t lastLimitMs_{0};
};

}  // namespace waze_hud
