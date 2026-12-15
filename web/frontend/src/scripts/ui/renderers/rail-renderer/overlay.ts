import type { Vec3 } from "@wasm/supergame-web-sim.mjs";
import { appModule } from "@/scripts/constants";
import {
  BulletType,
  type GameState,
  type PlayerState,
} from "@/scripts/messages";
import { NORMALIZED_COLORS } from "../colors";
import { forwardSign } from "./facing";
import type { Instances } from "./instances";

/// Where an incoming shot crosses a player's plane, and in how many frames.
export type Impact = {
  hit: Vec3;
  t: number;
  onCourse: boolean;
};

/// The shots heading for @p player, by bullet id: the enemies' in coop, the
/// other team's in PvP. Velocity is the last frame's displacement.
export function impactsOnPlayer(
  gs: GameState,
  prevGs: GameState | null,
  player: PlayerState,
) {
  const map = new Map<number, Impact>();

  if (!prevGs?.state) return map;

  const prev = new Map(prevGs.state.bullets.map((b) => [b.id, b.position]));

  const myTeam =
    gs.mode === "pvp"
      ? gs.state.teams.find((t) => t?.players.some((p) => p?.id === player.id))
      : undefined;

  const fromMyTeam = (ownerId: number | null) =>
    ownerId != null && !!myTeam?.players.some((p) => p && p.id === ownerId);

  for (const b of gs.state.bullets) {
    if (
      (gs.mode === "coop" && b.type !== BulletType.ENEMY) ||
      (gs.mode === "pvp" && fromMyTeam(b.owner_id))
    )
      continue;

    const p0 = prev.get(b.id);
    if (!p0) continue;

    const d = {
      x: b.position.x - p0.x,
      y: b.position.y - p0.y,
      z: b.position.z - p0.z,
    };
    if (d.z === 0) continue;

    const t = (player.position.z - b.position.z) / d.z;
    if (t < 0) continue;

    const hit = {
      x: b.position.x + d.x * t,
      y: b.position.y + d.y * t,
      z: player.position.z,
    };

    map.set(b.id, {
      hit,
      t,
      onCourse:
        Math.abs(hit.x - player.position.x) <=
          (appModule.SIM_PLAYER_SIZE.x + appModule.SIM_BULLET_SIZE.x) / 2 &&
        Math.abs(hit.y - player.position.y) <=
          (appModule.SIM_PLAYER_SIZE.y + appModule.SIM_BULLET_SIZE.y) / 2,
    });
  }

  return map;
}

/// A view's overlay, from @p startingPoint: the aim line from the ship's nose
/// to @p frontZ (none when it isn't finite or lies behind), then a marker per
/// impact. Returns the next free index.
export function fillViewOverlay(
  instances: Instances,
  focusedPlayer: PlayerState,
  startingPoint: number,
  frontZ: number,
  impacts: Map<number, Impact>,
) {
  let count = startingPoint;

  const forward = forwardSign(focusedPlayer.orientation);
  const startZ =
    focusedPlayer.position.z + (forward * appModule.SIM_PLAYER_SIZE.z) / 2;
  const length = (frontZ - startZ) * forward;

  if (Number.isFinite(length) && length > 0) {
    const lineColor = [
      NORMALIZED_COLORS.players.main[0],
      NORMALIZED_COLORS.players.main[1],
      NORMALIZED_COLORS.players.main[2],
      0.4,
    ] as const;

    count = instances.put(
      count,
      {
        x: focusedPlayer.position.x,
        y: focusedPlayer.position.y,
        z: (startZ + frontZ) / 2,
      },
      {
        x: 2,
        y: 2,
        z: length,
      },
      lineColor,
      0,
    );
  }

  for (const { hit, t, onCourse } of impacts.values()) {
    const alpha = Math.min(Math.max(1 - t / 60, 0.2), 0.8);
    count = instances.put(
      count,
      hit,
      {
        x: 3 * appModule.SIM_BULLET_SIZE.x,
        y: 3 * appModule.SIM_BULLET_SIZE.y,
        z: 0,
      },
      onCourse ? NORMALIZED_COLORS.danger(alpha) : [1, 1, 1, alpha * 0.5],
      0,
    );
  }

  return count;
}
