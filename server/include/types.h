#pragma once

#include "shared/sim/constants.h"
#include "shared/wire.h"
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

using GameId = uint32_t;
using ServerPlayerId = uint32_t;

struct WsConnection {
  virtual ~WsConnection() = default;
  virtual void send(std::string_view payload) = 0;
  virtual shared::WireFormat format() const = 0;
};

struct PerSocketPlayers {
  std::array<
      std::optional<std::pair<ServerPlayerId, std::string>>,
      shared::sim::MAX_PLAYERS_PER_CLIENT>
      players{};
  WsConnection *ws{};
};

enum class GameWorld : uint8_t { FLAT, RAIL };

inline std::optional<GameWorld> parseGameWorld(std::string_view str) {
  if (str.empty() || str == "flat")
    return GameWorld::FLAT;
  if (str == "rail")
    return GameWorld::RAIL;
  return std::nullopt;
}
