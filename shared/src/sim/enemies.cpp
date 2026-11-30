#include "shared/sim/entities/enemies.h"
#include "shared/rnd_generator.h"
#include "shared/sim/constants.h"
#include "shared/sim/entities/bullets.h"
#include "shared/sim/helpers.h"
#include "shared/sim/types.h"
#include <algorithm>
#include <array>
#include <cfloat>
#include <cstddef>
#include <mathlib.hpp>

using namespace shared::sim;

static_assert(scaled(30, 50, 3, MAX_PLAYERS_COOP) <= MAX_ENEMIES);

void shared::sim::EnemiesPoolSimState::placeEnemy(
    shared::sim::EnemySimState &enemy, std::size_t idx
) {
  enemy.position = offset + shape.slot(idx);
}

void shared::sim::EnemySimState::spawnBullet(BulletsPool &bulletsPool) const {
  bulletsPool.spawn(
      position - mathlib::Vec3f::unitZ().scaleBy(SIZE / 2),
      -mathlib::Vec3f::unitZ().scaleBy(BulletSimState::SPEED),
      shared::sim::BulletType::ENEMY
  );
}

void shared::sim::EnemiesPoolSimState::init(
    const FormationShape &shape, const GetEntranceFn entranceFn, PlayerCount playersCount
) {
  this->shape = shape;
  active_count = shape.roundedToLines(scaled(30, 50, 3, playersCount));
  entrance = entranceFn(active_count);
  offset = entrance.trajectory.start;

  for (std::size_t idx = 0; idx < enemies.size(); ++idx) {
    auto &enemy = enemies[idx];

    if (idx >= active_count) {
      enemy.alive = false;
      continue;
    }

    enemy.alive = true;
    placeEnemy(enemy, idx);

    enemy.type = (idx % 2 == 0) ? EnemyType::TYPE_1 : EnemyType::TYPE_2;
    enemy.shooting_cooldown = RndGenerator::getRandom(
        EnemySimState::SHOOTING_INTERVAL_MIN, EnemySimState::SHOOTING_INTERVAL_MAX
    );
  }
}

void shared::sim::EnemiesPoolSimState::stepEntrance(float dt) {
  offset.moveTowards(entrance.trajectory.end, entrance.speed * dt);

  for (std::size_t idx = 0; idx < enemies.size(); ++idx) {
    placeEnemy(enemies[idx], idx);
  }
}

bool shared::sim::EnemiesPoolSimState::allEnemiesDefeated() {
  return std::ranges::none_of(enemies, &EnemySimState::alive);
}

void shared::sim::EnemiesPoolSimState::step(
    mathlib::Vec3f offsetDelta, float dt, BulletsPool &bulletsPool
) {
  offset += offsetDelta;

  for (std::size_t idx = 0; idx < enemies.size(); ++idx) {
    auto &enemy = enemies[idx];

    if (!enemy.alive)
      continue;

    enemy.shooting_cooldown -= dt;

    auto next = shape.ahead(idx);
    while (next && !enemies[*next].alive)
      next = shape.ahead(*next);

    if (enemy.shooting_cooldown <= 0.0f && !next) {
      enemy.spawnBullet(bulletsPool);
      enemy.shooting_cooldown = RndGenerator::getRandom(
          EnemySimState::SHOOTING_INTERVAL_MIN, EnemySimState::SHOOTING_INTERVAL_MAX
      );
    }

    placeEnemy(enemy, idx);
  }
}

mathlib::Cuboidf shared::sim::EnemySimState::getHitBox() const {
  return mathlib::Cuboidf::fromCenterAndSize(position, SIZE);
}

bool shared::sim::EnemiesPoolSimState::isEntranceComplete() {
  return offset.approxEquals(entrance.trajectory.end);
}

std::optional<mathlib::Cuboidf> shared::sim::EnemiesPoolSimState::aliveExtents() const {
  std::optional<mathlib::Cuboidf> box{};

  for (const auto &enemy : enemies) {
    if (!enemy.alive)
      continue;

    box = box ? mathlib::Cuboidf::fromCorners(
                    box->min.minWith(enemy.position), box->max.maxWith(enemy.position)
                )
              : mathlib::Cuboidf::fromCorners(enemy.position, enemy.position);
  }

  return box;
}
