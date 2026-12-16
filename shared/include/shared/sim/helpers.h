#pragma once

#include "shared/sim/types.h"

namespace shared::sim {

inline constexpr auto scaled(int solo, int perExtraNum, int perExtraDen, PlayerCount n) {
  return static_cast<int>(solo + (perExtraNum * (n - 1) + perExtraDen / 2) / perExtraDen);
}

} // namespace shared::sim
