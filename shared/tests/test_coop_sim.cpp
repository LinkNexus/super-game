/// Behavioural tests for `CoopGameSim`. Everything here is driven only
/// through the public surface - `start`/`step`/`removePlayer` and the
/// `CoopGameState` written out each tick - so the tests stay valid across
/// refactors of the sim's internals.
///
/// These cases deliberately avoid depending on `RndGenerator`: enemy shot
/// timing is the only randomised input to the coop sim, and nothing asserted
/// below is a function of it.

#include <testing/testing.hpp>

#include "shared/helpers.h"
#include "shared/sim/constants.h"
#include "shared/sim/entities/boss.h"
#include "shared/sim/messages.h"
#include "shared/sim/modes.h"
#include "shared/sim/world.h"

#include <algorithm>
#include <array>
#include <cstddef>

using namespace shared::sim;
using shared::count_optional;

namespace {

using Sim = CoopGameSim<FlatWorld>;
using Phase = CoopGamePhase;
using CoopInputs = PlayerInputs<MAX_PLAYERS_COOP>;

Phase phaseOf(const CoopGameState &state) {
  return static_cast<Phase>(state.phase);
}

/// How many slots across the *whole* wire array carry @p id.
///
/// Scans every slot rather than a live prefix, deliberately: a vacated slot
/// that still holds the departed player's last snapshot is a ghost ship on
/// the client, and it is exactly what these cases are about.
std::size_t countById(const CoopGameState &state, PlayerId id) {
  std::size_t found = 0;

  for (const auto &player : state.players) {
    if (player && player->id == id)
      ++found;
  }

  return found;
}

std::size_t livePlayers(const CoopGameState &state) {
  return count_optional(state.players);
}

std::size_t aliveEnemies(const CoopGameState &state) {
  std::size_t found = 0;

  for (const auto &enemy : state.enemies) {
    if (enemy.first)
      ++found;
  }

  return found;
}

/// Steps until @p pred holds, or gives up after @p maxTicks.
/// @return true if the predicate was satisfied.
bool stepUntil(
    Sim &sim,
    CoopGameState &state,
    const CoopInputs &inputs,
    int maxTicks,
    bool (*pred)(const CoopGameState &)
) {
  for (int tick = 0; tick < maxTicks; ++tick) {
    sim.step(state, inputs, FIXED_DT);
    if (pred(state))
      return true;
  }

  return false;
}

/// The upper bound on the roster is a `requires` clause on `start`, so it is
/// a compile error rather than a runtime one and cannot be tested here. The
/// empty roster is the only reachable rejection.
TEST(coop_start_rejects_an_empty_roster) {
  Sim sim;

  CHECK_THROWS(sim.start(PlayerIds<MAX_PLAYERS_COOP>{}));
}

TEST(coop_start_uses_the_ids_it_is_given) {
  Sim sim;
  sim.start(PlayerIds<3>{7u, 8u, 9u});

  CoopGameState state{};
  const CoopInputs idle{};
  sim.step(state, idle, FIXED_DT);

  CHECK_EQ(livePlayers(state), 3u);
  CHECK_EQ(countById(state, 7), 1u);
  CHECK_EQ(countById(state, 8), 1u);
  CHECK_EQ(countById(state, 9), 1u);
}

TEST(coop_state_mirrors_roster_after_first_step) {
  Sim sim;
  sim.start(PlayerIds<2>{1u, 2u});

  CoopGameState state{};
  const CoopInputs idle{};
  sim.step(state, idle, FIXED_DT);

  REQUIRE(livePlayers(state) == 2u);

  // Starting lives are private to the sim; every player must start with the
  // same, non-zero count.
  const auto &first = *std::find_if(state.players.begin(), state.players.end(), [](const auto &p) {
    return p.has_value();
  });
  CHECK(first->lives > 0);

  for (const auto &player : state.players) {
    if (player) {
      CHECK_EQ(player->lives, first->lives);
      CHECK_EQ(player->points, 0u);
    }
  }
}

TEST(coop_entrance_phase_terminates_and_hands_over_to_fight) {
  Sim sim;
  sim.start(PlayerIds<MAX_PLAYERS_COOP>{1u, 2u, 3u, 4u});

  CoopGameState state{};
  const CoopInputs idle{};

  // Players fly in first, then the grid; one tick must not be enough to
  // finish either.
  sim.step(state, idle, FIXED_DT);
  CHECK_EQ(phaseOf(state), Phase::PLAYERS_ENTRANCE);

  // The players fly ~100 units at 50/s (~120 ticks), then a full grid ~500 at
  // 70/s (~430 ticks). The bound is deliberately generous - the assertion is
  // "it terminates at all", which is the regression that matters.
  const bool reachedFight = stepUntil(sim, state, idle, 3000, [](const CoopGameState &s) {
    return static_cast<Phase>(s.phase) == Phase::FIGHT_ENEMIES;
  });

  CHECK(reachedFight);
}

TEST(coop_entrance_leaves_enemies_alive_and_boss_inactive) {
  Sim sim;
  sim.start(PlayerIds<1>{1u});

  CoopGameState state{};
  const CoopInputs idle{};
  sim.step(state, idle, FIXED_DT);

  std::size_t aliveEnemies = 0;
  for (const auto &enemy : state.enemies) {
    if (enemy.first)
      ++aliveEnemies;
  }

  CHECK(aliveEnemies > 0);
  CHECK(!state.boss.active);
}

// --- Removal leaves nothing behind (L63) -----------------------------------
//
// These replace an earlier `coop_remove_player_compacts_the_roster`, which
// asserted the behaviour L63 exists to remove.
//
// They no longer assert that a surviving player's *slot index* is stable.
// That was the right requirement while the client lerped players by array
// index between snapshots; now that `OnlineSession::interpolateState` matches
// players by id, where a player sits in the wire array is unobservable and
// asserting it would test the layout instead of the requirement.
//
// What still matters, and what these pin: a departed player must leave
// nothing addressable behind. The client iterates the array and draws every
// engaged slot, so a stale or duplicated entry is a ghost ship - or two ships
// for one player. No assertions on any count field either; `player_count` is
// gone from the wire and liveness is now the optional itself.

TEST(coop_remove_player_leaves_no_duplicate_or_stale_entry) {
  Sim sim;
  sim.start(PlayerIds<3>{1u, 2u, 3u});

  CoopGameState state{};
  const CoopInputs idle{};
  sim.step(state, idle, FIXED_DT);

  REQUIRE(countById(state, 1) == 1u);

  // The player in the first slot leaves - the case that shifts the most.
  sim.removePlayer(1);
  sim.step(state, idle, FIXED_DT);

  CHECK_EQ(countById(state, 1), 0u);
  CHECK_EQ(countById(state, 2), 1u);
  CHECK_EQ(countById(state, 3), 1u);
  CHECK_EQ(livePlayers(state), 2u);
}

/// Two removals in a row, from both ends, so the fix can't work for a single
/// hole and break for two.
TEST(coop_two_removals_leave_only_the_remaining_player) {
  Sim sim;
  sim.start(PlayerIds<3>{1u, 2u, 3u});

  CoopGameState state{};
  const CoopInputs idle{};
  sim.step(state, idle, FIXED_DT);

  sim.removePlayer(1);
  sim.step(state, idle, FIXED_DT);
  sim.removePlayer(3);
  sim.step(state, idle, FIXED_DT);

  CHECK_EQ(countById(state, 1), 0u);
  CHECK_EQ(countById(state, 3), 0u);
  CHECK_EQ(countById(state, 2), 1u);
  CHECK_EQ(livePlayers(state), 1u);
}

TEST(coop_losing_the_last_player_ends_the_match) {
  Sim sim;
  sim.start(PlayerIds<2>{1u, 2u});

  CoopGameState state{};
  const CoopInputs idle{};
  sim.step(state, idle, FIXED_DT);

  sim.removePlayer(1);
  sim.removePlayer(2);
  sim.step(state, idle, FIXED_DT);

  CHECK_EQ(livePlayers(state), 0u);
  CHECK_EQ(phaseOf(state), Phase::GAME_OVER);
}

TEST(coop_removing_an_unknown_id_is_a_no_op) {
  Sim sim;
  sim.start(PlayerIds<2>{1u, 2u});

  CoopGameState state{};
  const CoopInputs idle{};
  sim.step(state, idle, FIXED_DT);

  sim.removePlayer(9999);
  sim.step(state, idle, FIXED_DT);

  CHECK_EQ(livePlayers(state), 2u);
  CHECK_EQ(phaseOf(state), Phase::PLAYERS_ENTRANCE);
}

// --- Difficulty is set at start, not by live occupancy ---------------------
//
// `initial_player_count_` is the *match size*, captured once in `start()`.
// The live roster shrinks on disconnect; the difficulty must not follow it,
// or a 4-player match quietly turns into a 1-player one the moment somebody
// leaves - and the two halves would disagree, since the enemy grid is sized
// in `start()` while the boss is sized later, at the FIGHT_ENEMIES ->
// BOSS_ENTRANCE transition.

TEST(coop_enemy_grid_scales_with_the_starting_player_count) {
  Sim solo;
  solo.start(PlayerIds<1>{1u});
  CoopGameState soloState{};
  const CoopInputs idle{};
  solo.step(soloState, idle, FIXED_DT);

  Sim full;
  full.start(PlayerIds<MAX_PLAYERS_COOP>{1u, 2u, 3u, 4u});
  CoopGameState fullState{};
  full.step(fullState, idle, FIXED_DT);

  CHECK(aliveEnemies(soloState) > 0u);
  CHECK(aliveEnemies(fullState) > aliveEnemies(soloState));
  // A full roster gets the whole grid - the top row of ROWS_PER_PLAYERS_COUNT.
  CHECK_EQ(aliveEnemies(fullState), static_cast<std::size_t>(MAX_ENEMIES));
}

/// The regression this pins: if the grid were sized from live occupancy
/// rather than the stored match size, losing three of four players would
/// shrink it mid-match.
TEST(coop_enemy_grid_does_not_shrink_when_players_leave) {
  Sim sim;
  sim.start(PlayerIds<MAX_PLAYERS_COOP>{1u, 2u, 3u, 4u});

  CoopGameState state{};
  const CoopInputs idle{};
  sim.step(state, idle, FIXED_DT);
  const auto before = aliveEnemies(state);
  REQUIRE(before > 0u);

  sim.removePlayer(1);
  sim.removePlayer(2);
  sim.removePlayer(3);
  sim.step(state, idle, FIXED_DT);

  REQUIRE(livePlayers(state) == 1u);
  // Idle inputs kill nothing, so any change here is a re-sizing, not a fight.
  CHECK_EQ(aliveEnemies(state), before);
}

/// The boss half of the same invariant, tested on `BossSimState` directly.
///
/// Reaching BOSS_ENTRANCE through `CoopGameSim` means clearing all 80
/// enemies, which needs a long fight whose outcome depends on `RndGenerator`
/// (enemy return fire) - exactly what the rest of this file avoids. So this
/// covers the scaling table itself; that `step()` feeds it the *stored*
/// count rather than the live one is covered by the grid cases above, which
/// read the same field.
TEST(boss_difficulty_scales_with_the_count_it_is_given) {
  BossSimState solo{};
  BossSimState full{};
  solo.init(FlatWorld::BOSS_ENTRANCE, 1);
  full.init(FlatWorld::BOSS_ENTRANCE, MAX_PLAYERS_COOP);

  CHECK_EQ(solo.max_health, BossSimState::INITIAL_LP);
  CHECK_EQ(full.max_health, BossSimState::INITIAL_LP * MAX_PLAYERS_COOP);
  CHECK_EQ(full.health, full.max_health);

  CHECK(full.spread_shot_bullets_count > solo.spread_shot_bullets_count);

  // A full roster gets the spread's cap.
  CHECK_EQ(full.spread_shot_bullets_count, BossSimState::MAX_SPREAD_SHOT_BULLETS);
}

// --- Difficulty formulas (L87) ---------------------------------------------
// Each value is `solo + perExtra · (n − 1)`, rounded; these pin today's
// numbers, which L87 keeps. Enemies are a count the world fits to its layout:
// Flat rounds 30, 47, 63, 80 to whole rows, giving back 3, 5, 6, 8 rows.

/// A match of @p N players with ids 1..N, one idle step in.
template <std::size_t N>
CoopGameState startedWith() {
  PlayerIds<N> ids{};
  for (std::size_t i = 0; i < N; ++i)
    ids[i] = static_cast<PlayerId>(i + 1);

  Sim sim;
  sim.start(ids);

  CoopGameState state{};
  const CoopInputs idle{};
  sim.step(state, idle, FIXED_DT);
  return state;
}

TEST(coop_enemy_count_follows_the_formula) {
  CHECK_EQ(aliveEnemies(startedWith<1>()), 30u);
  CHECK_EQ(aliveEnemies(startedWith<2>()), 50u);
  CHECK_EQ(aliveEnemies(startedWith<3>()), 60u);
  CHECK_EQ(aliveEnemies(startedWith<4>()), 80u);
}

/// Flat fits the count to whole rows: a row is all alive or all dead.
TEST(coop_flat_fills_whole_rows_only) {
  const auto check = [](const CoopGameState &state) {
    const std::size_t cols = FlatWorld::FORMATION.counts.x;
    for (std::size_t row = 0; row < FlatWorld::FORMATION.counts.z; ++row) {
      const auto first = state.enemies[row * cols].first;
      for (std::size_t col = 1; col < cols; ++col)
        CHECK_EQ(state.enemies[row * cols + col].first, first);
    }
  };

  check(startedWith<1>());
  check(startedWith<2>());
  check(startedWith<3>());
  check(startedWith<4>());
}

TEST(boss_health_follows_the_formula) {
  for (PlayerCount n = 1; n <= MAX_PLAYERS_COOP; ++n) {
    BossSimState boss{};
    boss.init(FlatWorld::BOSS_ENTRANCE, n);
    CHECK_EQ(boss.max_health, static_cast<BossHealth>(100 * n));
  }
}

TEST(boss_spread_follows_the_formula) {
  constexpr std::array<BulletCount, MAX_PLAYERS_COOP> expected{10, 12, 14, 16};

  for (PlayerCount n = 1; n <= MAX_PLAYERS_COOP; ++n) {
    BossSimState boss{};
    boss.init(FlatWorld::BOSS_ENTRANCE, n);
    CHECK_EQ(boss.spread_shot_bullets_count, expected[n - 1]);
    CHECK(boss.spread_shot_bullets_count <= BossSimState::MAX_SPREAD_SHOT_BULLETS);
  }
}

/// How many volleys one burst fires with @p n players. Each volley sends one
/// bullet per player, so the volley count is the burst's length; bullets
/// aren't stepped, so they all stay in the pool to be counted.
std::size_t burstVolleys(PlayerCount n) {
  BossSimState boss{};
  boss.init(FlatWorld::BOSS_ENTRANCE, n);
  boss.shooting_pattern = BossPattern::SUCCESSIVE_SHOTS;

  std::array<std::optional<mathlib::Vec3f>, MAX_PLAYERS_COOP> players{};
  for (PlayerCount i = 0; i < n; ++i)
    players[i] = mathlib::Vec3f{-150.0f + 100.0f * i, 0, -340};

  BulletsPool pool{};
  pool.init();

  for (int tick = 0; tick < 10000 && boss.shooting_pattern == BossPattern::SUCCESSIVE_SHOTS; ++tick)
    boss.spawnBullets(
        &FlatWorld::bossBulletsSpreadDirections,
        FIXED_DT,
        players,
        pool,
        FlatWorld::BOSS_BULLETS_SPEED
    );

  REQUIRE(boss.shooting_pattern == BossPattern::SPREAD_SHOT);

  const auto fired = std::count_if(pool.bullets.begin(), pool.bullets.end(), [](const auto &b) {
    return b.active;
  });
  REQUIRE(fired % n == 0);
  return static_cast<std::size_t>(fired) / n;
}

/// A volley already scales with n (one bullet per player), so the burst's
/// length must not scale too.
TEST(boss_burst_length_is_the_same_for_every_player_count) {
  const auto solo = burstVolleys(1);
  CHECK(solo > 0u);

  for (PlayerCount n = 2; n <= MAX_PLAYERS_COOP; ++n)
    CHECK_EQ(burstVolleys(n), solo);
}

/// A successive shot flies at its player from where it leaves the boss's
/// nose, not from the boss's centre: aimed from the centre, it passed beside
/// an off-centre player.
TEST(boss_successive_shots_aim_from_their_spawn_point) {
  BossSimState boss{};
  boss.init(FlatWorld::BOSS_ENTRANCE, 1);
  boss.shooting_pattern = BossPattern::SUCCESSIVE_SHOTS;
  boss.phase2_shooting_cooldown = 0;

  const mathlib::Vec3f player{-150, 0, -340};
  std::array<std::optional<mathlib::Vec3f>, MAX_PLAYERS_COOP> players{};
  players[0] = player;

  BulletsPool pool{};
  pool.init();
  boss.spawnBullets(
      &FlatWorld::bossBulletsSpreadDirections, FIXED_DT, players, pool, FlatWorld::BOSS_BULLETS_SPEED
  );

  const auto shot = std::find_if(pool.bullets.begin(), pool.bullets.end(), [](const auto &b) {
    return b.active;
  });
  REQUIRE(shot != pool.bullets.end());

  const auto flying = shot->velocity.normalized();
  const auto toPlayer = (player - shot->position).normalized();
  CHECK_NEAR(flying.x, toPlayer.x, 1e-4f);
  CHECK_NEAR(flying.y, toPlayer.y, 1e-4f);
  CHECK_NEAR(flying.z, toPlayer.z, 1e-4f);
}

} // namespace
