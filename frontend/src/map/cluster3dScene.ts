// A cluster in 3D: its sectors where they lie, as discs far larger than they are, with gates and stations inside, and the superhighways between them
import { BoxGeometry, BufferGeometry, CylinderGeometry, EllipseCurve, Group, Line, LineBasicMaterial, LineDashedMaterial, LineLoop, Mesh, MeshStandardMaterial, TorusGeometry, TubeGeometry, Vector3 } from "three";
import type { WayPoint } from "./course";
import { css, curveOf, Scene3d, shine, type Tag } from "./scene3d";

interface Flat { x: number; z: number }  // metres from the sector's middle
export interface Disc { key: string; name: string; x: number; y: number; z: number; colour: string; gates: (Flat & { to: string; accelerator: boolean })[]; stations: Flat[] }
export interface Road { key: string; way: WayPoint[] }
export interface ClusterSeen { sectors: Disc[]; roads: Road[] }

const kSpan = 60, kDisc = 7.5;  // the farthest sectors apart, and a sector's radius
export class ClusterScene extends Scene3d {
  private world = new Group();
  private started = false;
  private middle = 0;  // of the heights

  constructor(host: HTMLElement) {
    super(host, 600, 8);
    this.scene.add(this.world);
  }

  show({ sectors, roads }: ClusterSeen, selected: string) {
    this.free(this.world);
    const span = Math.max(1, ...sectors.flatMap((a) => sectors.map((b) => Math.hypot(a.x - b.x, a.y - b.y, a.z - b.z)))), k = (kSpan * 1000) / span;
    const middle = (axis: "x" | "z") => (Math.min(...sectors.map((s) => s[axis])) + Math.max(...sectors.map((s) => s[axis]))) / 2, mx = middle("x"), mz = middle("z");
    const line = (points: Vector3[], colour: string) => new LineLoop(new BufferGeometry().setFromPoints(points), new LineBasicMaterial({ color: css(colour) }));
    for (const r of [10, 20, 30, 40, 50]) this.world.add(line(new EllipseCurve(0, 0, r, r).getPoints(120).map((p) => new Vector3(p.x, 0, p.y)), "var(--border)"));
    const tags: Tag[] = [], names: Tag[] = [];
    for (const s of sectors) {
      const o = new Vector3(((s.x - mx) * k) / 1000, (s.y * k) / 1000, (-(s.z - mz) * k) / 1000), colour = css(s.colour), group = new Group();
      group.userData.key = s.key;
      group.position.copy(o);
      group.add(new Mesh(new CylinderGeometry(kDisc, kDisc, 0.25, 64), new MeshStandardMaterial({ color: colour, roughness: 0.7, transparent: true, opacity: 0.55 })));
      const edge = new Mesh(new TorusGeometry(kDisc, 0.12, 8, 80), shine(colour));
      edge.rotation.x = Math.PI / 2;
      group.add(edge);
      // true to scale within the sector, the farthest near the edge, as on the map
      const reach = Math.max(200_000, ...[...s.gates, ...s.stations].map((p) => Math.hypot(p.x, p.z))), inside = (p: Flat, y: number) => new Vector3((p.x * kDisc * 0.88) / reach, y, (-p.z * kDisc * 0.88) / reach);
      for (const g of s.gates) {
        const ring = new Mesh(new TorusGeometry(0.75, 0.14, 8, 28), shine(css(g.accelerator ? "var(--plan-accelerator)" : "var(--accent)")));
        ring.position.copy(inside(g, 1));
        if (g.x || g.z) ring.rotation.y = Math.atan2(ring.position.x, ring.position.z);
        group.add(ring);
        if (g.to) tags.push({ text: `\u2192 ${g.to}`, at: ring.position.clone().add(o).setY(o.y + 2), key: "", below: -6 });
      }
      for (const p of s.stations) {
        const box = new Mesh(new BoxGeometry(0.7, 0.9, 0.7), new MeshStandardMaterial({ color: css("#c9ced8"), roughness: 0.5 }));
        box.position.copy(inside(p, 0.6));
        group.add(box);
      }
      this.world.add(group);
      if (Math.abs(o.y) > 1) {  // (how high it lies)
        const down = new Line(new BufferGeometry().setFromPoints([o, o.clone().setY(0)]), new LineDashedMaterial({ color: css("var(--text-dim)"), dashSize: 1, gapSize: 1 }));
        down.computeLineDistances();
        this.world.add(down);
      }
      names.push({ text: s.name, at: o.clone().add(new Vector3(0, 0.4, kDisc + 0.8)), key: s.key });
    }
    for (const r of roads) {
      if (r.way.length < 2) continue;
      const chosen = r.key === selected, colour = css(chosen ? "var(--accent)" : "var(--plan-lane)"), group = new Group();
      const curve = curveOf(r.way.map((p) => ({ ...p, x: (p.x - mx) * k, y: p.y * k, z: (p.z - mz) * k, before: p.before * k, after: p.after * k })));
      group.userData.key = r.key;
      group.add(new Mesh(new TubeGeometry(curve, 120, chosen ? 0.35 : 0.22, 8), shine(colour, 0.95)), new Mesh(new TubeGeometry(curve, 120, 0.8, 10), shine(colour, 0.14)));
      this.world.add(group);
    }
    this.name([...names, ...tags]);
    const heights = sectors.map((s) => (s.y * k) / 1000);
    this.middle = (Math.min(0, ...heights) + Math.max(0, ...heights)) / 2;
    if (!this.started) {
      this.started = true;
      this.look();
    }
    this.draw();
  }

  look() {
    this.controls.target.set(0, this.middle, 0);
    this.camera.position.set(-8, this.middle + 56 + Math.abs(this.middle), 74 + Math.abs(this.middle));
    this.controls.update();
    this.draw();
  }
  protected solid() {
    return [this.world];
  }
  protected clear() {
    this.free(this.world);
  }
}
