import type { Vec3 } from "@wasm/supergame-web-sim.mjs";

/// Turns @p v by a sim `orientation`: positive is a rotation around -y
/// (CLAUDE.md), the same as `rotatedAroundAxis(-unitY, θ)` in the sim.
export function rotateByOrientation(v: Vec3, orientation: number): Vec3 {
  const c = Math.cos(-orientation);
  const s = Math.sin(-orientation);

  return {
    x: c * v.x + s * v.z,
    y: v.y,
    z: -s * v.x + c * v.z,
  };
}

/// The z sign of a ship's forward direction: +1 for orientation 0, -1 for π.
export function forwardSign(orientation: number) {
  return rotateByOrientation({ x: 0, y: 0, z: 1 }, orientation).z >= 0 ? 1 : -1;
}
