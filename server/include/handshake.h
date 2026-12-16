#pragma once

#include "game.h"
#include "shared/sim/constants.h"
#include "shared/wire.h"
#include "types.h"
#include <array>
#include <expected>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

/// What a connection asks for in its WebSocket upgrade: the wire format (from
/// its subprotocol offer), the world and mode, and a name per claimed slot.
struct Handshake {
  shared::WireFormat format{};
  GameWorld world{};
  GameType game_type{};
  std::array<std::optional<std::string>, MAX_PLAYERS_PER_CLIENT> names{};
};

/// A query parameter's value, or an empty view when it's absent (as uWS's
/// `getQuery`).
using QueryFn = std::function<std::string_view(std::string_view)>;

/// The handshake, or the reason for a 400.
std::expected<Handshake, std::string>
parseHandshake(std::string_view offeredProtocols, const QueryFn &query);
