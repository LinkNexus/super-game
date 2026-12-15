#pragma once

#include "game.h"
#include "shared/helpers.h"
#include "types.h"
#include <functional>
#include <memory>
#include <unordered_map>
#include <vector>

/// Matchmaking: assigns newly-connected players to an open game (creating
/// one if needed) and owns every `Game`'s lifetime.
class GameManager {
public:
  ServerPlayerId next_player_id{1};
  GameId next_game_id{1};

public:
  CoopGame *
  joinOrCreateCoopGame(const PerSocketPlayers &players_data, GameWorld world = GameWorld::FLAT);

  CoopGame *createCoopGame(GameWorld world = GameWorld::FLAT);

  PvPGame *joinOrCreatePvPGame(
      const PerSocketPlayers &players_data,
      PlayerCount team_size,
      PlayerCount team_count,
      GameWorld world = GameWorld::FLAT
  );

  PvPGame *
  createPvPGame(PlayerCount team_size, PlayerCount team_count, GameWorld world = GameWorld::FLAT);

  Game *findGameById(GameId id) const;
  void destroyGame(GameId id);
  void forEachGame(std::function<void(Game *)> fn);

private:
  std::unordered_map<GameId, std::unique_ptr<Game>> games_by_id{};
  std::unordered_map<GameWorld, std::vector<CoopGame *>> open_coop_games_{};
  std::unordered_map<
      std::tuple<PlayerCount, PlayerCount, GameWorld>,
      std::vector<PvPGame *>,
      shared::TupleHash>
      open_pvp_games_{};
};
