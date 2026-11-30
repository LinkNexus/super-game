/// Behavioural tests for `PvPGameSim`, driven only through its public
/// surface. PvP has no enemies or boss and therefore no `RndGenerator` use at
/// all, so every case here is fully deterministic.

#include <testing/testing.hpp>

#include "shared/helpers.h"
#include "shared/sim/constants.h"
#include "shared/sim/messages.h"
#include "shared/sim/modes.h"
#include "shared/sim/world.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <map>
#include <numbers>
#include <set>
#include <utility>
#include <vector>

using namespace shared::sim;
using shared::count_optional;

namespace {

using Sim = PvPGameSim<FlatWorld>;
using Phase = PvPGamePhase;
using PvPInputs = PlayerInputs<MAX_TEAMS * MAX_PLAYERS_PER_TEAM>;
using TeamRoster = std::pair<TeamId, PlayerIds<MAX_PLAYERS_PER_TEAM>>;

Phase phaseOf(const PvPGameState &state) {
  return static_cast<Phase>(state.phase);
}

/// Two teams, each roster given as the ids on that team. Team ids are 1-based
/// because the sim indexes an internal status array by `id - 1`.
PvPGameTeamRosters rosters(
    const PlayerIds<MAX_PLAYERS_PER_TEAM> &first, const PlayerIds<MAX_PLAYERS_PER_TEAM> &second
) {
  PvPGameTeamRosters ids{};
  ids[0] = TeamRoster{1, first};
  ids[1] = TeamRoster{2, second};

  return ids;
}

/// The team carrying @p id, searched across every engaged team slot.
const TeamState *teamById(const PvPGameState &state, TeamId id) {
  for (const auto &team : state.teams) {
    if (team && team->id == id)
      return &team.value();
  }

  return nullptr;
}

/// How many slots across @p state's whole team/player arrays carry @p id - a
/// vacated slot still holding a departed player is a ghost ship on the
/// client, which is what the removal cases below are about.
std::size_t countById(const PvPGameState &state, PlayerId id) {
  std::size_t found = 0;

  for (const auto &team : state.teams) {
    if (!team)
      continue;

    for (const auto &player : team->players) {
      if (player && player->id == id)
        ++found;
    }
  }

  return found;
}

const PlayerState *findPlayer(const PvPGameState &state, PlayerId id) {
  for (const auto &team : state.teams) {
    if (!team)
      continue;

    for (const auto &player : team->players) {
      if (player && player->id == id)
        return &player.value();
    }
  }

  return nullptr;
}

/// Steps idle until the players have flown in and the fight has started.
/// @return true if it started within a generous bound.
bool stepThroughEntrance(Sim &sim, PvPGameState &state) {
  const PvPInputs idle{};

  for (int tick = 0; tick < 1000; ++tick) {
    sim.step(state, idle, FIXED_DT);
    if (phaseOf(state) == Phase::PLAYERS_FIGHT)
      return true;
  }

  return false;
}

TEST(pvp_start_rejects_a_team_with_no_players) {
  Sim sim;

  CHECK_THROWS(sim.start(rosters({5u, 6u}, {})));
}

/// The ids handed to `start` must land on their own team, one player per id.
/// Both halves matter: a team whose two players share an id is one ship the
/// sim can never address separately, and input routing is by id.
TEST(pvp_start_assigns_each_given_id_to_its_team) {
  Sim sim;
  sim.start(rosters({5u, 6u}, {7u, 8u}));

  PvPGameState state{};
  const PvPInputs idle{};
  sim.step(state, idle, FIXED_DT);

  CHECK_EQ(countById(state, 5), 1u);
  CHECK_EQ(countById(state, 6), 1u);
  CHECK_EQ(countById(state, 7), 1u);
  CHECK_EQ(countById(state, 8), 1u);

  const auto *first = teamById(state, 1);
  const auto *second = teamById(state, 2);
  REQUIRE(first != nullptr);
  REQUIRE(second != nullptr);
  CHECK_EQ(count_optional(first->players), 2u);
  CHECK_EQ(count_optional(second->players), 2u);
}

TEST(pvp_teams_start_at_opposite_ends_facing_each_other) {
  Sim sim;
  sim.start(rosters({1u, std::nullopt}, {2u, std::nullopt}));

  PvPGameState state{};
  REQUIRE(stepThroughEntrance(sim, state));

  // The first team gets orientation 0, the bottom end.
  const auto *bottom = findPlayer(state, 1);
  const auto *top = findPlayer(state, 2);
  REQUIRE(top != nullptr);
  REQUIRE(bottom != nullptr);

  // Opposite ends of the field's depth, each inside it.
  const auto field = FlatWorld::FIELD_BOUNDS;
  CHECK(bottom->position.z > field.min.z);
  CHECK(bottom->position.z < field.center().z);
  CHECK(top->position.z > field.center().z);
  CHECK(top->position.z < field.max.z);

  // Facing each other: the two orientations must differ, or the top team's
  // bullets would travel away from their opponents.
  CHECK(top->orientation != bottom->orientation);

  // Single-player teams are centred, so the two are aligned on x - which is
  // what makes the duel case below deterministic.
  CHECK_NEAR(top->position.x, bottom->position.x, 0.001);
}

// --- Two players per team (L81) --------------------------------------------
// Every case above this point gives each team a single player, so nothing in
// the suite has ever asserted what a 2v2 start produces. These two are the
// 2v2 readings of `pvp_teams_start_at_opposite_ends_facing_each_other` and
// `pvp_opposing_fire_costs_lives_and_awards_points` directly above/below, and
// they state what a 2v2 is *supposed* to do rather than what it currently
// does.

/// A team's side of the field is the team's property, not the player's: both
/// of a team's players belong on that team's end, facing the opponents.
TEST(pvp_2v2_puts_each_whole_team_on_its_own_end) {
  Sim sim;
  sim.start(rosters({1u, 2u}, {3u, 4u}));

  PvPGameState state{};
  REQUIRE(stepThroughEntrance(sim, state));

  const auto *first = findPlayer(state, 1);
  const auto *second = findPlayer(state, 2);
  const auto *third = findPlayer(state, 3);
  const auto *fourth = findPlayer(state, 4);
  REQUIRE(first != nullptr);
  REQUIRE(second != nullptr);
  REQUIRE(third != nullptr);
  REQUIRE(fourth != nullptr);

  // Teammates share an end and an orientation.
  CHECK_NEAR(first->position.z, second->position.z, 0.001);
  CHECK_NEAR(third->position.z, fourth->position.z, 0.001);
  CHECK_NEAR(first->orientation, second->orientation, 0.001);
  CHECK_NEAR(third->orientation, fourth->orientation, 0.001);

  // The two ends are opposite ones, and the two teams face each other - the
  // same claim the 1v1 case makes, which is orientation-dependent: bullet
  // velocity is rotated by the shooter's orientation, so two teams sharing an
  // orientation can never fire at one another.
  CHECK(first->position.z != third->position.z);
  CHECK(first->orientation != third->orientation);

  // No two players may occupy the same point. Opponents are deliberately
  // aligned on x (that is what makes the combat case below deterministic), so
  // this is a claim about z for cross-team pairs and about x for teammates.
  CHECK(first->position.x != second->position.x);
  CHECK(third->position.x != fourth->position.x);
}

// --- Mirror symmetry (L85) -------------------------------------------------
// With the origin at the field's centre, team 2's spawn is team 1's turned
// 180° around y, so each position is the negation of an opponent's.

bool mirrors(const PlayerState &a, const PlayerState &b) {
  constexpr float tolerance = 0.01f;
  return std::abs(a.position.x + b.position.x) < tolerance &&
         std::abs(a.position.y + b.position.y) < tolerance &&
         std::abs(a.position.z + b.position.z) < tolerance;
}

TEST(pvp_1v1_spawns_mirror_through_the_origin) {
  Sim sim;
  sim.start(rosters({1u, std::nullopt}, {2u, std::nullopt}));

  PvPGameState state{};
  REQUIRE(stepThroughEntrance(sim, state));

  const auto *bottom = findPlayer(state, 1);
  const auto *top = findPlayer(state, 2);
  REQUIRE(bottom != nullptr);
  REQUIRE(top != nullptr);

  CHECK(mirrors(*bottom, *top));
  CHECK_NEAR(top->orientation - bottom->orientation, std::numbers::pi_v<float>, 0.001);
}

/// Every player on team 1 has an opponent at its mirror point; which one is
/// left open, since that depends on how spacing is applied per team.
TEST(pvp_2v2_spawns_mirror_through_the_origin) {
  Sim sim;
  sim.start(rosters({1u, 2u}, {3u, 4u}));

  PvPGameState state{};
  REQUIRE(stepThroughEntrance(sim, state));

  const auto *third = findPlayer(state, 3);
  const auto *fourth = findPlayer(state, 4);
  REQUIRE(third != nullptr);
  REQUIRE(fourth != nullptr);

  for (PlayerId id : {1u, 2u}) {
    const auto *player = findPlayer(state, id);
    REQUIRE(player != nullptr);
    CHECK(mirrors(*player, *third) || mirrors(*player, *fourth));
  }
}

/// The 2v2 reading of the duel's combat case: a 2v2 must be *contestable*.
/// Both teams spawn their players from the same x formula, so each player
/// faces an opponent on its own column - every one of the four should both
/// deal and take damage.
///
/// This is the case that matters most of the two: "the teams spawn apart" is
/// a weaker claim than "the match can be played to a result", and a 2v2 that
/// cannot take a life can only ever end by disconnect.
TEST(pvp_2v2_opposing_fire_costs_lives_on_both_teams) {
  Sim sim;
  sim.start(rosters({1u, 2u}, {3u, 4u}));

  PvPGameState state{};
  REQUIRE(stepThroughEntrance(sim, state));

  const auto *before = findPlayer(state, 1);
  REQUIRE(before != nullptr);
  const auto initialLives = before->lives;
  REQUIRE(initialLives > 1);

  PvPInputs firing{};
  firing[0] = PlayerInput{.buttons = Button::SHOOT, .player_id = 1};
  firing[1] = PlayerInput{.buttons = Button::SHOOT, .player_id = 2};
  firing[2] = PlayerInput{.buttons = Button::SHOOT, .player_id = 3};
  firing[3] = PlayerInput{.buttons = Button::SHOOT, .player_id = 4};

  // Same budget as the duel case, for the same reasons: ~66 ticks of travel
  // and a 9-tick cooldown, so 100 ticks lands hits without emptying anyone.
  for (int tick = 0; tick < 100; ++tick)
    sim.step(state, firing, FIXED_DT);

  for (const PlayerId id : {1u, 2u, 3u, 4u}) {
    const auto *player = findPlayer(state, id);
    REQUIRE(player != nullptr);

    CHECK(player->lives < initialLives);
    CHECK(player->points > 0u);
    CHECK(player->lives > 0);
  }

  CHECK_EQ(phaseOf(state), Phase::PLAYERS_FIGHT);
}

/// Covers input routing end to end: an input is matched to a player by id,
/// never by slot, so an input addressed to one player must leave every other
/// player untouched.
TEST(pvp_movement_input_is_routed_by_player_id) {
  Sim sim;
  sim.start(rosters({1u, std::nullopt}, {2u, std::nullopt}));

  PvPGameState state{};
  REQUIRE(stepThroughEntrance(sim, state));

  const auto *before = findPlayer(state, 2);
  REQUIRE(before != nullptr);
  const float startX = before->position.x;

  PvPInputs inputs{};
  inputs[0] = PlayerInput{.buttons = Button::RIGHT, .player_id = 2};

  for (int tick = 0; tick < 30; ++tick)
    sim.step(state, inputs, FIXED_DT);

  const auto *moved = findPlayer(state, 2);
  const auto *still = findPlayer(state, 1);
  REQUIRE(moved != nullptr);
  REQUIRE(still != nullptr);

  CHECK(moved->position.x > startX);
  // The unaddressed player must not have moved.
  CHECK_NEAR(still->position.x, startX, 0.001);
}

/// Covers bullet ownership, bullet stepping and `checkCollisions` together:
/// two aligned opponents firing at each other must both take damage and both
/// be credited points. Initial lives are read off the first broadcast rather
/// than from a constant - `PvPGameSim::INITIAL_LIVES` is private.
TEST(pvp_opposing_fire_costs_lives_and_awards_points) {
  Sim sim;
  sim.start(rosters({1u, std::nullopt}, {2u, std::nullopt}));

  PvPGameState state{};
  REQUIRE(stepThroughEntrance(sim, state));

  const auto *topBefore = findPlayer(state, 1);
  REQUIRE(topBefore != nullptr);
  const auto initialLives = topBefore->lives;
  REQUIRE(initialLives > 1);

  PvPInputs firing{};
  firing[0] = PlayerInput{.buttons = Button::SHOOT, .player_id = 1};
  firing[1] = PlayerInput{.buttons = Button::SHOOT, .player_id = 2};

  // 660px of travel at 600px/s is ~66 ticks, and the fire cooldown is 9
  // ticks, so 100 ticks lands a handful of hits on each side without either
  // player running out of lives.
  for (int tick = 0; tick < 100; ++tick)
    sim.step(state, firing, FIXED_DT);

  const auto *top = findPlayer(state, 1);
  const auto *bottom = findPlayer(state, 2);
  REQUIRE(top != nullptr);
  REQUIRE(bottom != nullptr);

  CHECK(top->lives < initialLives);
  CHECK(bottom->lives < initialLives);
  CHECK(top->points > 0u);
  CHECK(bottom->points > 0u);

  // Neither should be dead yet, so the match is still live.
  CHECK(top->lives > 0);
  CHECK(bottom->lives > 0);
  CHECK_EQ(phaseOf(state), Phase::PLAYERS_FIGHT);
}

TEST(pvp_firing_puts_bullets_on_the_wire) {
  Sim sim;
  sim.start(rosters({1u, std::nullopt}, {2u, std::nullopt}));

  PvPGameState state{};
  REQUIRE(stepThroughEntrance(sim, state));

  PvPInputs firing{};
  firing[0] = PlayerInput{.buttons = Button::SHOOT, .player_id = 2};

  for (int tick = 0; tick < 20; ++tick)
    sim.step(state, firing, FIXED_DT);

  // The wire lists only bullets in flight (L86).
  CHECK(!state.bullets.empty());
}

// --- Removal leaves nothing behind (L63) -----------------------------------
// See the longer note in test_coop_sim.cpp: slot indices are no longer
// asserted (the client matches players by id), but a departed player must
// leave no stale or duplicated entry on the wire.

TEST(pvp_remove_player_leaves_no_duplicate_or_stale_entry) {
  Sim sim;
  sim.start(rosters({5u, 6u}, {7u, 8u}));

  PvPGameState state{};
  const PvPInputs idle{};
  sim.step(state, idle, FIXED_DT);

  REQUIRE(countById(state, 5) == 1u);

  sim.removePlayer(5);
  sim.step(state, idle, FIXED_DT);

  CHECK_EQ(countById(state, 5), 0u);
  CHECK_EQ(countById(state, 6), 1u);
  // The other team must be untouched by a removal on this one.
  CHECK_EQ(countById(state, 7), 1u);
  CHECK_EQ(countById(state, 8), 1u);
}

/// L57's severe case, at sim level: with one team emptied, the match must
/// reach a terminal phase with the survivors credited the win, rather than
/// sitting in PLAYERS_FIGHT forever with no winner possible.
TEST(pvp_last_team_standing_wins_once_the_other_empties) {
  Sim sim;
  sim.start(rosters({1u, std::nullopt}, {2u, std::nullopt}));

  PvPGameState state{};
  const PvPInputs idle{};
  REQUIRE(stepThroughEntrance(sim, state));

  sim.removePlayer(1);
  sim.step(state, idle, FIXED_DT);

  CHECK_EQ(phaseOf(state), Phase::END);

  const auto *loser = teamById(state, 1);
  const auto *winner = teamById(state, 2);
  REQUIRE(loser != nullptr);
  REQUIRE(winner != nullptr);
  CHECK_EQ(winner->outcome, PvPGameTeamOutcome::WON);
  CHECK_EQ(loser->outcome, PvPGameTeamOutcome::LOST);
}

// --- Bullet ids (L86) -------------------------------------------------------
// The state carries only bullets in flight, each with an id the sim stamps at
// spawn. Clients pair bullets across snapshots by id, so an id must follow
// one bullet for its whole flight and never pass to another.

/// One tick in which only player 1 acts, holding @p buttons.
void stepPlayerOne(Sim &sim, PvPGameState &state, Button buttons) {
  PvPInputs inputs{};
  inputs[0] = PlayerInput{buttons, 1};
  sim.step(state, inputs, FIXED_DT);
}

/// A 1v1 past the entrance, with player 1 moved off player 2's column so its
/// shots fly to the far edge instead of hitting (which would end the match).
void startOffsetDuel(Sim &sim, PvPGameState &state) {
  sim.start(rosters({1u, std::nullopt}, {2u, std::nullopt}));
  REQUIRE(stepThroughEntrance(sim, state));

  for (int tick = 0; tick < 30; ++tick)
    stepPlayerOne(sim, state, Button::LEFT);
}

/// The ids in @p state, in the order the state lists them.
std::vector<uint32_t> bulletIds(const PvPGameState &state) {
  std::vector<uint32_t> ids;
  for (const auto &bullet : state.bullets)
    ids.push_back(bullet.id);

  return ids;
}

TEST(pvp_state_lists_only_bullets_in_flight) {
  Sim sim;
  PvPGameState state{};
  startOffsetDuel(sim, state);

  CHECK_EQ(state.bullets.size(), 0u);

  stepPlayerOne(sim, state, Button::SHOOT);
  CHECK_EQ(state.bullets.size(), 1u);
}

/// Three seconds of fire outlives the first shots (~1.3 s to the far edge),
/// so freed slots get reused - and a reused slot must get a fresh id.
TEST(pvp_a_bullet_id_is_never_reused) {
  Sim sim;
  PvPGameState state{};
  startOffsetDuel(sim, state);

  std::set<uint32_t> seen;
  std::set<uint32_t> previous;

  for (int tick = 0; tick < 180; ++tick) {
    stepPlayerOne(sim, state, Button::SHOOT);
    REQUIRE(phaseOf(state) == Phase::PLAYERS_FIGHT);

    std::set<uint32_t> current;
    for (const auto id : bulletIds(state)) {
      CHECK(current.insert(id).second); // unique within one state

      // New this tick, so it must never have been seen before.
      if (!previous.contains(id))
        CHECK(!seen.contains(id));
    }

    seen.insert(current.begin(), current.end());
    previous = std::move(current);
  }

  // Sanity: the run did fire more shots than were ever in flight at once.
  CHECK(seen.size() > previous.size());
}

/// Team 1 faces +z, so a bullet keeping its id between ticks must have moved
/// forward - an id that jumped to another bullet would show up as a jump back.
TEST(pvp_a_bullet_keeps_its_id_while_in_flight) {
  Sim sim;
  PvPGameState state{};
  startOffsetDuel(sim, state);

  std::map<uint32_t, float> lastZ;

  for (int tick = 0; tick < 120; ++tick) {
    stepPlayerOne(sim, state, Button::SHOOT);

    std::map<uint32_t, float> currentZ;
    for (const auto &bullet : state.bullets) {
      currentZ[bullet.id] = bullet.position.z;

      if (const auto it = lastZ.find(bullet.id); it != lastZ.end())
        CHECK(bullet.position.z > it->second);
    }

    lastZ = std::move(currentZ);
  }
}

/// Ids come from the sim alone, so the same inputs give the same ids - which
/// is what keeps a local game and its online replay in agreement.
TEST(pvp_the_same_inputs_give_the_same_bullet_ids) {
  Sim first;
  Sim second;
  PvPGameState a{};
  PvPGameState b{};
  startOffsetDuel(first, a);
  startOffsetDuel(second, b);

  for (int tick = 0; tick < 90; ++tick) {
    stepPlayerOne(first, a, Button::SHOOT);
    stepPlayerOne(second, b, Button::SHOOT);
    CHECK(bulletIds(a) == bulletIds(b));
  }
}

/// `start()` resets the counter: a restarted sim hands out the same ids as a
/// fresh one.
TEST(pvp_start_resets_the_bullet_ids) {
  Sim restarted;
  PvPGameState used{};
  startOffsetDuel(restarted, used);
  for (int tick = 0; tick < 60; ++tick)
    stepPlayerOne(restarted, used, Button::SHOOT);

  Sim fresh;
  PvPGameState a{};
  PvPGameState b{};
  startOffsetDuel(restarted, a);
  startOffsetDuel(fresh, b);

  stepPlayerOne(restarted, a, Button::SHOOT);
  stepPlayerOne(fresh, b, Button::SHOOT);
  REQUIRE(a.bullets.size() == 1u);
  REQUIRE(b.bullets.size() == 1u);
  CHECK_EQ(a.bullets[0].id, b.bullets[0].id);
}

} // namespace
