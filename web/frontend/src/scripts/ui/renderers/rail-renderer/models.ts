import type { Vec3 } from "@wasm/supergame-web-sim.mjs";
import { appModule } from "@/scripts/constants";
import { loadMesh, prepareMeshForRendering } from "./meshes";

const MODELS = {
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

export type ModelName = keyof typeof MODELS;

export type GPUMesh = {
  vertexBuffer: GPUBuffer;
  indexBuffer: GPUBuffer;
  indexCount: number;
  scale: number;
};

export type GPUMeshes = Record<ModelName, GPUMesh>;

/// Fetches every model, fits it to its entity's size and uploads it.
export async function loadGPUMeshes(device: GPUDevice): Promise<GPUMeshes> {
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

  return Object.fromEntries(
    await Promise.all(
      Object.entries(MODELS).map(([key, { fileName, size }]) =>
        load(`/models/${fileName}`, size, key === "player").then((mesh) => {
          const vertexBuffer = device.createBuffer({
            size: mesh.vertices.byteLength,
            usage: GPUBufferUsage.VERTEX | GPUBufferUsage.COPY_DST,
          });

          device.queue.writeBuffer(vertexBuffer, 0, mesh.vertices);

          const indexBuffer = device.createBuffer({
            size: mesh.indices.byteLength,
            usage: GPUBufferUsage.INDEX | GPUBufferUsage.COPY_DST,
          });

          device.queue.writeBuffer(indexBuffer, 0, mesh.indices);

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
