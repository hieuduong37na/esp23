#pragma once

#include <cstdint>

namespace waze_hud::colors {

constexpr uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return static_cast<uint16_t>(((r & 0xF8U) << 8U) | ((g & 0xFCU) << 3U) | (b >> 3U));
}

constexpr uint16_t Background = rgb565(0, 0, 0);
constexpr uint16_t Panel = rgb565(0, 0, 0);
constexpr uint16_t Foreground = rgb565(255, 255, 255);
constexpr uint16_t Muted = rgb565(255, 255, 255);
constexpr uint16_t Red = rgb565(255, 0, 0);
constexpr uint16_t DarkRed = rgb565(220, 0, 0);
constexpr uint16_t Blue = rgb565(255, 255, 255);
constexpr uint16_t Amber = rgb565(255, 220, 0);
constexpr uint16_t Green = rgb565(255, 255, 255);
constexpr uint16_t White = rgb565(255, 255, 255);
constexpr uint16_t Black = rgb565(0, 0, 0);
constexpr uint16_t Cyan = rgb565(255, 255, 0);

}  // namespace waze_hud::colors
