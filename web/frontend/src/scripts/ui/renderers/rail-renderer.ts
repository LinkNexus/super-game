import type { Vec3 } from "@wasm/supergame-web-sim.mjs";
import { mat4 } from "wgpu-matrix";
import { appModule, SCREEN_HEIGHT, SCREEN_WIDTH } from "@/scripts/constants";
import type {
  CoopGameState,
  GameState,
  PlayerIds,
  PvPGameState,
} from "@/scripts/messages";
import type { GameType } from "@/scripts/types";
import { getPlayerColor, NORMALIZED_COLORS } from "./entities-colors";
import shaderSource from "./shader.wgsl?raw";

const canvas = document.getElementById("rail-game") as HTMLCanvasElement;
const dpr = window.devicePixelRatio || 1;

canvas.width = SCREEN_WIDTH * dpr;
canvas.height = SCREEN_HEIGHT * dpr;

class RailRenderer {
  static FLOATS_PER_INSTANCE = 10; // position (3), size (3), color (4);
  static MAX_INSTANCES = 512; // 4 players + 80 enemies + 1 boss + 256 bullets = 341 rounded up

  private device: GPUDevice;
  private context: GPUCanvasContext;
  private format: GPUTextureFormat;

  private pipeline: GPURenderPipeline | null = null;
  private vertexBuffer: GPUBuffer | null = null;
  private cameraBuffer: GPUBuffer | null = null;
  private bindGroup: GPUBindGroup | null = null;

  private depthTexture: GPUTexture | null = null;
  private depthView: GPUTextureView | null = null;

  private instanceData: Float32Array | null = null;
  private instanceBuffer: GPUBuffer | null = null;

  constructor(
    format: GPUTextureFormat,
    device: GPUDevice,
    context: GPUCanvasContext,
  ) {
    this.device = device;
    this.device.lost.then((info) => console.error("WebGPU device lost:", info));
    this.context = context;
    this.format = format;

    context.configure({
      device,
      format,
      alphaMode: "premultiplied",
    });

    this.initInstanceData();

    this.initVertexBuffer();
    this.initPipeline();
    this.initCameraBuffer();
  }

  private initInstanceData() {
    this.instanceData = new Float32Array(
      RailRenderer.MAX_INSTANCES * RailRenderer.FLOATS_PER_INSTANCE,
    );
    this.instanceBuffer = this.device.createBuffer({
      size: this.instanceData.byteLength,
      usage: GPUBufferUsage.VERTEX | GPUBufferUsage.COPY_DST,
    });
  }

  private initCameraBuffer() {
    this.cameraBuffer = this.device.createBuffer({
      size: 64,
      usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST,
    });

    this.bindGroup = this.device.createBindGroup({
      layout: this.pipeline!.getBindGroupLayout(0),
      entries: [
        {
          binding: 0,
          resource: {
            buffer: this.cameraBuffer!,
          },
        },
      ],
    });

    this.resize();
  }

  private resize() {
    this.depthTexture?.destroy();

    this.depthTexture = this.device.createTexture({
      size: [canvas.width, canvas.height, 1],
      format: "depth24plus",
      usage: GPUTextureUsage.RENDER_ATTACHMENT,
    });

    this.depthView = this.depthTexture.createView();
  }

  private initVertexBuffer() {
    const vertices = RailRenderer.unitCubeVertices();

    this.vertexBuffer = this.device.createBuffer({
      size: vertices.byteLength,
      usage: GPUBufferUsage.VERTEX | GPUBufferUsage.COPY_DST,
    });

    this.device.queue.writeBuffer(this.vertexBuffer, 0, vertices);
  }

  private initPipeline() {
    const module = this.device.createShaderModule({
      code: shaderSource,
    });

    this.pipeline = this.device.createRenderPipeline({
      layout: "auto",
      vertex: {
        module,
        entryPoint: "vertex_main",
        buffers: [
          {
            arrayStride: 3 * 4,
            attributes: [
              {
                shaderLocation: 0,
                offset: 0,
                format: "float32x3",
              },
            ],
          },
          {
            arrayStride: RailRenderer.FLOATS_PER_INSTANCE * 4,
            stepMode: "instance",
            attributes: [
              { shaderLocation: 1, offset: 0, format: "float32x3" }, // position
              { shaderLocation: 2, offset: 3 * 4, format: "float32x3" }, // size
              { shaderLocation: 3, offset: 6 * 4, format: "float32x4" }, // color
            ],
          },
        ],
      },
      fragment: {
        module,
        entryPoint: "fragment_main",
        targets: [{ format: this.format }],
      },
      primitive: {
        topology: "triangle-list",
      },
      depthStencil: {
        format: "depth24plus",
        depthWriteEnabled: true,
        depthCompare: "less",
      },
    });
  }

  private static unitCubeVertices() {
    const h = {
      x: 0.5,
      y: 0.5,
      z: 0.5,
    };

    const faces = [
      [0, 4, 6, 2], // -x
      [1, 3, 7, 5], // +x
      [0, 1, 5, 4], // -y
      [2, 6, 7, 3], // +y
      [0, 2, 3, 1], // -z
      [4, 5, 7, 6], // +z
    ];
    const corners = [0, 1, 2, 0, 2, 3];

    return new Float32Array(
      faces.flatMap((face) =>
        corners.flatMap((c) => {
          const idx = face[c]!;
          return [
            idx & 1 ? h.x : -h.x,
            idx & 2 ? h.y : -h.y,
            idx & 4 ? h.z : -h.z,
          ];
        }),
      ),
    );
  }

  private static getViewProj() {
    const eye = [0, 80, -940 - 300];
    const target = [0, 0, -940 + 800];

    const viewMatrix = mat4.lookAt(eye, target, [0, 1, 0]);
    const proj = mat4.perspective(
      (2 * Math.PI) / 5,
      canvas.width / canvas.height,
      10,
      4000,
    );

    return mat4.multiply(proj, viewMatrix);
  }

  private put(i: number, p: Vec3, s: Vec3, c: readonly number[]) {
    const o = i * RailRenderer.FLOATS_PER_INSTANCE;

    this.instanceData![o + 0] = p.x;
    this.instanceData![o + 1] = p.y;
    this.instanceData![o + 2] = p.z;

    this.instanceData![o + 3] = s.x;
    this.instanceData![o + 4] = s.y;
    this.instanceData![o + 5] = s.z;

    this.instanceData![o + 6] = c[0]!;
    this.instanceData![o + 7] = c[1]!;
    this.instanceData![o + 8] = c[2]!;
    this.instanceData![o + 9] = c[3]!;

    return i + 1;
  }

  draw(gameType: GameType, gs: GameState, playerIds: PlayerIds) {
    const encoder = this.device.createCommandEncoder();

    const renderPass = encoder.beginRenderPass({
      colorAttachments: [
        {
          view: this.context.getCurrentTexture().createView(),
          clearValue: { r: 0.02, g: 0.02, b: 0.06, a: 1 },
          loadOp: "clear",
          storeOp: "store",
        },
      ],
      depthStencilAttachment: {
        view: this.depthView!,
        depthClearValue: 1.0,
        depthLoadOp: "clear",
        depthStoreOp: "store",
      },
    });

    this.device.queue.writeBuffer(
      this.cameraBuffer!,
      0,
      new Float32Array(RailRenderer.getViewProj()),
    );

    renderPass.setPipeline(this.pipeline!);
    renderPass.setBindGroup(0, this.bindGroup!);
    renderPass.setVertexBuffer(0, this.vertexBuffer!);

    let count: number = 0;

    switch (gs.mode) {
      case "coop":
        count = this.drawCoopGame(gs.state, playerIds);
        break;

      case "pvp":
        count = this.drawPvPGame(gameType, gs.state, playerIds);
        break;
    }

    this.device.queue.writeBuffer(
      this.instanceBuffer!,
      0,
      new Float32Array(this.instanceData!),
      0,
      count * RailRenderer.FLOATS_PER_INSTANCE,
    );
    renderPass.setVertexBuffer(1, this.instanceBuffer!);

    renderPass.draw(36, count);

    renderPass.end();
    this.device.queue.submit([encoder.finish()]);
  }

  private drawCoopGame(state: CoopGameState, playerIds: PlayerIds) {
    let count: number = 0;

    for (let i = 0; i < state.players.length; ++i) {
      const player = state.players[i];

      if (!player || player.lives < 1) continue;

      count = this.put(
        count,
        player.position,
        appModule.SIM_PLAYER_SIZE,
        getPlayerColor(NORMALIZED_COLORS, player.id, i, playerIds, false),
      );
    }

    for (const bullet of state.bullets) {
      count = this.put(
        count,
        bullet.position,
        appModule.SIM_BULLET_SIZE,
        NORMALIZED_COLORS.bullet,
      );
    }

    for (let i = 0; i < state.enemies.length; ++i) {
      if (!state.enemies[i]![0]) continue;
      const position = appModule.RailWorld.formationSlot(i);

      const realPos = {
        x: state.enemies_offset.x + position.x,
        y: state.enemies_offset.y + position.y,
        z: state.enemies_offset.z + position.z,
      };

      count = this.put(
        count,
        realPos,
        appModule.SIM_ENEMY_SIZE,
        NORMALIZED_COLORS.enemy,
      );
    }

    if (state.boss.active) {
      count = this.put(
        count,
        state.boss.position,
        appModule.SIM_BOSS_SIZE,
        NORMALIZED_COLORS.boss,
      );
    }

    return count;
  }

  private drawPvPGame(
    gameType: GameType,
    state: PvPGameState,
    playerIds: PlayerIds,
  ) {
    let count = 0;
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
          NORMALIZED_COLORS,
          player.id,
          teamIdx * appModule.MAX_PLAYERS_PER_TEAM + rank,
          playerIds,
          myTeamIdx !== -1 && teamIdx !== myTeamIdx,
        );

        if (player.lives < 1) return;

        count = this.put(
          count,
          player.position,
          appModule.SIM_PLAYER_SIZE,
          color,
        );
      });
    });

    for (const bullet of state.bullets) {
      count = this.put(
        count,
        bullet.position,
        appModule.SIM_BULLET_SIZE,
        NORMALIZED_COLORS.bullet,
      );
    }

    return count;
  }
}

export async function initRailRenderer(): Promise<RailRenderer | null> {
  if (!("gpu" in navigator)) {
    console.error("WebGPU is not supported in this browser.");
    return null;
  }

  const context = canvas.getContext("webgpu");
  if (!context) {
    console.error("Failed to get WebGPU context.");
    return null;
  }

  const adapter = await navigator.gpu.requestAdapter();
  if (!adapter) {
    console.error("Failed to get GPU adapter.");
    return null;
  }

  try {
    return new RailRenderer(
      navigator.gpu.getPreferredCanvasFormat(),
      await adapter.requestDevice(),
      context,
    );
  } catch (e) {
    console.error("Failed to create WebGPU device:", e);
    return null;
  }
}
