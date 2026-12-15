import type { Vec3 } from "@wasm/supergame-web-sim.mjs";
import { appModule } from "@/scripts/constants";
import type { RGBA } from "../colors";

type Star = {
  position: Vec3;
  size: number;
  color: RGBA;
};

const reduceMotion = window.matchMedia(
  "(prefers-reduced-motion: reduce)",
).matches;

const { RAIL_WORLD_FIELD_BOUNDS_MIN: min, RAIL_WORLD_FIELD_BOUNDS_MAX: max } =
  appModule;

/// Render-only stars around the Rail field (L94): a box far wider and taller
/// than the field, deep enough for both ends' cameras, with the field's own
/// cross-section (plus a margin) left empty so a star never reads as a shot.
export class Starfield {
  private static readonly COUNT = 600;
  private static readonly MARGIN = 200;

  private static readonly HALF_WIDTH = 3000;
  private static readonly HALF_HEIGHT = 2000;
  private static readonly MIN_Z = -3500;
  private static readonly MAX_Z = 3500;

  /// World units per second toward -z (forward is +z on Rail).
  private static readonly SPEED = 250;

  private stars: Star[] = Array.from({ length: Starfield.COUNT }, () =>
    Starfield.randomStar(
      Starfield.MIN_Z + Math.random() * (Starfield.MAX_Z - Starfield.MIN_Z),
    ),
  );

  get count() {
    return this.stars.length;
  }

  /// Coop flies forward; a PvP arena has no forward, so its stars hold still.
  update(dt: number, moving: boolean) {
    if (!moving) return;

    const step = Starfield.SPEED * dt * (reduceMotion ? 0.1 : 1);

    for (const star of this.stars) {
      star.position.z -= step;

      if (star.position.z < Starfield.MIN_Z) {
        Object.assign(
          star,
          Starfield.randomStar(
            star.position.z + (Starfield.MAX_Z - Starfield.MIN_Z),
          ),
        );
      }
    }
  }

  forEach(fn: (star: Star) => void) {
    this.stars.forEach(fn);
  }

  private static randomStar(z: number): Star {
    const random = (half: number) => (Math.random() * 2 - 1) * half;

    let x: number, y: number;
    do {
      x = random(Starfield.HALF_WIDTH);
      y = random(Starfield.HALF_HEIGHT);
    } while (
      x > min.x - Starfield.MARGIN &&
      x < max.x + Starfield.MARGIN &&
      y > min.y - Starfield.MARGIN &&
      y < max.y + Starfield.MARGIN
    );

    // Opaque pipeline: dimness is a darker grey, never the shots' yellow.
    const brightness = 0.35 + Math.random() * 0.45;

    return {
      position: { x, y, z },
      size: 4 + Math.random() * 5,
      color: [brightness, brightness, brightness * 1.1, 1],
    };
  }
}
