/// Tests for `RailWorld` without a sim: the player's steering in the x-y plane
/// at a fixed z (L44), turned by the player's orientation (L93), the formation's shape, entrance and motion (L45), and
/// the rows' spacing (L48d), the boss's entrance, figure-eight and aimed
/// spread (L47), the players' homing shots (L91), plus one whole
/// `RailCoop` match run headless, and that match held in the `GameSim` variant
/// the server and wasm visit (L48a).
/// Values are checked by how they relate, not by the exact numbers, which stay
/// tunable until L48 shows them.

#include <testing/testing.hpp>

#include <numbers>

#include "shared/helpers.h"
#include "shared/sim/constants.h"
#include "shared/sim/entities/boss.h"
#include "shared/sim/entities/bullets.h"
#include "shared/sim/entities/enemies.h"
#include "shared/sim/entities/player.h"
#include "shared/sim/modes.h"
#include "shared/sim/world.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <mathlib.hpp>
#include <numbers>
#include <optional>
#include <type_traits>
#include <variant>
#include <vector>

using namespace shared::sim;

namespace {

constexpr float TOLERANCE = 0.01f;

static_assert(PlayerConstraints<RailWorld>);
static_assert(EnemyConstraints<RailWorld>);
static_assert(BossConstraints<RailWorld>);
static_assert(World<RailWorld>);
static_assert(RailWorld::FORMATION.size() <= MAX_ENEMIES);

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
  const auto d = RailWorld::moveDirection(Button::NONE, 0);

  // Exactly zero: normalising a zero vector would give NaN.
  CHECK(std::isfinite(d.x) && std::isfinite(d.y) && std::isfinite(d.z));
  CHECK_EQ(d.x, 0.0f);
  CHECK_EQ(d.y, 0.0f);
  CHECK_EQ(d.z, 0.0f);
}

/// Facing +z with +y up, the player's left is +x (right-handed axes:
/// forward × up = -x is their right), so LEFT steers toward +x on Rail.
TEST(rail_each_button_steers_along_its_axis) {
  const auto left = RailWorld::moveDirection(Button::LEFT, 0);
  const auto right = RailWorld::moveDirection(Button::RIGHT, 0);
  const auto up = RailWorld::moveDirection(Button::UP, 0);
  const auto down = RailWorld::moveDirection(Button::DOWN, 0);

  CHECK_NEAR(left.x, 1.0f, TOLERANCE);
  CHECK_NEAR(right.x, -1.0f, TOLERANCE);
  CHECK_NEAR(up.y, 1.0f, TOLERANCE);
  CHECK_NEAR(down.y, -1.0f, TOLERANCE);

  CHECK_NEAR(left.y, 0.0f, TOLERANCE);
  CHECK_NEAR(up.x, 0.0f, TOLERANCE);
}

TEST(rail_opposite_buttons_cancel) {
  const auto d =
      RailWorld::moveDirection(Button::LEFT | Button::RIGHT | Button::UP | Button::DOWN, 0);

  CHECK_EQ(d.x, 0.0f);
  CHECK_EQ(d.y, 0.0f);
}

/// Diagonals are normalised, or they'd be √2 faster.
TEST(rail_diagonals_move_at_unit_speed) {
  const auto d = RailWorld::moveDirection(Button::LEFT | Button::UP, 0);

  CHECK_NEAR(d.length(), 1.0f, TOLERANCE);
  CHECK(d.x > 0.0f); // LEFT is +x on Rail
  CHECK(d.y > 0.0f);
}

/// Steering never leaves the player's plane, and shooting doesn't steer.
TEST(rail_steering_never_moves_along_z) {
  for (const auto b :
       {Button::LEFT,
        Button::RIGHT,
        Button::UP,
        Button::DOWN,
        Button::SHOOT,
        Button::LEFT | Button::DOWN | Button::SHOOT}) {
    CHECK_EQ(RailWorld::moveDirection(b, 0).z, 0.0f);
  }

  const auto shoot = RailWorld::moveDirection(Button::SHOOT, 0);
  CHECK_EQ(shoot.x, 0.0f);
  CHECK_EQ(shoot.y, 0.0f);
}

/// Team 2 faces -z (orientation π), so its left is -x: buttons stay relative
/// to the player, and its camera turns with it (L93).
TEST(rail_steering_turns_with_the_orientation) {
  constexpr auto PI = std::numbers::pi_v<float>;

  const auto left = RailWorld::moveDirection(Button::LEFT, PI);
  const auto right = RailWorld::moveDirection(Button::RIGHT, PI);
  const auto up = RailWorld::moveDirection(Button::UP, PI);
  const auto down = RailWorld::moveDirection(Button::DOWN, PI);

  CHECK_NEAR(left.x, -1.0f, TOLERANCE);
  CHECK_NEAR(right.x, 1.0f, TOLERANCE);
  CHECK_NEAR(up.y, 1.0f, TOLERANCE);
  CHECK_NEAR(down.y, -1.0f, TOLERANCE);

  // The rotation leaves float noise in z, never a real step out of the plane.
  for (const auto &d : {left, right, up, down}) {
    CHECK_NEAR(d.z, 0.0f, TOLERANCE);
  }
}

/// Facing each other, one team's left is the other's right.
TEST(rail_opposite_teams_steer_mirrored) {
  constexpr auto PI = std::numbers::pi_v<float>;

  for (const auto b : {Button::LEFT, Button::RIGHT, Button::LEFT | Button::UP}) {
    const auto team1 = RailWorld::moveDirection(b, 0);
    const auto team2 = RailWorld::moveDirection(b, PI);

    CHECK_NEAR(team2.x, -team1.x, TOLERANCE);
    CHECK_NEAR(team2.y, team1.y, TOLERANCE);
  }
}

// --- Formation: shape (L45) --------------------------------------------------

/// A wall facing the player: 5 columns, 4 rows in height, 4 layers deep
/// (L48d: half the columns, so half the shooters, of the first {10, 4, 2}).
TEST(rail_formation_is_a_wall_in_four_layers) {
  const auto &counts = RailWorld::FORMATION.counts;

  CHECK_EQ(counts.x, EnemyCount{5});
  CHECK_EQ(counts.y, EnemyCount{4});
  CHECK_EQ(counts.z, EnemyCount{4});
}

/// No stagger (L48d): every enemy sits right behind the one in front of it,
/// one pitch further away.
TEST(rail_layers_line_up_behind_each_other) {
  const auto &shape = RailWorld::FORMATION;

  for (EnemyCount iz = 1; iz < shape.counts.z; ++iz) {
    for (EnemyCount iy = 0; iy < shape.counts.y; ++iy) {
      for (EnemyCount ix = 0; ix < shape.counts.x; ++ix) {
        const auto front = shape.slot(shape.index(ix, iy, iz - 1));
        const auto behind = shape.slot(shape.index(ix, iy, iz));

        CHECK_NEAR(behind.x, front.x, TOLERANCE);
        CHECK_NEAR(behind.y, front.y, TOLERANCE);
        CHECK_NEAR(front.z - behind.z, shape.pitch.z, TOLERANCE);
      }
    }
  }
}

// Shots fly straight both ways, so wherever a ship's shot can hit an enemy,
// that enemy's shot can hit the ship: a ship at least as big as an enemy can't
// score from a spot safe from its fire (L48d). Hiding only stalls.
static_assert(PlayerSimState::SIZE.x >= EnemySimState::SIZE.x);
static_assert(PlayerSimState::SIZE.y >= EnemySimState::SIZE.y);

/// Rows further apart than a ship plus a bullet are tall leave a band between
/// their lines of fire to dodge into (L48d). It's safe, but nothing can be hit
/// from there (see the static_asserts above).
TEST(rail_formation_rows_leave_room_to_dodge_between_them) {
  CHECK(RailWorld::FORMATION.pitch.y > PlayerSimState::SIZE.y + BulletSimState::SIZE.y);
}

// --- Formation: entrance (L45) -----------------------------------------------

// One line along x: the active count is always a multiple (L88's rounding).
constexpr EnemyCount LINE = RailWorld::FORMATION.counts.x;

/// The active part ends centred on the plane, however many enemies are active
/// (with 50, the second layer has one row, so the centre shifts with it).
TEST(rail_formation_entrance_ends_centred_in_x_and_y) {
  const auto field = RailWorld::FIELD_BOUNDS;

  for (EnemyCount active = LINE; active <= MAX_ENEMIES; active += LINE) {
    const auto end = RailWorld::formationEntrance(active).trajectory.end;
    const auto middle = end + RailWorld::FORMATION.activeCentre(active);

    CHECK_NEAR(middle.x, field.center().x, TOLERANCE);
    CHECK_NEAR(middle.y, field.center().y, TOLERANCE);
  }
}

/// The fly-in comes from far away along -z only.
TEST(rail_formation_enters_along_minus_z) {
  for (EnemyCount active = LINE; active <= MAX_ENEMIES; active += LINE) {
    const auto trajectory = RailWorld::formationEntrance(active).trajectory;

    CHECK(trajectory.start.z > trajectory.end.z);
    CHECK_NEAR(trajectory.start.x, trajectory.end.x, TOLERANCE);
    CHECK_NEAR(trajectory.start.y, trajectory.end.y, TOLERANCE);
  }
}

/// The nearest active slice starts beyond the field's far end, so the whole
/// formation flies in from out of sight.
TEST(rail_formation_starts_beyond_the_far_end) {
  for (EnemyCount active = LINE; active <= MAX_ENEMIES; active += LINE) {
    const auto start = RailWorld::formationEntrance(active).trajectory.start;
    const auto nearest = RailWorld::FORMATION.slot(active - 1);

    CHECK(start.z + nearest.z > RailWorld::FIELD_BOUNDS.max.z);
  }
}

/// Every active enemy ends inside the box its centre may move in, so the
/// first fight tick doesn't bounce the formation off a wall.
TEST(rail_formation_ends_inside_its_bounds) {
  for (EnemyCount active = LINE; active <= MAX_ENEMIES; active += LINE) {
    const auto end = RailWorld::formationEntrance(active).trajectory.end;

    for (std::size_t idx = 0; idx < active; ++idx)
      CHECK(RailWorld::ENEMIES_BOUNDS.containsPoint(end + RailWorld::FORMATION.slot(idx)));
  }
}

// --- Formation: motion (L45) -------------------------------------------------

constexpr float DT = 1.0f / 60.0f;

constexpr float EXTENTS_HALF_WIDTH = 150.0f;

/// Alive extents (through the outer enemies' centres) around @p centre.
mathlib::Cuboidf extentsAt(mathlib::Vec3f centre) {
  return mathlib::Cuboidf::fromCenterAndSize(centre, {2.0f * EXTENTS_HALF_WIDTH, 100.0f, 60.0f});
}

/// Away from the walls: a steady approach along -z plus the sweep along x.
TEST(rail_formation_approaches_and_sweeps) {
  RailWorld::FormationMotion motion{};
  const auto direction = static_cast<float>(motion.direction);

  const auto d = RailWorld::moveFormation(motion, extentsAt(mathlib::Vec3f::zero()), DT);

  CHECK(d.z < 0.0f);
  CHECK_NEAR(d.z, -RailWorld::FormationMotion::APPROACH_SPEED * DT, TOLERANCE);
  CHECK_NEAR(d.x, direction * RailWorld::FormationMotion::CYCLE_SPEED * DT, TOLERANCE);
  CHECK_EQ(d.y, 0.0f);
  CHECK_EQ(static_cast<float>(motion.direction), direction);
}

/// Past a side wall the sweep turns back inside, and the approach goes on at
/// the same speed: no step-down on Rail.
TEST(rail_formation_turns_at_the_side_walls_without_stepping_down) {
  const auto bounds = RailWorld::ENEMIES_BOUNDS;

  for (const EnemyDirection heading : {EnemyDirection{1}, EnemyDirection{-1}}) {
    // 5 past the wall the formation is heading into.
    const auto edge = heading > 0 ? bounds.max.x : bounds.min.x;
    const auto box = extentsAt({edge + heading * (5.0f - EXTENTS_HALF_WIDTH), 0.0f, 0.0f});

    RailWorld::FormationMotion motion{};
    motion.direction = heading;
    const auto d = RailWorld::moveFormation(motion, box, DT);

    CHECK_EQ(static_cast<int>(motion.direction), -heading);
    CHECK(box.min.x + d.x >= bounds.min.x - TOLERANCE);
    CHECK(box.max.x + d.x <= bounds.max.x + TOLERANCE);
    CHECK_NEAR(d.z, -RailWorld::FormationMotion::APPROACH_SPEED * DT, TOLERANCE);
    CHECK_EQ(d.y, 0.0f);
  }
}

// --- Boss: entrance (L47) ----------------------------------------------------

TEST(rail_boss_enters_from_beyond_the_far_end_along_minus_z) {
  const auto trajectory = RailWorld::BOSS_ENTRANCE.trajectory;

  CHECK(trajectory.start.z > RailWorld::FIELD_BOUNDS.max.z);
  CHECK(trajectory.start.z > trajectory.end.z);
  CHECK_NEAR(trajectory.start.x, trajectory.end.x, TOLERANCE);
  CHECK_NEAR(trajectory.start.y, trajectory.end.y, TOLERANCE);
}

TEST(rail_boss_settles_centred_inside_its_bounds) {
  const auto end = RailWorld::BOSS_ENTRANCE.trajectory.end;

  CHECK_NEAR(end.x, RailWorld::FIELD_BOUNDS.center().x, TOLERANCE);
  CHECK_NEAR(end.y, RailWorld::FIELD_BOUNDS.center().y, TOLERANCE);
  CHECK(RailWorld::BOSS_BOUNDS.containsPoint(end));
}

// --- Boss: figure-eight (L47) ------------------------------------------------

/// The boss's path for @p seconds in @p phase, one point per tick, starting
/// where the entrance ends.
std::vector<mathlib::Vec3f> bossPath(std::uint8_t phase, float seconds) {
  RailWorld::BossMotion motion{};
  auto position = RailWorld::BOSS_ENTRANCE.trajectory.end;

  std::vector<mathlib::Vec3f> path;
  for (float t = 0.0f; t < seconds; t += DT) {
    position = RailWorld::moveBoss(motion, position, phase, DT);
    path.push_back(position);
  }
  return path;
}

/// The figure-eight passes through its centre at the start, so the fight
/// begins where the entrance left the boss: no jump on the first tick.
TEST(rail_boss_motion_starts_where_the_entrance_ends) {
  const auto end = RailWorld::BOSS_ENTRANCE.trajectory.end;
  const auto first = bossPath(1, DT).front();

  CHECK((first - end).length() < 10.0f);
}

/// Over long enough for several loops in every phase, the boss stays inside
/// its bounds, at its depth, and where the players' shots (straight along +z
/// from inside their bounds) can reach it.
TEST(rail_boss_stays_inside_its_bounds_and_within_reach) {
  const auto reach = RailWorld::playerBounds(0.0f);
  const auto depth = RailWorld::BOSS_ENTRANCE.trajectory.end.z;

  for (std::uint8_t phase = 1; phase <= BossSimState::PHASES_COUNT; ++phase) {
    for (const auto &p : bossPath(phase, 30.0f)) {
      CHECK(RailWorld::BOSS_BOUNDS.containsPoint(p));
      CHECK(p.x >= reach.min.x && p.x <= reach.max.x);
      CHECK(p.y >= reach.min.y && p.y <= reach.max.y);
      CHECK_NEAR(p.z, depth, TOLERANCE);
    }
  }
}

/// It really moves around: both sides in x and both halves in y, by at least
/// a quarter of the room its bounds give it.
TEST(rail_boss_figure_eight_covers_both_sides_and_both_halves) {
  const auto centre = RailWorld::BOSS_ENTRANCE.trajectory.end;
  const auto bounds = RailWorld::BOSS_BOUNDS;
  const auto minX = (bounds.max.x - bounds.min.x) / 8.0f;
  const auto minY = (bounds.max.y - bounds.min.y) / 8.0f;

  const auto path = bossPath(1, 30.0f);
  const auto [left, right] = std::ranges::minmax(path, {}, &mathlib::Vec3f::x);
  const auto [low, high] = std::ranges::minmax(path, {}, &mathlib::Vec3f::y);

  CHECK(left.x < centre.x - minX);
  CHECK(right.x > centre.x + minX);
  CHECK(low.y < centre.y - minY);
  CHECK(high.y > centre.y + minY);
}

/// Each phase flies the same curve faster.
TEST(rail_boss_moves_faster_in_later_phases) {
  const auto travelled = [](std::uint8_t phase) {
    const auto path = bossPath(phase, 1.0f);
    float distance = 0.0f;
    for (std::size_t i = 1; i < path.size(); ++i)
      distance += (path[i] - path[i - 1]).length();
    return distance;
  };

  CHECK(travelled(2) > travelled(1));
  CHECK(travelled(3) > travelled(2));
}

/// The boss flies its loops without stopping (L91: homing replaced L48d's
/// stop at the centre) and without a jump where the angle wraps at the end
/// of each loop: no tick moves further than the curve's top speed allows.
TEST(rail_boss_flies_its_loops_without_stopping_or_jumping) {
  constexpr auto twoPi = 2.0f * std::numbers::pi_v<float>;
  constexpr auto Rx = RailWorld::BossMotion::RADIUS_X;
  constexpr auto Ry = RailWorld::BossMotion::RADIUS_Y;

  for (std::uint8_t phase = 1; phase <= BossSimState::PHASES_COUNT; ++phase) {
    const auto omega = RailWorld::BossMotion::ANGULAR_SPEEDS[phase - 1];
    const auto path = bossPath(phase, 2.0f * twoPi / omega + 1.0f); // past two wraps

    const auto maxStep = omega * std::sqrt(Rx * Rx + 4.0f * Ry * Ry) * DT * 1.05f;
    for (std::size_t i = 1; i < path.size(); ++i) {
      const auto step = (path[i] - path[i - 1]).length();
      CHECK(step > TOLERANCE);
      CHECK(step <= maxStep);
    }
  }
}

// --- Boss: aimed spread (L47) ------------------------------------------------

/// Where each shot crosses the players' plane.
template <std::size_t N>
std::array<mathlib::Vec3f, N> landings(const mathlib::Vec3f &from, const mathlib::Vec3f &aim) {
  std::array<mathlib::Vec3f, N> directions{};
  RailWorld::bossBulletsSpreadDirections(from, aim, directions);

  std::array<mathlib::Vec3f, N> out{};
  for (std::size_t i = 0; i < N; ++i) {
    const auto &d = directions[i];
    CHECK_NEAR(d.length(), 1.0f, TOLERANCE);
    REQUIRE(d.z < 0.0f);
    const auto t = (aim.z - from.z) / d.z;
    out[i] = from + d.scaledBy(t);
  }
  return out;
}

/// Off-centre on purpose, so a spread built around the plane's centre fails.
constexpr mathlib::Vec3f AIM_OFFSET{120.0f, -60.0f, 0.0f};

template <std::size_t N>
void checkAimedCircle() {
  const auto from = RailWorld::BOSS_ENTRANCE.trajectory.end;
  const auto aim = RailWorld::playerEntrance(0.0f).trajectory.end + AIM_OFFSET;
  const auto radius = RailWorld::BOSS_SPREAD_RADIUS;
  const auto hits = landings<N>(from, aim);

  const auto offAim = [&](const mathlib::Vec3f &p) { return (p - aim).length(); };

  // A player standing still on the aim point is hit.
  CHECK(std::ranges::any_of(hits, [&](const auto &p) { return offAim(p) < 1.0f; }));
  // Nothing lands outside the circle, and something reaches its rim.
  for (const auto &p : hits)
    CHECK(offAim(p) <= radius + 1.0f);
  CHECK(std::ranges::any_of(hits, [&](const auto &p) { return offAim(p) > 0.9f * radius; }));
  // It surrounds the aim: shots well out on both sides in x and in y.
  const auto beyond = radius / 3.0f;
  CHECK(std::ranges::any_of(hits, [&](const auto &p) { return p.x > aim.x + beyond; }));
  CHECK(std::ranges::any_of(hits, [&](const auto &p) { return p.x < aim.x - beyond; }));
  CHECK(std::ranges::any_of(hits, [&](const auto &p) { return p.y > aim.y + beyond; }));
  CHECK(std::ranges::any_of(hits, [&](const auto &p) { return p.y < aim.y - beyond; }));
}

/// Fewest and most shots a spread has (solo and a full roster, L87).
TEST(rail_boss_spread_is_a_circle_around_the_aim_solo) {
  checkAimedCircle<10>();
}

TEST(rail_boss_spread_is_a_circle_around_the_aim_full_roster) {
  checkAimedCircle<16>();
}

/// A few ship widths: wide enough that standing still is hit, narrow enough
/// to escape by moving.
TEST(rail_boss_spread_radius_is_a_few_ship_widths) {
  CHECK(RailWorld::BOSS_SPREAD_RADIUS > PlayerSimState::SIZE.x);
  CHECK(RailWorld::BOSS_SPREAD_RADIUS < 5.0f * PlayerSimState::SIZE.x);
}

// --- Player shots (L91) ------------------------------------------------------

/// In the boss phase the players' shots home in on the boss; how hard is a
/// tuning value, checked by the match tests in test_debug_hooks.cpp.
TEST(rail_player_shots_turn) {
  CHECK(RailWorld::PLAYER_BULLET_TURN_RATE > 0.0f);
}

// --- Bullet pool (L47) -------------------------------------------------------

/// Bullets cross Rail's 2000-deep corridor in about 3.3 s instead of Flat's
/// 1.3 s. A full roster holding fire must still leave half the pool for the
/// enemies and the boss, or spawn() silently drops shots.
TEST(rail_bullet_pool_fits_a_full_roster_firing_down_the_corridor) {
  const auto depth = RailWorld::BULLET_BOUNDS.max.z - RailWorld::BULLET_BOUNDS.min.z;
  const auto lifetime = depth / BulletSimState::SPEED;
  const auto perPlayer = std::ceil(lifetime / PlayerSimState::FIRE_COOLDOWN);

  CHECK(MAX_PLAYERS_COOP * perPlayer <= MAX_BULLETS / 2.0f);
}

// --- A whole match, headless (L47) -------------------------------------------

/// Nobody presses anything: the players fly in, the formation enters and
/// closes in, and the match ends in GAME_OVER (shot down or reached).
TEST(rail_coop_runs_a_match_to_its_end) {
  RailCoop sim;
  PlayerIds<2> ids{};
  ids[0] = 1;
  ids[1] = 2;
  sim.start(ids);

  CoopGameState state{};
  const PlayerInputs<MAX_PLAYERS_COOP> idle{};

  bool sawFight = false;
  std::optional<float> fightStartZ;
  float lowestZ = 0.0f;

  // Two and a half minutes of sim time: the approach alone takes about one.
  for (int tick = 0;
       tick < 150 * 60 && static_cast<CoopGamePhase>(state.phase) != CoopGamePhase::GAME_OVER;
       ++tick) {
    sim.step(state, idle, FIXED_DT);

    if (static_cast<CoopGamePhase>(state.phase) == CoopGamePhase::FIGHT_ENEMIES) {
      sawFight = true;
      if (!fightStartZ)
        fightStartZ = state.enemies_offset.z;
      lowestZ = state.enemies_offset.z;
    }
  }

  CHECK(sawFight);
  REQUIRE(fightStartZ.has_value());
  CHECK(lowestZ < *fightStartZ); // the formation closed in
  CHECK(static_cast<CoopGamePhase>(state.phase) == CoopGamePhase::GAME_OVER);
}

// --- In the GameSim variant (L48a) -------------------------------------------

/// Stepped through `std::visit` with a `<World W>` lambda, the way the server
/// and `WebSim` do: the visit reaches the Rail alternative, not a Flat one.
TEST(game_sim_holds_and_steps_a_rail_coop) {
  GameSim sim;
  auto &rail = sim.emplace<RailCoop>();
  PlayerIds<2> ids{};
  ids[0] = 1;
  rail.start(ids);

  CoopGameState state{};
  const PlayerInputs<MAX_PLAYERS_COOP> idle{};
  bool steppedRail = false;

  std::visit(
      shared::overloaded{
          [&]<World W>(CoopGameSim<W> &s) {
            s.step(state, idle, FIXED_DT);
            steppedRail = std::is_same_v<W, RailWorld>;
          },
          [](auto &) {}
      },
      sim
  );

  CHECK(steppedRail);
  CHECK(static_cast<CoopGamePhase>(state.phase) == CoopGamePhase::PLAYERS_ENTRANCE);
  CHECK(state.players[0].has_value());
}

/// Flat's alternatives are still there, unchanged.
TEST(game_sim_still_holds_flat_matches) {
  GameSim sim;
  CHECK(std::holds_alternative<FlatCoop>(sim)); // the default stays Flat coop
  sim.emplace<FlatPvP>();
  CHECK(std::holds_alternative<FlatPvP>(sim));
}

} // namespace
