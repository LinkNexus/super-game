/// Tests for `FormationShape` (L88): the slot, index and "ahead" math every
/// world shares, Flat's shape, which must reproduce today's grid exactly, and
/// the pool's shooting rule built on `ahead`.

#include <testing/testing.hpp>

#include "shared/sim/constants.h"
#include "shared/sim/entities/enemies.h"
#include "shared/sim/world.h"

#include <cmath>
#include <cstddef>
#include <mathlib.hpp>
#include <set>
#include <tuple>

using namespace shared::sim;

namespace {

constexpr float TOLERANCE = 0.01f;

static_assert(EnemyConstraints<FlatWorld>);
static_assert(FlatWorld::FORMATION.size() <= MAX_ENEMIES);

// Uneven counts and pitches, so a swapped axis can't pass by symmetry.
constexpr FormationShape SHAPE{
    .counts = {.x = 3, .y = 2, .z = 4},
    .pitch = {10.0f, 20.0f, 30.0f},
};

void checkVecNear(const mathlib::Vec3f &actual, const mathlib::Vec3f &expected) {
  CHECK_NEAR(actual.x, expected.x, TOLERANCE);
  CHECK_NEAR(actual.y, expected.y, TOLERANCE);
  CHECK_NEAR(actual.z, expected.z, TOLERANCE);
}

// --- The shape ---------------------------------------------------------------

TEST(formation_size_is_the_product_of_its_counts) { CHECK_EQ(SHAPE.size(), std::size_t{24}); }

/// `x` varies fastest, then `y`, then `z`: idx = ix + cx·(iy + cy·iz).
TEST(formation_index_is_x_fastest_then_y_then_z) {
  CHECK_EQ(SHAPE.index(0, 0, 0), std::size_t{0});
  CHECK_EQ(SHAPE.index(1, 0, 0), std::size_t{1});
  CHECK_EQ(SHAPE.index(0, 1, 0), std::size_t{3});
  CHECK_EQ(SHAPE.index(0, 0, 1), std::size_t{6});
  CHECK_EQ(SHAPE.index(2, 1, 3), std::size_t{23});
}

/// Later slices go right, down and toward the player.
TEST(formation_slot_follows_the_pitch_on_every_axis) {
  for (EnemyCount iz = 0; iz < SHAPE.counts.z; ++iz)
    for (EnemyCount iy = 0; iy < SHAPE.counts.y; ++iy)
      for (EnemyCount ix = 0; ix < SHAPE.counts.x; ++ix)
        checkVecNear(SHAPE.slot(SHAPE.index(ix, iy, iz)), {ix * 10.0f, -iy * 20.0f, -iz * 30.0f});
}

TEST(formation_slots_are_all_distinct) {
  std::set<std::tuple<float, float, float>> seen;

  for (std::size_t idx = 0; idx < SHAPE.size(); ++idx) {
    const auto s = SHAPE.slot(idx);
    seen.insert({s.x, s.y, s.z});
  }

  CHECK_EQ(seen.size(), SHAPE.size());
}

/// The stagger shifts every odd slice along `z`, so a back layer shows
/// through the gaps of the one in front.
TEST(formation_stagger_shifts_only_odd_slices) {
  auto staggered = SHAPE;
  staggered.stagger = {5.0f, -10.0f, 0.0f};

  for (EnemyCount iz = 0; iz < SHAPE.counts.z; ++iz) {
    const auto idx = SHAPE.index(1, 1, iz);
    const auto shift = (iz % 2 == 1) ? staggered.stagger : mathlib::Vec3f::zero();

    checkVecNear(staggered.slot(idx), SHAPE.slot(idx) + shift);
  }
}

/// "Ahead" is the same column and row, one slice nearer the player.
TEST(formation_ahead_is_the_next_slice_along_z) {
  for (EnemyCount iz = 0; iz + 1 < SHAPE.counts.z; ++iz) {
    const auto idx = SHAPE.index(2, 1, iz);
    const auto ahead = SHAPE.ahead(idx);

    REQUIRE(ahead.has_value());
    CHECK_EQ(*ahead, SHAPE.index(2, 1, iz + 1));
    CHECK(SHAPE.slot(*ahead).z < SHAPE.slot(idx).z);
  }
}

TEST(formation_nothing_is_ahead_of_the_nearest_slice) {
  for (EnemyCount iy = 0; iy < SHAPE.counts.y; ++iy)
    for (EnemyCount ix = 0; ix < SHAPE.counts.x; ++ix)
      CHECK(!SHAPE.ahead(SHAPE.index(ix, iy, SHAPE.counts.z - 1)).has_value());
}

// --- Flat's shape ------------------------------------------------------------

/// Today's grid, unchanged: 10 columns, index = row · 10 + col, so the wire
/// keeps its order. Spelled out, not read from the shape, so it pins the layout.
TEST(flat_formation_reproduces_todays_grid) {
  const auto &shape = FlatWorld::FORMATION;

  CHECK_EQ(shape.size(), static_cast<std::size_t>(MAX_ENEMIES));

  for (std::size_t idx = 0; idx < shape.size(); ++idx) {
    const auto row = static_cast<float>(idx / 10);
    const auto col = static_cast<float>(idx % 10);

    checkVecNear(
        shape.slot(idx),
        {col * EnemiesPoolSimState::PITCH.x, 0.0f, -row * EnemiesPoolSimState::PITCH.z}
    );
  }
}

TEST(flat_formation_is_one_enemy_high_and_unstaggered) {
  CHECK_EQ(FlatWorld::FORMATION.counts.y, EnemyCount{1});
  checkVecNear(FlatWorld::FORMATION.stagger, mathlib::Vec3f::zero());
}

// --- Shooting: nobody alive ahead (L88) --------------------------------------

/// A pool for @p players with every cooldown run out, so one step fires every
/// enemy the rule allows to.
EnemiesPoolSimState readyPool(PlayerCount players) {
  EnemiesPoolSimState pool{};
  pool.init(FlatWorld::FORMATION, FlatWorld::formationEntrance, players);
  for (auto &enemy : pool.enemies)
    enemy.shooting_cooldown = 0.0f;
  return pool;
}

/// Indices of the enemies that fire in one step, matched by where their
/// bullet spawns (straight in front of them).
std::set<std::size_t> shooters(EnemiesPoolSimState &pool) {
  BulletsPool bullets{};
  bullets.init();
  pool.step(mathlib::Vec3f::zero(), 1.0f / 60.0f, bullets);

  std::set<std::size_t> fired;
  for (const auto &bullet : bullets.bullets) {
    if (!bullet.active)
      continue;
    for (std::size_t idx = 0; idx < pool.enemies.size(); ++idx) {
      const auto &enemy = pool.enemies[idx];
      if (enemy.alive && std::abs(bullet.position.x - enemy.position.x) < TOLERANCE &&
          bullet.position.z < enemy.position.z &&
          enemy.position.z - bullet.position.z < EnemySimState::SIZE.z)
        fired.insert(idx);
    }
  }
  return fired;
}

std::set<std::size_t> range(std::size_t first, std::size_t last) {
  std::set<std::size_t> out;
  for (auto idx = first; idx <= last; ++idx)
    out.insert(idx);
  return out;
}

/// Solo is 3 rows (indices 0-29). The nearest active row fires, even though
/// slots exist ahead of it: they're inactive, so dead.
TEST(enemies_fire_from_the_nearest_active_row) {
  auto pool = readyPool(1);
  CHECK(shooters(pool) == range(20, 29));
}

TEST(enemies_fire_from_the_front_row_of_a_full_formation) {
  auto pool = readyPool(4);
  CHECK(shooters(pool) == range(70, 79));
}

/// Column 3 lost its front enemy: the one behind it takes over.
TEST(an_enemy_fires_once_everything_ahead_of_it_is_dead) {
  auto pool = readyPool(1);
  pool.enemies[23].alive = false;

  auto expected = range(20, 29);
  expected.erase(23);
  expected.insert(13);
  CHECK(shooters(pool) == expected);
}

TEST(an_enemy_behind_a_live_one_holds_fire) {
  auto pool = readyPool(1);
  pool.enemies[23].alive = false;
  pool.enemies[13].alive = false;

  const auto fired = shooters(pool);
  CHECK(fired.contains(3));
  CHECK(!fired.contains(13));
  CHECK(!fired.contains(23));
}

TEST(a_column_with_nobody_left_stays_silent) {
  auto pool = readyPool(1);
  for (const std::size_t idx : {3u, 13u, 23u})
    pool.enemies[idx].alive = false;

  auto expected = range(20, 29);
  expected.erase(23);
  CHECK(shooters(pool) == expected);
}

} // namespace
