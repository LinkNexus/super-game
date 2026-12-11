/// Tests for the coop sim's debug hooks (L90): shortcuts that only move the
/// state to a point a real match could reach, so the sim's own rules then
/// take over. Each one runs on both worlds.

#include <testing/testing.hpp>

#include "shared/sim/constants.h"
#include "shared/sim/entities/boss.h"
#include "shared/sim/entities/player.h"
#include "shared/sim/messages.h"
#include "shared/sim/modes.h"
#include "shared/sim/types.h"
#include "shared/sim/world.h"

#include <cmath>
#include <map>

using namespace shared::sim;

namespace {

constexpr PlayerLives INITIAL_LIVES = 3;

/// A started 1-player match with its state, stepped with idle inputs.
template <World W>
struct Match {
  CoopGameSim<W> sim{};
  CoopGameState state{};
  PlayerInputs<1> idle{};

  Match() {
    PlayerIds<1> ids{};
    ids[0] = 1;
    sim.start(ids);
  }

  void step() { sim.step(state, idle, FIXED_DT); }

  /// One step with player 1 holding @p buttons, kept alive (god mode).
  void stepHolding(Button buttons) {
    PlayerInputs<1> inputs{};
    inputs[0] = PlayerInput{.buttons = buttons, .player_id = 1};
    sim.debugRefillLives();
    sim.step(state, inputs, FIXED_DT);
  }

  /// Steps steering toward the height of the formation's first row, so its
  /// shots line up with the ship: on Rail the start height can lie between
  /// rows (L48d). Flat has no height, so there the ship stays put.
  void stepOntoARow() {
    const auto rowY = state.enemies_offset.y + W::FORMATION.slot(0).y;
    const auto y = state.players[0] ? state.players[0]->position.y : rowY;
    const auto step = PlayerSimState::SPEED * FIXED_DT;

    PlayerInputs<1> inputs{};
    inputs[0] = PlayerInput{
        .buttons = y < rowY - step ? Button::UP : y > rowY + step ? Button::DOWN : Button::NONE,
        .player_id = 1,
    };
    sim.step(state, inputs, FIXED_DT);
  }

  CoopGamePhase phase() const { return static_cast<CoopGamePhase>(state.phase); }

  /// Steps until @p target or @p seconds of sim time, whichever is first.
  bool stepUntil(CoopGamePhase target, float seconds) {
    for (int tick = 0; tick < static_cast<int>(seconds * 60.0f); ++tick) {
      step();
      if (phase() == target)
        return true;
    }
    return false;
  }

  /// Kills the formation and waits for the boss to settle in.
  void reachBossFight() {
    REQUIRE(stepUntil(CoopGamePhase::FIGHT_ENEMIES, 60.0f));
    sim.debugKillAllEnemies();
    REQUIRE(stepUntil(CoopGamePhase::FIGHT_BOSS, 60.0f));
  }
};

// --- Skip to the boss -------------------------------------------------------

template <World W>
void checkKillAllEnemiesDuringTheFight() {
  Match<W> m;
  REQUIRE(m.stepUntil(CoopGamePhase::FIGHT_ENEMIES, 60.0f));

  m.sim.debugKillAllEnemies();
  m.step();

  CHECK(m.phase() == CoopGamePhase::BOSS_ENTRANCE);
  for (const auto &[alive, type] : m.state.enemies)
    CHECK(!alive);
}

TEST(flat_debug_kill_all_enemies_starts_the_boss_entrance) {
  checkKillAllEnemiesDuringTheFight<FlatWorld>();
}
TEST(rail_debug_kill_all_enemies_starts_the_boss_entrance) {
  checkKillAllEnemiesDuringTheFight<RailWorld>();
}

/// Pressed right at the start: the entrances still play, then the boss comes.
template <World W>
void checkKillAllEnemiesFromTheStart() {
  Match<W> m;
  m.sim.debugKillAllEnemies();
  CHECK(m.stepUntil(CoopGamePhase::BOSS_ENTRANCE, 60.0f));
}

TEST(flat_debug_kill_all_enemies_from_the_start_reaches_the_boss) {
  checkKillAllEnemiesFromTheStart<FlatWorld>();
}
TEST(rail_debug_kill_all_enemies_from_the_start_reaches_the_boss) {
  checkKillAllEnemiesFromTheStart<RailWorld>();
}

// --- Jump to a boss phase -----------------------------------------------------

/// Health lands at the fraction (rounded down) and the fight goes on.
template <World W>
void checkBossHealthFraction() {
  Match<W> m;
  m.reachBossFight();

  for (const auto threshold : BossSimState::MIN_LP_PER_SWITCH) {
    const auto fraction = threshold - 0.01f;
    m.sim.debugSetBossHealthFraction(fraction);
    m.step();

    const auto max = static_cast<float>(m.state.boss.max_health);
    CHECK(static_cast<float>(m.state.boss.health) <= fraction * max);
    // Rounded down, minus at most a few hits landing in the same tick.
    CHECK(static_cast<float>(m.state.boss.health) > fraction * max - 3.0f);
    CHECK(m.phase() == CoopGamePhase::FIGHT_BOSS);
  }
}

TEST(flat_debug_boss_health_fraction_sets_the_health) { checkBossHealthFraction<FlatWorld>(); }
TEST(rail_debug_boss_health_fraction_sets_the_health) { checkBossHealthFraction<RailWorld>(); }

/// Zero is "skip to the win screen".
template <World W>
void checkBossHealthZeroWins() {
  Match<W> m;
  m.reachBossFight();

  m.sim.debugSetBossHealthFraction(0.0f);
  m.step();

  CHECK(m.phase() == CoopGamePhase::WON);
}

TEST(flat_debug_boss_health_zero_wins) { checkBossHealthZeroWins<FlatWorld>(); }
TEST(rail_debug_boss_health_zero_wins) { checkBossHealthZeroWins<RailWorld>(); }

/// Before the boss exists there is nothing to set: the formation fight goes on.
TEST(debug_boss_health_fraction_before_the_boss_changes_nothing) {
  Match<FlatWorld> m;
  REQUIRE(m.stepUntil(CoopGamePhase::FIGHT_ENEMIES, 60.0f));

  m.sim.debugSetBossHealthFraction(0.0f);
  m.step();

  CHECK(m.phase() == CoopGamePhase::FIGHT_ENEMIES);
  CHECK(!m.state.boss.active);
}

// --- God mode: refill lives -------------------------------------------------

/// Lives come back to the start value, without stopping hits from counting.
template <World W>
void checkRefillLives() {
  Match<W> m;
  REQUIRE(m.stepUntil(CoopGamePhase::FIGHT_ENEMIES, 60.0f));

  // A player at a row's height is hit sooner or later by the formation's fire.
  bool hit = false;
  for (int tick = 0; tick < 60 * 60 && !hit; ++tick) {
    m.stepOntoARow();
    REQUIRE(m.state.players[0].has_value());
    hit = m.state.players[0]->lives < INITIAL_LIVES;
  }
  REQUIRE(hit);

  m.sim.debugRefillLives();
  m.step();

  REQUIRE(m.state.players[0].has_value());
  // Full again, unless a shot landed in this very tick.
  CHECK(m.state.players[0]->lives >= INITIAL_LIVES - 1);
}

TEST(flat_debug_refill_lives_restores_them) { checkRefillLives<FlatWorld>(); }
TEST(rail_debug_refill_lives_restores_them) { checkRefillLives<RailWorld>(); }

/// Refilled before every step, an idle player never dies of shots.
template <World W>
void checkRefillEveryTickKeepsThePlayerAlive() {
  Match<W> m;
  REQUIRE(m.stepUntil(CoopGamePhase::FIGHT_ENEMIES, 60.0f));

  for (int tick = 0; tick < 40 * 60 && m.phase() == CoopGamePhase::FIGHT_ENEMIES; ++tick) {
    m.sim.debugRefillLives();
    m.step();
    REQUIRE(m.state.players[0].has_value());
    CHECK(m.state.players[0]->lives > 0);
  }
}

TEST(flat_debug_refill_every_tick_keeps_the_player_alive) {
  checkRefillEveryTickKeepsThePlayerAlive<FlatWorld>();
}
TEST(rail_debug_refill_every_tick_keeps_the_player_alive) {
  checkRefillEveryTickKeepsThePlayerAlive<RailWorld>();
}

/// A finished match stays finished: refilling doesn't revive it.
TEST(debug_refill_lives_does_not_reopen_a_lost_match) {
  Match<RailWorld> m;
  REQUIRE(m.stepUntil(CoopGamePhase::GAME_OVER, 150.0f));

  m.sim.debugRefillLives();
  m.step();

  CHECK(m.phase() == CoopGamePhase::GAME_OVER);
}

// --- Rail's homing shots (L91) -----------------------------------------------

/// Homing is the boss phase's only: at the formation, shots fly straight
/// along +z, so lining up with a row still matters.
TEST(rail_player_shots_fly_straight_at_the_formation) {
  Match<RailWorld> m;
  REQUIRE(m.stepUntil(CoopGamePhase::FIGHT_ENEMIES, 60.0f));

  std::map<BulletId, mathlib::Vec3f> firstSeen;
  for (int tick = 0; tick < 3 * 60 && m.phase() == CoopGamePhase::FIGHT_ENEMIES; ++tick) {
    m.stepHolding(Button::SHOOT);

    for (const auto &bullet : m.state.bullets) {
      if (bullet.type != BulletType::PLAYER)
        continue;
      const auto [it, isNew] = firstSeen.try_emplace(bullet.id, bullet.position);
      CHECK_NEAR(bullet.position.x, it->second.x, 0.01f);
      CHECK_NEAR(bullet.position.y, it->second.y, 0.01f);
    }
  }
  CHECK(!firstSeen.empty());
}

/// What L91 is for. One player holding fire just off-centre: with straight
/// shots this took over 6 minutes (measured 2026-12-11, when the boss still
/// stopped at the centre each loop). Homing brings it within Flat's pace,
/// which is about 90 s at the centre.
TEST(rail_one_player_off_centre_beats_the_boss_within_90_s) {
  Match<RailWorld> m;
  m.reachBossFight();

  // Half a second up and to the side, firing all along.
  for (int tick = 0; tick < 30; ++tick)
    m.stepHolding(Button::LEFT | Button::UP | Button::SHOOT);

  bool won = false;
  for (int tick = 0; tick < 90 * 60 && !won; ++tick) {
    m.stepHolding(Button::SHOOT);
    won = m.phase() == CoopGamePhase::WON;
  }
  CHECK(won);
}

} // namespace
