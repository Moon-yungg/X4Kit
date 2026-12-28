// The 3D view of a ship import: the fitted model with real pictures, the template beside it or over it, and the
// connection points, one of which can be dragged with a gizmo. Space is glTF's as the host sends it: the game's x
// mirrored (host ship.preview / ship.template), so points arrive and leave in game space and are mirrored here.
import {
  Box3, BoxGeometry, Color, ConeGeometry, DirectionalLight, EdgesGeometry, GridHelper, Group, HemisphereLight, LineBasicMaterial, LineSegments, Matrix4, Mesh, MeshBasicMaterial, MeshStandardMaterial, NeutralToneMapping, PerspectiveCamera,
  PMREMGenerator, Quaternion, Scene, SphereGeometry, Sphere, Texture, Vector3, WebGLRenderer, type Object3D,
} from "three";
import { OrbitControls } from "three/addons/controls/OrbitControls.js";
import { FreeFlight } from "../freeFlight";
import { wheelZoomsAlways } from "../orbitWheel";
import { TransformControls } from "three/addons/controls/TransformControls.js";
import { RoomEnvironment } from "three/addons/environments/RoomEnvironment.js";
import { GLTFLoader } from "three/addons/loaders/GLTFLoader.js";
import { bytes } from "../gameMaterials";

export interface ShipPoint {
  name: string;
  kind: string;  // engine, weapon, turret, shield, dock, cockpit, camera, exhaust, storage, snap, muzzle, joint, other
  tags: string;
  partner: string;
  position: [number, number, number];  // game space
  rotation: [number, number, number, number];
}

// room a template needs free: a landing place, the way to it, a building place, someone's place, the pilot's eye
export interface ShipZone {
  kind: "pad" | "approach" | "bay" | "person" | "eye" | "opening";
  name: string;
  position: [number, number, number];  // game space
  rotation: [number, number, number, number];
  bounds: { min: [number, number, number]; max: [number, number, number] };
}

// a moving part of the modder's own and its way: what its shape is moved by at even steps, in game space, before its parent's
export interface OwnWay {
  part: string;
  object: string;
  clip: string;
  when: string;
  seconds: number;  // one way; "always": once round
  parent: string;
  way: number[][];  // x y z, then the rotation x y z w
}

const token = (name: string, fallback = "gray") => new Color(getComputedStyle(document.documentElement).getPropertyValue(name).trim() || fallback);
// kinds of points that look somewhere
const directed = new Set(["snap", "engine", "weapon", "turret", "shield", "dock"]);
const kindColour = (kind: string) => token(`--ship-point-${kind}`, "#888");

function free(root: Object3D) {
  root.traverse((o) => {
    const mesh = o as Mesh;
    if (!mesh.isMesh) return;
    mesh.geometry.dispose();
    for (const m of [mesh.material].flat() as MeshStandardMaterial[]) {
      for (const v of Object.values(m)) if (v instanceof Texture) v.dispose();
      m.dispose();
    }
  });
}

async function load(glb: string): Promise<Object3D> {
  const gltf = await new GLTFLoader().parseAsync(bytes(glb), "");
  return gltf.scene;
}

export class ShipStage {
  private renderer = new WebGLRenderer({ antialias: true, preserveDrawingBuffer: true });
  private scene = new Scene();
  private camera = new PerspectiveCamera(35, 1, 0.1, 20000);
  private orbit: OrbitControls;
  private flight: FreeFlight;
  private bounds = new Sphere(new Vector3(), 1);
  private gizmo: TransformControls;
  private environment;
  private resize: ResizeObserver;
  private frame = 0;
  private framed = false;
  private model: Object3D | null = null;
  private template: Object3D | null = null;
  private floor: GridHelper | null = null;
  private kept: Object3D | null = null;  // what stays of the template, where it stands in the game
  private ownKept = false;  // its shapes are its own, not the template's
  private keeps: (part: string) => boolean = () => true;
  private zones = new Group();
  private markers = new Group();
  private byName = new Map<string, Mesh>();
  private selected = "";
  private beside = true;
  private turned: number[] = [0, 0, 0, 0, 0, 0, 1];
  private stay = false;  // the points belong to the template and are not dragged
  onMove: ((name: string, position: [number, number, number]) => void) | null = null;
  onSelect: ((name: string) => void) | null = null;

  constructor(private host: HTMLElement) {
    this.renderer.setPixelRatio(window.devicePixelRatio);
    this.renderer.toneMapping = NeutralToneMapping;
    this.scene.background = token("--model-background");
    const maker = new PMREMGenerator(this.renderer);
    this.environment = maker.fromScene(new RoomEnvironment(), 0.04);
    maker.dispose();
    this.scene.environment = this.environment.texture;
    this.scene.environmentIntensity = 0.55;
    this.scene.add(new HemisphereLight(token("--model-sky"), token("--model-ground"), 0.5));
    const key = new DirectionalLight(token("--model-light", "white"), 1.8);
    key.position.set(-0.9, 1.1, 0.7);
    this.camera.add(key, key.target);
    this.zones.scale.x = -1;  // (made in game space)
    this.scene.add(this.camera, this.markers, this.zones);
    host.appendChild(this.renderer.domElement);
    this.orbit = new OrbitControls(this.camera, this.renderer.domElement);
    wheelZoomsAlways(this.orbit);
    this.flight = new FreeFlight(this.orbit, { radius: () => this.bounds.radius, center: () => this.bounds.center });
    this.orbit.addEventListener("change", this.draw);
    this.gizmo = new TransformControls(this.camera, this.renderer.domElement);
    this.gizmo.addEventListener("change", this.draw);
    this.gizmo.addEventListener("dragging-changed", (e) => {
      this.orbit.enabled = !(e as unknown as { value: boolean }).value;
      if (!(e as unknown as { value: boolean }).value && this.selected) {
        const m = this.byName.get(this.selected);
        if (m) this.onMove?.(this.selected, [-m.position.x, m.position.y, m.position.z]);
      }
    });
    this.scene.add(this.gizmo.getHelper());
    this.renderer.domElement.addEventListener("pointerdown", this.pick);
    this.resize = new ResizeObserver(this.layout);
    this.resize.observe(host);
    this.layout();
  }

  private layout = () => {
    const w = Math.max(1, this.host.clientWidth), h = Math.max(1, this.host.clientHeight);
    this.renderer.setSize(w, h);
    this.camera.aspect = w / h;
    this.camera.updateProjectionMatrix();
    this.draw();
  };
  private draw = () => {
    if (!this.frame) this.frame = requestAnimationFrame(() => {
      this.frame = 0;
      this.renderer.render(this.scene, this.camera);
    });
  };

  // a click on a marker chooses it (the gizmo's own handles come first)
  private pick = (e: PointerEvent) => {
    if ((this.gizmo as unknown as { dragging: boolean }).dragging || (this.gizmo as unknown as { axis: string | null }).axis) return;
    const r = this.renderer.domElement.getBoundingClientRect();
    const x = ((e.clientX - r.left) / r.width) * 2 - 1, y = -((e.clientY - r.top) / r.height) * 2 + 1;
    let best = "", bestD = 0.04;
    for (const [name, m] of this.byName) {
      const p = m.getWorldPosition(new Vector3()).project(this.camera);
      const d = Math.hypot(p.x - x, p.y - y);
      if (p.z < 1 && d < bestD) best = name, bestD = d;
    }
    if (best) this.onSelect?.(best);
  };

  private place() {
    const subject = this.model ?? this.template;  // (a pad nobody sees has no model: the game's stands there as a shadow)
    if (!subject) return;
    if (this.template) {  // (first: it may be the subject itself)
      this.template.position.set(-this.turned[0], this.turned[1], this.turned[2]);
      this.template.quaternion.set(this.turned[3], -this.turned[4], -this.turned[5], this.turned[6]);
      this.template.updateMatrixWorld(true);
    }
    const box = new Box3().setFromObject(subject), size = box.getSize(new Vector3()), mid = box.getCenter(new Vector3());
    if (this.template) {
      const beside = this.beside && !!this.model;
      if (beside) {
        const tb = new Box3().setFromObject(this.template);
        this.template.position.x += box.min.x - tb.max.x - Math.max(size.x, size.z) * 0.15;  // to the model's right, seen from the front
        this.template.updateMatrixWorld(true);
      }
      this.template.traverse((o) => {
        const mesh = o as Mesh;
        if (!mesh.isMesh) return;
        for (const m of [mesh.material].flat() as MeshStandardMaterial[]) {
          m.transparent = !beside;
          m.opacity = beside ? 1 : 0.25;
          m.depthWrite = beside;
          m.needsUpdate = true;
        }
      });
    }
    if (this.floor) {
      this.scene.remove(this.floor);
      this.floor.dispose();
    }
    const span = Math.max(size.x, size.z) * (this.template && this.beside ? 3 : 1.6);
    this.floor = new GridHelper(span, 20, token("--model-grid-axis"), token("--model-grid"));
    this.floor.position.set(mid.x, box.min.y, mid.z);
    this.scene.add(this.floor);
    if (!this.framed) {
      const all = new Box3().setFromObject(subject);
      if (this.template) all.union(new Box3().setFromObject(this.template));
      const s = all.getSize(new Vector3()), c = all.getCenter(new Vector3());
      all.getBoundingSphere(this.bounds);
      const away = Math.max(s.x, s.y, s.z) * 1.4;
      this.orbit.target.copy(c);
      this.camera.position.set(c.x - away * 0.6, c.y + away * 0.45, c.z + away * 0.75);
      this.camera.near = Math.max(0.05, away / 2000);
      this.camera.far = away * 20;
      this.camera.updateProjectionMatrix();
      this.framed = !!this.model;  // (else again with the model)
    }
    this.orbit.update();
    this.draw();
  }

  // a picture that was asked for later may be read sooner: only the last one of each kind counts
  private asked = { model: 0, template: 0, kept: 0 };
  private async latest(kind: "model" | "template" | "kept", glb: string): Promise<Object3D | null> {
    const mine = ++this.asked[kind], next = await load(glb);
    if (mine === this.asked[kind]) return next;
    free(next);
    return null;
  }

  // ---- moving parts of the modder's own ----
  private own: OwnWay[] = [];
  private ownNodes = new Map<string, Object3D>();
  private playing = false;
  private began = 0;
  private tick = 0;

  // for the model shown next
  setOwn(own: OwnWay[]) {
    this.own = own;
  }
  play(on: boolean) {
    if (on === this.playing) return;
    this.playing = on;
    this.began = performance.now();
    cancelAnimationFrame(this.tick);
    if (on) this.tick = requestAnimationFrame(this.step);
    else this.pose(null);
  }
  private step = () => {
    this.pose((performance.now() - this.began) / 1000);
    this.tick = requestAnimationFrame(this.step);
  };
  // seconds since it began; null: in flight. There, a rest, back again and a rest; what always moves goes on and on
  private pose(time: number | null) {
    const rest = 0.7;
    for (const p of this.own) {
      const node = this.ownNodes.get(p.part);
      if (!node || !p.way.length) continue;
      let at = 0;
      if (time !== null && p.when === "always") at = (time % p.seconds) / p.seconds;
      else if (time !== null) {
        const s = time % (2 * (p.seconds + rest));
        at = Math.min(1, s < p.seconds + rest ? s / p.seconds : Math.max(0, 1 - (s - p.seconds - rest) / p.seconds));
      }
      const x = at * (p.way.length - 1), i = Math.min(p.way.length - 1, Math.floor(x)), a = p.way[i], b = p.way[Math.min(p.way.length - 1, i + 1)];
      const from = new Quaternion(a[3], -a[4], -a[5], a[6]).slerp(new Quaternion(b[3], -b[4], -b[5], b[6]), x - i);  // (game space mirrored in x)
      const place = new Vector3(-a[0], a[1], a[2]).lerp(new Vector3(-b[0], b[1], b[2]), x - i);
      node.matrixAutoUpdate = false;
      node.matrix.copy(new Matrix4().compose(place, from, new Vector3(1, 1, 1)));
      node.matrixWorldNeedsUpdate = true;
    }
    this.draw();
  }
  private linkOwn(model: Object3D) {
    this.ownNodes.clear();
    model.traverse((o) => {
      const name = String(o.userData.name ?? o.name);
      if (name.startsWith("part:")) this.ownNodes.set(name.slice(5), o);
    });
    for (const p of this.own) {
      const above = this.ownNodes.get(p.parent), node = this.ownNodes.get(p.part);
      if (above && node) above.add(node);
    }
    this.pose(null);
    model.updateMatrixWorld(true);
  }

  async showModel(glb: string | null) {
    const next = glb ? await this.latest("model", glb) : (++this.asked.model, null);
    if (glb && !next) return;
    if (this.model) {
      this.scene.remove(this.model);
      free(this.model);
    }
    this.model = next;
    if (next) this.scene.add(next), this.linkOwn(next);
    else this.framed = false;
    this.place();
  }
  async showTemplate(glb: string | null) {
    ++this.asked.template;
    this.dropKept();
    if (this.template) {
      this.scene.remove(this.template);
      free(this.template);
      this.template = null;
    }
    if (glb) {
      const next = await this.latest("template", glb);
      if (!next) return;
      this.template = next;
      this.scene.add(this.template);
      this.framed = false;  // (a new template: both in sight again)
    }
    this.place();
  }
  // a landing place taken out of a pad with several: the shadow of the pad stands so that this one fits (x, y, z and a quaternion, game space)
  turnTemplate(to: number[] = [0, 0, 0, 0, 0, 0, 1]) {
    if (to.join() === this.turned.join()) return;
    this.turned = to;
    this.framed = false;
    this.place();
  }
  setBeside(on: boolean) {
    this.beside = on;
    this.framed = false;
    this.place();
  }

  private dropKept() {
    if (!this.kept) return;
    this.scene.remove(this.kept);
    if (this.ownKept) free(this.kept);
    else this.kept.traverse((o) => (o as Mesh).isMesh && [(o as Mesh).material].flat().forEach((m) => m.dispose()));
    this.kept = null;
  }
  // what stays of the template, shown with the model: of the template's own scene, or a scene of its own
  async showKept(glb: string | null, ofTemplate = false) {
    ++this.asked.kept;
    this.dropKept();
    if (ofTemplate && this.template) {
      this.kept = this.template.clone();
      this.kept.position.set(0, 0, 0);
      this.kept.traverse((o) => {
        const mesh = o as Mesh;
        if (mesh.isMesh) mesh.material = Array.isArray(mesh.material) ? mesh.material.map((m) => m.clone()) : mesh.material.clone();
      });
    } else if (glb) {
      const next = await this.latest("kept", glb);
      if (!next) return;
      this.dropKept();
      this.kept = next;
    }
    this.ownKept = !ofTemplate;
    if (this.kept) this.scene.add(this.kept);
    this.setKeeps(this.keeps);
  }
  setKeeps(keeps: (part: string) => boolean) {
    this.keeps = keeps;
    // (three.js takes the colon out of a node's name; userData has it as written)
    this.kept?.traverse((o) => {
      const name = String(o.userData.name ?? "");
      if (name.startsWith("part:")) o.visible = keeps(name.slice(5));
    });
    this.draw();
  }
  setZones(zones: ShipZone[], on: boolean) {
    for (const z of [...this.zones.children]) {
      this.zones.remove(z);
      z.traverse((o) => {
        const m = o as Mesh;
        if (m.geometry) m.geometry.dispose(), (m.material as MeshBasicMaterial).dispose();
      });
    }
    for (const z of on ? zones : []) {
      const colour = token(`--ship-zone-${z.kind}`), at = new Group();
      at.position.set(...z.position);
      at.quaternion.set(...z.rotation);
      if (z.kind === "eye") {
        const cone = new Mesh(new ConeGeometry(0.12, 0.4, 16), new MeshBasicMaterial({ color: colour, depthTest: false, transparent: true }));
        cone.quaternion.setFromUnitVectors(new Vector3(0, 1, 0), new Vector3(0, 0, 1));
        cone.renderOrder = 10;
        at.add(cone);
      } else {
        const { min, max } = z.bounds, box = new BoxGeometry(max[0] - min[0], max[1] - min[1], max[2] - min[2]);
        box.translate((min[0] + max[0]) / 2, (min[1] + max[1]) / 2, (min[2] + max[2]) / 2);
        const fill = new Mesh(box, new MeshBasicMaterial({ color: colour, transparent: true, opacity: 0.12, depthWrite: false }));
        fill.renderOrder = 5;
        at.add(fill, new LineSegments(new EdgesGeometry(box), new LineBasicMaterial({ color: colour })));
      }
      this.zones.add(at);
    }
    this.draw();
  }

  // the points as markers; sizes by the ship's length
  setPoints(points: ShipPoint[], length: number, stay = false) {
    this.stay = stay;
    this.gizmo.detach();
    for (const m of this.byName.values()) {
      this.markers.remove(m);
      for (const c of m.children) (c as Mesh).geometry.dispose();
      m.geometry.dispose();
      (m.material as MeshBasicMaterial).dispose();
    }
    this.byName.clear();
    const geometry = new SphereGeometry(Math.max(0.08, length * 0.012), 12, 8);
    for (const p of points) {
      const m = new Mesh(geometry.clone(), new MeshBasicMaterial({ color: kindColour(p.kind), depthTest: false, transparent: true }));
      m.renderOrder = 10;
      m.position.set(-p.position[0], p.position[1], p.position[2]);
      m.userData.kind = p.kind;
      if (directed.has(p.kind)) {  // which way it faces, or the next module joins: the point's own +z, mirrored like all else
        const size = Math.max(0.16, length * 0.024), way = new Vector3(0, 0, 1).applyQuaternion(new Quaternion(...p.rotation));
        way.x = -way.x;
        const arrow = new Mesh(new ConeGeometry(size * 0.45, size * 1.6, 12), m.material);
        arrow.renderOrder = 10;
        arrow.quaternion.setFromUnitVectors(new Vector3(0, 1, 0), way);
        arrow.position.copy(way).multiplyScalar(size * 1.2);
        arrow.visible = p.kind === "snap";  // (the others' when they are chosen: a carrier has dozens)
        m.add(arrow);
      }
      this.markers.add(m);
      this.byName.set(p.name, m);
    }
    geometry.dispose();
    this.select(this.selected);
  }
  select(name: string) {
    this.selected = name;
    for (const [n, m] of this.byName) {
      const mat = m.material as MeshBasicMaterial;
      mat.opacity = !name || n === name ? 1 : 0.45;
      m.scale.setScalar(n === name ? 1.6 : 1);
      if (m.children[0] && m.userData.kind !== "snap") m.children[0].visible = n === name;
    }
    const m = this.byName.get(name);
    if (m && !this.stay) this.gizmo.attach(m);
    else this.gizmo.detach();
    this.draw();
  }

  // the ship alone from the front left above, for the menus' picture: PNG as base64
  picture(size = 256): string {
    this.pose(null);
    const keep = { bg: this.scene.background, w: this.renderer.domElement.width, h: this.renderer.domElement.height, aspect: this.camera.aspect };
    const hidden = [this.template, this.floor, this.markers, this.zones, this.gizmo.getHelper()].filter(Boolean) as Object3D[];
    const was = hidden.map((o) => o.visible);
    hidden.forEach((o) => (o.visible = false));
    const pos = this.camera.position.clone(), target = this.orbit.target.clone();
    if (this.model) {
      const box = new Box3().setFromObject(this.model);
      if (this.kept) box.union(new Box3().setFromObject(this.kept));
      const s = box.getSize(new Vector3()), c = box.getCenter(new Vector3());
      const away = Math.max(s.x, s.y, s.z) * 1.9;
      this.camera.position.set(c.x + away * 0.55, c.y + away * 0.35, c.z + away * 0.75);
      this.camera.lookAt(c);
    }
    this.scene.background = null;
    this.renderer.setSize(size, size, false);
    this.camera.aspect = 1;
    this.camera.updateProjectionMatrix();
    this.renderer.setClearColor(0x000000, 0);
    this.renderer.render(this.scene, this.camera);
    const url = this.renderer.domElement.toDataURL("image/png");
    hidden.forEach((o, i) => (o.visible = was[i]));
    this.scene.background = keep.bg;
    this.camera.position.copy(pos);
    this.orbit.target.copy(target);
    this.camera.aspect = keep.aspect;
    this.layout();
    this.orbit.update();
    return url.slice(url.indexOf(",") + 1);
  }

  dispose() {
    for (const kind of ["model", "template", "kept"] as const) ++this.asked[kind];  // (what still arrives is freed)
    this.gizmo.detach();
    this.gizmo.dispose();
    this.dropKept();
    this.setZones([], false);
    if (this.model) free(this.model);
    if (this.template) free(this.template);
    cancelAnimationFrame(this.tick);
    cancelAnimationFrame(this.frame);
    this.resize.disconnect();
    this.flight.dispose();
    this.orbit.dispose();
    this.environment.dispose();
    this.renderer.dispose();
    this.renderer.forceContextLoss();
    this.renderer.domElement.remove();
  }
}
