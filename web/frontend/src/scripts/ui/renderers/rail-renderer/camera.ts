import type { Vec3 } from "@wasm/supergame-web-sim.mjs";
import { mat4 } from "wgpu-matrix";
import { rotateByOrientation } from "./facing";

export const CAMERA = {
  POV: [0, 0.05] as const, // [yaw, pitch]
  FOLLOW_RATE: 5,
  DISTANCE: 600,
  TARGET_OFFSET: { x: 0, y: 150, z: 200 },
} as const;

/// A view's camera: behind its ship, looking along the ship's facing; follows
/// the ship's x/y (smoothed), its z fixed.
export class Camera {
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
      initialPosition.z +
      rotateByOrientation(this.targetOffset, this.orientation).z;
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

    const worldTargetOffset = rotateByOrientation(
      this.targetOffset,
      this.orientation,
    );
    const worldCameraOffset = rotateByOrientation(
      localCameraOffset,
      this.orientation,
    );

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
