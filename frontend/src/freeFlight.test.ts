import { Vector3 } from "three";
import { describe, expect, it } from "vitest";
import { heading, turned } from "./freeFlight";

const near = (v: Vector3, x: number, y: number, z: number) => expect(v.distanceTo(new Vector3(x, y, z))).toBeLessThan(1e-6);

describe("flying through a 3D view", () => {
  const ahead = new Vector3(0, 0, -1);
  it("goes where the keys lead, seen from the camera", () => {
    near(heading(["KeyW"], ahead), 0, 0, -1);
    near(heading(["KeyD"], ahead), 1, 0, 0);
    near(heading(["KeyA"], new Vector3(1, 0, 0)), 0, 0, -1);
    near(heading(["KeyE"], ahead), 0, 1, 0);
    near(heading(["KeyW", "KeyS"], ahead), 0, 0, 0);
    expect(heading(["KeyW", "KeyD"], ahead).length()).toBeCloseTo(1);
    near(heading(["ShiftLeft"], ahead), 0, 0, 0);
  });
  it("looks where the mouse goes, and never over the top", () => {
    expect(turned(ahead, 100, 0).x).toBeGreaterThan(0);
    expect(turned(ahead, 0, 100).y).toBeLessThan(0);
    let d = ahead.clone();
    for (let i = 0; i < 100; i++) d = turned(d, 0, -40);
    expect(d.y).toBeLessThan(0.9999);
    expect(d.z).toBeLessThan(0);
  });
});
