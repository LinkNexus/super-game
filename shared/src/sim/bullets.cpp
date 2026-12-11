#include "shared/sim/entities/bullets.h"
#include "shared/sim/types.h"
#include <algorithm>
#include <mathlib.hpp>

void shared::sim::BulletSimState::step(const mathlib::Cuboidf &bounds, float dt) {
  if (!active)
    return;

  position += velocity * dt;

  if (!bounds.containsPoint(position))
    active = false;
}

mathlib::Cuboidf shared::sim::BulletSimState::getHitBox() const {
  return mathlib::Cuboidf::fromCenterAndSize(position, SIZE);
}

void shared::sim::BulletSimState::steerTowards(const mathlib::Vec3f &target, float maxAngle) {
  const auto direction = target - position;

  if (direction.dotProductWith(velocity) <= 0)
    return;

  const auto rotationAxis = velocity.crossProductWith(direction).normalized();
  const auto angle = std::min(direction.angleWith(velocity), maxAngle);

  if (rotationAxis.approxEquals(mathlib::Vec3f::zero()))
    return;

  velocity.rotateAroundAxis(rotationAxis, angle);
}

void shared::sim::BulletsPool::spawn(
    const mathlib::Vec3f &from,
    const mathlib::Vec3f &velocity,
    BulletType type,
    std::optional<PlayerId> owner,
    std::optional<std::size_t> slot
) {
  const auto spawnBullet = [&](std::size_t idx) {
    auto &bullet = bullets[idx];
    bullet.id = currentId++;
    bullet.active = true;
    bullet.position = from;
    bullet.velocity = velocity;
    bullet.type = type;
    bullet.owner_id = owner;
  };

  if (slot && slot < bullets.size() && !bullets[slot.value()].active) {
    spawnBullet(slot.value());
  } else {
    for (std::size_t i = 0; i < bullets.size(); ++i) {
      if (!bullets[i].active) {
        spawnBullet(i);
        break;
      }
    }
  }
}

void shared::sim::BulletsPool::init() {
  currentId = 1;
  bullets.fill(BulletSimState{});
}

void shared::sim::BulletsPool::step(const mathlib::Cuboidf &bulletsBounds, float dt) {
  for (auto &bullet : bullets) {
    if (bullet.active) {
      bullet.step(bulletsBounds, dt);
    }
  }
}

void shared::sim::BulletsPool::steerPlayerBullets(const mathlib::Vec3f &target, float maxAngle) {
  for (auto &bullet : bullets) {
    if (bullet.active && bullet.type == BulletType::PLAYER) {
      bullet.steerTowards(target, maxAngle);
    }
  }
}
