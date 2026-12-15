import { appModule, SCREEN_HEIGHT, SCREEN_WIDTH } from "@/scripts/constants";
import { countOptional, findPlayerById } from "@/scripts/helpers";
import type { GameState, PlayerIds, PlayerState } from "@/scripts/messages";
import { CAMERA, Camera } from "./camera";
import { fillCoopGameEntities, fillPvPGameEntities, fillStars } from "./fills";
import { Instances } from "./instances";
import { type GPUMeshes, loadGPUMeshes } from "./models";
import { fillViewOverlay, type Impact, impactsOnPlayer } from "./overlay";
import { Pipelines } from "./pipelines";
import { Starfield } from "./starfield";

const canvas = document.getElementById("rail-game") as HTMLCanvasElement;
const dpr = window.devicePixelRatio || 1;

canvas.width = SCREEN_WIDTH * dpr;
canvas.height = SCREEN_HEIGHT * dpr;

/// One local player's view: its camera and the uniform it writes each frame.
type CameraView = {
  camera: Camera;
  buffer: GPUBuffer;
  bindGroup: GPUBindGroup;
};

/// The Rail renderer: one render pass a frame, a viewport per local player
/// (split screen), every view drawing from one shared instance buffer.
class RailRenderer {
  private device: GPUDevice;
  private context: GPUCanvasContext;

  private pipelines: Pipelines;
  private instances: Instances;
  private meshes: GPUMeshes;
  private depthView: GPUTextureView;

  private lastFrame = performance.now();
  private starfield = new Starfield();
  private views: Record<number, CameraView> = {};

  private constructor(
    format: GPUTextureFormat,
    device: GPUDevice,
    context: GPUCanvasContext,
    meshes: GPUMeshes,
  ) {
    this.device = device;
    this.device.lost.then((info) => console.error("WebGPU device lost:", info));
    this.context = context;

    context.configure({
      device,
      format,
      alphaMode: "premultiplied",
    });

    this.pipelines = new Pipelines(device, format);
    this.instances = new Instances(device);
    this.meshes = meshes;
    this.depthView = device
      .createTexture({
        size: [canvas.width, canvas.height, 1],
        format: Pipelines.DEPTH_FORMAT,
        usage: GPUTextureUsage.RENDER_ATTACHMENT,
      })
      .createView();
  }

  static async create(
    format: GPUTextureFormat,
    device: GPUDevice,
    context: GPUCanvasContext,
  ) {
    return new RailRenderer(
      format,
      device,
      context,
      await loadGPUMeshes(device),
    );
  }

  cleanUp() {
    for (const k of Object.keys(this.views)) {
      this.views[Number(k)]!.buffer.destroy();
      delete this.views[Number(k)];
    }
  }

  draw(gs: GameState, prevGs: GameState | null, playerIds: PlayerIds) {
    const [encoder, pass] = this.createEncoderAndRenderPass();
    pass.setVertexBuffer(1, this.instances.buffer);

    for (const id of playerIds) {
      if (!id || this.views[id]) continue;
      this.initCameraView(findPlayerById(gs, id)!);
    }

    const now = performance.now();
    const dt = Math.min((now - this.lastFrame) / 1000, 0.1);
    this.lastFrame = now;

    this.starfield.update(dt, gs.mode === "coop");
    const starsCount = fillStars(this.instances, this.starfield);

    const count = this.drawEachCameraView(
      pass,
      gs,
      prevGs,
      playerIds,
      dt,
      starsCount,
    );

    this.instances.upload(count);

    pass.end();
    this.device.queue.submit([encoder.finish()]);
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
          view: this.depthView,
          depthClearValue: 1.0,
          depthLoadOp: "clear",
          depthStoreOp: "store",
        },
      }),
    ] as const;
  }

  private initCameraView(player: PlayerState) {
    const buffer = this.device.createBuffer({
      size: 64,
      usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST,
    });

    this.views[player.id] = {
      camera: new Camera(
        CAMERA.POV,
        CAMERA.DISTANCE,
        { ...CAMERA.TARGET_OFFSET },
        appModule.RailWorld.playerPositionEndEntrance(player.orientation),
        player.orientation,
      ),
      buffer,
      bindGroup: this.device.createBindGroup({
        layout: this.pipelines.bindGroupLayout,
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

  /// Each local player's half: its camera, viewport and draws. The entities
  /// are filled after the stars, each view after the previous one; returns
  /// the instance count.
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
          CAMERA.FOLLOW_RATE * dt,
          w / canvas.height,
        ),
      );

      pass.setViewport(i * w, 0, w, canvas.height, 0, 1);
      pass.setScissorRect(i * w, 0, w, canvas.height);
      pass.setBindGroup(0, view.bindGroup);
      this.encodeStarsDraw(pass, starsCount);
      base = this.encodeDraws(
        pass,
        gs,
        player,
        impactsOnPlayer(gs, prevGs, player),
        base,
      );
    }

    return base;
  }

  private encodeStarsDraw(pass: GPURenderPassEncoder, starsCount: number) {
    pass.setPipeline(this.pipelines.cube);
    pass.setVertexBuffer(0, this.pipelines.cubeVertexBuffer);
    pass.draw(Pipelines.UNIT_CUBE_VERTEX_COUNT, starsCount, 0, 0);
  }

  /// One view's entities and overlay, filled from @p startingPoint and drawn:
  /// models, then opaque cubes, then the blended overlay. Returns the next
  /// free instance index.
  private encodeDraws(
    pass: GPURenderPassEncoder,
    gs: GameState,
    focusedPlayer: PlayerState,
    impacts: Map<number, Impact>,
    startingPoint: number,
  ) {
    const { meshRanges, cuboidsRange, frontZ, count } =
      gs.mode === "coop"
        ? fillCoopGameEntities(
            this.instances,
            this.meshes,
            gs.state,
            focusedPlayer,
            impacts,
            startingPoint,
          )
        : fillPvPGameEntities(
            this.instances,
            this.meshes,
            gs.state,
            focusedPlayer,
            impacts,
            startingPoint,
          );

    const totalCount = fillViewOverlay(
      this.instances,
      focusedPlayer,
      count,
      frontZ,
      impacts,
    );

    pass.setPipeline(this.pipelines.mesh);

    for (const [mesh, [start, end]] of meshRanges) {
      if (end === start) continue;

      pass.setVertexBuffer(0, mesh.vertexBuffer);
      pass.setIndexBuffer(mesh.indexBuffer, "uint32");
      pass.drawIndexed(mesh.indexCount, end - start, 0, 0, start);
    }

    pass.setPipeline(this.pipelines.cube);
    pass.setVertexBuffer(0, this.pipelines.cubeVertexBuffer);

    pass.draw(
      Pipelines.UNIT_CUBE_VERTEX_COUNT,
      cuboidsRange[1] - cuboidsRange[0],
      0,
      cuboidsRange[0],
    );

    pass.setPipeline(this.pipelines.overlay);
    pass.draw(Pipelines.UNIT_CUBE_VERTEX_COUNT, totalCount - count, 0, count);

    return totalCount;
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
