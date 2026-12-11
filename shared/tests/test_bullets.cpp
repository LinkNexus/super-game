/// Tests for steering bullets toward a target (L91): Rail's homing player shots
/// in the boss phase. A turn is capped by the angle given, keeps the speed, and
/// only happens while the target is still ahead.

#include <testing/testing.hpp>

#include "shared/sim/entities/bullets.h"
#include "shared/sim/types.h"

#include <mathlib.hpp>
#include <numbers>

using namespace shared::sim;

namespace {

constexpr float TOLERANCE = 0.001f;
constexpr float SPEED = BulletSimState::SPEED;
constexpr float QUARTER_TURN = std::numbers::pi_v<float> / 2.0f;

const mathlib::Vec3f FORWARD = mathlib::Vec3f::unitZ() * SPEED;

BulletSimState playerBullet(mathlib::Vec3f position, mathlib::Vec3f velocity = FORWARD) {
  BulletSimState bullet{};
  bullet.position = position;
  bullet.velocity = velocity;
  bullet.type = BulletType::PLAYER;
  bullet.active = true;
  return bullet;
}

void checkSameVector(const mathlib::Vec3f &a, const mathlib::Vec3f &b) {
  CHECK_NEAR(a.x, b.x, TOLERANCE);
  CHECK_NEAR(a.y, b.y, TOLERANCE);
  CHECK_NEAR(a.z, b.z, TOLERANCE);
}

// --- One bullet ---------------------------------------------------------------

TEST(steering_towards_a_target_dead_ahead_changes_nothing) {
  auto bullet = playerBullet(mathlib::Vec3f::zero());

  bullet.steerTowards({0.0f, 0.0f, 1000.0f}, QUARTER_TURN);

  checkSameVector(bullet.velocity, FORWARD);
}

/// With room to turn, the bullet heads straight for the target, at the same speed.
TEST(steering_with_room_to_turn_points_at_the_target) {
  const mathlib::Vec3f target{300.0f, -200.0f, 1000.0f};
  auto bullet = playerBullet(mathlib::Vec3f::zero());

  bullet.steerTowards(target, QUARTER_TURN);

  CHECK_NEAR(bullet.velocity.angleWith(target - bullet.position), 0.0f, TOLERANCE);
  CHECK_NEAR(bullet.velocity.length(), SPEED, 0.01f);
}

/// The cap: one call turns by exactly the angle given when the target is
/// further off than that, toward the target, and keeps the speed.
TEST(steering_turns_at_most_the_angle_given) {
  const mathlib::Vec3f target{1000.0f, 0.0f, 200.0f};
  constexpr float maxAngle = 0.05f;
  auto bullet = playerBullet(mathlib::Vec3f::zero());
  const auto before = bullet.velocity;
  const auto offBefore = before.angleWith(target);

  bullet.steerTowards(target, maxAngle);

  CHECK_NEAR(bullet.velocity.angleWith(before), maxAngle, TOLERANCE);
  CHECK_NEAR(bullet.velocity.angleWith(target), offBefore - maxAngle, TOLERANCE);
  CHECK_NEAR(bullet.velocity.length(), SPEED, 0.01f);
}

/// A turn rate of zero (Flat's) leaves every shot straight.
TEST(steering_by_no_angle_changes_nothing) {
  auto bullet = playerBullet(mathlib::Vec3f::zero());

  bullet.steerTowards({300.0f, -200.0f, 1000.0f}, 0.0f);

  checkSameVector(bullet.velocity, FORWARD);
}

/// Once past the target's depth, a miss stays a miss: no turning around to
/// chase the target forever.
TEST(a_bullet_past_its_target_flies_on_straight) {
  auto bullet = playerBullet({0.0f, 0.0f, 500.0f});

  bullet.steerTowards({50.0f, 0.0f, 400.0f}, QUARTER_TURN);

  checkSameVector(bullet.velocity, FORWARD);
}

// --- The pool ----------------------------------------------------------------

/// Only the players' shots home in: the enemies' and the boss's fly as fired.
TEST(the_pool_steers_only_player_bullets) {
  BulletsPool pool;
  pool.init();
  const mathlib::Vec3f target{300.0f, 0.0f, 1000.0f};
  const auto enemyVelocity = -FORWARD;

  pool.spawn(mathlib::Vec3f::zero(), FORWARD, BulletType::PLAYER, PlayerId{1});
  // Coming at the players from beyond the target, so it too has it ahead.
  pool.spawn({100.0f, 0.0f, 2000.0f}, enemyVelocity, BulletType::ENEMY);

  pool.steerPlayerBullets(target, QUARTER_TURN);

  int seen = 0;
  for (const auto &bullet : pool.bullets) {
    if (!bullet.active)
      continue;
    ++seen;
    if (bullet.type == BulletType::PLAYER)
      CHECK_NEAR(bullet.velocity.angleWith(target - bullet.position), 0.0f, TOLERANCE);
    else
      checkSameVector(bullet.velocity, enemyVelocity);
  }
  CHECK_EQ(seen, 2);
}

} // namespace
