#include "shared/sim/entities/boss.h"
#include "shared/sim/constants.h"
#include "shared/sim/entities/bullets.h"
#include "shared/sim/helpers.h"
#include "shared/sim/types.h"
#include <mathlib.hpp>

using namespace shared::sim;

static_assert(scaled(10, 2, 1, MAX_PLAYERS_COOP) <= BossSimState::MAX_SPREAD_SHOT_BULLETS);

void shared::sim::BossSimState::init(LinearEntrance entrance, PlayerCount playersCount) {
  spread_shot_bullets_count = scaled(10, 2, 1, playersCount);

  this->entrance = entrance;
  position = this->entrance.trajectory.start;
  health = max_health = INITIAL_LP * playersCount;
  active = true;
  current_phase = 1;
  pattern_switching_cooldown = PATTERN_SWITCHING_COOLDOWNS_PER_PHASE[current_phase - 1];
  shooting_pattern = BossPattern::SPREAD_SHOT;

  phase2_shooting_cooldown = PHASE2_SHOOTING_COOLDOWN;
  phase2_bullets_shot = 0;

  next_target = 0;
}

void shared::sim::BossSimState::spawnBullets(
    BossSimState::BulletsSpreadFn spreadFn,
    float dt,
    const std::array<std::optional<mathlib::Vec3f>, MAX_PLAYERS_COOP> &playersPositions,
    BulletsPool &bulletsPool,
    float bulletsSpeed
) {
  mathlib::Vec3f bulletSpawnPosition =
      position + -mathlib::Vec3f::unitZ().scaleBy(BossSimState::SIZE / 2);

  switch (shooting_pattern) {
  case BossPattern::SPREAD_SHOT: {
    std::array<mathlib::Vec3f, MAX_SPREAD_SHOT_BULLETS> bulletsDirections{};

    auto out = std::span(bulletsDirections).first(spread_shot_bullets_count);

    std::optional<mathlib::Vec3f> aim;
    for (std::size_t step = 0; step < MAX_PLAYERS_COOP && !aim; ++step) {
      const auto idx = (next_target + step) % MAX_PLAYERS_COOP;
      if (playersPositions[idx]) {
        aim = playersPositions[idx];
        next_target = idx + 1;
      }
    }

    if (!aim)
      break;
    spreadFn(bulletSpawnPosition, aim.value(), out);

    std::size_t next = 0;
    for (const auto &dir : out) {
      while (next < bulletsPool.bullets.size() && bulletsPool.bullets[next].active)
        ++next;
      if (next == bulletsPool.bullets.size())
        break;

      bulletsPool.spawn(
          bulletSpawnPosition, dir.scaledBy(bulletsSpeed), BulletType::ENEMY, std::nullopt, next++
      );
    }

    shooting_pattern = BossPattern::SUCCESSIVE_SHOTS;
    pattern_switching_cooldown = PATTERN_SWITCHING_COOLDOWNS_PER_PHASE[current_phase - 1];

    break;
  }
  case BossPattern::SUCCESSIVE_SHOTS: {
    phase2_shooting_cooldown -= dt;

    if (phase2_shooting_cooldown <= 0) {
      for (const auto &p : playersPositions) {
        if (!p)
          continue;

        bulletsPool.spawn(
            bulletSpawnPosition,
            (p.value() - bulletSpawnPosition).normalized().scaledBy(bulletsSpeed),
            BulletType::ENEMY
        );
      }

      phase2_bullets_shot++;
      phase2_shooting_cooldown = PHASE2_SHOOTING_COOLDOWN;

      if (phase2_bullets_shot == SUCCESSIVE_SHOTS_BULLETS) {
        shooting_pattern = BossPattern::SPREAD_SHOT;
        phase2_bullets_shot = 0;
        pattern_switching_cooldown = PATTERN_SWITCHING_COOLDOWNS_PER_PHASE[current_phase - 1];
        break;
      }
    }
    break;
  }
  }
}

void shared::sim::BossSimState::step(
    BossSimState::BulletsSpreadFn spreadFn,
    const mathlib::Vec3f &newPosition,
    const std::array<std::optional<mathlib::Vec3f>, MAX_PLAYERS_COOP> &playersPositions,
    float dt,
    BulletsPool &bulletsPool,
    float bulletsSpeed
) {
  position = newPosition;

  if (current_phase < PHASES_COUNT && health <= MIN_LP_PER_SWITCH[current_phase - 1] * max_health) {
    current_phase++;
    pattern_switching_cooldown = PATTERN_SWITCHING_COOLDOWNS_PER_PHASE[current_phase - 1];
  }

  if (pattern_switching_cooldown > 0) {
    pattern_switching_cooldown -= dt;
  } else
    spawnBullets(spreadFn, dt, playersPositions, bulletsPool, bulletsSpeed);
}

void shared::sim::BossSimState::stepEntrance(float dt) {
  position.moveTowards(entrance.trajectory.end, entrance.speed * dt);
}

mathlib::Cuboidf shared::sim::BossSimState::getHitBox() const {
  return mathlib::Cuboidf::fromCenterAndSize(position, SIZE);
}

bool shared::sim::BossSimState::isEntranceComplete() const {
  return position.approxEquals(entrance.trajectory.end);
}
