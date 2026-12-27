// SPDX-License-Identifier: AGPL-3.0-or-later
#include "vietmap/vietmap_decoder.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace waze_hud {
namespace {
constexpr uint8_t kCmdNavigation = 0x00;
constexpr uint8_t kCmdCamera = 0x01;
constexpr uint8_t kCmdHeartbeat = 0x02;
constexpr uint8_t kCmdNavigationImage = 0x40;

constexpr uint8_t kDirectionEnd = 0xFF;
constexpr uint32_t kNoGuidance = 0xFFFFFFFFU;
// "Nothing ahead" is sent as 100 km, cut to 16 bits by the app.
constexpr uint16_t kNoCameraDistance = 100000U & 0xFFFFU;

constexpr int kVietnamOffsetMinutes = 7 * 60;
constexpr uint32_t kEarliestClock = 1735689600U;  // 2025-01-01, rejects uptime counters

constexpr uint64_t kSpeedFreshMs = 3000;
constexpr uint64_t kNavigationFreshMs = 10000;
constexpr uint64_t kCameraFreshMs = 5000;
constexpr uint64_t kLimitHoldMs = 5000;
constexpr uint64_t kSignalLostMs = 10000;

bool expired(uint64_t sinceMs, uint64_t nowMs, uint64_t limitMs) {
    return nowMs > sinceMs && nowMs - sinceMs > limitMs;
}

// Copies UTF-8 without splitting a character, stopping at NUL padding.
template <std::size_t Size>
void copyText(std::array<char, Size> &target, const uint8_t *text, std::size_t length) {
    std::size_t end = 0;
    while (end < length && text[end] != 0) ++end;
    // The fixed layout may already cut a character at 80 bytes: drop its remains.
    std::size_t limit = std::min(end, Size - 1);
    if (limit > 0) {
        std::size_t lead = limit;
        while (lead > 0 && (text[lead - 1] & 0xC0) == 0x80) --lead;
        if (lead > 0) {
            const uint8_t first = text[lead - 1];
            const std::size_t need = first < 0x80 ? 1 : first >= 0xF0 ? 4 : first >= 0xE0 ? 3 : first >= 0xC0 ? 2 : 1;
            if (lead - 1 + need > limit) limit = lead - 1;
        } else {
            limit = 0;
        }
    }
    std::memcpy(target.data(), text, limit);
    std::memset(target.data() + limit, 0, Size - limit);
}

// The fonts have no degree sign: "31°" becomes "31 độ".
template <std::size_t Size>
void spellDegrees(std::array<char, Size> &text) {
    static constexpr char kSign[] = "\xC2\xB0";
    static constexpr char kWord[] = " độ";
    char *sign = std::strstr(text.data(), kSign);
    if (!sign || std::strlen(text.data()) + sizeof(kWord) - sizeof(kSign) >= Size) return;
    std::memmove(sign + sizeof(kWord) - 1, sign + sizeof(kSign) - 1, std::strlen(sign + sizeof(kSign) - 1) + 1);
    std::memcpy(sign, kWord, sizeof(kWord) - 1);
}

bool plausibleSpeed(unsigned kmh) { return kmh <= 300; }

// Only type 0 (the limit in force) is confirmed by a capture. The other codes
// are not documented, so they are shown generically and logged for study.
AlertKind alertKind(uint8_t, uint8_t limitKmh) {
    return limitKmh > 0 ? AlertKind::SpeedCamera : AlertKind::Hazard;
}
}  // namespace

void VietmapDecoder::reset() {
    // The arrow revision keeps counting: the display compares it with the last
    // one it drew, which may date from before this reset.
    const uint32_t revision = state_.arrowRevision;
    state_ = {};
    sign_.reset();
    state_.arrowRevision = revision;
}

void VietmapDecoder::connected() {
    reset();
    state_.connected = true;
    imageUsable_ = false;
    heartbeatSpeed_ = {};
    navigationSpeed_ = {};
    lastFrameMs_ = lastNavigationMs_ = lastCameraMs_ = lastLimitMs_ = 0;
    state_.fromVietmap = true;
}

void VietmapDecoder::disconnected() {
    reset();
    imageUsable_ = false;
}

void VietmapDecoder::updateSpeed(uint64_t nowMs) {
    // The speed is present in two messages and either may stay at zero, so the
    // larger of the recent ones is the real one.
    int speed = 0;
    for (const SpeedSample *sample : {&heartbeatSpeed_, &navigationSpeed_})
        if (sample->valid && !expired(sample->atMs, nowMs, kSpeedFreshMs)) speed = std::max(speed, sample->kmh);
    state_.speedKmh = speed;
}

void VietmapDecoder::handleNavigation(const vmhud::Frame &frame, const vmhud::Nav &nav, uint64_t nowMs) {
    lastNavigationMs_ = nowMs;
    if (plausibleSpeed(nav.speed)) navigationSpeed_ = {nav.speed, nowMs, true};

    const bool active = nav.direction != kDirectionEnd && nav.distance != kNoGuidance;

    // Command 0x40 carries: 1 + flag 0 = no picture, 1 + flag 1 = same picture
    // as before, otherwise the length of a new JPEG. Command 0x00 has no
    // picture: the previous arrow may be wrong by then, so it is hidden.
    bool showImage = false;
    if (frame.command == kCmdNavigationImage) {
        const uint32_t length = vmhud::be32(frame.payload + 1);
        if (length == 1) {
            showImage = imageUsable_ && frame.payload[5] == 1;
        } else {
            const int kind = imageHandler_ ? imageHandler_(frame.payload + 5, length, context_) : 0;
            imageUsable_ = kind != 0;
            imageSign_ = kind == 2;
            if (imageUsable_) ++state_.arrowRevision;
            showImage = imageUsable_;
        }
    }

    state_.navigationActive = active;
    copyText(state_.currentStreet, nav.current, nav.currentSize);
    if (!active) {
        // While idle the "next road" field carries information such as weather.
        state_.maneuver = Maneuver::None;
        state_.arrowVisible = false;
        state_.maneuverDistanceM = -1;
        state_.signAhead = false;
        sign_.reset();
        state_.nextStreet = {};
        state_.eta = {};
        state_.remainingMinutes = 0;
        state_.remainingMeters = 0;
        state_.remainingKm = 0.0F;
        return;
    }

    const int distance = static_cast<int>(std::min<uint32_t>(nav.distance, 9999999U));
    state_.signAhead = (showImage && imageSign_) || isSignText(nav.next, nav.nextSize);
    if (state_.signAhead) {
        // Bien bao len hang tren; giu lai lenh re va ten duong cua goi re truoc do
        state_.signImage = showImage;
        state_.signDistanceM = distance;
        const int turn = state_.maneuver == Maneuver::AppImage ? state_.maneuverDistanceM : -1;
        state_.maneuverDistanceM = sign_.signFrame(distance, turn);
        state_.maneuver = state_.maneuverDistanceM >= 0 ? Maneuver::AppImage : Maneuver::None;
        if (state_.maneuver == Maneuver::None) state_.nextStreet = {};
    } else {
        sign_.turnFrame();
        state_.maneuver = Maneuver::AppImage;
        state_.arrowVisible = showImage;
        state_.maneuverDistanceM = distance;
        copyText(state_.nextStreet, nav.next, nav.nextSize);
    }

    const uint32_t remainingSeconds = nav.hours * 3600U + nav.minutes * 60U + std::min<uint8_t>(nav.timeThird, 59);
    state_.remainingMinutes = static_cast<int>((remainingSeconds + 30U) / 60U);
    state_.remainingMeters = static_cast<int>(std::min<uint32_t>(nav.remainingDistance, 99999999U));
    state_.remainingKm = static_cast<float>(state_.remainingMeters) / 1000.0F;
    state_.eta = {};
    if (remainingSeconds > 0 && state_.clockUnixSeconds > 0) {
        const int64_t arrival = state_.clockUnixSeconds + kVietnamOffsetMinutes * 60 + remainingSeconds;
        const int minute = static_cast<int>((arrival / 60) % 1440);
        std::snprintf(state_.eta.data(), state_.eta.size(), "%02d:%02d", minute / 60, minute % 60);
    }
}

void VietmapDecoder::handleCameras(const uint8_t *slots, std::size_t size, uint64_t nowMs) {
    lastCameraMs_ = nowMs;
    state_.nearestAlert = {};
    state_.upcomingAlertCount = 0;
    for (std::size_t offset = 0; offset + 4 <= size; offset += 4) {
        const uint8_t type = slots[offset];
        const uint16_t distance = vmhud::be16(slots + offset + 1);
        const uint8_t limit = slots[offset + 3];
        if (type == 0) {
            if (limit > 0) {
                state_.speedLimitKmh = limit;
                lastLimitMs_ = nowMs;
            }
            continue;
        }
        if (distance == kNoCameraDistance) continue;
        AlertState alert{};
        alert.kind = alertKind(type, limit);
        alert.distanceM = distance;
        alert.valueKmh = limit;
        if (state_.nearestAlert.kind == AlertKind::None) state_.nearestAlert = alert;
        else state_.upcomingAlerts[state_.upcomingAlertCount++] = alert;
    }
}

bool VietmapDecoder::handle(const vmhud::Frame &frame, uint64_t nowMs) {
    bool known = false;
    if (!frame.legacy && frame.timestamp >= kEarliestClock) {
        state_.clockUnixSeconds = frame.timestamp;
        state_.timezoneOffsetMinutes = kVietnamOffsetMinutes;
        state_.clockSyncMonotonicMs = nowMs;
    }
    switch (frame.command) {
        case kCmdNavigation:
        case kCmdNavigationImage: {
            vmhud::Nav nav;
            if (!vmhud::navigation(frame, nav)) return false;
            handleNavigation(frame, nav, nowMs);
            known = true;
            break;
        }
        case kCmdCamera:
            if (frame.size != 4 && frame.size != 8) return false;
            handleCameras(frame.payload, frame.size, nowMs);
            known = true;
            break;
        case kCmdHeartbeat:
            if (frame.size == 2 && plausibleSpeed(vmhud::be16(frame.payload)))
                heartbeatSpeed_ = {vmhud::be16(frame.payload), nowMs, true};
            else if (frame.size == 1 && frame.payload[0] != 0xFF)
                heartbeatSpeed_ = {frame.payload[0], nowMs, true};
            known = true;
            break;
        default:
            break;
    }
    if (!known) return false;
    lastFrameMs_ = nowMs;
    state_.connected = true;
    state_.hasProducerState = true;
    state_.signalStale = false;
    updateSpeed(nowMs);
    return true;
}

bool VietmapDecoder::tick(uint64_t nowMs) {
    if (!state_.hasProducerState) return false;
    if (expired(lastFrameMs_, nowMs, kSignalLostMs)) {
        reset();
        state_.connected = true;
        state_.signalStale = true;
        return true;
    }
    bool changed = false;
    const int previousSpeed = state_.speedKmh;
    updateSpeed(nowMs);
    changed |= previousSpeed != state_.speedKmh;
    if (state_.navigationActive && expired(lastNavigationMs_, nowMs, kNavigationFreshMs)) {
        state_.navigationActive = false;
        state_.signAhead = false;
        sign_.reset();
        state_.maneuver = Maneuver::None;
        state_.arrowVisible = false;
        state_.nextStreet = {};
        state_.eta = {};
        changed = true;
    }
    if (state_.nearestAlert.kind != AlertKind::None && expired(lastCameraMs_, nowMs, kCameraFreshMs)) {
        state_.nearestAlert = {};
        state_.upcomingAlertCount = 0;
        changed = true;
    }
    if (state_.speedLimitKmh > 0 && expired(lastLimitMs_, nowMs, kLimitHoldMs)) {
        state_.speedLimitKmh = 0;
        changed = true;
    }
    return changed;
}

}  // namespace waze_hud
