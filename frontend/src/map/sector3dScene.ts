// A sector as a picture in 3D, to look round in: what stands in it is drawn far larger than it is, else one would see nothing. Kilometres,
// north away from the viewer. It changes nothing; a click chooses, as in the view from above (SectorView.tsx)
import {
  BoxGeometry, BufferGeometry, CanvasTexture, CircleGeometry, Color, CubicBezierCurve3, CurvePath, DirectionalLight, DoubleSide, EllipseCurve, Group, HemisphereLight,
  IcosahedronGeometry, InstancedMesh, Line, LineBasicMaterial, LineDashedMaterial, LineLoop, Mesh, MeshBasicMaterial, MeshStandardMaterial, Object3D, PerspectiveCamera, Points, PointsMaterial,
  Raycaster, Scene, Shape, ShapeGeometry, TorusGeometry, TubeGeometry, Vector2, Vector3, WebGLRenderer, type Material,
} from "three";
import { OrbitControls } from "three/addons/controls/OrbitControls.js";
import { wheelZoomsAlways } from "../orbitWheel";
import type { WayPoint } from "./course";

export interface Seen {
  key: string;
  kind: "gate" | "accelerator" | "highway" | "station" | "field" | "road";
  x: number; y: number; z: number;
  yaw?: number;      // of a gate
  leaves?: boolean;  // of a superhighway's end: ships leave there
  label: string;
  colour: string;    // CSS
  radius?: number;   // of a field
  way?: WayPoint[];  // a belt's from its place, a road's from the sector's middle
  rock?: boolean;    // of a field: solid
}

const mostRocks = 1500, mostPuffs = 600;  // of one field: only an impression of it, whatever its size
const kSize: Partial<Record<Seen["kind"], number>> = { gate: 0.02, accelerator: 0.02, highway: 0.016, station: 0.014 };  // of the distance to the viewer
const css = (colour: string) => new Color(colour.startsWith("var(") ? getComputedStyle(document.documentElement).getPropertyValue(colour.slice(4, -1)).trim() || "gray" : colour);
const at = (x: number, y: number, z: number) => new Vector3(x / 1000, y / 1000, -z / 1000);
const metal = (colour: string, rough = 0.5) => new MeshStandardMaterial({ color: css(colour), roughness: rough, metalness: rough < 0.9 ? 0.35 : 0, flatShading: rough >= 0.9 });
const shine = (colour: Color, opacity = 1) => new MeshBasicMaterial({ color: colour, transparent: opacity < 1, opacity, depthWrite: opacity >= 1, side: DoubleSide });

export function curveOf(way: WayPoint[], from = { x: 0, y: 0, z: 0 }) {
  const path = new CurvePath<Vector3>();
  const point = (p: WayPoint, far: number) => at(from.x + p.x + far * p.tx, from.y + p.y + far * p.ty, from.z + p.z + far * p.tz);
  way.slice(1).forEach((b, i) => path.add(new CubicBezierCurve3(point(way[i], 0), point(way[i], way[i].after), point(b, -b.before), point(b, 0))));
  return path;
}
// the same places each time: a field must not flicker while something else is edited
function chance(text: string) {
  let seed = 7;
  for (const c of text) seed = (seed * 31 + c.charCodeAt(0)) % 2147483647;
  return () => (seed = (seed * 16807) % 2147483647) / 2147483647;
}

export class SectorScene {
  onPick?: (key: string) => void;
  onLost?: () => void;
  private renderer = new WebGLRenderer({ antialias: true });
  private camera = new PerspectiveCamera(42, 1, 1, 8000);
  private controls: OrbitControls;
  private scene = new Scene();
  private parts = new Map<string, { group: Group; seen: string; body?: Object3D }>();
  private rings = new Group();
  private tags: { element: HTMLElement; at: Vector3; key: string }[] = [];
  private labels = document.createElement("div");
  private frame = 0;
  private far = 0;
  private gone = false;
  private puff = this.softDot();
  private watch = new ResizeObserver(() => this.draw());
  private pressed: { x: number; y: number } | null = null;

  constructor(private host: HTMLElement) {
    this.renderer.setPixelRatio(Math.min(window.devicePixelRatio, 2));
    this.scene.background = css("var(--view)");
    this.scene.add(new HemisphereLight(0xcfe0ff, 0x1a1c22, 1.6), this.rings);
    const sun = new DirectionalLight(0xfff2dd, 2.6);
    sun.position.set(3, 5, 2);
    this.scene.add(sun);
    this.labels.className = "plan-3d-tags";
    host.append(this.renderer.domElement, this.labels);
    const el = this.renderer.domElement;
    this.controls = new OrbitControls(this.camera, el);
    this.controls.maxPolarAngle = 1.55;  // (not from below)
    this.controls.minDistance = 5;
    this.controls.maxDistance = 4000;
    wheelZoomsAlways(this.controls);
    this.controls.addEventListener("change", this.draw);
    el.addEventListener("pointerdown", (e) => (this.pressed = { x: e.clientX, y: e.clientY }));
    el.addEventListener("pointerup", this.click);
    el.addEventListener("webglcontextlost", () => !this.gone && this.onLost?.());
    this.watch.observe(host);
  }

  // what is there now: only what changed is built anew
  show(list: Seen[], selected: string) {
    const keep = new Set(list.map((s) => s.key));
    for (const [key, p] of this.parts) if (!keep.has(key)) this.drop(key, p.group);
    for (const s of list) {
      const seen = JSON.stringify(s), old = this.parts.get(s.key);
      if (old?.seen === seen) continue;
      if (old) this.drop(s.key, old.group);
      const group = new Group();
      const body = this.build(s, group);
      group.userData = { key: s.key, kind: s.kind };
      this.scene.add(group);
      this.parts.set(s.key, { group, seen, body });
    }
    const far = Math.max(60, ...list.filter((s) => s.kind !== "field" && s.kind !== "road").map((s) => Math.hypot(s.x, s.z) / 1000));
    if (!this.far || far > this.far * 1.4) {
      const first = !this.far;
      this.far = far;
      this.circles(far);
      if (first) this.look(false);
    }
    // names: the chosen one first, so that none hides it, then ways, stations, fields and distances
    const order = (s: Seen) => (s.key === selected ? 0 : s.kind === "station" ? 2 : s.kind === "field" ? 3 : 1);
    this.labels.replaceChildren();
    this.tags = [];
    for (const s of [...list].sort((a, b) => order(a) - order(b))) if (s.label && !(s.kind === "field" && (s.way?.length ?? 0) > 1 && s.key !== selected)) this.tag(s.label, at(s.x, s.y, s.z), s.key, s.key === selected);
    for (const r of this.rings.children) this.tag(`${r.userData.km as number} km`, new Vector3(0, 0, -(r.userData.km as number)), "", false);
    this.draw();
  }

  look(above: boolean) {
    const d = this.far;
    this.controls.target.set(0, 0, 0);
    if (above) this.camera.position.set(0, d * 2.9, 0.01);
    else this.camera.position.set(d * 0.5, d * 1.05, d * 1.95);
    this.controls.update();
    this.draw();
  }

  dispose() {
    this.gone = true;
    cancelAnimationFrame(this.frame);
    this.watch.disconnect();
    for (const [key, p] of this.parts) this.drop(key, p.group);
    this.free(this.rings);
    this.puff.dispose();
    this.controls.dispose();
    this.renderer.dispose();
    this.renderer.forceContextLoss();
    this.renderer.domElement.remove();
    this.labels.remove();
  }

  private free(group: Group) {
    group.traverse((o) => {
      const m = o as Mesh;
      m.geometry?.dispose();
      for (const x of m.material ? ([] as Material[]).concat(m.material) : []) x.dispose();
      if (o instanceof InstancedMesh) o.dispose();
    });
    group.clear();
  }
  private drop(key: string, group: Group) {
    this.scene.remove(group);
    this.free(group);
    this.parts.delete(key);
  }

  private circles(far: number) {
    this.free(this.rings);
    const step = far > 150 ? 50 : 25;
    for (let km = step; km <= far * 1.35; km += step) {
      const ring = new LineLoop(new BufferGeometry().setFromPoints(new EllipseCurve(0, 0, km, km).getPoints(120).map((p) => new Vector3(p.x, 0, p.y))), new LineBasicMaterial({ color: css("var(--border)") }));
      ring.userData.km = km;
      this.rings.add(ring);
    }
  }

  // what stands somewhere; gives back the part that keeps its size on the screen
  private build(s: Seen, group: Group): Object3D | undefined {
    if (s.kind === "field") return void this.field(s, group);
    if (s.kind === "road") {
      if (!s.way || s.way.length < 2) return;
      group.add(new Mesh(new TubeGeometry(curveOf(s.way), 120, 0.4, 6), shine(css(s.colour), 0.85)));
      return;
    }
    const body = s.kind === "station" ? this.station() : s.kind === "highway" ? this.mouth(css(s.colour)) : this.gate(css(s.colour), s.kind === "accelerator");
    body.position.copy(at(s.x, s.y, s.z));
    if (s.yaw !== undefined) body.rotation.y = Math.PI - (s.yaw * Math.PI) / 180;
    else if (s.kind === "highway" && (s.x || s.z)) body.lookAt(body.position.clone().multiplyScalar(s.leaves ? 2 : 0).setY(body.position.y));
    group.add(body);
    if (Math.abs(s.y) > 500) {  // (how high it lies)
      const line = new Line(new BufferGeometry().setFromPoints([body.position, body.position.clone().setY(0)]), new LineDashedMaterial({ color: css("var(--text-dim)"), dashSize: 2, gapSize: 2 }));
      line.computeLineDistances();
      group.add(line);
    }
    return body;
  }
  private gate(colour: Color, accelerator: boolean) {
    const g = new Group();
    const ring = (r: number, thick: number, m: Material, z = 0) => {
      const o = new Mesh(new TorusGeometry(r, thick, 10, 48), m);
      o.position.z = z;
      g.add(o);
    };
    ring(1, accelerator ? 0.09 : 0.14, metal("#8d95a3"));
    ring(accelerator ? 0.9 : 0.86, 0.035, shine(colour));
    if (accelerator) for (const z of [-0.45, 0.45]) ring(0.8, 0.05, metal("#8d95a3"), z);
    else {
      g.add(new Mesh(new CircleGeometry(0.85, 48), shine(colour, 0.22)));
      for (let i = 0; i < 6; ++i) {
        const block = new Mesh(new BoxGeometry(0.3, 0.22, 0.42), metal("#6d7584")), a = (i * Math.PI) / 3;
        block.position.set(Math.cos(a) * 1.08, Math.sin(a) * 1.08, 0);
        block.rotation.z = a;
        g.add(block);
      }
    }
    // where ships come out
    const arrow = new Shape([[-0.16, 0], [-0.16, 1.5], [-0.42, 1.5], [0, 2.2], [0.42, 1.5], [0.16, 1.5], [0.16, 0]].map(([x, y]) => new Vector2(x, y)));
    const pointer = new Mesh(new ShapeGeometry(arrow), shine(colour, 0.95));
    pointer.rotation.x = Math.PI / 2;
    pointer.position.z = 0.2;
    g.add(pointer);
    return g;
  }
  private mouth(colour: Color) {
    const g = new Group();
    for (const [z, r] of [[-0.5, 0.8], [0, 0.64], [0.5, 0.48]])
      for (const [thick, size, m] of [[0.07, r, metal("#8aa4bd")], [0.03, r * 0.9, shine(colour)]] as const) {
        const o = new Mesh(new TorusGeometry(size, thick, 6, 6), m);
        o.position.z = z;
        g.add(o);
      }
    return g;
  }
  private station() {
    const g = new Group();
    for (const [x, y, z, a, b, c] of [[0, 0, 0, 0.5, 1.5, 0.5], [0.7, 0.1, 0, 0.8, 0.4, 0.45], [-0.6, -0.25, 0.1, 0.7, 0.35, 0.5], [0, 0.2, 0.65, 0.4, 0.5, 0.8], [0.05, -0.3, -0.6, 0.35, 0.35, 0.7]]) {
      const box = new Mesh(new BoxGeometry(a, b, c), metal("#c9ced8"));
      box.position.set(x, y, z);
      g.add(box);
    }
    return g;
  }
  private field(s: Seen, group: Group) {
    const next = chance(s.key), r = (s.radius ?? 0) / 1000, wide = r > 100, belt = (s.way?.length ?? 0) > 1, points: Vector3[] = [];
    const ball = (size: number) => {
      const v = new Vector3();
      do v.set(next() * 2 - 1, next() * 2 - 1, next() * 2 - 1);
      while (v.lengthSq() > 1);
      return v.multiplyScalar(size);
    };
    if (belt) {
      const curve = curveOf(s.way!, s), n = Math.min(mostRocks, Math.round(curve.getLength() * 5));
      for (let i = 0; i < n; ++i) points.push(curve.getPointAt(next()).add(ball(r * 0.8)));
    } else {
      const middle = at(s.x, s.y, s.z), n = Math.min(500, 60 + r * 4);
      for (let i = 0; i < n; ++i) {
        const v = ball(r);
        if (wide) v.y *= 0.12;  // (what fills a sector is flat, and would hide everything)
        points.push(v.add(middle));
      }
    }
    const colour = css(s.colour);
    if (s.rock) {
      const rocks = new InstancedMesh(new IcosahedronGeometry(1, 0), new MeshStandardMaterial({ color: colour, roughness: 0.95, flatShading: true }), points.length), o = new Object3D();
      points.forEach((p, i) => {
        o.position.copy(p);
        o.rotation.set(next() * 6, next() * 6, 0);
        o.scale.setScalar((belt || wide ? 0.8 : 0.5) * (0.4 + next() * next() * 1.6));
        o.updateMatrix();
        rocks.setMatrixAt(i, o.matrix);
      });
      rocks.computeBoundingSphere();
      group.add(rocks);
    }
    const size = belt ? r * 2.2 : wide ? 45 : r * 0.9;
    group.add(new Points(new BufferGeometry().setFromPoints(points.slice(0, belt ? mostPuffs : 160)), new PointsMaterial({ color: colour, size, map: this.puff, transparent: true, opacity: s.rock ? 0.06 : 0.13, depthWrite: false })));
  }
  private softDot() {
    const c = document.createElement("canvas"), n = (c.width = c.height = 64), g = c.getContext("2d")!, fade = g.createRadialGradient(32, 32, 0, 32, 32, 32);
    fade.addColorStop(0, "white");
    fade.addColorStop(1, "transparent");
    g.fillStyle = fade;
    g.fillRect(0, 0, n, n);
    return new CanvasTexture(c);
  }

  private tag(text: string, where: Vector3, key: string, chosen: boolean) {
    const element = document.createElement(key ? "button" : "span");
    element.className = !key ? "plan-3d-far" : chosen ? "plan-3d-chosen" : "";
    element.textContent = text;
    if (key) element.addEventListener("click", () => this.onPick?.(key)), (element.dataset.tag = key);
    this.labels.appendChild(element);
    this.tags.push({ element, at: where, key });
  }
  private click = (e: PointerEvent) => {
    const from = this.pressed;
    this.pressed = null;
    if (!from || e.button !== 0 || Math.hypot(e.clientX - from.x, e.clientY - from.y) > 4) return;
    const b = this.renderer.domElement.getBoundingClientRect(), ray = new Raycaster();
    ray.params.Points.threshold = 0;
    ray.setFromCamera(new Vector2(((e.clientX - b.x) / b.width) * 2 - 1, 1 - ((e.clientY - b.y) / b.height) * 2), this.camera);
    const hit = ray.intersectObjects([...this.parts.values()].map((p) => p.group), true).find((h) => !(h.object instanceof Points));
    let o: Object3D | null = hit?.object ?? null;
    while (o && !o.userData.key) o = o.parent;
    this.onPick?.((o?.userData.key as string) ?? "");
  };

  private draw = () => {
    this.frame ||= requestAnimationFrame(() => this.render());
  };
  private render() {
    this.frame = 0;
    const w = this.host.clientWidth, h = this.host.clientHeight;
    if (!w || !h || this.gone) return;
    const size = this.renderer.getSize(new Vector2());
    if (size.x !== w || size.y !== h) this.renderer.setSize(w, h);
    this.camera.aspect = w / h;
    this.camera.updateProjectionMatrix();
    for (const { group, body } of this.parts.values()) {
      if (!body) continue;
      const kind = group.userData.kind as Seen["kind"];
      body.scale.setScalar(Math.max(1.2, this.camera.position.distanceTo(body.position) * (kSize[kind] ?? 0.018)));
    }
    this.renderer.render(this.scene, this.camera);
    const taken: { x: number; y: number; wide: number }[] = [], p = new Vector3();
    for (const { element, at: where, key } of this.tags) {
      p.copy(where).project(this.camera);
      const x = ((p.x + 1) / 2) * w, y = ((1 - p.y) / 2) * h + (key ? 20 : 0), wide = element.textContent!.length * 7;
      const free = p.z < 1 && !taken.some((o) => Math.abs(o.x - x) < (o.wide + wide) / 2 && Math.abs(o.y - y) < 16);
      element.hidden = !free;
      if (!free) continue;
      taken.push({ x, y, wide });
      element.style.transform = `translate(${x}px, ${y}px) translate(-50%, -50%)`;
    }
  }
}
