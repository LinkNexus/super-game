import { appModule } from "@/scripts/constants";
import type {
  CoopGameState,
  PlayerState,
  PvPGameState,
} from "@/scripts/messages";
import { NORMALIZED_COLORS } from "../colors";
import { forwardSign } from "./facing";
import type { Instances } from "./instances";
import type { GPUMesh, GPUMeshes } from "./models";
import type { Impact } from "./overlay";
import type { Starfield } from "./starfield";

/// One view's entities in the instance buffer: a range per model, then the
/// cubes (bullets), and the z the aim line runs to.
export type EntitiesFillResult = {
  meshRanges: [GPUMesh, [number, number]][];
  cuboidsRange: readonly [number, number];
  count: number;
  frontZ: number;
};

/// The stars, from index 0: filled once a frame and drawn by every view.
export function fillStars(instances: Instances, starfield: Starfield) {
  let count = 0;

  starfield.forEach(({ position, size, color }) => {
    count = instances.put(
      count,
      position,
      { x: size, y: size, z: size },
      color,
      0,
    );
  });

  return count;
}

export function fillCoopGameEntities(
  instances: Instances,
  meshes: GPUMeshes,
  state: CoopGameState,
  focusedPlayer: PlayerState,
  impacts: Map<number, Impact>,
  startingPoint: number,
): EntitiesFillResult {
  let count: number = startingPoint;
  let frontZ = Infinity;

  let previousCount: number;
  const meshRanges: EntitiesFillResult["meshRanges"] = [];

  const scaleVec = (s: number) => ({ x: s, y: s, z: s });

  let playerIdx = 0;
  for (let i = 0; i < state.players.length; ++i) {
    const player = state.players[i];
    if (!player) continue;

    if (player.lives < 1) continue;

    const color =
      player.id === focusedPlayer.id
        ? NORMALIZED_COLORS.players.main
        : NORMALIZED_COLORS.players.allies[
            playerIdx % NORMALIZED_COLORS.players.allies.length
          ]!;

    count = instances.put(
      count,
      player.position,
      scaleVec(meshes.player.scale),
      color,
      0,
    );

    playerIdx++;
  }
  meshRanges.push([meshes.player, [startingPoint, count]]);
  previousCount = count;

  for (let i = 0; i < state.enemies.length; ++i) {
    if (!state.enemies[i]![0]) continue;
    const position = appModule.RailWorld.formationSlot(i);

    const realPos = {
      x: state.enemies_offset.x + position.x,
      y: state.enemies_offset.y + position.y,
      z: state.enemies_offset.z + position.z,
    };

    frontZ = Math.min(frontZ, realPos.z - appModule.SIM_ENEMY_SIZE.z / 2);

    count = instances.put(
      count,
      realPos,
      scaleVec(meshes.enemies.scale),
      NORMALIZED_COLORS.enemy,
      0,
    );
  }
  meshRanges.push([meshes.enemies, [previousCount, count]]);
  previousCount = count;

  if (state.boss.active) {
    frontZ = Math.min(
      frontZ,
      state.boss.position.z - appModule.SIM_BOSS_SIZE.z / 2,
    );

    count = instances.put(
      count,
      state.boss.position,
      scaleVec(meshes.boss.scale),
      NORMALIZED_COLORS.boss,
      0,
    );
    meshRanges.push([meshes.boss, [previousCount, count]]);
    previousCount = count;
  }

  for (const bullet of state.bullets) {
    const color = impacts.get(bullet.id)?.onCourse
      ? NORMALIZED_COLORS.danger()
      : NORMALIZED_COLORS.bullet;

    count = instances.put(
      count,
      bullet.position,
      appModule.SIM_BULLET_SIZE,
      color,
      0,
    );
  }

  return {
    meshRanges,
    cuboidsRange: [previousCount, count],
    count,
    frontZ,
  };
}

export function fillPvPGameEntities(
  instances: Instances,
  meshes: GPUMeshes,
  state: PvPGameState,
  focusedPlayer: PlayerState,
  impacts: Map<number, Impact>,
  startingPoint: number,
): EntitiesFillResult {
  let count = startingPoint;
  const meshRanges: EntitiesFillResult["meshRanges"] = [];

  const myTeam = state.teams.find((t) =>
    t?.players.some((p) => p?.id === focusedPlayer.id),
  )!;

  const targetedEnemy = state.teams
    .find((t) => t && t.id !== myTeam.id)
    ?.players.find((p) => p && p.lives > 0);

  state.teams.forEach((team) => {
    let idx = 0;

    team?.players.forEach((player) => {
      if (!player) return;

      const color =
        myTeam.id === team.id
          ? player.id === focusedPlayer.id
            ? NORMALIZED_COLORS.players.main
            : NORMALIZED_COLORS.players.allies[
                idx % NORMALIZED_COLORS.players.allies.length
              ]!
          : NORMALIZED_COLORS.enemy;

      if (player.lives < 1) return;

      count = instances.put(
        count,
        player.position,
        appModule.SIM_PLAYER_SIZE,
        color,
        player.orientation,
      );

      idx++;
    });
  });
  meshRanges.push([meshes.player, [startingPoint, count]]);
  const previousCount = count;

  for (const bullet of state.bullets) {
    const color = impacts.get(bullet.id)?.onCourse
      ? NORMALIZED_COLORS.danger()
      : NORMALIZED_COLORS.bullet;

    count = instances.put(
      count,
      bullet.position,
      appModule.SIM_BULLET_SIZE,
      color,
      0,
    );
  }

  return {
    meshRanges,
    cuboidsRange: [previousCount, count] as const,
    count,
    // the opponent's near face; NaN (no line) once the other team is out
    frontZ: targetedEnemy
      ? targetedEnemy.position.z -
        (forwardSign(focusedPlayer.orientation) * appModule.SIM_PLAYER_SIZE.z) /
          2
      : NaN,
  };
}
