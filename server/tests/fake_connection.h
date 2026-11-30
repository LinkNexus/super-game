#pragma once

/// Fake connections for the server's tests.
///
/// With the transport behind `WsConnection`, a test hands `Game` a recording
/// implementation instead of a real socket. That makes every broadcast path
/// drivable - including `update()`, which was unreachable while the roster
/// held raw uWS pointers - and makes the frames the server would have put on
/// the wire inspectable as JSON.
///
/// Deliberately the only place the suite builds one, so a change to the
/// interface lands here rather than in every case.

#include "nlohmann/json.hpp"
#include "shared/sim/messages.h"
#include "shared/wire.h"
#include "types.h"
#include <cstddef>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace test_support {

/// A `WsConnection` that keeps every frame instead of writing it anywhere.
/// JSON unless a case asks for another format (L82).
struct FakeConnection final : WsConnection {
  std::vector<std::string> sent{};

  explicit FakeConnection(shared::WireFormat format = shared::WireFormat::JSON) : format_{format} {}

  shared::WireFormat format() const override { return format_; }

  void send(std::string_view payload) override { sent.emplace_back(payload); }

  /// The most recent frame, decoded in this connection's format as a
  /// `{type, payload}` envelope. Throws if nothing was sent or the frame
  /// doesn't decode - the runner reports either as a failed case rather than
  /// crashing the binary.
  nlohmann::json lastEnvelope() const {
    if (sent.empty())
      throw std::runtime_error("no frame was sent on this connection");

    return shared::decode(sent.back(), format_);
  }

  shared::sim::ServerMessageType lastType() const {
    return lastEnvelope().at("type").get<shared::sim::ServerMessageType>();
  }

private:
  shared::WireFormat format_;
};

/// The payload `.upgrade`/`.open` hands to `addPlayers`: @p ids claimed as
/// slots on @p connection, named `P<id>` so roster assertions can tell them
/// apart. The ids are the server-global `ServerPlayerId`s that `.open`
/// normally draws from `GameManager::next_player_id` - and since the two id
/// namespaces were collapsed, the same number is what reaches the sim and
/// the wire.
inline PerSocketPlayers
fakeConnection(FakeConnection &connection, std::initializer_list<ServerPlayerId> ids) {
  PerSocketPlayers data{};
  data.ws = &connection;

  std::size_t i = 0;
  for (const auto id : ids) {
    data.players[i++] = std::pair{id, "P" + std::to_string(id)};
  }

  return data;
}

} // namespace test_support
