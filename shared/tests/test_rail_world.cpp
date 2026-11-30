/// Tests for `RailWorld` without a sim: the player's steering in the x-y plane
/// at a fixed z (L44), and the formation's shape, entrance and motion (L45).
/// Values are checked by how they relate, not by the exact numbers, which stay
/// tunable until L48 shows them.

#include <testing/testing.hpp>

#include "shared/sim/constants.h"
#include "shared/sim/entities/enemies.h"
#include "shared/sim/entities/player.h"
#include "shared/sim/world.h"

#include <cmath>
#include <cstddef>
#include <mathlib.hpp>

using namespace shared::sim;

namespace {

constexpr float TOLERANCE = 0.01f;

static_assert(PlayerConstraints<RailWorld>);
static_assert(EnemyConstraints<RailWorld>);
static_assert(RailWorld::FORMATION.size() <= MAX_ENEMIES);

// --- Field -----------------------------------------------------------------

TEST(rail_field_is_centred_on_the_origin) {
  const auto field = RailWorld::FIELD_BOUNDS;

  CHECK_NEAR(field.center().x, 0.0f, TOLERANCE);
  CHECK_NEAR(field.center().y, 0.0f, TOLERANCE);
  CHECK_NEAR(field.center().z, 0.0f, TOLERANCE);
}

/// Unlike Flat, the field has height, and is wider than tall (side-to-side
/// stays the main dodge; the boss's figure-eight lies on its side).
TEST(rail_field_has_height_and_is_wider_than_tall) {
  const auto field = RailWorld::FIELD_BOUNDS;
  const auto width = field.max.x - field.min.x;
  const auto height = field.max.y - field.min.y;

  CHECK(height > PlayerSimState::SIZE.y);
  CHECK(width > height);
}

// --- Entrance --------------------------------------------------------------

TEST(rail_player_rests_at_the_centre_of_its_plane) {
  const auto end = RailWorld::playerEntrance(0.0f).trajectory.end;

  CHECK_NEAR(end.x, 0.0f, TOLERANCE);
  CHECK_NEAR(end.y, 0.0f, TOLERANCE);
}

/// The player sits near the field's near edge, with the corridor ahead.
TEST(rail_player_rests_near_the_near_edge) {
  const auto field = RailWorld::FIELD_BOUNDS;
  const auto end = RailWorld::playerEntrance(0.0f).trajectory.end;

  CHECK(end.z > field.min.z);
  CHECK(end.z < field.center().z);
}

/// The fly-in comes from behind along +z only.
TEST(rail_player_enters_from_behind_along_z) {
  const auto trajectory = RailWorld::playerEntrance(0.0f).trajectory;

  CHECK(trajectory.start.z < trajectory.end.z);
  CHECK_NEAR(trajectory.start.x, trajectory.end.x, TOLERANCE);
  CHECK_NEAR(trajectory.start.y, trajectory.end.y, TOLERANCE);
}

// --- Bounds ----------------------------------------------------------------

/// A flat rectangle in x-y at the player's depth.
TEST(rail_player_bounds_are_a_plane_at_the_players_depth) {
  const auto bounds = RailWorld::playerBounds(0.0f);
  const auto end = RailWorld::playerEntrance(0.0f).trajectory.end;

  CHECK_NEAR(bounds.max.z - bounds.min.z, 0.0f, TOLERANCE);
  CHECK_NEAR(bounds.min.z, end.z, TOLERANCE);
}

/// The ship's centre is clamped, so the bounds are the field shrunk by one
/// ship size on x and y: the ship's edge can touch the field's, not cross it.
TEST(rail_player_bounds_keep_the_whole_ship_inside_the_field) {
  const auto field = RailWorld::FIELD_BOUNDS;
  const auto bounds = RailWorld::playerBounds(0.0f);
  const auto half = PlayerSimState::SIZE / 2.0f;

  CHECK_NEAR(bounds.min.x, field.min.x + half.x, TOLERANCE);
  CHECK_NEAR(bounds.max.x, field.max.x - half.x, TOLERANCE);
  CHECK_NEAR(bounds.min.y, field.min.y + half.y, TOLERANCE);
  CHECK_NEAR(bounds.max.y, field.max.y - half.y, TOLERANCE);
}

/// Otherwise the first fight tick would snap the ship to a new spot.
TEST(rail_player_entrance_ends_inside_the_bounds) {
  const auto end = RailWorld::playerEntrance(0.0f).trajectory.end;

  CHECK(RailWorld::playerBounds(0.0f).containsPoint(end));
}

// --- Steering --------------------------------------------------------------

TEST(rail_no_buttons_means_no_movement) {
  const auto d = RailWorld::moveDirection(Button::NONE);

  // Exactly zero: normalising a zero vector would give NaN.
  CHECK(std::isfinite(d.x) && std::isfinite(d.y) && std::isfinite(d.z));
  CHECK_EQ(d.x, 0.0f);
  CHECK_EQ(d.y, 0.0f);
  CHECK_EQ(d.z, 0.0f);
}

/// Facing +z with +y up, the player's left is +x (right-handed axes:
/// forward × up = -x is their right), so LEFT steers toward +x on Rail.
TEST(rail_each_button_steers_along_its_axis) {
  const auto left = RailWorld::moveDirection(Button::LEFT);
  const auto right = RailWorld::moveDirection(Button::RIGHT);
  const auto up = RailWorld::moveDirection(Button::UP);
  const auto down = RailWorld::moveDirection(Button::DOWN);

  CHECK_NEAR(left.x, 1.0f, TOLERANCE);
  CHECK_NEAR(right.x, -1.0f, TOLERANCE);
  CHECK_NEAR(up.y, 1.0f, TOLERANCE);
  CHECK_NEAR(down.y, -1.0f, TOLERANCE);

  CHECK_NEAR(left.y, 0.0f, TOLERANCE);
  CHECK_NEAR(up.x, 0.0f, TOLERANCE);
}

TEST(rail_opposite_buttons_cancel) {
  const auto d = RailWorld::moveDirection(Button::LEFT | Button::RIGHT | Button::UP | Button::DOWN);

  CHECK_EQ(d.x, 0.0f);
  CHECK_EQ(d.y, 0.0f);
}

/// Diagonals are normalised, or they'd be √2 faster.
TEST(rail_diagonals_move_at_unit_speed) {
  const auto d = RailWorld::moveDirection(Button::LEFT | Button::UP);

  CHECK_NEAR(d.length(), 1.0f, TOLERANCE);
  CHECK(d.x > 0.0f); // LEFT is +x on Rail
  CHECK(d.y > 0.0f);
}

/// Steering never leaves the player's plane, and shooting doesn't steer.
TEST(rail_steering_never_moves_along_z) {
  for (const auto b : {Button::LEFT, Button::RIGHT, Button::UP, Button::DOWN, Button::SHOOT,
                       Button::LEFT | Button::DOWN | Button::SHOOT}) {
    CHECK_EQ(RailWorld::moveDirection(b).z, 0.0f);
  }

  const auto shoot = RailWorld::moveDirection(Button::SHOOT);
  CHECK_EQ(shoot.x, 0.0f);
  CHECK_EQ(shoot.y, 0.0f);
}

// --- Formation: shape (L45) --------------------------------------------------

/// A wall facing the player: 10 columns, 4 rows in height, 2 layers deep.
TEST(rail_formation_is_a_wall_in_two_layers) {
  const auto &counts = RailWorld::FORMATION.counts;

  CHECK_EQ(counts.x, EnemyCount{10});
  CHECK_EQ(counts.y, EnemyCount{4});
  CHECK_EQ(counts.z, EnemyCount{2});
}

/// Every enemy of the second layer sits half a pitch off the one in front of
/// it in both x and y, so it shows through a gap instead of hiding behind.
TEST(rail_second_layer_sits_in_the_gaps_of_the_first) {
  const auto &shape = RailWorld::FORMATION;

  for (EnemyCount iy = 0; iy < shape.counts.y; ++iy) {
    for (EnemyCount ix = 0; ix < shape.counts.x; ++ix) {
      const auto first = shape.slot(shape.index(ix, iy, 0));
      const auto second = shape.slot(shape.index(ix, iy, 1));

      CHECK_NEAR(std::abs(second.x - first.x), shape.pitch.x / 2.0f, TOLERANCE);
      CHECK_NEAR(std::abs(second.y - first.y), shape.pitch.y / 2.0f, TOLERANCE);
      CHECK(second.z < first.z);
    }
  }
}

// --- Formation: entrance (L45) -----------------------------------------------

// One line along x: the active count is always a multiple (L88's rounding).
constexpr EnemyCount LINE = RailWorld::FORMATION.counts.x;

/// The active part ends centred on the plane, however many enemies are active
/// (with 50, the second layer has one row, so the centre shifts with it).
TEST(rail_formation_entrance_ends_centred_in_x_and_y) {
  const auto field = RailWorld::FIELD_BOUNDS;

  for (EnemyCount active = LINE; active <= MAX_ENEMIES; active += LINE) {
    const auto end = RailWorld::formationEntrance(active).trajectory.end;
    const auto middle = end + RailWorld::FORMATION.activeCentre(active);

    CHECK_NEAR(middle.x, field.center().x, TOLERANCE);
    CHECK_NEAR(middle.y, field.center().y, TOLERANCE);
  }
}

/// The fly-in comes from far away along -z only.
TEST(rail_formation_enters_along_minus_z) {
  for (EnemyCount active = LINE; active <= MAX_ENEMIES; active += LINE) {
    const auto trajectory = RailWorld::formationEntrance(active).trajectory;

    CHECK(trajectory.start.z > trajectory.end.z);
    CHECK_NEAR(trajectory.start.x, trajectory.end.x, TOLERANCE);
    CHECK_NEAR(trajectory.start.y, trajectory.end.y, TOLERANCE);
  }
}

/// The nearest active slice starts beyond the field's far end, so the whole
/// formation flies in from out of sight.
TEST(rail_formation_starts_beyond_the_far_end) {
  for (EnemyCount active = LINE; active <= MAX_ENEMIES; active += LINE) {
    const auto start = RailWorld::formationEntrance(active).trajectory.start;
    const auto nearest = RailWorld::FORMATION.slot(active - 1);

    CHECK(start.z + nearest.z > RailWorld::FIELD_BOUNDS.max.z);
  }
}

/// Every active enemy ends inside the box its centre may move in, so the
/// first fight tick doesn't bounce the formation off a wall.
TEST(rail_formation_ends_inside_its_bounds) {
  for (EnemyCount active = LINE; active <= MAX_ENEMIES; active += LINE) {
    const auto end = RailWorld::formationEntrance(active).trajectory.end;

    for (std::size_t idx = 0; idx < active; ++idx)
      CHECK(RailWorld::ENEMIES_BOUNDS.containsPoint(end + RailWorld::FORMATION.slot(idx)));
  }
}

// --- Formation: motion (L45) -------------------------------------------------

constexpr float DT = 1.0f / 60.0f;

constexpr float EXTENTS_HALF_WIDTH = 150.0f;

/// Alive extents (through the outer enemies' centres) around @p centre.
mathlib::Cuboidf extentsAt(mathlib::Vec3f centre) {
  return mathlib::Cuboidf::fromCenterAndSize(centre, {2.0f * EXTENTS_HALF_WIDTH, 100.0f, 60.0f});
}

/// Away from the walls: a steady approach along -z plus the sweep along x.
TEST(rail_formation_approaches_and_sweeps) {
  RailWorld::FormationMotion motion{};
  const auto direction = static_cast<float>(motion.direction);

  const auto d = RailWorld::moveFormation(motion, extentsAt(mathlib::Vec3f::zero()), DT);

  CHECK(d.z < 0.0f);
  CHECK_NEAR(d.z, -RailWorld::FormationMotion::APPROACH_SPEED * DT, TOLERANCE);
  CHECK_NEAR(d.x, direction * RailWorld::FormationMotion::CYCLE_SPEED * DT, TOLERANCE);
  CHECK_EQ(d.y, 0.0f);
  CHECK_EQ(static_cast<float>(motion.direction), direction);
}

/// Past a side wall the sweep turns back inside, and the approach goes on at
/// the same speed: no step-down on Rail.
TEST(rail_formation_turns_at_the_side_walls_without_stepping_down) {
  const auto bounds = RailWorld::ENEMIES_BOUNDS;

  for (const EnemyDirection heading : {EnemyDirection{1}, EnemyDirection{-1}}) {
    // 5 past the wall the formation is heading into.
    const auto edge = heading > 0 ? bounds.max.x : bounds.min.x;
    const auto box = extentsAt({edge + heading * (5.0f - EXTENTS_HALF_WIDTH), 0.0f, 0.0f});

    RailWorld::FormationMotion motion{};
    motion.direction = heading;
    const auto d = RailWorld::moveFormation(motion, box, DT);

    CHECK_EQ(static_cast<int>(motion.direction), -heading);
    CHECK(box.min.x + d.x >= bounds.min.x - TOLERANCE);
    CHECK(box.max.x + d.x <= bounds.max.x + TOLERANCE);
    CHECK_NEAR(d.z, -RailWorld::FormationMotion::APPROACH_SPEED * DT, TOLERANCE);
    CHECK_EQ(d.y, 0.0f);
  }
}

} // namespace
