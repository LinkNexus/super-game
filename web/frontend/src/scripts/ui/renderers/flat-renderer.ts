import type { Vec3 } from "@wasm/supergame-web-sim.mjs";
import { getAsset } from "@/scripts/assets";
import { appModule, SCREEN_HEIGHT, SCREEN_WIDTH } from "@/scripts/constants";
import { toScreen, toScreenSize, toScreenSizeVec } from "@/scripts/helpers";
import {
  type BossState,
  type BulletState,
  type CoopGameState,
  type EnemySlot,
  EnemyType,
  type GameState,
  type PlayerId,
  type PlayerIds,
  type PlayerState,
  type PvPGameState,
} from "@/scripts/messages";
import type { GameType } from "@/scripts/types";
import { drawParticles } from "@/scripts/ui/particles";
import { STRING_COLORS } from "./colors";

const canvas = document.getElementById("flat-game") as HTMLCanvasElement;
const dpr = window.devicePixelRatio || 1;

canvas.style.aspectRatio = `${SCREEN_WIDTH} / ${SCREEN_HEIGHT}`;
canvas.width = SCREEN_WIDTH * dpr;
canvas.height = SCREEN_HEIGHT * dpr;

const STATUS_FONT_SIZE = 30;
const PLAYER_MARKER_GAP = 10;
const PLAYER_MARKER_FONT_SIZE = 15;

export type TextStyle = {
  size?: number;
  color?: string;
  align?: CanvasTextAlign;
  baseline?: CanvasTextBaseline;
};

const offCanvasesMap = new Map<string, HTMLCanvasElement>();

function getPlayerColor(
  id: PlayerId,
  slot: number,
  myIds: PlayerIds,
  isOpponent: boolean,
) {
  if (isOpponent) return STRING_COLORS.enemy;

  const mine = myIds.indexOf(id);
  if (mine === 0) return STRING_COLORS.players.main;

  const idx = mine > 0 ? mine - 1 : myIds.length - 1 + slot;
  return STRING_COLORS.players.allies[
    idx % STRING_COLORS.players.allies.length
  ]!;
}

class FlatRenderer {
  private context: CanvasRenderingContext2D;

  constructor(context: CanvasRenderingContext2D) {
    this.context = context;
  }

  setFont(size: number) {
    this.context.font = `${size}px "PackMan"`;
  }

  drawText(
    text: string,
    x: number,
    y: number,
    {
      size = STATUS_FONT_SIZE,
      color = "white",
      align = "left",
      baseline = "top",
    }: TextStyle = {},
  ) {
    this.setFont(size);
    this.context.fillStyle = color;
    this.context.textAlign = align;
    this.context.textBaseline = baseline;
    this.context.fillText(text, x, y);
  }

  drawImage(
    image: HTMLImageElement,
    x: number,
    y: number,
    width: number,
    height: number,
    angle: number = 0,
    tintColor?: string,
  ) {
    this.context.save();

    this.context.translate(x + width / 2, y + height / 2);
    this.context.rotate(angle);

    let source: CanvasImageSource = image;

    if (tintColor) {
      const key = `${image.src}_${width}_${height}_${tintColor}`;
      let off = offCanvasesMap.get(key);

      if (!off) {
        off = document.createElement("canvas");
        off.width = width;
        off.height = height;
        const offCtx = off.getContext("2d")!;
        offCtx.drawImage(image, 0, 0, width, height);
        offCtx.globalCompositeOperation = "multiply";
        offCtx.fillStyle = tintColor;
        offCtx.fillRect(0, 0, width, height);
        offCtx.globalCompositeOperation = "destination-in";
        offCtx.drawImage(image, 0, 0, width, height);
        offCanvasesMap.set(key, off);
      }

      source = off;
    }

    this.context.drawImage(source, -width / 2, -height / 2, width, height);
    this.context.restore();
  }

  draw(gameType: GameType, gs: GameState, playerIds: PlayerIds) {
    this.clear();

    switch (gs.mode) {
      case "coop":
        this.drawCoopGame(gs.state, playerIds);
        break;

      case "pvp":
        this.drawPvpGame(gameType, gs.state, playerIds);
        break;
    }
  }

  private clear() {
    this.context.fillStyle = "black";
    this.context.clearRect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
  }

  private drawCoopGame(state: CoopGameState, playerIds: PlayerIds) {
    for (let i = 0; i < state.players.length; ++i) {
      const player = state.players[i];

      if (!player || player.lives < 1) continue;

      this.drawPlayer(
        player,
        playerIds.indexOf(player.id),
        getPlayerColor(player.id, i, playerIds, false),
      );
    }

    this.drawBullets(state.bullets);
    this.drawEnemies(state.enemies, state.enemies_offset);
    drawParticles(this.context);
    this.drawBoss(state.boss);
  }

  private drawPvpGame(
    gameType: GameType,
    state: PvPGameState,
    playerIds: PlayerIds,
  ) {
    const myTeams = new Set(
      state.teams.flatMap((t, idx) =>
        t?.players.some((p) => p && playerIds.includes(p.id)) ? [idx] : [],
      ),
    );

    const myTeamIdx =
      gameType === "online" && myTeams.size === 1 ? [...myTeams][0]! : -1;

    state.teams.forEach((team, teamIdx) => {
      team?.players.forEach((player, rank) => {
        if (!player) return;

        const color = getPlayerColor(
          player.id,
          teamIdx * appModule.MAX_PLAYERS_PER_TEAM + rank,
          playerIds,
          myTeamIdx !== -1 && teamIdx !== myTeamIdx,
        );

        if (player.lives < 1) return;

        this.drawPlayer(player, playerIds.indexOf(player.id), color);
      });
    });

    this.drawBullets(state.bullets);
    drawParticles(this.context);
  }

  private drawPlayer(player: PlayerState, playerIdx: number, color: string) {
    const playerShipImage = getAsset("playerShip");
    const size = toScreenSize(appModule.SIM_PLAYER_SIZE.x) / 2;
    const scale = (size * 2) / playerShipImage.naturalWidth;

    const screenPos = toScreen(player.position);
    this.drawImage(
      playerShipImage,
      screenPos.x - size,
      screenPos.y - size,
      playerShipImage.naturalWidth * scale,
      playerShipImage.naturalHeight * scale,
      player.orientation,
      color,
    );

    if (playerIdx >= 0) {
      const drawnHalfHeight =
        (playerShipImage.naturalHeight *
          ((size * 2) / playerShipImage.naturalWidth)) /
        2;

      const d = drawnHalfHeight + PLAYER_MARKER_GAP + PLAYER_MARKER_FONT_SIZE;

      const markerPos = toScreen({
        x: player.position.x + d * Math.sin(player.orientation),
        y: 0,
        z: player.position.z - d * Math.cos(player.orientation),
      });

      this.drawText(`P${playerIdx + 1}`, markerPos.x, markerPos.y, {
        align: "center",
        size: PLAYER_MARKER_FONT_SIZE,
      });
    }
  }

  private drawBullets(bullets: BulletState[]) {
    for (const bullet of bullets) {
      const screenPos = toScreen(bullet.position);
      const size = toScreenSizeVec(appModule.SIM_BULLET_SIZE);

      this.context.fillStyle = STRING_COLORS.bullet;
      this.context.fillRect(
        screenPos.x - size.x / 2,
        screenPos.y - size.z / 2,
        size.x,
        size.z,
      );
    }
  }

  private drawEnemies(enemies: EnemySlot[], offset: Vec3) {
    for (let i = 0; i < enemies.length; ++i) {
      if (!enemies[i]![0]) continue;

      const image = getAsset(
        enemies[i]![1] === EnemyType.TYPE_1 ? "enemy1" : "enemy2",
      );
      const size = toScreenSizeVec(appModule.SIM_ENEMY_SIZE);
      const pos = appModule.FlatWorld.formationSlot(i);

      const realPos = {
        x: offset.x + pos.x,
        y: offset.y + pos.y,
        z: offset.z + pos.z,
      };

      const scale = size.x / image.naturalWidth;
      const screenPos = toScreen(realPos);

      this.drawImage(
        image,
        screenPos.x - (image.naturalWidth * scale) / 2,
        screenPos.y - (image.naturalHeight * scale) / 2,
        image.naturalWidth * scale,
        image.naturalHeight * scale,
      );
    }
  }

  private drawBoss(boss: BossState) {
    if (!boss.active) return;

    const screenPos = toScreen(boss.position);
    const size = toScreenSizeVec(appModule.SIM_BOSS_SIZE);

    this.drawImage(
      getAsset("boss"),
      screenPos.x - size.x / 2,
      screenPos.y - size.z / 2,
      size.x,
      size.z,
    );
  }
}

export function initFlatRenderer() {
  const context = canvas.getContext("2d")!;
  context.setTransform(dpr, 0, 0, dpr, 0, 0);
  return new FlatRenderer(context);
}
