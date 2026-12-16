#pragma once

#include <cstdint>
#include <string_view>

inline constexpr uint16_t SCREEN_WIDTH = 1000;
inline constexpr uint16_t SCREEN_HEIGHT = 800;
inline constexpr uint8_t TARGET_FPS = 144;
inline constexpr uint8_t LP_FONT_SIZE = 20;
inline constexpr uint8_t STAR_COUNT = 150;
inline constexpr uint8_t STATUS_FONT_SIZE = 20;
inline constexpr uint8_t MAX_PLAYERS_ON_THIS_MACHINE = 2;
inline constexpr uint8_t MAX_PARTICLES = 128;
inline constexpr std::string_view DEFAULT_SERVER_URL = "wss://supergame.levynkeneng.dev";
