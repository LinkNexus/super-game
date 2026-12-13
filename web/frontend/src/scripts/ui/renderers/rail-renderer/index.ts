import type { Vec3 } from "@wasm/supergame-web-sim.mjs";
import { mat4 } from "wgpu-matrix";
import { appModule, SCREEN_HEIGHT, SCREEN_WIDTH } from "@/scripts/constants";
import {
  BulletType,
  type CoopGameState,
  type GameState,
  type PlayerIds,
  type PlayerState,
  type PvPGameState,
} from "@/scripts/messages";
import type { GameType } from "@/scripts/types";
import { getPlayerColor, NORMALIZED_COLORS } from "../colors";
import { loadMesh, prepareMeshForRendering } from "./meshes";
import shaderSource from "./shader.wgsl?raw";

const canvas = document.getElementById("rail-game") as HTMLCanvasElement;
const dpr = window.devicePixelRatio || 1;

canvas.width = SCREEN_WIDTH * dpr;
canvas.height = SCREEN_HEIGHT * dpr;

type Impact = {
  hit: Vec3;
  t: number;
  onCourse: boolean;
};

function predictImpacts(
  state: CoopGameState,
  prevState: CoopGameState | null,
): Map<number, Impact> {
  const livePlayers = state.players.filter(
    (p): p is PlayerState => !!p && p.lives > 0,
  );

  const map = new Map<number, Impact>();

  if (!prevState || livePlayers.length === 0) return map;

  const prev = new Map(prevState.bullets.map((b) => [b.id, b.position]));

  for (const b of state.bullets) {
    if (b.type !== BulletType.ENEMY) continue;

    const p0 = prev.get(b.id);
    if (!p0) continue;

    const d = {
      x: b.position.x - p0.x,
      y: b.position.y - p0.y,
      z: b.position.z - p0.z,
    };
    if (d.z >= 0) continue;

    const t = (livePlayers[0]!.position.z - b.position.z) / d.z;
    if (t < 0) continue;

    const hit = {
      x: b.position.x + d.x * t,
      y: b.position.y + d.y * t,
      z: livePlayers[0]!.position.z,
    };

    map.set(b.id, {
      hit,
      t,
      onCourse: livePlayers.some(
        (p) =>
          Math.abs(hit.x - p.position.x) <=
            (appModule.SIM_PLAYER_SIZE.x + appModule.SIM_BULLET_SIZE.x) / 2 &&
          Math.abs(hit.y - p.position.y) <=
            (appModule.SIM_PLAYER_SIZE.y + appModule.SIM_BULLET_SIZE.y) / 2,
      ),
    });
  }

  return map;
}

function unitCubeVertices(): Array<number> {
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

  return faces.flatMap((face) =>
    corners.flatMap((c) => {
      const idx = face[c]!;
      return [idx & 1 ? h.x : -h.x, idx & 2 ? h.y : -h.y, idx & 4 ? h.z : -h.z];
    }),
  );
}

class Camera {
  private yaw: number;
  private pitch: number;

  private distance: number;
  private target: Vec3;

  constructor(
    [yaw, pitch]: readonly [number, number],
    distance: number,
    target: Vec3,
  ) {
    this.yaw = yaw;
    this.pitch = pitch;
    this.distance = distance;
    this.target = target;
  }

  switchPoV([yaw, pitch]: readonly [number, number]) {
    this.yaw = yaw;
    this.pitch = pitch;
  }

  getViewProjection() {
    const eye = [
      this.target.x - this.distance * Math.cos(this.pitch) * Math.sin(this.yaw),
      this.target.y + this.distance * Math.sin(this.pitch),
      this.target.z - this.distance * Math.cos(this.pitch) * Math.cos(this.yaw),
    ];

    const viewMatrix = mat4.lookAt(eye, Object.values(this.target), [0, 1, 0]);

    const proj = mat4.perspective(
      (2 * Math.PI) / 5,
      canvas.width / canvas.height,
      10,
      4000,
    );

    return mat4.multiply(proj, viewMatrix);
  }
}

type GPUMesh = {
  vertexBuffer: GPUBuffer;
  indexBuffer: GPUBuffer;
  indexCount: number;
  scale: number;
};

class RailRenderer {
  private static readonly FLOATS_PER_INSTANCE = 10; // position (3), size (3), color (4);
  // 4 players + 80 enemies + 1 boss + 256 bullets + overlay (<= 4 aim lines + 256 markers) (total rounded up)
  private static readonly MAX_INSTANCES = 1024;

  private static readonly UNIT_CUBE_VERTICES = unitCubeVertices();
  private static readonly UNIT_CUBE_VERTEX_COUNT =
    RailRenderer.UNIT_CUBE_VERTICES.length / 3; // (3d space);

  private static readonly POVs = [
    [0, 0.05],
    [0.45, 0.25],
  ] as const;
  private static readonly CAMERA_DISTANCE = 600;
  private static readonly CAMERA_TARGET = {
    x: 0,
    y: 150,
    z: appModule.SIM_PLAYER_RAIL_PLANE_Z + 200,
  };

  private static readonly ALPHA_BLEND: GPUBlendState = {
    color: {
      srcFactor: "src-alpha",
      dstFactor: "one-minus-src-alpha",
    },
    alpha: {
      srcFactor: "one",
      dstFactor: "one-minus-src-alpha",
    },
  };

  private static readonly MODELS = {
    player: {
      fileName: "craft_speederA.glb",
      size: appModule.SIM_PLAYER_SIZE,
    },
    enemies: {
      fileName: "craft_speederB.glb",
      size: appModule.SIM_ENEMY_SIZE,
    },
    boss: {
      fileName: "craft_miner.glb",
      size: appModule.SIM_BOSS_SIZE,
    },
  } as const;

  private device: GPUDevice;
  private context: GPUCanvasContext;
  private format: GPUTextureFormat;

  private shaderModule: GPUShaderModule | null = null;
  private bindGroupLayout: GPUBindGroupLayout | null = null;
  private pipelineLayout: GPUPipelineLayout | null = null;

  private pipeline: GPURenderPipeline | null = null;
  private overlayPipeline: GPURenderPipeline | null = null;
  private cubeVertexBuffer: GPUBuffer | null = null;

  private camera: Camera;
  private povIdx: number = 0;
  private cameraBuffer: GPUBuffer | null = null;
  private cameraBindGroup: GPUBindGroup | null = null;

  private depthTexture: GPUTexture | null = null;
  private depthView: GPUTextureView | null = null;

  private instanceData: Float32Array<ArrayBuffer> | null = null;
  private instanceBuffer: GPUBuffer | null = null;

  private meshes: Record<keyof typeof RailRenderer.MODELS, GPUMesh> | null =
    null;
  private meshPipeline: GPURenderPipeline | null = null;

  private constructor(
    format: GPUTextureFormat,
    device: GPUDevice,
    context: GPUCanvasContext,
  ) {
    this.device = device;
    this.device.lost.then((info) => console.error("WebGPU device lost:", info));
    this.context = context;
    this.format = format;

    this.camera = new Camera(
      RailRenderer.POVs[this.povIdx]!,
      RailRenderer.CAMERA_DISTANCE,
      RailRenderer.CAMERA_TARGET,
    );

    context.configure({
      device,
      format,
      alphaMode: "premultiplied",
    });

    this.initInstanceData();
    this.initCubeVertexBuffer();
    this.initPipelineLayout();
    this.initCubePipelines();
    this.initMeshPipeline();
    this.initCameraBuffer();
    this.initDepthTexture();
  }

  static async create(
    format: GPUTextureFormat,
    device: GPUDevice,
    context: GPUCanvasContext,
  ) {
    const renderer = new RailRenderer(format, device, context);
    await renderer.initGPUMeshes();
    return renderer;
  }

  private async initGPUMeshes() {
    const load = async (path: string, size: Vec3, isPlayer: boolean) => {
      const response = await fetch(path);

      if (!response.ok)
        throw new Error(`Failed to load mesh ${path}: ${response.statusText}`);

      return prepareMeshForRendering(
        loadMesh(await response.arrayBuffer()),
        size,
        isPlayer,
      );
    };

    this.meshes = Object.fromEntries(
      await Promise.all(
        Object.entries(RailRenderer.MODELS).map(([key, { fileName, size }]) =>
          load(`/models/${fileName}`, size, key === "player").then((mesh) => {
            const vertexBuffer = this.device.createBuffer({
              size: mesh.vertices.byteLength,
              usage: GPUBufferUsage.VERTEX | GPUBufferUsage.COPY_DST,
            });

            this.device.queue.writeBuffer(vertexBuffer, 0, mesh.vertices);

            const indexBuffer = this.device.createBuffer({
              size: mesh.indices.byteLength,
              usage: GPUBufferUsage.INDEX | GPUBufferUsage.COPY_DST,
            });

            this.device.queue.writeBuffer(indexBuffer, 0, mesh.indices);

            return [
              key,
              {
                vertexBuffer,
                indexBuffer,
                scale: mesh.scale,
                indexCount: mesh.indices.length,
              },
            ];
          }),
        ),
      ),
    );
  }

  private initMeshPipeline() {
    this.meshPipeline = this.device.createRenderPipeline({
      layout: this.pipelineLayout!,

      vertex: {
        module: this.shaderModule!,
        entryPoint: "mesh_vertex",
        buffers: [
          {
            arrayStride: 10 * 4,
            attributes: [
              { shaderLocation: 0, offset: 0, format: "float32x3" },
              { shaderLocation: 1, offset: 3 * 4, format: "float32x3" },
              { shaderLocation: 2, offset: 6 * 4, format: "float32x3" },
              { shaderLocation: 3, offset: 9 * 4, format: "float32" },
            ],
          },
          {
            arrayStride: RailRenderer.FLOATS_PER_INSTANCE * 4,
            stepMode: "instance",
            attributes: [
              { shaderLocation: 4, offset: 0, format: "float32x3" },
              { shaderLocation: 5, offset: 3 * 4, format: "float32x3" },
              { shaderLocation: 6, offset: 6 * 4, format: "float32x4" },
            ],
          },
        ],
      },

      fragment: {
        module: this.shaderModule!,
        entryPoint: "mesh_fragment",
        targets: [{ format: this.format }],
      },

      primitive: {
        topology: "triangle-list",
        frontFace: "ccw",
        cullMode: "back",
      },

      depthStencil: {
        format: "depth24plus",
        depthWriteEnabled: true,
        depthCompare: "less",
      },
    });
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

  private initPipelineLayout() {
    this.bindGroupLayout = this.device.createBindGroupLayout({
      entries: [
        {
          binding: 0,
          visibility: GPUShaderStage.VERTEX,
          buffer: { type: "uniform" },
        },
      ],
    });

    this.pipelineLayout = this.device.createPipelineLayout({
      bindGroupLayouts: [this.bindGroupLayout],
    });

    this.shaderModule = this.device.createShaderModule({
      code: shaderSource,
    });
  }

  private initCameraBuffer() {
    this.cameraBuffer = this.device.createBuffer({
      size: 64,
      usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST,
    });

    this.cameraBindGroup = this.device.createBindGroup({
      layout: this.bindGroupLayout!,
      entries: [
        {
          binding: 0,
          resource: {
            buffer: this.cameraBuffer!,
          },
        },
      ],
    });
  }

  private initDepthTexture() {
    this.depthTexture = this.device.createTexture({
      size: [canvas.width, canvas.height, 1],
      format: "depth24plus",
      usage: GPUTextureUsage.RENDER_ATTACHMENT,
    });

    this.depthView = this.depthTexture.createView();
  }

  private initCubeVertexBuffer() {
    const vertexData = new Float32Array(RailRenderer.UNIT_CUBE_VERTICES);
    this.cubeVertexBuffer = this.device.createBuffer({
      size: vertexData.byteLength,
      usage: GPUBufferUsage.VERTEX | GPUBufferUsage.COPY_DST,
    });

    this.device.queue.writeBuffer(this.cubeVertexBuffer, 0, vertexData);
  }

  private createCubePipeline(overlay: boolean) {
    return this.device.createRenderPipeline({
      layout: this.pipelineLayout!,
      vertex: {
        module: this.shaderModule!,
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
        module: this.shaderModule!,
        entryPoint: "fragment_main",
        targets: [
          {
            format: this.format,
            blend: overlay ? RailRenderer.ALPHA_BLEND : undefined,
          },
        ],
      },
      primitive: {
        topology: "triangle-list",
      },
      depthStencil: {
        format: "depth24plus",
        depthWriteEnabled: !overlay,
        depthCompare: "less",
      },
    });
  }

  private initCubePipelines() {
    this.pipeline = this.createCubePipeline(false);
    this.overlayPipeline = this.createCubePipeline(true);
  }

  private put(i: number, p: Vec3, s: Vec3, c: readonly number[]) {
    if (i >= RailRenderer.MAX_INSTANCES) {
      throw new Error("Overflow: too many instances for the renderer");
    }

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

  draw(
    gameType: GameType,
    gs: GameState,
    prevGs: GameState | null,
    playerIds: PlayerIds,
  ) {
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
      new Float32Array(this.camera.getViewProjection()),
    );

    renderPass.setBindGroup(0, this.cameraBindGroup!);
    renderPass.setVertexBuffer(1, this.instanceBuffer!);
    // renderPass.setVertexBuffer(0, this.cubeVertexBuffer!);

    let totalCount = 0;

    // each draw sets its own pipeline; the bind group and buffers carry over
    switch (gs.mode) {
      case "coop": {
        const impacts = predictImpacts(
          gs.state,
          (prevGs?.state ?? null) as CoopGameState | null,
        );

        const {
          players: playersRange,
          enemies: enemiesRange,
          boss: bossRange,
          bullets: bulletsRange,
          entitiesCount,
          frontZ,
        } = this.drawCoopGame(
          gs.state,
          playerIds,
          {
            player: this.meshes!.player.scale,
            enemies: this.meshes!.enemies.scale,
            boss: this.meshes!.boss.scale,
          },
          impacts,
        );

        renderPass.setPipeline(this.meshPipeline!);
        for (const [mesh, [start, end]] of [
          [this.meshes!.player, playersRange],
          [this.meshes!.enemies, enemiesRange],
          [this.meshes!.boss, bossRange],
        ] as const) {
          if (end === start) continue;

          renderPass.setVertexBuffer(0, mesh.vertexBuffer);
          renderPass.setIndexBuffer(mesh.indexBuffer, "uint32");
          renderPass.drawIndexed(mesh.indexCount, end - start, 0, 0, start);
        }

        renderPass.setPipeline(this.pipeline!);
        renderPass.setVertexBuffer(0, this.cubeVertexBuffer!);
        renderPass.draw(
          RailRenderer.UNIT_CUBE_VERTEX_COUNT,
          bulletsRange[1] - bulletsRange[0],
          0,
          bossRange[1],
        );

        totalCount = this.drawCoopOverlays(
          gs.state,
          playerIds,
          entitiesCount,
          frontZ,
          impacts,
        );
        renderPass.setPipeline(this.overlayPipeline!);
        renderPass.draw(
          RailRenderer.UNIT_CUBE_VERTEX_COUNT,
          totalCount - entitiesCount,
          0,
          entitiesCount,
        );
        break;
      }

      case "pvp":
        totalCount = this.drawPvPGame(gameType, gs.state, playerIds);
        renderPass.setPipeline(this.pipeline!);
        renderPass.setVertexBuffer(0, this.cubeVertexBuffer!);
        renderPass.draw(RailRenderer.UNIT_CUBE_VERTEX_COUNT, totalCount, 0, 0);
        break;
    }

    // Always executed before the draw calls so it is not a problem of writing it after them
    this.device.queue.writeBuffer(
      this.instanceBuffer!,
      0,
      this.instanceData!,
      0,
      totalCount * RailRenderer.FLOATS_PER_INSTANCE,
    );

    renderPass.end();
    this.device.queue.submit([encoder.finish()]);
  }

  private drawCoopGame(
    state: CoopGameState,
    playerIds: PlayerIds,
    scales: {
      player: number;
      enemies: number;
      boss: number;
    },
    impacts: Map<number, Impact>,
  ) {
    let count: number = 0;
    let frontZ = Infinity;

    for (let i = 0; i < state.players.length; ++i) {
      const player = state.players[i];

      if (!player || player.lives < 1) continue;

      count = this.put(
        count,
        player.position,
        { x: scales.player, y: scales.player, z: scales.player },
        getPlayerColor(NORMALIZED_COLORS, player.id, i, playerIds, false),
      );
    }
    const p = count;

    for (let i = 0; i < state.enemies.length; ++i) {
      if (!state.enemies[i]![0]) continue;
      const position = appModule.RailWorld.formationSlot(i);

      const realPos = {
        x: state.enemies_offset.x + position.x,
        y: state.enemies_offset.y + position.y,
        z: state.enemies_offset.z + position.z,
      };

      frontZ = Math.min(frontZ, realPos.z - appModule.SIM_ENEMY_SIZE.z / 2);

      count = this.put(
        count,
        realPos,
        { x: scales.enemies, y: scales.enemies, z: scales.enemies },
        NORMALIZED_COLORS.enemy,
      );
    }
    const e = count;

    if (state.boss.active) {
      frontZ = Math.min(
        frontZ,
        state.boss.position.z - appModule.SIM_BOSS_SIZE.z / 2,
      );

      count = this.put(
        count,
        state.boss.position,
        { x: scales.boss, y: scales.boss, z: scales.boss },
        NORMALIZED_COLORS.boss,
      );
    }
    const b = count;

    for (const bullet of state.bullets) {
      const color = impacts.get(bullet.id)?.onCourse
        ? NORMALIZED_COLORS.danger()
        : NORMALIZED_COLORS.bullet;

      count = this.put(
        count,
        bullet.position,
        appModule.SIM_BULLET_SIZE,
        color,
      );
    }

    return {
      players: [0, p],
      enemies: [p, e],
      boss: [e, b],
      bullets: [b, count],
      entitiesCount: count,
      frontZ,
    } as const;
  }

  private drawCoopOverlays(
    state: CoopGameState,
    playerIds: PlayerIds,
    startCount: number,
    frontZ: number,
    impacts: Map<number, Impact>,
  ) {
    let count = startCount;
    let alivePlayer: PlayerState | null = null;

    for (let i = 0; i < state.players.length; ++i) {
      const player = state.players[i];
      if (!player || player.lives < 1) continue;

      if (!alivePlayer) alivePlayer = player;
      const startZ = player.position.z + appModule.SIM_PLAYER_SIZE.z / 2;
      const length = frontZ - startZ;

      if (!Number.isFinite(length) || length <= 0) continue;

      const color = getPlayerColor(
        NORMALIZED_COLORS,
        player.id,
        i,
        playerIds,
        false,
      );
      const lineColor = [color[0], color[1], color[2], 0.4];

      count = this.put(
        count,
        {
          x: player.position.x,
          y: player.position.y,
          z: startZ + length / 2,
        },
        {
          x: 2,
          y: 2,
          z: length,
        },
        lineColor,
      );
    }

    for (const { hit, t, onCourse } of impacts.values()) {
      const alpha = Math.min(Math.max(1 - t / 60, 0.2), 0.8);
      count = this.put(
        count,
        hit,
        {
          x: 3 * appModule.SIM_BULLET_SIZE.x,
          y: 3 * appModule.SIM_BULLET_SIZE.y,
          z: 1,
        },
        onCourse ? NORMALIZED_COLORS.danger(alpha) : [1, 1, 1, alpha * 0.5],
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

  nextPoV() {
    this.povIdx = (this.povIdx + 1) % RailRenderer.POVs.length;
    this.camera.switchPoV(RailRenderer.POVs[this.povIdx]!);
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
    return await RailRenderer.create(
      navigator.gpu.getPreferredCanvasFormat(),
      await adapter.requestDevice(),
      context,
    );
  } catch (e) {
    console.error("Failed to create WebGPU device:", e);
    return null;
  }
}
