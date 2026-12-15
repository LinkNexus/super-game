import type { Vec3 } from "@wasm/supergame-web-sim.mjs";
import { mat4 } from "wgpu-matrix";
import { appModule, SCREEN_HEIGHT, SCREEN_WIDTH } from "@/scripts/constants";
import { countOptional, findPlayerById, rotateNegY } from "@/scripts/helpers";
import {
  BulletType,
  type CoopGameState,
  type GameState,
  type PlayerIds,
  type PlayerState,
  type PvPGameState,
} from "@/scripts/messages";
import { NORMALIZED_COLORS, type RGBA } from "../colors";
import { loadMesh, prepareMeshForRendering } from "./meshes";
import shaderSource from "./shader.wgsl?raw";
import { Starfield } from "./starfield";

const canvas = document.getElementById("rail-game") as HTMLCanvasElement;
const dpr = window.devicePixelRatio || 1;

canvas.width = SCREEN_WIDTH * dpr;
canvas.height = SCREEN_HEIGHT * dpr;

type Impact = {
  hit: Vec3;
  t: number;
  onCourse: boolean;
};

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

// The z sign of a ship's forward direction (+1 for orientation 0, -1 for π).
function forwardSign(orientation: number) {
  return Math.cos(orientation) >= 0 ? 1 : -1;
}

class Camera {
  private yaw: number;
  private pitch: number;

  private distance: number;
  private targetOffset: Vec3;

  private followed: Vec3;
  private zPosition: number;

  private orientation: number;

  constructor(
    [yaw, pitch]: readonly [number, number],
    distance: number,
    targetOffset: Vec3,
    initialPosition: Vec3,
    orientation: number,
  ) {
    this.yaw = yaw;
    this.pitch = pitch;
    this.distance = distance;
    this.followed = initialPosition;

    this.orientation = orientation;
    this.targetOffset = targetOffset;
    this.zPosition =
      initialPosition.z + rotateNegY(this.targetOffset, this.orientation).z;
  }

  getViewProjection(target: Vec3, followRate: number, aspect: number) {
    const k = 1 - Math.exp(-followRate);

    this.followed.x += k * (target.x - this.followed.x);
    this.followed.y += k * (target.y - this.followed.y);

    const localEyeOffset = {
      x: -this.distance * Math.cos(this.pitch) * Math.sin(this.yaw),
      y: this.distance * Math.sin(this.pitch),
      z: -this.distance * Math.cos(this.pitch) * Math.cos(this.yaw),
    };

    const localCameraOffset = {
      x: this.targetOffset.x + localEyeOffset.x,
      y: this.targetOffset.y + localEyeOffset.y,
      z: this.targetOffset.z + localEyeOffset.z,
    };

    const worldTargetOffset = rotateNegY(this.targetOffset, this.orientation);
    const worldCameraOffset = rotateNegY(localCameraOffset, this.orientation);

    const eye = [
      this.followed.x + worldCameraOffset.x,
      this.followed.y + worldCameraOffset.y,
      this.followed.z + worldCameraOffset.z,
    ];

    const finalTarget = {
      x: this.followed.x + worldTargetOffset.x,
      y: this.followed.y + worldTargetOffset.y,
      z: this.zPosition,
    };

    const viewMatrix = mat4.lookAt(
      eye,
      [finalTarget.x, finalTarget.y, finalTarget.z],
      [0, 1, 0],
    );

    const proj = mat4.perspective((2 * Math.PI) / 5, aspect, 10, 4000);

    return mat4.multiply(proj, viewMatrix) as Float32Array<ArrayBuffer>;
  }
}

type GPUMesh = {
  vertexBuffer: GPUBuffer;
  indexBuffer: GPUBuffer;
  indexCount: number;
  scale: number;
};

type CameraView = {
  camera: Camera;
  buffer: GPUBuffer;
  bindGroup: GPUBindGroup;
};

type EntitiesFillResult = {
  meshRanges: [GPUMesh, [number, number]][];
  cuboidsRange: readonly [number, number];
  count: number;
  frontZ: number;
};

class RailRenderer {
  private static readonly FLOATS_PER_INSTANCE = 11; // position (3), size (3), color (4), yaw (1)
  // Stars (600, shared) + per view, up to 2 views: 4 players + 80 enemies + 1 boss
  // + 256 bullets + overlay (<= 1 aim line + 256 markers) (total rounded up)
  private static readonly MAX_INSTANCES = 2048;

  private static readonly UNIT_CUBE_VERTICES = unitCubeVertices();
  private static readonly UNIT_CUBE_VERTEX_COUNT =
    RailRenderer.UNIT_CUBE_VERTICES.length / 3; // (3d space);

  private static readonly POV = [0, 0.05] as const;
  private static readonly CAMERA_FOLLOW_RATE = 5;
  private static readonly CAMERA_DISTANCE = 600;
  private static readonly CAMERA_TARGET_OFFSET = {
    x: 0,
    y: 150,
    z: 200,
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

  private depthTexture: GPUTexture | null = null;
  private depthView: GPUTextureView | null = null;

  private instanceData: Float32Array<ArrayBuffer> | null = null;
  private instanceBuffer: GPUBuffer | null = null;

  private meshes: Record<keyof typeof RailRenderer.MODELS, GPUMesh> | null =
    null;
  private meshPipeline: GPURenderPipeline | null = null;

  private lastFrame = performance.now();

  private starfield = new Starfield();

  private views: Record<number, CameraView> = {};

  private constructor(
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
    this.initCubeVertexBuffer();
    this.initPipelineLayout();
    this.initCubePipelines();
    this.initMeshPipeline();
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

  cleanUp() {
    for (const k of Object.keys(this.views)) {
      this.views[Number(k)]!.buffer.destroy();
      delete this.views[Number(k)];
    }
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
              { shaderLocation: 7, offset: 10 * 4, format: "float32" },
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
              { shaderLocation: 4, offset: 10 * 4, format: "float32" }, // yaw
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

  private put(i: number, p: Vec3, s: Vec3, c: RGBA, yaw: number) {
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

    this.instanceData![o + 6] = c[0];
    this.instanceData![o + 7] = c[1];
    this.instanceData![o + 8] = c[2];
    this.instanceData![o + 9] = c[3];

    this.instanceData![o + 10] = yaw;

    return i + 1;
  }

  private meshesScales() {
    return Object.entries(this.meshes!).reduce(
      (prev, [key, val]) => {
        prev[key as keyof typeof RailRenderer.MODELS] = val.scale;
        return prev;
      },
      {} as Record<keyof typeof RailRenderer.MODELS, number>,
    );
  }

  private createEncoderAndRenderPass() {
    const encoder = this.device.createCommandEncoder();
    return [
      encoder,
      encoder.beginRenderPass({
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
      }),
    ] as const;
  }

  private encodeDraws(
    pass: GPURenderPassEncoder,
    gs: GameState,
    focusedPlayer: PlayerState,
    impacts: Map<number, Impact>,
    startingPoint: number,
  ) {
    const { meshRanges, cuboidsRange, frontZ, count } =
      gs.mode === "coop"
        ? this.fillCoopGameEntities(
            gs.state,
            focusedPlayer,
            this.meshesScales(),
            impacts,
            startingPoint,
          )
        : this.fillPvPGameEntities(
            gs.state,
            focusedPlayer,
            startingPoint,
            impacts,
          );

    const totalCount = this.fillViewOverlays(
      focusedPlayer,
      count,
      frontZ,
      impacts,
    );

    pass.setPipeline(this.meshPipeline!);

    for (const [mesh, [start, end]] of meshRanges) {
      if (end === start) continue;

      pass.setVertexBuffer(0, mesh.vertexBuffer);
      pass.setIndexBuffer(mesh.indexBuffer, "uint32");
      pass.drawIndexed(mesh.indexCount, end - start, 0, 0, start);
    }

    pass.setPipeline(this.pipeline!);
    pass.setVertexBuffer(0, this.cubeVertexBuffer!);

    pass.draw(
      RailRenderer.UNIT_CUBE_VERTEX_COUNT,
      cuboidsRange[1] - cuboidsRange[0],
      0,
      cuboidsRange[0],
    );

    pass.setPipeline(this.overlayPipeline!);
    pass.draw(
      RailRenderer.UNIT_CUBE_VERTEX_COUNT,
      totalCount - count,
      0,
      count,
    );

    return totalCount;
  }

  private drawEachCameraView(
    pass: GPURenderPassEncoder,
    gs: GameState,
    prevGs: GameState | null,
    playerIds: PlayerIds,
    dt: number,
    starsCount: number,
  ) {
    const alivePartner = (playerId: number) => {
      if (gs.mode === "coop")
        return gs.state.players.find((p) => p && p.lives > 0) ?? null;

      const myTeam = gs.state.teams.find((t) =>
        t?.players.some((p) => p && p.id === playerId),
      );

      return myTeam?.players.find((p) => p && p.lives > 0) ?? null;
    };

    const followed = (id: number) => {
      const me = findPlayerById(gs, id);

      if (!me) return null;
      if (me.lives > 0) return me;
      return alivePartner(me.id) || me;
    };

    let base = starsCount;

    const w = canvas.width / countOptional(playerIds);

    const impactsOnPlayer = (player: PlayerState) => {
      const map = new Map<number, Impact>();

      if (!prevGs?.state) return map;

      const prev = new Map(prevGs.state.bullets.map((b) => [b.id, b.position]));

      const myTeam =
        gs.mode === "pvp"
          ? gs.state.teams.find((t) =>
              t?.players.some((p) => p?.id === player.id),
            )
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
    };

    for (const [i, id] of playerIds.entries()) {
      if (!id) continue;

      const player = findPlayerById(gs, id)!;

      const view = this.views[id]!;
      const target = followed(id);
      if (!target) continue;

      this.device.queue.writeBuffer(
        view.buffer,
        0,
        view.camera.getViewProjection(
          target.position,
          RailRenderer.CAMERA_FOLLOW_RATE * dt,
          w / canvas.height,
        ),
      );

      pass.setViewport(i * w, 0, w, canvas.height, 0, 1);
      pass.setScissorRect(i * w, 0, w, canvas.height);
      pass.setBindGroup(0, view.bindGroup);
      this.encodeStarsDraw(pass, starsCount);
      base = this.encodeDraws(pass, gs, player, impactsOnPlayer(player), base);
    }

    return base;
  }

  private initCameraView(player: PlayerState) {
    const buffer = this.device.createBuffer({
      size: 64,
      usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST,
    });

    this.views[player.id] = {
      camera: new Camera(
        RailRenderer.POV,
        RailRenderer.CAMERA_DISTANCE,
        { ...RailRenderer.CAMERA_TARGET_OFFSET },
        appModule.RailWorld.playerPositionEndEntrance(player.orientation),
        player.orientation,
      ),
      buffer,
      bindGroup: this.device.createBindGroup({
        layout: this.bindGroupLayout!,
        entries: [
          {
            binding: 0,
            resource: {
              buffer,
            },
          },
        ],
      }),
    };
  }

  draw(gs: GameState, prevGs: GameState | null, playerIds: PlayerIds) {
    const [encoder, pass] = this.createEncoderAndRenderPass();
    pass.setVertexBuffer(1, this.instanceBuffer!);

    for (const id of playerIds) {
      if (!id || this.views[id]) continue;
      this.initCameraView(findPlayerById(gs, id)!);
    }

    const now = performance.now();
    const dt = Math.min((now - this.lastFrame) / 1000, 0.1);
    this.lastFrame = now;

    this.starfield.update(dt, gs.mode === "coop");
    const starsCount = this.fillStars();

    const count = this.drawEachCameraView(
      pass,
      gs,
      prevGs,
      playerIds,
      dt,
      starsCount,
    );

    this.device.queue.writeBuffer(
      this.instanceBuffer!,
      0,
      this.instanceData!,
      0,
      count * RailRenderer.FLOATS_PER_INSTANCE,
    );

    pass.end();
    this.device.queue.submit([encoder.finish()]);
  }

  /// Stars go first in the instance buffer, filled once and drawn by every view.
  private fillStars() {
    let count = 0;

    this.starfield.forEach(({ position, size, color }) => {
      count = this.put(
        count,
        position,
        { x: size, y: size, z: size },
        color,
        0,
      );
    });

    return count;
  }

  private encodeStarsDraw(pass: GPURenderPassEncoder, starsCount: number) {
    pass.setPipeline(this.pipeline!);
    pass.setVertexBuffer(0, this.cubeVertexBuffer!);
    pass.draw(RailRenderer.UNIT_CUBE_VERTEX_COUNT, starsCount, 0, 0);
  }

  private fillCoopGameEntities(
    state: CoopGameState,
    focusedPlayer: PlayerState,
    scales: Record<keyof typeof RailRenderer.MODELS, number>,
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

      count = this.put(
        count,
        player.position,
        scaleVec(scales.player),
        color,
        0,
      );

      playerIdx++;
    }
    meshRanges.push([this.meshes!.player, [startingPoint, count]]);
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

      count = this.put(
        count,
        realPos,
        scaleVec(scales.enemies),
        NORMALIZED_COLORS.enemy,
        0,
      );
    }
    meshRanges.push([this.meshes!.enemies, [previousCount, count]]);
    previousCount = count;

    if (state.boss.active) {
      frontZ = Math.min(
        frontZ,
        state.boss.position.z - appModule.SIM_BOSS_SIZE.z / 2,
      );

      count = this.put(
        count,
        state.boss.position,
        scaleVec(scales.boss),
        NORMALIZED_COLORS.boss,
        0,
      );
      meshRanges.push([this.meshes!.boss, [previousCount, count]]);
      previousCount = count;
    }

    for (const bullet of state.bullets) {
      const color = impacts.get(bullet.id)?.onCourse
        ? NORMALIZED_COLORS.danger()
        : NORMALIZED_COLORS.bullet;

      count = this.put(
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

  private fillViewOverlays(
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

      count = this.put(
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
      count = this.put(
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

  private fillPvPGameEntities(
    state: PvPGameState,
    focusedPlayer: PlayerState,
    startingPoint: number,
    impacts: Map<number, Impact>,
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

        count = this.put(
          count,
          player.position,
          appModule.SIM_PLAYER_SIZE,
          color,
          player.orientation,
        );

        idx++;
      });
    });
    meshRanges.push([this.meshes!.player, [startingPoint, count]]);
    const previousCount = count;

    for (const bullet of state.bullets) {
      const color = impacts.get(bullet.id)?.onCourse
        ? NORMALIZED_COLORS.danger()
        : NORMALIZED_COLORS.bullet;

      count = this.put(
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
          (forwardSign(focusedPlayer.orientation) *
            appModule.SIM_PLAYER_SIZE.z) /
            2
        : NaN,
    };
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
