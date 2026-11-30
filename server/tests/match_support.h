#pragma once

/// Helpers for driving a `Game` through real ticks and reading what it put on
/// the wire.
///
/// Assertions go through the broadcast payload rather than through getters,
/// deliberately: what a client actually receives is the server's contract, and
/// a test that reads private state through a friend accessor would pass even
/// if the state never reached anybody.

#include "fake_connection.h"
#include "game.h"
#include "nlohmann/json.hpp"
#include "shared/helpers.h"
#include "shared/sim/constants.h"
#include "shared/sim/messages.h"
#include <cstddef>
#include <optional>
#include <string_view>

namespace test_support {

/// Steps @p game at the fixed tick rate until @p predicate holds, up to
/// @p maxTicks. Returns whether it held.
///
/// Always ticks at least once, and checks the predicate only after a tick -
/// predicates here read the broadcast state, which does not exist until the
/// first `update()`. The budget is generous because the coop entrance phase
/// is time-based (several seconds of sim time), and bounded so a
/// never-satisfied condition fails the case instead of hanging the suite.
template <typename Predicate>
bool stepUntil(Game &game, Predicate predicate, int maxTicks = 1200) {
  for (int tick = 0; tick < maxTicks; ++tick) {
    game.update(FIXED_DT);

    if (predicate())
      return true;
  }

  return false;
}

/// Readies every player on @p ws - setup for cases that aren't about ready.
/// The wire readies one player at a time (L74); this replaces the old
/// whole-connection `Game::setPlayersReady`.
inline void readyConnection(Game &game, WsConnection *ws, bool ready) {
  for (const auto &player : game.getPlayers()) {
    if (player && player->ws == ws)
      game.setPlayerReady(player->id, ready, ws);
  }
}

/// The coop state carried by @p connection's most recent frame.
inline CoopGameState coopState(const FakeConnection &connection) {
  return connection.lastEnvelope().at("payload").get<CoopGameState>();
}

inline shared::sim::PvPGameState pvpState(const FakeConnection &connection) {
  return connection.lastEnvelope().at("payload").get<PvPGameState>();
}

/// Steps @p game past the players' fly-in, after which they accept movement.
inline bool stepPastCoopEntrance(Game &game, const FakeConnection &connection) {
  return stepUntil(game, [&] {
    return coopState(connection).phase != shared::sim::CoopGamePhase::PLAYERS_ENTRANCE;
  });
}

inline bool stepToPvPFight(Game &game, const FakeConnection &connection) {
  return stepUntil(game, [&] {
    return pvpState(connection).phase == shared::sim::PvPGamePhase::PLAYERS_FIGHT;
  });
}

/// One player from a broadcast coop state, looked up by id.
///
/// Vacancy is the `std::optional` itself now - there is no count field on the
/// wire to bound a scan by, and no implicit id-0 sentinel to skip.
inline std::optional<shared::sim::PlayerState>
findPlayer(const shared::sim::CoopGameState &state, shared::sim::PlayerId id) {
  for (const auto &player : state.players) {
    if (player && player->id == id)
      return player;
  }

  return std::nullopt;
}

/// Same for PvP, searching every engaged team slot.
inline std::optional<shared::sim::PlayerState>
findPlayer(const shared::sim::PvPGameState &state, shared::sim::PlayerId id) {
  for (const auto &team : state.teams) {
    if (!team)
      continue;

    for (const auto &player : team->players) {
      if (player && player->id == id)
        return player;
    }
  }

  return std::nullopt;
}

/// How many player slots the broadcast actually carries.
inline std::size_t livePlayers(const shared::sim::CoopGameState &state) {
  return shared::count_optional(state.players);
}

inline std::size_t livePlayers(const shared::sim::PvPGameState &state) {
  std::size_t found = 0;

  for (const auto &team : state.teams) {
    if (team)
      found += shared::count_optional(team->players);
  }

  return found;
}

/// The team carrying @p id, or nullptr. Teams are looked up by id rather than
/// by slot for the same reason players are.
inline const shared::sim::TeamState *teamById(const shared::sim::PvPGameState &state, shared::sim::TeamId id) {
  for (const auto &team : state.teams) {
    if (team && team->id == id)
      return &team.value();
  }

  return nullptr;
}

/// Whether any player in @p state carries @p name.
///
/// Name-based rather than id-based on purpose: the name-patching cases must
/// keep holding across the id-namespace collapse, which changed *which* ids
/// show up here. A missing patch still leaves the name empty, so this keeps
/// the assertion's teeth either way.
inline bool hasPlayerNamed(const shared::sim::CoopGameState &state, std::string_view name) {
  for (const auto &player : state.players) {
    if (player && player->name == name)
      return true;
  }

  return false;
}

inline bool hasPlayerNamed(const shared::sim::PvPGameState &state, std::string_view name) {
  for (const auto &team : state.teams) {
    if (!team)
      continue;

    for (const auto &player : team->players) {
      if (player && player->name == name)
        return true;
    }
  }

  return false;
}

} // namespace test_support
