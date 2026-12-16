#pragma once

#include "shared/sim/entities/boss.h"
#include "shared/sim/entities/bullets.h"
#include "shared/sim/entities/enemies.h"
#include "shared/sim/entities/player.h"
#include "shared/sim/types.h"
#include <concepts>
#include <mathlib.hpp>
#include <span>

namespace shared::sim {
// Both worlds have the player's z-axis locked to the same value, so...
inline constexpr auto PLAYER_Z_OFFSET = 60.0f;

// Simply because it is the same for both worlds
inline auto playerEntranceImpl(
    const mathlib::Cuboidf &field, const mathlib::Vec2f &xYRatios, float orientation
) {
  constexpr auto PLAYER_INITIAL_Z_OFFSET = 100.0f;

  const auto fieldDepth = field.max.z - field.min.z;
  const auto playerFieldPerspective =
      mathlib::OrientedCuboidf(field).rotateAroundCenter(-mathlib::Vec3f::unitY(), orientation);

  const auto end =
      playerFieldPerspective.pointAt({xYRatios.x, xYRatios.y, PLAYER_Z_OFFSET / fieldDepth});
  const auto start = end - mathlib::Vec3f{0.0f, 0.0f, PLAYER_INITIAL_Z_OFFSET}.rotatedAroundAxis(
                               -mathlib::Vec3f::unitY(), orientation
                           );

  return LinearEntrance{.trajectory = mathlib::LineSegment3f(start, end), .speed = 50.0f};
}

// It is basically the same for both worlds, so a common function is used here. Will change this if
// logic for one/both changes in the future
constexpr auto formationEntranceImpl(
    const mathlib::Cuboidf &field,
    const FormationShape &formation,
    EnemyCount activeEnemies,
    bool yComp
) {
  const auto depth = -formation.slot(activeEnemies - 1).z;
  const auto middle = formation.activeCentre(activeEnemies);

  const auto start = mathlib::Vec3f(
      field.center().x - middle.x,
      yComp ? field.center().y - middle.y : 0,
      field.max.z + 30.0f + depth
  );

  return LinearEntrance{
      .trajectory = mathlib::LineSegment3f::fromStartAndDirection(start, {0, 0, -(depth + 80.0f)}),
      .speed = 70.0f
  };
}

template <class W>
concept PlayerConstraints = requires(Button b, float orientation) {
  { W::PLAYER_BULLET_TURN_RATE } -> std::convertible_to<float>;
  { W::playerEntrance(orientation) } -> std::same_as<LinearEntrance>;
  { W::playerBounds(orientation) } -> std::convertible_to<mathlib::Cuboidf>;
  { W::moveDirection(b, orientation) } -> std::same_as<mathlib::Vec3f>;
};

template <class W>
concept EnemyConstraints = requires(
    typename W::FormationMotion &motion,
    const mathlib::Cuboidf &extends,
    EnemyCount activeRows,
    EnemyCount enemyRow,
    EnemyCount enemyCol,
    EnemyCount enemyCount,
    float dt
) {
  { W::FORMATION } -> std::convertible_to<FormationShape>;
  { W::formationEntrance(activeRows) } -> std::same_as<LinearEntrance>;
  { W::moveFormation(motion, extends, dt) } -> std::same_as<mathlib::Vec3f>;
};

template <class W>
concept BossConstraints = requires(
    const mathlib::Vec3f &bossPosition,
    const mathlib::Vec3f &aim,
    const mathlib::Vec3f &dimensions,
    uint8_t phase,
    std::span<mathlib::Vec3f> outBullets,
    typename W::BossMotion &motion,
    float dt
) {
  { W::BOSS_ENTRANCE } -> std::convertible_to<LinearEntrance>;
  { W::BOSS_BULLETS_SPEED } -> std::convertible_to<float>;
  { W::bossBulletsSpreadDirections(bossPosition, aim, outBullets) } -> std::same_as<void>;
  { W::moveBoss(motion, bossPosition, phase, dt) } -> std::same_as<mathlib::Vec3f>;
};

template <class W>
concept World = PlayerConstraints<W> && EnemyConstraints<W> && BossConstraints<W> && requires {
  { W::BULLET_BOUNDS } -> std::convertible_to<mathlib::Cuboidf>;
};

inline auto axis(Button buttons, Button negative, Button positive) {
  return (buttonsHave(buttons, positive) ? 1.f : 0.f) -
         (buttonsHave(buttons, negative) ? 1.f : 0.f);
}

struct FlatWorld {
  struct FormationMotion {
    EnemyDirection direction{1};

    static constexpr auto CYCLE_SPEED = 200.0f;
    static constexpr auto DESCENT_SPEED = 35.0f;
  };

  struct BossMotion {
    BossDirection direction{1};

    static constexpr auto CYCLE_SPEED = 400.0f;
  };

  static constexpr auto FIELD_WIDTH = 1000.0f;
  static constexpr auto FIELD_DEPTH = 800.0f;

  static constexpr float PLAYER_BULLET_TURN_RATE = 0.0f;
  static constexpr float BOSS_BULLETS_SPEED = BulletSimState::SPEED * 1.5f;

  // 1000 by 800 field with the origin at the center of the cube
  static constexpr auto FIELD_BOUNDS =
      mathlib::Cuboidf::fromCenterAndSize(mathlib::Vec3f::zero(), FIELD_WIDTH, 0, FIELD_DEPTH);

  static constexpr LinearEntrance playerEntrance(float orientation) {
    return playerEntranceImpl(FIELD_BOUNDS, {0.5f, 0.0f}, orientation);
  }

  // The boss entrance starts from 30 units above the screen and ends at 81
  // units below the top of it.
  static constexpr auto BOSS_ENTRANCE = LinearEntrance{
      .trajectory = mathlib::LineSegment3f::fromStartAndDirection(
          {FIELD_BOUNDS.center().x, 0, FIELD_BOUNDS.max.z + 30.0f}, {0, 0, -111.0f}
      ),
      .speed = 70.0f
  };

  static constexpr LinearEntrance formationEntrance(EnemyCount activeEnemies) {
    return formationEntranceImpl(FIELD_BOUNDS, FORMATION, activeEnemies, false);
  }

  // In the flat world, the player can only move in a one dimensional-fashion
  // along the x-axis, so we flatten to xy which -> x since y=0
  static constexpr mathlib::Cuboidf playerBounds(float orientation) {
    return FIELD_BOUNDS.flattenedToXY(playerEntrance(orientation).trajectory.end.z)
        .resizedBy({-PlayerSimState::SIZE.x, 0, 0});
  }

  static constexpr auto BULLET_BOUNDS = FIELD_BOUNDS.resizedBy(-BulletSimState::SIZE);

  // The enemies movement is 2 dimensional, cycling along the x-axis and
  // gradually coming down the z-one, so no need to flatten to xz since y is
  // already 0 in flat world
  static constexpr auto ENEMIES_BOUNDS = FIELD_BOUNDS.resizedBy(-EnemySimState::SIZE);

  // The boss movement is like the enemies' but is one dimensional along the
  // x-axis in a cycle-pattern. Hence, we flatten the bounds to just the xy
  // plane (which is in reality the x-plane since y = 0)
  static constexpr auto BOSS_BOUNDS = FIELD_BOUNDS.flattenedToXY(BOSS_ENTRANCE.trajectory.end.z)
                                          .resizeBy({-BossSimState::SIZE.x, 0, 0});

  static constexpr FormationShape FORMATION{
      .counts = {10, 1, 8}, .pitch = EnemiesPoolSimState::PITCH
  };

  static mathlib::Vec3f moveDirection(Button b, float) {
    return {axis(b, Button::LEFT, Button::RIGHT), 0, 0};
  }

  static mathlib::Vec3f
  moveFormation(FormationMotion &motion, const mathlib::Cuboidf &extents, float dt) {
    std::optional<mathlib::Vec3f> overflow = std::nullopt;

    if (!mathlib::contains(ENEMIES_BOUNDS, extents)) {
      motion.direction *= -1;
      overflow = mathlib::correction(ENEMIES_BOUNDS, extents);
    }

    return overflow ? overflow.value() + mathlib::Vec3f(0, 0, -FormationMotion::DESCENT_SPEED)
                    : mathlib::Vec3f(motion.direction * FormationMotion::CYCLE_SPEED * dt, 0, 0);
  }

  static void bossBulletsSpreadDirections(
      const mathlib::Vec3f &from, const mathlib::Vec3f &, std::span<mathlib::Vec3f> out
  ) {
    constexpr auto bottomLeft = FIELD_BOUNDS.min;
    constexpr auto bottomRight =
        mathlib::Vec3f{FIELD_BOUNDS.max.x, FIELD_BOUNDS.min.y, FIELD_BOUNDS.min.z};
    constexpr auto straightDown = -mathlib::Vec3f::unitZ();

    const auto dir1 = (bottomLeft - from).normalize();
    const auto dir2 = (bottomRight - from).normalize();

    const auto angle = dir1.angleWith(dir2);

    for (std::size_t i = 0; i < out.size(); ++i) {
      auto angleOffset = 0.0f;
      if (out.size() > 1) {
        angleOffset = -angle / 2 + (angle / (out.size() - 1)) * i;
      }

      out[i] = straightDown.rotatedAroundAxis(-mathlib::Vec3f::unitY(), angleOffset);
    }
  }

  static mathlib::Vec3f
  moveBoss(BossMotion &motion, const mathlib::Vec3f &position, uint8_t, float dt) {
    std::optional<mathlib::Vec3f> overflow = std::nullopt;

    if (!BOSS_BOUNDS.containsPoint(position)) {
      motion.direction *= -1;
      overflow = BOSS_BOUNDS.closestPointTo(position);
    }

    return overflow
               ? overflow.value()
               : position + mathlib::Vec3f{motion.direction * BossMotion::CYCLE_SPEED * dt, 0, 0};
  }
};

struct RailWorld {
  struct FormationMotion {
    EnemyDirection direction{1};

    static constexpr auto CYCLE_SPEED = 200.0f;
    static constexpr auto APPROACH_SPEED = 18.0f;
  };

  struct BossMotion {
    float angle{};

    static constexpr auto RADIUS_X = 300.0f;
    static constexpr auto RADIUS_Y = 150.0f;
    static constexpr std::array ANGULAR_SPEEDS{0.75f, 0.9f, 1.2f};
  };

  static constexpr FormationShape FORMATION{
      .counts = {5, 4, 4},
      // rows more than a ship plus a bullet apart: room to dodge between their lines of fire
      .pitch = {
          EnemiesPoolSimState::PITCH.x, PlayerSimState::SIZE.y * 1.5f, EnemiesPoolSimState::PITCH.z
      },
  };

  static constexpr auto FIELD_WIDTH = 1000.0f;
  static constexpr auto FIELD_HEIGHT = 600.0f;
  static constexpr auto FIELD_DEPTH = 1200.0f;

  static constexpr float PLAYER_BULLET_TURN_RATE = 0.85f;
  static constexpr float BOSS_BULLETS_SPEED = BulletSimState::SPEED * 2.8f;

  static constexpr mathlib::Cuboidf FIELD_BOUNDS = mathlib::Cuboidf::fromCenterAndSize(
      mathlib::Vec3f::zero(), FIELD_WIDTH, FIELD_HEIGHT, FIELD_DEPTH
  );

  static constexpr auto BULLET_BOUNDS = FIELD_BOUNDS.resizedBy(-BulletSimState::SIZE);

  static constexpr auto ENEMIES_BOUNDS = FIELD_BOUNDS.resizedBy(-EnemySimState::SIZE);

  static constexpr auto BOSS_BOUNDS = FIELD_BOUNDS.resizedBy(-BossSimState::SIZE);

  static constexpr mathlib::Cuboidf playerBounds(float orientation) {
    return FIELD_BOUNDS.flattenedToXY(playerEntrance(orientation).trajectory.end.z)
        .resizedBy({-PlayerSimState::SIZE.x, -PlayerSimState::SIZE.y, 0});
  }

  static constexpr auto BOSS_ENTRANCE = LinearEntrance{
      .trajectory = mathlib::LineSegment3f::fromStartAndDirection(
          {FIELD_BOUNDS.center().x, FIELD_BOUNDS.center().y, FIELD_BOUNDS.max.z + 30.0f},
          {0, 0, -180.0f}
      ),
      .speed = 70.0f
  };

  static constexpr LinearEntrance playerEntrance(float orientation) {
    return playerEntranceImpl(FIELD_BOUNDS, {0.5f, 0.5f}, orientation);
  }

  static constexpr LinearEntrance formationEntrance(EnemyCount activeEnemies) {
    return formationEntranceImpl(FIELD_BOUNDS, FORMATION, activeEnemies, true);
  }

  static mathlib::Vec3f moveDirection(Button b, float orientation) {
    return mathlib::Vec3f{
        axis(b, Button::RIGHT, Button::LEFT), axis(b, Button::DOWN, Button::UP), 0
    }
        .normalized()
        .rotatedAroundAxis(-mathlib::Vec3f::unitY(), orientation);
  }

  static mathlib::Vec3f
  moveFormation(FormationMotion &motion, const mathlib::Cuboidf &extents, float dt) {
    std::optional<mathlib::Vec3f> overflow = std::nullopt;

    if (!mathlib::contains(ENEMIES_BOUNDS, extents)) {
      motion.direction *= -1;
      overflow = mathlib::correction(ENEMIES_BOUNDS, extents);
    }

    return overflow ? overflow.value() + mathlib::Vec3f(0, 0, -FormationMotion::APPROACH_SPEED * dt)
                    : mathlib::Vec3f(
                          motion.direction * FormationMotion::CYCLE_SPEED * dt,
                          0,
                          -FormationMotion::APPROACH_SPEED * dt
                      );
  }

  static mathlib::Vec3f
  moveBoss(BossMotion &motion, const mathlib::Vec3f &, uint8_t phase, float dt) {
    motion.angle += BossMotion::ANGULAR_SPEEDS[phase - 1] * dt;

    const auto twoPi = 2.0f * std::numbers::pi_v<float>;
    if (motion.angle > twoPi) {
      motion.angle = 0.0f; // restart exactly at the centre: no jump when the freeze ends
    }

    const auto initialPos = BOSS_ENTRANCE.trajectory.end;
    return initialPos + mathlib::Vec3f(
                            BossMotion::RADIUS_X * std::sin(motion.angle),
                            BossMotion::RADIUS_Y * std::sin(2 * motion.angle),
                            0
                        );
  }

  static constexpr auto BOSS_SPREAD_RADIUS = PlayerSimState::SIZE.x * 3;

  static void bossBulletsSpreadDirections(
      const mathlib::Vec3f &from, const mathlib::Vec3f &aim, std::span<mathlib::Vec3f> out
  ) {
    const auto bulletCount = out.size();

    for (std::size_t i = 0; i < bulletCount; ++i) {
      mathlib::Vec3f target;

      if (bulletCount == 1)
        target = aim;
      else {
        const auto r = BOSS_SPREAD_RADIUS * std::sqrt((float)i / (bulletCount - 1));
        const auto phi = i * std::numbers::pi_v<float> * (3 - std::sqrt(5.0f));
        target = aim + mathlib::Vec3f(r * std::cos(phi), r * std::sin(phi), 0);
      }

      out[i] = (target - from).normalize();
    }
  }
};

/// No shot may skip through a target between two ticks (L46): it moves less
/// per tick than its own length plus the thinnest thing it must hit.
template <World W> constexpr bool shotsCannotTunnel() {
  constexpr auto bullet = BulletSimState::SIZE;
  constexpr auto player = PlayerSimState::SIZE * PlayerSimState::HITBOX_SCALE;

  constexpr auto bossStep = W::BOSS_BULLETS_SPEED * FIXED_DT;
  constexpr auto playerStep = BulletSimState::SPEED * FIXED_DT;

  // Boss shots at a player, head-on (z) and, for the fan, sideways (x).
  return bossStep < bullet.z + player.z && bossStep < bullet.x + player.x &&
         // Player shots at an enemy, and at the other team in PvP.
         playerStep < bullet.z + EnemySimState::SIZE.z && playerStep < bullet.z + player.z;
}

static_assert(shotsCannotTunnel<FlatWorld>());
static_assert(shotsCannotTunnel<RailWorld>());

} // namespace shared::sim
