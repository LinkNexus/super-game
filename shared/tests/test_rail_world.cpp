/// Tests for `RailWorld`'s player part (L44), without a sim: steering in the
/// x-y plane at a fixed z. Values are checked by how they relate, not by the
/// exact numbers, which stay tunable until L48 shows them.

#include <testing/testing.hpp>

#include "shared/sim/entities/player.h"
#include "shared/sim/world.h"

#include <cmath>
#include <mathlib.hpp>

using namespace shared::sim;

namespace {

constexpr float TOLERANCE = 0.01f;

static_assert(PlayerConstraints<RailWorld>);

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

} // namespace
