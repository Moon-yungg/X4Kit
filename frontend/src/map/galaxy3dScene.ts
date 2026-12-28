// The galaxy in 3D: the map's hexagons as columns, whose height tells what one chooses (heights.ts). Units of the map (hex.ts)
import { BufferGeometry, CubicBezierCurve3, CylinderGeometry, Group, LineBasicMaterial, LineLoop, LineSegments, Mesh, MeshStandardMaterial, SphereGeometry, TubeGeometry, Vector3 } from "three";
import { RADIUS, type Point } from "./hex";
import { css, Scene3d, shine } from "./scene3d";

export interface Column { key: string; name: string; at: Point; radius: number; colour: string; faint: boolean; dim: boolean; height: number; text: string }  // height: 0 to 1
export interface Bridge { from: string; to: string; fromAt: Point; toAt: Point; colour: string }  // its ends on the map
export interface GalaxySeen { cells: Point[]; borders: string[]; columns: Column[]; bridges: Bridge[] }  // borders: of systems, SVG paths (hex.ts, border)

const kTallest = 34, kFlat = 0.4;
const prism = (radius: number, height: number) => new CylinderGeometry(radius, radius, height, 6).rotateY(Math.PI / 2).translate(0, height / 2, 0);
const rim = (radius: number) => new BufferGeometry().setFromPoints([0, 1, 2, 3, 4, 5].map((i) => new Vector3(radius * Math.cos((i * Math.PI) / 3), 0, radius * Math.sin((i * Math.PI) / 3))));

export class GalaxyScene extends Scene3d {
  private world = new Group();
  private columns = new Group();
  private seen?: GalaxySeen;
  private started = false;

  constructor(host: HTMLElement) {
    super(host, 1200, 12);
    this.scene.add(this.world, this.columns);
  }

  show(seen: GalaxySeen, selected: string) {
    this.seen = seen;
    this.free(this.world);
    this.free(this.columns);
    const grey = css("var(--text-disabled)"), plate = css("var(--card)");
    for (const c of seen.cells) {
      const base = new Mesh(prism(RADIUS * 0.97, 0.5), new MeshStandardMaterial({ color: plate, roughness: 0.9 }));
      base.position.set(c.x, -0.6, c.y);
      this.world.add(base);
    }
    for (const d of seen.borders) {
      const n = (d.match(/-?[\d.]+/g) ?? []).map(Number), points: Vector3[] = [];
      for (let i = 0; i + 1 < n.length; i += 2) points.push(new Vector3(n[i], 0, n[i + 1]));
      this.world.add(new LineSegments(new BufferGeometry().setFromPoints(points), new LineBasicMaterial({ color: css("var(--text)") })));
    }
    const top = new Map<string, number>();
    for (const c of seen.columns) {
      const height = kFlat + c.height * kTallest, radius = c.radius * 0.88, colour = c.faint ? grey : css(c.colour), chosen = c.key === selected;
      top.set(c.key, height);
      const column = new Mesh(prism(radius, height), new MeshStandardMaterial({ color: colour, roughness: 0.7, metalness: 0.1, transparent: c.dim, opacity: c.dim ? 0.12 : 1, depthWrite: !c.dim }));
      column.position.set(c.at.x, 0, c.at.y);
      column.userData.key = c.key;
      this.columns.add(column);
      if (c.dim) continue;
      const edge = new LineLoop(rim(radius), new LineBasicMaterial({ color: chosen ? css("var(--accent)") : colour.clone().lerp(css("var(--text)"), 0.5) }));
      edge.position.set(c.at.x, height + 0.03, c.at.y);
      this.world.add(edge);
      if (chosen) {
        const ring = new Mesh(new CylinderGeometry(radius * 1.12, radius * 1.12, 0.35, 6, 1, true).rotateY(Math.PI / 2), shine(css("var(--accent)")));
        ring.position.copy(edge.position);
        this.world.add(ring);
      }
    }
    for (const b of seen.bridges) {
      const near = selected !== "" && (b.from === selected || b.to === selected), colour = css(near ? "var(--accent)" : b.colour);
      const from = new Vector3(b.fromAt.x, (top.get(b.from) ?? 0) + 0.15, b.fromAt.y), to = new Vector3(b.toAt.x, (top.get(b.to) ?? 0) + 0.15, b.toAt.y);
      const over = Math.max(from.y, to.y) + Math.min(9, 0.8 + from.distanceTo(to) * 0.14), way = (k: number) => from.clone().lerp(to, k).setY(over);
      this.world.add(new Mesh(new TubeGeometry(new CubicBezierCurve3(from, way(0.25), way(0.75), to), 24, near ? 0.2 : 0.12, 5), shine(colour, near ? 1 : 0.75)));
      for (const end of [from, to]) {
        const dot = new Mesh(new SphereGeometry(0.36, 10, 8), shine(colour));
        dot.position.copy(end);
        this.world.add(dot);
      }
    }
    // the chosen one's name first, then those that stand out
    const first = (c: Column) => (c.key === selected ? 2 : c.height);
    this.name(seen.columns.filter((c) => !c.dim || c.key === selected).sort((a, b) => first(b) - first(a)).map((c) => ({
      text: c.key === selected && c.text ? `${c.name}: ${c.text}` : c.name, at: new Vector3(c.at.x, top.get(c.key)!, c.at.y), key: c.key, look: c.key === selected ? "plan-3d-chosen" : "", below: -8 })));
    if (!this.started && seen.cells.length) {
      this.started = true;
      this.look();
    }
    this.draw();
  }

  look() {
    const cells = this.seen?.cells ?? [], xs = cells.map((c) => c.x), ys = cells.map((c) => c.y);
    if (!cells.length) return;
    const x = (Math.min(...xs) + Math.max(...xs)) / 2, z = (Math.min(...ys) + Math.max(...ys)) / 2;
    this.stand(x, 0, z, 1.12 * this.distanceFor(Math.max((Math.max(...xs) - Math.min(...xs)) / 2 + RADIUS, 30)));
  }
  goTo(p: Point) {
    const high = Math.max(0, ...(this.seen?.columns ?? []).filter((c) => Math.hypot(c.at.x - p.x, c.at.y - p.y) < RADIUS).map((c) => kFlat + c.height * kTallest));
    this.stand(p.x, high * 0.8, p.y, 95);
  }
  private stand(x: number, y: number, z: number, away: number) {
    this.controls.target.set(x, y, z);
    this.camera.position.set(x - away * 0.08, y + away * 0.67, z + away * 0.74);
    this.controls.update();
    this.draw();
  }

  protected solid() {
    return [this.columns];
  }
  protected clear() {
    this.free(this.world);
    this.free(this.columns);
  }
}
