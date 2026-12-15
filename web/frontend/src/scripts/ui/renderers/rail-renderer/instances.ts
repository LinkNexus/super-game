import type { Vec3 } from "@wasm/supergame-web-sim.mjs";
import type { RGBA } from "../colors";

/// The one per-instance buffer every draw reads from: stars first, then each
/// view's entities and overlay, filled on the CPU and uploaded once a frame.
export class Instances {
  static readonly FLOATS_PER_INSTANCE = 11; // position (3), size (3), color (4), yaw (1)
  // Stars (600, shared) + per view, up to 2 views: 4 players + 80 enemies + 1 boss
  // + 256 bullets + overlay (<= 1 aim line + 256 markers) (total rounded up)
  static readonly MAX = 2048;

  readonly buffer: GPUBuffer;
  private readonly data = new Float32Array(
    Instances.MAX * Instances.FLOATS_PER_INSTANCE,
  );

  constructor(private readonly device: GPUDevice) {
    this.buffer = device.createBuffer({
      size: this.data.byteLength,
      usage: GPUBufferUsage.VERTEX | GPUBufferUsage.COPY_DST,
    });
  }

  /// Writes instance @p i and returns the next free index.
  put(i: number, p: Vec3, s: Vec3, c: RGBA, yaw: number) {
    if (i >= Instances.MAX) {
      throw new Error("Overflow: too many instances for the renderer");
    }

    const o = i * Instances.FLOATS_PER_INSTANCE;

    this.data[o + 0] = p.x;
    this.data[o + 1] = p.y;
    this.data[o + 2] = p.z;

    this.data[o + 3] = s.x;
    this.data[o + 4] = s.y;
    this.data[o + 5] = s.z;

    this.data[o + 6] = c[0];
    this.data[o + 7] = c[1];
    this.data[o + 8] = c[2];
    this.data[o + 9] = c[3];

    this.data[o + 10] = yaw;

    return i + 1;
  }

  /// Uploads the first @p count instances.
  upload(count: number) {
    this.device.queue.writeBuffer(
      this.buffer,
      0,
      this.data,
      0,
      count * Instances.FLOATS_PER_INSTANCE,
    );
  }
}
