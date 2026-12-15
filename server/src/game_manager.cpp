#include "game_manager.h"
#include "game.h"

using namespace shared::sim;

void GameManager::forEachGame(std::function<void(Game *)> fn) {
  for (const auto &game : games_by_id) {
    fn(game.second.get());
  }
}

CoopGame *GameManager::createCoopGame(GameWorld world) {
  auto game = std::make_unique<CoopGame>(world);
  game->id = next_game_id++;
  auto gamePtr = game.get();
  games_by_id[game->id] = std::move(game);
  return gamePtr;
}

CoopGame *GameManager::joinOrCreateCoopGame(const PerSocketPlayers &players_data, GameWorld world) {
  for (auto &[w, games] : open_coop_games_) {
    if (w != world)
      continue;

    for (auto game : games) {
      if (game->addPlayers(players_data)) {
        return game;
      }
    }
  }

  auto new_game = createCoopGame(world);
  open_coop_games_[world].push_back(new_game);
  return new_game->addPlayers(players_data) ? new_game : nullptr;
}

PvPGame *
GameManager::createPvPGame(PlayerCount team_size, PlayerCount team_count, GameWorld world) {
  auto game = std::make_unique<PvPGame>(team_size, team_count, world);
  game->id = next_game_id++;
  auto gamePtr = game.get();
  games_by_id[game->id] = std::move(game);
  return gamePtr;
}

PvPGame *GameManager::joinOrCreatePvPGame(
    const PerSocketPlayers &players_data,
    PlayerCount team_size,
    PlayerCount team_count,
    GameWorld world
) {
  auto &openGames = open_pvp_games_[{team_count, team_size, world}];

  for (auto game : openGames) {
    if (game->addPlayers(players_data)) {
      return game;
    }
  }

  auto new_game = createPvPGame(team_size, team_count, world);
  openGames.push_back(new_game);
  return new_game->addPlayers(players_data) ? new_game : nullptr;
}

Game *GameManager::findGameById(GameId id) const {
  auto it = games_by_id.find(id);
  if (it != games_by_id.end()) {
    return it->second.get();
  }
  return nullptr;
}

void GameManager::destroyGame(GameId gameId) {
  auto game = findGameById(gameId);
  if (!game)
    return;

  for (auto &[world, games] : open_coop_games_) {
    std::erase(games, game);
  }

  for (auto &[key, games] : open_pvp_games_) {
    std::erase(games, game);
  }

  games_by_id.erase(gameId);
}
