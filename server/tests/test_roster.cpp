/// Roster, matchmaking and broadcast cases for `supergame-server-lib`.

#include "fake_connection.h"
#include "game.h"
#include "match_support.h"
#include "game_manager.h"
#include "helpers.h"
#include "shared/sim/constants.h"
#include "shared/helpers.h"
#include <testing/testing.hpp>

using test_support::FakeConnection;
using test_support::fakeConnection;
using test_support::readyConnection;

TEST(coop_two_single_slot_connections_occupy_distinct_slots) {
  FakeConnection a, b;
  CoopGame game;

  REQUIRE(game.addPlayers(fakeConnection(a, {1})));
  REQUIRE(game.addPlayers(fakeConnection(b, {2})));

  CHECK_EQ(shared::count_optional(game.getPlayers()), 2u);
  CHECK(game.findPlayerById(1) != nullptr);
  CHECK(game.findPlayerById(2) != nullptr);
  // Nobody has readied, so the match must still be waiting.
  CHECK_EQ(game.isRunning(), false);
}

TEST(coop_one_connection_can_claim_two_slots) {
  FakeConnection a;
  CoopGame game;

  REQUIRE(game.addPlayers(fakeConnection(a, {1, 2})));

  CHECK_EQ(shared::count_optional(game.getPlayers()), 2u);
  CHECK_EQ(game.getPlayerSockets().size(), 1u);
  // One connection is not "enough players" for online coop, whatever the slot
  // count - see the L58/L59 decision in ROADMAP.md Phase 4.
  CHECK_EQ(game.thereIsEnoughPlayers(), false);
}

/// The L59 regression: once a mid-lobby disconnect leaves a hole, the player
/// count is no longer the first free index. Writing at the count overwrote a
/// still-connected player, who then couldn't move and whose socket was never
/// erased.
TEST(coop_join_after_mid_lobby_disconnect_keeps_the_later_player) {
  FakeConnection a, b, c, d;
  CoopGame game;

  REQUIRE(game.addPlayers(fakeConnection(a, {1})));
  REQUIRE(game.addPlayers(fakeConnection(b, {2})));
  REQUIRE(game.addPlayers(fakeConnection(c, {3})));

  game.removePlayers(&b);
  REQUIRE(game.findPlayerById(2) == nullptr);

  REQUIRE(game.addPlayers(fakeConnection(d, {4})));

  CHECK_EQ(shared::count_optional(game.getPlayers()), 3u);
  CHECK(game.findPlayerById(3) != nullptr);
  CHECK(game.findPlayerById(4) != nullptr);
  CHECK_EQ(game.getPlayerSockets().size(), 3u);
}

TEST(coop_rejects_a_connection_that_would_exceed_the_slot_cap) {
  FakeConnection a, b, c;
  CoopGame game;

  REQUIRE(game.addPlayers(fakeConnection(a, {1, 2})));
  REQUIRE(game.addPlayers(fakeConnection(b, {3, 4})));
  CHECK_EQ(shared::count_optional(game.getPlayers()), shared::sim::MAX_PLAYERS_COOP);

  CHECK_EQ(game.addPlayers(fakeConnection(c, {5})), false);
  CHECK_EQ(shared::count_optional(game.getPlayers()), shared::sim::MAX_PLAYERS_COOP);
}

TEST(coop_empties_once_every_connection_leaves) {
  FakeConnection a, b;
  CoopGame game;

  REQUIRE(game.addPlayers(fakeConnection(a, {1})));
  REQUIRE(game.addPlayers(fakeConnection(b, {2})));
  CHECK_EQ(game.isEmpty(), false);

  game.removePlayers(&a);
  CHECK_EQ(game.isEmpty(), false);

  game.removePlayers(&b);
  CHECK_EQ(game.isEmpty(), true);
  CHECK_EQ(shared::count_optional(game.getPlayers()), 0u);
}

TEST(coop_starts_once_two_connections_are_ready) {
  FakeConnection a, b;
  CoopGame game;

  REQUIRE(game.addPlayers(fakeConnection(a, {1})));
  REQUIRE(game.addPlayers(fakeConnection(b, {2})));

  readyConnection(game, &a, true);
  CHECK_EQ(game.isRunning(), false);

  readyConnection(game, &b, true);
  CHECK_EQ(game.isRunning(), true);
}

TEST(pvp_auto_balances_arrivals_across_teams) {
  FakeConnection a, b;
  PvPGame game{/*team_size=*/1, /*team_count=*/2};

  REQUIRE(game.addPlayers(fakeConnection(a, {1})));
  REQUIRE(game.addPlayers(fakeConnection(b, {2})));

  const auto &teamIds = game.getTeamIds();
  const auto &players = game.getPlayers();

  CHECK_EQ(test_support::countPlayersInTeam(teamIds[0], players), 1);
  CHECK_EQ(test_support::countPlayersInTeam(teamIds[1], players), 1);
  CHECK_EQ(game.thereIsEnoughPlayers(), true);
}

TEST(pvp_duo_on_one_connection_lands_on_a_single_team) {
  FakeConnection a;
  PvPGame game{/*team_size=*/2, /*team_count=*/2};

  REQUIRE(game.addPlayers(fakeConnection(a, {1, 2})));

  const auto &teamIds = game.getTeamIds();
  const auto &players = game.getPlayers();

  CHECK_EQ(test_support::countPlayersInTeam(teamIds[0], players), 2);
  CHECK_EQ(test_support::countPlayersInTeam(teamIds[1], players), 0);
  CHECK_EQ(game.thereIsEnoughPlayers(), false);
}

/// L74: together first, split if needed. No team fits both, so the duo
/// splits, which makes a same-machine online 1v1 possible.
TEST(pvp_duo_splits_across_teams_when_no_team_fits_both) {
  FakeConnection a;
  PvPGame game{/*team_size=*/1, /*team_count=*/2};

  REQUIRE(game.addPlayers(fakeConnection(a, {1, 2})));

  const auto *first = game.findPlayerById(1);
  const auto *second = game.findPlayerById(2);
  REQUIRE(first != nullptr);
  REQUIRE(second != nullptr);
  REQUIRE(first->team_id.has_value());
  REQUIRE(second->team_id.has_value());
  CHECK(first->team_id != second->team_id);
  CHECK_EQ(game.thereIsEnoughPlayers(), true);
}

/// "Together first" beats "first free slot": team 0 has one seat left, but
/// team 1 fits the whole duo, so the duo goes there.
TEST(pvp_duo_prefers_a_team_that_fits_both_over_the_first_free_slot) {
  FakeConnection a, b;
  PvPGame game{/*team_size=*/2, /*team_count=*/2};

  REQUIRE(game.addPlayers(fakeConnection(a, {1})));
  REQUIRE(game.addPlayers(fakeConnection(b, {2, 3})));

  const auto *solo = game.findPlayerById(1);
  const auto *second = game.findPlayerById(2);
  const auto *third = game.findPlayerById(3);
  REQUIRE(solo != nullptr);
  REQUIRE(second != nullptr);
  REQUIRE(third != nullptr);
  CHECK(second->team_id == third->team_id);
  CHECK(second->team_id != solo->team_id);
}

/// Splitting needs one free seat per player overall; otherwise nobody from
/// the connection is placed (no half-joined duo).
TEST(pvp_join_is_all_or_nothing_when_the_game_lacks_seats) {
  FakeConnection a, b;
  PvPGame game{/*team_size=*/1, /*team_count=*/2};

  REQUIRE(game.addPlayers(fakeConnection(a, {1})));
  CHECK_EQ(game.addPlayers(fakeConnection(b, {2, 3})), false);

  CHECK(game.findPlayerById(2) == nullptr);
  CHECK(game.findPlayerById(3) == nullptr);
  CHECK_EQ(game.isEmpty(), false);
  CHECK_EQ(game.thereIsEnoughPlayers(), false);
}

TEST(manager_matches_a_second_coop_connection_into_the_same_game) {
  FakeConnection a, b;
  GameManager manager;

  auto *first = manager.joinOrCreateCoopGame(fakeConnection(a, {1}));
  auto *second = manager.joinOrCreateCoopGame(fakeConnection(b, {2}));

  REQUIRE(first != nullptr);
  REQUIRE(second != nullptr);
  CHECK_EQ(first, second);
  CHECK(manager.findGameById(first->id) != nullptr);
}

TEST(manager_keeps_coop_and_pvp_seekers_in_separate_pools) {
  FakeConnection a, b;
  GameManager manager;

  const auto *coop = manager.joinOrCreateCoopGame(fakeConnection(a, {1}));
  const auto *pvp = manager.joinOrCreatePvPGame(fakeConnection(b, {2}), 1, 2);

  REQUIRE(coop != nullptr);
  REQUIRE(pvp != nullptr);
  // Compared by id rather than by pointer: the two handles are unrelated
  // types now, and distinct ids is the property that matters anyway.
  CHECK(coop->id != pvp->id);
}

TEST(manager_destroys_a_game_and_stops_matching_into_it) {
  FakeConnection a, b;
  GameManager manager;

  auto *game = manager.joinOrCreateCoopGame(fakeConnection(a, {1}));
  REQUIRE(game != nullptr);

  // Read the id out before the destroy: the handle itself dangles from that
  // point on, which is the whole hazard this case is about.
  const auto id = game->id;

  manager.destroyGame(id);
  CHECK(manager.findGameById(id) == nullptr);

  // The destroyed game must also be gone from the open-games pool, or the
  // next joiner gets matched into freed memory.
  auto *next = manager.joinOrCreateCoopGame(fakeConnection(b, {2}));
  REQUIRE(next != nullptr);
  CHECK(next->id != id);
}
