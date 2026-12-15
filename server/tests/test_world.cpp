/// Online Rail (L89): the world a connection asks for, the pools that keep
/// worlds apart, and the sim each game starts.
///
/// The interface these cases are written against:
/// - `GameWorld` (`FLAT`, `RAIL`) and `parseGameWorld(std::string_view)` in
///   `types.h`: `"flat"`/`"rail"`, an absent parameter (empty) as `FLAT` so the
///   native client keeps working, anything else `std::nullopt` (a 400).
/// - A trailing `GameWorld` parameter, defaulting to `FLAT`, on `CoopGame`'s
///   and `PvPGame`'s constructors and on `GameManager::joinOrCreate*Game`.
///
/// Which sim runs is read off the broadcast, not a getter: once the fly-in is
/// over, each ship sits at its world's entrance end.

#include "fake_connection.h"
#include "game.h"
#include "game_manager.h"
#include "match_support.h"
#include "shared/sim/messages.h"
#include "shared/sim/world.h"
#include "types.h"
#include <cmath>
#include <numbers>
#include <testing/testing.hpp>

using shared::sim::FlatWorld;
using shared::sim::RailWorld;
using test_support::coopState;
using test_support::FakeConnection;
using test_support::fakeConnection;
using test_support::findPlayer;
using test_support::pvpState;
using test_support::readyConnection;
using test_support::stepPastCoopEntrance;
using test_support::stepToPvPFight;

namespace {

constexpr float TOLERANCE = 1e-3f;
constexpr float PI = std::numbers::pi_v<float>;

/// Where a ship facing @p orientation ends its fly-in, along z.
template <class W> float entranceEndZ(float orientation) {
  return W::playerEntrance(orientation).trajectory.end.z;
}

void startCoopMatch(CoopGame &game, FakeConnection &first, FakeConnection &second) {
  REQUIRE(game.addPlayers(fakeConnection(first, {1})));
  REQUIRE(game.addPlayers(fakeConnection(second, {2})));

  readyConnection(game, &first, true);
  readyConnection(game, &second, true);
  REQUIRE(game.isRunning());
}

void startDuelMatch(PvPGame &game, FakeConnection &first, FakeConnection &second) {
  REQUIRE(game.addPlayers(fakeConnection(first, {1})));
  REQUIRE(game.addPlayers(fakeConnection(second, {2})));

  readyConnection(game, &first, true);
  readyConnection(game, &second, true);
  REQUIRE(game.isRunning());
}

float coopPlayerZ(const FakeConnection &connection, shared::sim::PlayerId id) {
  const auto player = findPlayer(coopState(connection), id);
  REQUIRE(player.has_value());

  return player->position.z;
}

float pvpPlayerZ(const FakeConnection &connection, shared::sim::PlayerId id) {
  const auto player = findPlayer(pvpState(connection), id);
  REQUIRE(player.has_value());

  return player->position.z;
}

} // namespace

// --- The handshake's parameter -----------------------------------------------

TEST(world_parses_flat_and_rail) {
  CHECK(parseGameWorld("flat") == GameWorld::FLAT);
  CHECK(parseGameWorld("rail") == GameWorld::RAIL);
}

/// The native client predates the parameter and never sends it.
TEST(world_absent_means_flat) {
  CHECK(parseGameWorld("") == GameWorld::FLAT);
}

TEST(world_rejects_anything_else) {
  CHECK(!parseGameWorld("RAIL").has_value());
  CHECK(!parseGameWorld("3d").has_value());
  CHECK(!parseGameWorld("rail ").has_value());
  CHECK(!parseGameWorld("flatrail").has_value());
}

// --- The sim each game starts ------------------------------------------------

/// Guards the cases below: if both worlds put their ships at the same z, a
/// game in the wrong world would still pass them.
TEST(world_entrance_ends_differ_between_worlds) {
  CHECK(std::abs(entranceEndZ<FlatWorld>(0) - entranceEndZ<RailWorld>(0)) > 1.0f);
  CHECK(std::abs(entranceEndZ<RailWorld>(0) - entranceEndZ<RailWorld>(PI)) > 1.0f);
}

TEST(coop_defaults_to_the_flat_world) {
  FakeConnection a, b;
  CoopGame game;
  startCoopMatch(game, a, b);

  REQUIRE(stepPastCoopEntrance(game, a));
  CHECK_NEAR(coopPlayerZ(a, 1), entranceEndZ<FlatWorld>(0), TOLERANCE);
}

TEST(coop_in_the_rail_world_runs_the_rail_sim) {
  FakeConnection a, b;
  CoopGame game{GameWorld::RAIL};
  startCoopMatch(game, a, b);

  REQUIRE(stepPastCoopEntrance(game, a));
  CHECK_NEAR(coopPlayerZ(a, 1), entranceEndZ<RailWorld>(0), TOLERANCE);
  CHECK_NEAR(coopPlayerZ(a, 2), entranceEndZ<RailWorld>(0), TOLERANCE);
}

TEST(pvp_defaults_to_the_flat_world) {
  FakeConnection a, b;
  PvPGame game{/*team_size=*/1, /*team_count=*/2};
  startDuelMatch(game, a, b);

  REQUIRE(stepToPvPFight(game, a));
  CHECK_NEAR(pvpPlayerZ(a, 1), entranceEndZ<FlatWorld>(0), TOLERANCE);
}

/// Team 2 faces team 1 from the far end (orientation π, L93).
TEST(pvp_in_the_rail_world_runs_the_rail_sim_with_teams_at_both_ends) {
  FakeConnection a, b;
  PvPGame game{/*team_size=*/1, /*team_count=*/2, GameWorld::RAIL};
  startDuelMatch(game, a, b);

  REQUIRE(stepToPvPFight(game, a));

  const auto team1 = findPlayer(pvpState(a), 1);
  const auto team2 = findPlayer(pvpState(a), 2);
  REQUIRE(team1.has_value());
  REQUIRE(team2.has_value());

  CHECK_NEAR(team1->position.z, entranceEndZ<RailWorld>(team1->orientation), TOLERANCE);
  CHECK_NEAR(team2->position.z, entranceEndZ<RailWorld>(team2->orientation), TOLERANCE);
  CHECK(std::abs(team1->position.z - team2->position.z) > 1.0f);
}

/// Every connection gets the same frame, whichever world (one sim, one state).
TEST(rail_coop_broadcasts_the_same_state_to_every_connection) {
  FakeConnection a, b;
  CoopGame game{GameWorld::RAIL};
  startCoopMatch(game, a, b);

  REQUIRE(stepPastCoopEntrance(game, a));
  CHECK_EQ(a.sent.back(), b.sent.back());
}

// --- Matchmaking keeps worlds apart ------------------------------------------

TEST(manager_matches_two_rail_coop_seekers_into_the_same_game) {
  FakeConnection a, b;
  GameManager manager;

  const auto *first = manager.joinOrCreateCoopGame(fakeConnection(a, {1}), GameWorld::RAIL);
  const auto *second = manager.joinOrCreateCoopGame(fakeConnection(b, {2}), GameWorld::RAIL);

  REQUIRE(first != nullptr);
  REQUIRE(second != nullptr);
  CHECK_EQ(first->id, second->id);
}

TEST(manager_never_puts_flat_and_rail_coop_seekers_together) {
  FakeConnection a, b;
  GameManager manager;

  const auto *flat = manager.joinOrCreateCoopGame(fakeConnection(a, {1}), GameWorld::FLAT);
  const auto *rail = manager.joinOrCreateCoopGame(fakeConnection(b, {2}), GameWorld::RAIL);

  REQUIRE(flat != nullptr);
  REQUIRE(rail != nullptr);
  CHECK(flat->id != rail->id);
}

/// The default stays Flat, so callers that predate L89 still meet each other.
TEST(manager_matches_a_defaulted_and_an_explicit_flat_coop_seeker) {
  FakeConnection a, b;
  GameManager manager;

  const auto *first = manager.joinOrCreateCoopGame(fakeConnection(a, {1}));
  const auto *second = manager.joinOrCreateCoopGame(fakeConnection(b, {2}), GameWorld::FLAT);

  REQUIRE(first != nullptr);
  REQUIRE(second != nullptr);
  CHECK_EQ(first->id, second->id);
}

TEST(manager_matches_two_rail_duel_seekers_into_the_same_game) {
  FakeConnection a, b;
  GameManager manager;

  const auto *first = manager.joinOrCreatePvPGame(fakeConnection(a, {1}), 1, 2, GameWorld::RAIL);
  const auto *second = manager.joinOrCreatePvPGame(fakeConnection(b, {2}), 1, 2, GameWorld::RAIL);

  REQUIRE(first != nullptr);
  REQUIRE(second != nullptr);
  CHECK_EQ(first->id, second->id);
}

TEST(manager_never_puts_flat_and_rail_duel_seekers_together) {
  FakeConnection a, b;
  GameManager manager;

  const auto *flat = manager.joinOrCreatePvPGame(fakeConnection(a, {1}), 1, 2, GameWorld::FLAT);
  const auto *rail = manager.joinOrCreatePvPGame(fakeConnection(b, {2}), 1, 2, GameWorld::RAIL);

  REQUIRE(flat != nullptr);
  REQUIRE(rail != nullptr);
  CHECK(flat->id != rail->id);
}

/// A full Rail game started from the pool really runs the Rail sim: the world
/// survives the trip through `GameManager` into the game it creates.
TEST(manager_starts_a_rail_coop_game_in_the_rail_world) {
  FakeConnection a, b;
  GameManager manager;

  auto *game = manager.joinOrCreateCoopGame(fakeConnection(a, {1}), GameWorld::RAIL);
  REQUIRE(game != nullptr);
  REQUIRE(manager.joinOrCreateCoopGame(fakeConnection(b, {2}), GameWorld::RAIL) == game);

  readyConnection(*game, &a, true);
  readyConnection(*game, &b, true);
  REQUIRE(game->isRunning());

  REQUIRE(stepPastCoopEntrance(*game, a));
  CHECK_NEAR(coopPlayerZ(a, 1), entranceEndZ<RailWorld>(0), TOLERANCE);
}
