// The ways ships take to and from a landing pad, as lines with arrowheads seen through the hull; and the outline of a pad that
// has no shape of its own. All in game space (z is mirrored here).
import { ConeGeometry, Group, Mesh, MeshBasicMaterial, Vector3, type Color } from "three";
import { LineMaterial } from "three/addons/lines/LineMaterial.js";
import { LineSegments2 } from "three/addons/lines/LineSegments2.js";
import { LineSegmentsGeometry } from "three/addons/lines/LineSegmentsGeometry.js";

export type FlightKind = "arrival" | "departure" | "path" | "pad" | "chosen";
export interface Flight { kind: FlightKind; points: readonly (readonly [number, number, number])[] }

const kWidth = 2, kHeld = 4;  // pixels

export class FlightLines extends Group {
  constructor(flights: readonly Flight[], colours: Record<FlightKind, Color>) {
    super();
    for (const { kind, points } of flights) {
      const at = points.map(([x, y, z]) => new Vector3(x, y, -z));
      const pairs = at.slice(1).map((to, i) => [at[i], to] as const).filter(([a, b]) => a.distanceTo(b) > 0.01);
      if (!pairs.length) continue;
      const lines = new LineSegments2(new LineSegmentsGeometry().setPositions(pairs.flatMap(([a, b]) => [...a.toArray(), ...b.toArray()])),
        new LineMaterial({ color: colours[kind], linewidth: kind === "chosen" ? kHeld : kWidth, depthTest: false, depthWrite: false, transparent: true, toneMapped: false }));
      lines.renderOrder = kind === "chosen" ? 19 : 18;
      lines.frustumCulled = false;
      this.add(lines);
      if (kind === "pad" || kind === "chosen") continue;
      for (const [a, b] of pairs) {  // which way: in the middle, where no ring lies on it
        const long = a.distanceTo(b), size = Math.min(8, long / 7);
        const head = new Mesh(new ConeGeometry(size * 0.3, size, 12), new MeshBasicMaterial({ color: colours[kind], depthTest: false, depthWrite: false, transparent: true, toneMapped: false }));
        head.position.copy(a).lerp(b, 0.5);
        head.quaternion.setFromUnitVectors(new Vector3(0, 1, 0), b.clone().sub(a).normalize());
        head.renderOrder = 19;
        this.add(head);
      }
    }
  }
  dispose() {
    for (const m of this.children as Mesh[]) m.geometry.dispose(), (m.material as MeshBasicMaterial).dispose();
  }
}
