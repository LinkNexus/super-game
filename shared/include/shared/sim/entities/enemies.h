#pragma once

#include "shared/sim/constants.h"
#include "shared/sim/entities/bullets.h"
#include "shared/sim/types.h"
#include <array>
#include <cstddef>
#include <mathlib.hpp>
#include <optional>

namespace shared::sim {
struct EnemySimState {
  mathlib::Vec3f position;
  EnemyType type;
  bool alive = false;
  float shooting_cooldown = 0;

  static constexpr auto SIZE = mathlib::Vec3f{32, 20, 20};

  static constexpr float SHOOTING_INTERVAL_MIN = 1.5f;
  static constexpr float SHOOTING_INTERVAL_MAX = 3.5f;

  /// Activates the first free slot in @p bullets as a new enemy-owned
  /// bullet fired downward from this enemy's current position.
  void spawnBullet(BulletsPool &bulletsPool) const;

  [[nodiscard]]
  mathlib::Cuboidf getHitBox() const;
};

struct FormationShape {
  struct {
    EnemyCount x, y, z;
  } counts;

  mathlib::Vec3f pitch;
  mathlib::Vec3f stagger{};

  constexpr std::size_t size() const { return counts.x * counts.y * counts.z; }

  constexpr std::size_t index(EnemyCount ix, EnemyCount iy, EnemyCount iz) const {
    return iz * counts.x * counts.y + iy * counts.x + ix;
  }

  constexpr mathlib::Vec3f slot(std::size_t idx) const {
    const auto ix = idx % counts.x;
    const auto iy = (idx / counts.x) % counts.y;
    const auto iz = idx / (counts.x * counts.y);

    return mathlib::Vec3f(static_cast<float>(ix), -static_cast<float>(iy), -static_cast<float>(iz))
        .scaledBy(pitch)
        .added(iz % 2 == 1 ? stagger : mathlib::Vec3f::zero());
  }

  constexpr std::optional<std::size_t> ahead(std::size_t idx) const {
    const auto next = idx + counts.x * counts.y;
    if (next >= size())
      return std::nullopt;
    return next;
  }

  constexpr EnemyCount roundedToLines(EnemyCount count) const {
    return (count + counts.x / 2) / counts.x * counts.x;
  }

  constexpr mathlib::Vec3f activeCentre(std::size_t count) const {
    auto lo = slot(0), hi = slot(0);
    for (std::size_t i = 1; i < count; ++i) {
      lo = lo.minWith(slot(i));
      hi = hi.maxWith(slot(i));
    }

    return (lo + hi) / 2.0f;
  }
};

/// Owns the whole enemy grid: entrance descent, side-to-side/step-down
/// movement, per-enemy shooting, and win/loss condition checks
/// (allEnemiesDefeated / reachedPlayer).
struct EnemiesPoolSimState {
  using GetEntranceFn = LinearEntrance (*)(EnemyCount);

  static constexpr auto SPACING = 40.0f;
  static constexpr auto PITCH = EnemySimState::SIZE + mathlib::Vec3f(SPACING);

  FormationShape shape;
  EnemyCount active_count{};
  std::array<EnemySimState, MAX_ENEMIES> enemies{};
  mathlib::Vec3f offset{};
  LinearEntrance entrance{};

  void init(const FormationShape &shape, const GetEntranceFn entranceFn, PlayerCount playersCount);

  void stepEntrance(float dt);

  /// Advances one tick of the fight: side-to-side movement with a
  /// step-down on hitting a screen edge, and enemy shooting.
  void step(mathlib::Vec3f offsetDelta, float dt, BulletsPool &bulletsPool);

  /// @return true once every enemy in the grid has been marked dead.
  bool allEnemiesDefeated();

  bool isEntranceComplete();

  void placeEnemy(EnemySimState &enemy, std::size_t idx);

  // The box is through the center of the enemies at limits, it does not enclose
  // the whole formation
  std::optional<mathlib::Cuboidf> aliveExtents() const;
};

} // namespace shared::sim
