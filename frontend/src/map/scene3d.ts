// What the map's pictures in 3D share (a sector, a cluster, the galaxy): the camera, names over the picture, clicks, and drawing only when
// something changed. North lies away from the viewer
import {
  CanvasTexture, Color, CubicBezierCurve3, CurvePath, DirectionalLight, DoubleSide, Group, HemisphereLight, InstancedMesh, Mesh, MeshBasicMaterial, PerspectiveCamera, Points, Raycaster, Scene, Vector2, Vector3,
  WebGLRenderer, type Material, type Object3D,
} from "three";
import { OrbitControls } from "three/addons/controls/OrbitControls.js";
import { wheelZoomsAlways } from "../orbitWheel";
import type { WayPoint } from "./course";

// a colour or a token of the page; three does not read "rgb(1 2 3)"
export function css(colour: string): Color {
  const text = colour.startsWith("var(") ? getComputedStyle(document.documentElement).getPropertyValue(colour.slice(4, -1)).trim() || "gray" : colour;
  return new Color(text.replace(/^rgb\((\d+) (\d+) (\d+)\)$/, "rgb($1,$2,$3)"));
}
export const shine = (colour: Color, opacity = 1) => new MeshBasicMaterial({ color: colour, transparent: opacity < 1, opacity, depthWrite: opacity >= 1, side: DoubleSide });

// metres to kilometres
export const at = (x: number, y: number, z: number) => new Vector3(x / 1000, y / 1000, -z / 1000);
export function curveOf(way: WayPoint[], from = { x: 0, y: 0, z: 0 }) {
  const path = new CurvePath<Vector3>();
  const point = (p: WayPoint, far: number) => at(from.x + p.x + far * p.tx, from.y + p.y + far * p.ty, from.z + p.z + far * p.tz);
  way.slice(1).forEach((b, i) => path.add(new CubicBezierCurve3(point(way[i], 0), point(way[i], way[i].after), point(b, -b.before), point(b, 0))));
  return path;
}

export interface Tag { text: string; at: Vector3; key: string; look?: string; below?: number }  // key "": only to read; below: pixels

export abstract class Scene3d {
  onPick?: (key: string) => void;
  onOpen?: (key: string) => void;  // a second click on the same thing
  onLost?: () => void;
  protected camera: PerspectiveCamera;
  protected controls: OrbitControls;
  protected scene = new Scene();
  private renderer = new WebGLRenderer({ antialias: true });
  private tags: { element: HTMLElement; at: Vector3; below: number }[] = [];
  private labels = document.createElement("div");
  private frame = 0;
  private gone = false;
  private watch = new ResizeObserver(() => this.draw());
  private pressed: { x: number; y: number } | null = null;
  private last = { key: "", when: 0 };

  constructor(private host: HTMLElement, far: number, nearest: number) {
    this.renderer.setPixelRatio(Math.min(window.devicePixelRatio, 2));
    this.camera = new PerspectiveCamera(42, 1, 1, far * 2);
    this.scene.background = css("var(--view)");
    this.scene.add(new HemisphereLight(0xcfe0ff, 0x1a1c22, 1.6));
    const sun = new DirectionalLight(0xfff2dd, 2.6);
    sun.position.set(3, 5, 2);
    this.scene.add(sun);
    this.labels.className = "plan-3d-tags";
    host.append(this.renderer.domElement, this.labels);
    const el = this.renderer.domElement;
    this.controls = new OrbitControls(this.camera, el);
    this.controls.maxPolarAngle = 1.55;  // (not from below)
    this.controls.minDistance = nearest;
    this.controls.maxDistance = far;
    wheelZoomsAlways(this.controls);
    this.controls.addEventListener("change", this.draw);
    el.addEventListener("pointerdown", (e) => (this.pressed = { x: e.clientX, y: e.clientY }));
    el.addEventListener("pointerup", this.click);
    el.addEventListener("webglcontextlost", () => !this.gone && this.onLost?.());
    this.watch.observe(host);
  }

  abstract look(): void;                       // all of it
  protected abstract solid(): Object3D[];      // what a click can meet; userData.key says what it is
  protected abstract clear(): void;            // frees what it built
  protected beforeDraw(): void {}
  // how far away `wide` to both sides of the middle fits into the picture
  protected distanceFor(wide: number) {
    return wide / (Math.tan((this.camera.fov * Math.PI) / 360) * Math.min(1.6, this.host.clientWidth / Math.max(1, this.host.clientHeight) || 1));
  }

  dispose() {
    this.gone = true;
    cancelAnimationFrame(this.frame);
    this.watch.disconnect();
    this.clear();
    this.controls.dispose();
    this.renderer.dispose();
    this.renderer.forceContextLoss();
    this.renderer.domElement.remove();
    this.labels.remove();
  }

  protected free(group: Group) {
    group.traverse((o) => {
      const m = o as Mesh;
      m.geometry?.dispose();
      for (const x of m.material ? ([] as Material[]).concat(m.material) : []) x.dispose();
      if (o instanceof InstancedMesh) o.dispose();
    });
    group.clear();
  }
  protected softDot() {
    const c = document.createElement("canvas"), n = (c.width = c.height = 64), g = c.getContext("2d")!, fade = g.createRadialGradient(32, 32, 0, 32, 32, 32);
    fade.addColorStop(0, "white");
    fade.addColorStop(1, "transparent");
    g.fillStyle = fade;
    g.fillRect(0, 0, n, n);
    return new CanvasTexture(c);
  }

  // the names; where two would touch, the earlier one stays
  protected name(tags: Tag[]) {
    this.tags = tags.map((tag) => {
      const element = document.createElement(tag.key ? "button" : "span");
      element.className = tag.look ?? "";
      element.textContent = tag.text;
      if (tag.key) element.addEventListener("click", () => this.picked(tag.key)), (element.dataset.tag = tag.key);
      return { element, at: tag.at, below: tag.below ?? 0 };
    });
    this.labels.replaceChildren(...this.tags.map((x) => x.element));
  }

  // (told apart by time: the first click may build everything anew, and the browser then sees no double-click)
  private picked(key: string) {
    const again = key !== "" && key === this.last.key && performance.now() - this.last.when < 450;
    this.last = { key: again ? "" : key, when: performance.now() };
    if (again && this.onOpen) this.onOpen(key);
    else this.onPick?.(key);
  }
  private click = (e: PointerEvent) => {
    const from = this.pressed;
    this.pressed = null;
    if (!from || e.button !== 0 || Math.hypot(e.clientX - from.x, e.clientY - from.y) > 4) return;
    const b = this.renderer.domElement.getBoundingClientRect(), ray = new Raycaster();
    ray.params.Points.threshold = 0;
    ray.setFromCamera(new Vector2(((e.clientX - b.x) / b.width) * 2 - 1, 1 - ((e.clientY - b.y) / b.height) * 2), this.camera);
    const hit = ray.intersectObjects(this.solid(), true).find((h) => !(h.object instanceof Points));
    let o: Object3D | null = hit?.object ?? null;
    while (o && !o.userData.key) o = o.parent;
    this.picked((o?.userData.key as string) ?? "");
  };

  protected draw = () => {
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
    this.beforeDraw();
    this.renderer.render(this.scene, this.camera);
    const taken: { x: number; y: number; wide: number }[] = [], p = new Vector3();
    for (const { element, at: where, below } of this.tags) {
      p.copy(where).project(this.camera);
      const x = ((p.x + 1) / 2) * w, y = ((1 - p.y) / 2) * h + below, wide = element.textContent!.length * 7;
      const free = p.z < 1 && !taken.some((o) => Math.abs(o.x - x) < (o.wide + wide) / 2 && Math.abs(o.y - y) < 16);
      element.hidden = !free;
      if (!free) continue;
      taken.push({ x, y, wide });
      element.style.transform = `translate(${x}px, ${y}px) translate(-50%, -50%)`;
    }
  }
}
