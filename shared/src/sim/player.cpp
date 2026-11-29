#include "shared/sim/entities/player.h"
#include "shared/sim/entities/bullets.h"
#include "shared/sim/types.h"
#include <mathlib.hpp>

void shared::sim::PlayerSimState::init(
    PlayerId id, LinearEntrance entrance, int lives, float orientation
) {
  this->entrance = entrance;
  position = entrance.trajectory.start;
  fire_cooldown = 0.0f;
  this->lives = lives;
  this->orientation = orientation;
  points = 0;
  this->id = id;
}

void shared::sim::PlayerSimState::spawnBullet(BulletsPool &bulletsPool) const {
  const auto forward =
      mathlib::Vec3f::unitZ().rotatedAroundAxis(-mathlib::Vec3f::unitY(), orientation);

  bulletsPool.spawn(
      position + forward.scaledBy(PlayerSimState::SIZE / 2),
      forward * BulletSimState::SPEED,
      BulletType::PLAYER,
      id
  );
}

void shared::sim::PlayerSimState::stepEntrance(float dt) {
  position.moveTowards(entrance.trajectory.end, entrance.speed * dt);
}

bool shared::sim::PlayerSimState::isEntranceComplete() const {
  return position.approxEquals(entrance.trajectory.end);
}

void shared::sim::PlayerSimState::step(
    const mathlib::Vec3f &direction,
    const mathlib::Cuboidf &bounds,
    float dt,
    BulletsPool &bulletsPool,
    bool isShooting,
    bool canShoot
) {
  position += direction * SPEED * dt;

  if (!bounds.containsPoint(position)) {
    position = bounds.closestPointTo(position);
  }

  if (fire_cooldown > 0.0f)
    fire_cooldown -= dt;

  if (canShoot && isShooting && fire_cooldown <= 0.0f) {
    spawnBullet(bulletsPool);
    fire_cooldown = FIRE_COOLDOWN;
  }
}

mathlib::Cuboidf shared::sim::PlayerSimState::getHitBox() const {
  return mathlib::Cuboidf::fromCenterAndSize(position, SIZE * HITBOX_SCALE);
}
