/// The WebSocket handshake (L95): what a connection asks for, read from its
/// subprotocol offer and its query, or why it gets a 400.
///
/// The interface these cases are written against, in `handshake.h`:
///
///     struct Handshake {
///       shared::WireFormat format;
///       GameWorld world;
///       GameType game_type;
///       std::array<std::optional<std::string>, MAX_PLAYERS_PER_CLIENT> names; // one per slot
///     };
///
///     using QueryFn = std::function<std::string_view(std::string_view)>;
///
///     std::expected<Handshake, std::string>
///     parseHandshake(std::string_view offeredProtocols, const QueryFn &query);
///
/// `query` returns a parameter's value, or an empty view when it's absent (as
/// uWS's `getQuery` does). The error is the 400's reason; its wording isn't
/// pinned here, only that there is one.

#include "game.h"
#include "handshake.h"
#include "shared/sim/constants.h"
#include "shared/wire.h"
#include "types.h"
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <testing/testing.hpp>
#include <variant>

namespace {

using Params = std::map<std::string, std::string, std::less<>>;

/// A `QueryFn` over @p params: absent keys read as empty, like uWS.
QueryFn queryOf(const Params &params) {
  return [&params](std::string_view key) -> std::string_view {
    const auto it = params.find(key);
    return it == params.end() ? std::string_view{} : std::string_view{it->second};
  };
}

auto parse(const Params &params, std::string_view offered = "") {
  return parseHandshake(offered, queryOf(params));
}

/// Whether @p params is refused, with a reason to put in the 400.
bool refused(const Params &params, std::string_view offered = "") {
  const auto result = parse(params, offered);
  return !result.has_value() && !result.error().empty();
}

} // namespace

// --- Coop ------------------------------------------------------------------

TEST(handshake_one_coop_slot) {
  const auto result = parse({{"slots", "1"}, {"name1", "Ann"}});
  REQUIRE(result.has_value());

  CHECK(std::holds_alternative<CoopGameType>(result->game_type));
  CHECK(result->world == GameWorld::FLAT);
  CHECK(result->names[0] == std::optional<std::string>{"Ann"});
  CHECK(!result->names[1].has_value());
}

TEST(handshake_two_coop_slots_name_both) {
  const auto result = parse({{"slots", "2"}, {"name1", "Ann"}, {"name2", "Bob"}});
  REQUIRE(result.has_value());

  CHECK(result->names[0] == std::optional<std::string>{"Ann"});
  CHECK(result->names[1] == std::optional<std::string>{"Bob"});
}

/// The names outlive the request: they're copied, not views into it.
TEST(handshake_names_are_owned) {
  auto params = std::make_unique<Params>(Params{{"slots", "1"}, {"name1", "Ann"}});
  const auto result = parse(*params);
  params.reset();

  REQUIRE(result.has_value());
  CHECK(result->names[0] == std::optional<std::string>{"Ann"});
}

// --- PvP -------------------------------------------------------------------

TEST(handshake_a_duel_seeker) {
  const auto result =
      parse({{"slots", "1"}, {"name1", "Ann"}, {"team_size", "1"}, {"team_count", "2"}});
  REQUIRE(result.has_value());

  const auto *pvp = std::get_if<PvPGameType>(&result->game_type);
  REQUIRE(pvp != nullptr);
  CHECK_EQ(pvp->team_size, PlayerCount{1});
  CHECK_EQ(pvp->team_count, TeamCount{2});
}

/// A same-machine duo as one 2v2 team.
TEST(handshake_a_2v2_duo) {
  const auto result = parse(
      {{"slots", "2"},
       {"name1", "Ann"},
       {"name2", "Bob"},
       {"team_size", "2"},
       {"team_count", "2"}}
  );
  REQUIRE(result.has_value());

  const auto *pvp = std::get_if<PvPGameType>(&result->game_type);
  REQUIRE(pvp != nullptr);
  CHECK_EQ(pvp->team_size, PlayerCount{2});
  CHECK(result->names[1] == std::optional<std::string>{"Bob"});
}

// --- World (L89) -----------------------------------------------------------

TEST(handshake_reads_the_world) {
  const auto rail = parse({{"slots", "1"}, {"name1", "Ann"}, {"world", "rail"}});
  REQUIRE(rail.has_value());
  CHECK(rail->world == GameWorld::RAIL);

  const auto flat = parse({{"slots", "1"}, {"name1", "Ann"}, {"world", "flat"}});
  REQUIRE(flat.has_value());
  CHECK(flat->world == GameWorld::FLAT);
}

TEST(handshake_refuses_an_unknown_world) {
  CHECK(refused({{"slots", "1"}, {"name1", "Ann"}, {"world", "3d"}}));
}

// --- Wire format (L82) -----------------------------------------------------

TEST(handshake_without_a_subprotocol_speaks_json) {
  const auto result = parse({{"slots", "1"}, {"name1", "Ann"}}, "");
  REQUIRE(result.has_value());
  CHECK(result->format == shared::WireFormat::JSON);
}

TEST(handshake_takes_the_offered_format) {
  const auto result = parse({{"slots", "1"}, {"name1", "Ann"}}, "supergame.msgpack");
  REQUIRE(result.has_value());
  CHECK(result->format == shared::WireFormat::MSGPACK);
}

TEST(handshake_refuses_only_unknown_subprotocols) {
  CHECK(refused({{"slots", "1"}, {"name1", "Ann"}}, "chat.v2"));
}

// --- Slots -----------------------------------------------------------------

TEST(handshake_refuses_missing_or_bad_slots) {
  CHECK(refused({{"name1", "Ann"}}));
  CHECK(refused({{"slots", "0"}, {"name1", "Ann"}}));
  CHECK(refused({{"slots", "x"}, {"name1", "Ann"}}));
  CHECK(refused({{"slots", "-1"}, {"name1", "Ann"}}));
}

TEST(handshake_refuses_more_slots_than_a_client_may_claim) {
  const auto tooMany = std::to_string(MAX_PLAYERS_PER_CLIENT + 1);
  CHECK(refused({{"slots", tooMany}, {"name1", "Ann"}, {"name2", "Bob"}, {"name3", "Cid"}}));
}

/// PvP still needs `slots`: `team_size` alone says nothing about this machine.
TEST(handshake_refuses_pvp_without_slots) {
  CHECK(refused({{"name1", "Ann"}, {"team_size", "1"}, {"team_count", "2"}}));
}

// --- Names -----------------------------------------------------------------

TEST(handshake_refuses_an_invalid_name) {
  CHECK(refused({{"slots", "1"}, {"name1", "Ann-Marie"}}));
  CHECK(refused({{"slots", "1"}, {"name1", "Ann Marie"}}));
}

TEST(handshake_refuses_a_name_over_the_length_limit) {
  const std::string longName(MAX_NAME_LENGTH + 1, 'a');
  CHECK(refused({{"slots", "1"}, {"name1", longName}}));

  const std::string longest(MAX_NAME_LENGTH, 'a');
  CHECK(parse({{"slots", "1"}, {"name1", longest}}).has_value());
}

/// The second slot's name is checked too, not only the first.
TEST(handshake_refuses_an_invalid_second_name) {
  CHECK(refused({{"slots", "2"}, {"name1", "Ann"}, {"name2", "B0b"}}));
}

// --- Teams -----------------------------------------------------------------

TEST(handshake_refuses_bad_team_sizes) {
  const auto tooBig = std::to_string(MAX_PLAYERS_PER_TEAM + 1);
  CHECK(refused({{"slots", "1"}, {"name1", "Ann"}, {"team_size", "0"}, {"team_count", "2"}}));
  CHECK(refused({{"slots", "1"}, {"name1", "Ann"}, {"team_size", tooBig}, {"team_count", "2"}}));
}

TEST(handshake_refuses_missing_or_bad_team_counts) {
  const auto tooMany = std::to_string(MAX_TEAMS + 1);
  CHECK(refused({{"slots", "1"}, {"name1", "Ann"}, {"team_size", "1"}}));
  CHECK(refused({{"slots", "1"}, {"name1", "Ann"}, {"team_size", "1"}, {"team_count", "0"}}));
  CHECK(refused({{"slots", "1"}, {"name1", "Ann"}, {"team_size", "1"}, {"team_count", tooMany}}));
}

/// A machine can't bring more players than its team holds.
TEST(handshake_refuses_more_slots_than_the_team_size) {
  CHECK(refused(
      {{"slots", "2"},
       {"name1", "Ann"},
       {"name2", "Bob"},
       {"team_size", "1"},
       {"team_count", "2"}}
  ));
}
