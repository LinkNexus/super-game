#pragma once

#include "shared/sim/constants.h"
#include "shared/sim/types.h"
#include <mathlib.hpp>

namespace shared::sim {
struct BulletSimState {
  BulletId id{};
  mathlib::Vec3f position{};
  mathlib::Vec3f velocity{};
  BulletType type{};
  std::optional<PlayerId> owner_id;
  bool active = false;

  static constexpr float SPEED = 600.0f;
  static constexpr auto SIZE = mathlib::Vec3f{4, 4, 12};

  void step(const mathlib::Cuboidf &bounds, float dt);

  [[nodiscard]]
  mathlib::Cuboidf getHitBox() const;
  void steerTowards(const mathlib::Vec3f &target, float maxAngle);
};

struct BulletsPool {
  std::array<BulletSimState, MAX_BULLETS> bullets{};
  BulletId currentId{1};

  void init();

  void step(const mathlib::Cuboidf &bulletsBounds, float dt);

  void spawn(
      const mathlib::Vec3f &from,
      const mathlib::Vec3f &velocity,
      BulletType type,
      std::optional<PlayerId> owner = std::nullopt,
      std::optional<std::size_t> slot = std::nullopt
  );
  void steerPlayerBullets(const mathlib::Vec3f &target, float maxAngle);
};

} // namespace shared::sim
