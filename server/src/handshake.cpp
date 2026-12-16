#include "handshake.h"
#include "shared/helpers.h"
#include "shared/sim/messages.h"
#include <cstddef>

std::expected<Handshake, std::string>
parseHandshake(std::string_view offeredProtocols, const QueryFn &query) {
  using std::to_string;

  Handshake handshake{};

  const auto format = shared::negotiateWireFormat(offeredProtocols);
  if (!format)
    return std::unexpected("Unsupported WebSocket subprotocol");
  handshake.format = *format;

  const auto world = parseGameWorld(query("world"));
  if (!world)
    return std::unexpected("The selected world is not supported");
  handshake.world = *world;

  const auto slots = shared::toNumber<PlayerCount>(query("slots"));
  if (!slots || *slots == 0 || *slots > MAX_PLAYERS_PER_CLIENT)
    return std::unexpected(
        "Invalid slots query parameter: it must be in [1, " + to_string(MAX_PLAYERS_PER_CLIENT) +
        "]"
    );

  for (std::size_t i = 0; i < *slots; ++i) {
    const auto name = query("name" + to_string(i + 1));
    if (!shared::sim::isNameValid(name))
      return std::unexpected("Player name " + to_string(i + 1) + " is invalid");

    handshake.names[i] = std::string(name);
  }

  const auto teamSizeParam = query("team_size");
  if (teamSizeParam.empty()) {
    handshake.game_type = CoopGameType{};
    return handshake;
  }

  const auto teamSize = shared::toNumber<PlayerCount>(teamSizeParam);
  const auto teamCount = shared::toNumber<TeamCount>(query("team_count"));

  if (!teamSize || *teamSize == 0 || *teamSize > MAX_PLAYERS_PER_TEAM || !teamCount ||
      *teamCount == 0 || *teamCount > MAX_TEAMS)
    return std::unexpected(
        "Invalid team_size or team_count query parameter: team_size must be in [1, " +
        to_string(MAX_PLAYERS_PER_TEAM) + "] and team_count must be in [1, " +
        to_string(MAX_TEAMS) + "]"
    );

  if (*slots > *teamSize)
    return std::unexpected("A connection can't bring more players than its team holds");

  handshake.game_type = PvPGameType{.team_size = *teamSize, .team_count = *teamCount};
  return handshake;
}
