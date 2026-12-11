/// Tests for `Flat`'s geometry on its own, without a sim (L85: the field is
/// centred on the origin, and everything placed in it follows), and its
/// formation motion.

#include <testing/testing.hpp>

#include "shared/sim/constants.h"
#include "shared/sim/world.h"

#include <algorithm>
#include <array>
#include <mathlib.hpp>
#include <numbers>

using namespace shared::sim;

namespace {

constexpr float TOLERANCE = 0.01f;

// One line of the formation along x: the active count is always a multiple.
constexpr EnemyCount LINE = FlatWorld::FORMATION.counts.x;

TEST(flat_field_is_centred_on_the_origin) {
  const auto field = FlatWorld::FIELD_BOUNDS;

  CHECK_NEAR(field.center().x, 0.0f, TOLERANCE);
  CHECK_NEAR(field.center().y, 0.0f, TOLERANCE);
  CHECK_NEAR(field.center().z, 0.0f, TOLERANCE);
}

/// Moving the origin must not change the field's shape.
TEST(flat_field_keeps_its_size) {
  const auto field = FlatWorld::FIELD_BOUNDS;

  CHECK_NEAR(field.max.x - field.min.x, FlatWorld::FIELD_WIDTH, TOLERANCE);
  CHECK_NEAR(field.max.y - field.min.y, 0.0f, TOLERANCE);
  CHECK_NEAR(field.max.z - field.min.z, FlatWorld::FIELD_DEPTH, TOLERANCE);
}

TEST(flat_player_spawn_is_on_the_centre_line) {
  CHECK_NEAR(
      FlatWorld::playerEntrance(0.0f).trajectory.end.x,
      FlatWorld::FIELD_BOUNDS.center().x,
      TOLERANCE
  );
}

/// The opposing team's spawn is the first team's turned 180° around y, which
/// with the origin at the centre is plain negation.
TEST(flat_opposite_player_spawns_mirror_through_the_origin) {
  const auto bottom = FlatWorld::playerEntrance(0.0f).trajectory.end;
  const auto top = FlatWorld::playerEntrance(std::numbers::pi_v<float>).trajectory.end;

  CHECK_NEAR(top.x, -bottom.x, TOLERANCE);
  CHECK_NEAR(top.y, -bottom.y, TOLERANCE);
  CHECK_NEAR(top.z, -bottom.z, TOLERANCE);
}

TEST(flat_boss_entrance_ends_on_the_centre_line) {
  CHECK_NEAR(
      FlatWorld::BOSS_ENTRANCE.trajectory.end.x, FlatWorld::FIELD_BOUNDS.center().x, TOLERANCE
  );
}

/// The formation's anchor is its far-left enemy's centre, so the far-left and
/// far-right centres must straddle the field's centre equally.
TEST(flat_formation_entrance_ends_centred) {
  for (EnemyCount active = LINE; active <= MAX_ENEMIES; active += LINE) {
    const auto left = FlatWorld::formationEntrance(active).trajectory.end;
    const auto right = left + FlatWorld::FORMATION.slot(LINE - 1);

    CHECK_NEAR((left.x + right.x) / 2.0f, FlatWorld::FIELD_BOUNDS.center().x, TOLERANCE);
  }
}

/// The nearest active row starts just outside the field, and the formation
/// ends inside it, however many rows are active (L88 keeps today's entrance).
TEST(flat_formation_enters_from_outside_the_field) {
  const auto field = FlatWorld::FIELD_BOUNDS;

  for (EnemyCount active = LINE; active <= MAX_ENEMIES; active += LINE) {
    const auto entrance = FlatWorld::formationEntrance(active).trajectory;
    const auto nearest = FlatWorld::FORMATION.slot(active - 1);

    CHECK_NEAR(entrance.start.z + nearest.z, field.max.z + 30.0f, TOLERANCE);
    CHECK(field.containsPoint(entrance.end + nearest));
    CHECK(field.containsPoint(entrance.end));
  }
}

/// Fired from where the boss settles, the fan's outer shots aim at the
/// field's bottom corners, wherever the origin is.
TEST(flat_boss_spread_outer_shots_reach_the_bottom_corners) {
  const auto field = FlatWorld::FIELD_BOUNDS;
  const auto from = FlatWorld::BOSS_ENTRANCE.trajectory.end;

  std::array<mathlib::Vec3f, 5> directions{};
  FlatWorld::bossBulletsSpreadDirections(from, from, directions);

  // Where a shot from `from` along `d` crosses the field's bottom edge.
  const auto xAtBottom = [&](const mathlib::Vec3f &d) {
    const auto t = (field.min.z - from.z) / d.z;
    return from.x + t * d.x;
  };

  const auto first = xAtBottom(directions.front());
  const auto last = xAtBottom(directions.back());

  CHECK_NEAR(std::min(first, last), field.min.x, TOLERANCE);
  CHECK_NEAR(std::max(first, last), field.max.x, TOLERANCE);
}

/// Flat's fan covers the field's bottom edge whoever it's aimed at (L47 added
/// the aim point for Rail's aimed circle).
TEST(flat_boss_spread_ignores_the_aim) {
  const auto from = FlatWorld::BOSS_ENTRANCE.trajectory.end;
  const auto field = FlatWorld::FIELD_BOUNDS;

  std::array<mathlib::Vec3f, 7> atLeft{};
  std::array<mathlib::Vec3f, 7> atRight{};
  FlatWorld::bossBulletsSpreadDirections(from, {field.min.x, 0.0f, field.min.z}, atLeft);
  FlatWorld::bossBulletsSpreadDirections(from, {field.max.x, 0.0f, field.min.z}, atRight);

  for (std::size_t i = 0; i < atLeft.size(); ++i) {
    CHECK_NEAR(atLeft[i].x, atRight[i].x, TOLERANCE);
    CHECK_NEAR(atLeft[i].z, atRight[i].z, TOLERANCE);
  }
}

// --- Player shots (L91) ------------------------------------------------------

/// Flat's boss is hittable with straight shots: they never home in.
TEST(flat_player_shots_never_turn) {
  CHECK_EQ(FlatWorld::PLAYER_BULLET_TURN_RATE, 0.0f);
}

// --- Formation motion ---------------------------------------------------------
// Flat's rule since Phase 4: sweep sideways, and step one row toward the
// player only on hitting a side wall. (Rail approaches steadily instead; L45.)

constexpr float DT = 1.0f / 60.0f;
constexpr float EXTENTS_HALF_WIDTH = 150.0f;

/// Alive extents (through the outer enemies' centres) centred at x = @p x.
mathlib::Cuboidf extentsAtX(float x) {
  return mathlib::Cuboidf::fromCenterAndSize({x, 0.0f, 0.0f}, {2.0f * EXTENTS_HALF_WIDTH, 0.0f, 60.0f});
}

TEST(flat_formation_sweeps_without_descending_between_walls) {
  FlatWorld::FormationMotion motion{};
  const auto direction = static_cast<float>(motion.direction);

  const auto d = FlatWorld::moveFormation(motion, extentsAtX(0.0f), DT);

  CHECK_NEAR(d.x, direction * FlatWorld::FormationMotion::CYCLE_SPEED * DT, TOLERANCE);
  CHECK_EQ(d.y, 0.0f);
  CHECK_EQ(d.z, 0.0f);
}

/// Past a side wall: the sweep turns back inside and the formation steps one
/// whole DESCENT_SPEED toward the player, in that single tick.
TEST(flat_formation_steps_down_once_at_a_side_wall) {
  const auto bounds = FlatWorld::ENEMIES_BOUNDS;

  for (const EnemyDirection heading : {EnemyDirection{1}, EnemyDirection{-1}}) {
    const auto edge = heading > 0 ? bounds.max.x : bounds.min.x;
    const auto box = extentsAtX(edge + heading * (5.0f - EXTENTS_HALF_WIDTH));

    FlatWorld::FormationMotion motion{};
    motion.direction = heading;
    const auto d = FlatWorld::moveFormation(motion, box, DT);

    CHECK_EQ(static_cast<int>(motion.direction), -heading);
    CHECK(box.min.x + d.x >= bounds.min.x - TOLERANCE);
    CHECK(box.max.x + d.x <= bounds.max.x + TOLERANCE);
    CHECK_NEAR(d.z, -FlatWorld::FormationMotion::DESCENT_SPEED, TOLERANCE);
  }
}

} // namespace
