// The 3D view of a ship import: the fitted model with real pictures, the template beside it or over it, and the
// connection points, one of which can be dragged with a gizmo. Space is glTF's as the host sends it: the game's x
// mirrored (host ship.preview / ship.template), so points arrive and leave in game space and are mirrored here.
import {
  Box3, Color, DirectionalLight, GridHelper, Group, HemisphereLight, Mesh, MeshBasicMaterial, MeshStandardMaterial, NeutralToneMapping, PerspectiveCamera,
  PMREMGenerator, Scene, SphereGeometry, Texture, Vector3, WebGLRenderer, type Object3D,
} from "three";
import { OrbitControls } from "three/addons/controls/OrbitControls.js";
import { wheelZoomsAlways } from "../orbitWheel";
import { TransformControls } from "three/addons/controls/TransformControls.js";
import { RoomEnvironment } from "three/addons/environments/RoomEnvironment.js";
import { GLTFLoader } from "three/addons/loaders/GLTFLoader.js";
import { bytes } from "../gameMaterials";

export interface ShipPoint {
  name: string;
  kind: string;  // engine, weapon, turret, shield, dock, cockpit, camera, exhaust, storage, other
  tags: string;
  partner: string;
  position: [number, number, number];  // game space
  rotation: [number, number, number, number];
}

const token = (name: string, fallback = "gray") => new Color(getComputedStyle(document.documentElement).getPropertyValue(name).trim() || fallback);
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
  private gizmo: TransformControls;
  private environment;
  private resize: ResizeObserver;
  private frame = 0;
  private framed = false;
  private model: Object3D | null = null;
  private template: Object3D | null = null;
  private floor: GridHelper | null = null;
  private markers = new Group();
  private byName = new Map<string, Mesh>();
  private selected = "";
  private beside = true;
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
    this.scene.add(this.camera, this.markers);
    host.appendChild(this.renderer.domElement);
    this.orbit = new OrbitControls(this.camera, this.renderer.domElement);
    wheelZoomsAlways(this.orbit);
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
    if (!this.model) return;
    const box = new Box3().setFromObject(this.model), size = box.getSize(new Vector3()), mid = box.getCenter(new Vector3());
    if (this.template) {
      this.template.position.set(0, 0, 0);
      this.template.updateMatrixWorld(true);
      if (this.beside) {
        const tb = new Box3().setFromObject(this.template);
        this.template.position.x = box.min.x - tb.max.x - Math.max(size.x, size.z) * 0.15;  // to the model's right, seen from the front
        this.template.updateMatrixWorld(true);
      }
      this.template.traverse((o) => {
        const mesh = o as Mesh;
        if (!mesh.isMesh) return;
        for (const m of [mesh.material].flat() as MeshStandardMaterial[]) {
          m.transparent = !this.beside;
          m.opacity = this.beside ? 1 : 0.25;
          m.depthWrite = this.beside;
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
      const all = new Box3().setFromObject(this.model);
      if (this.template) all.union(new Box3().setFromObject(this.template));
      const s = all.getSize(new Vector3()), c = all.getCenter(new Vector3());
      const away = Math.max(s.x, s.y, s.z) * 1.4;
      this.orbit.target.copy(c);
      this.camera.position.set(c.x - away * 0.6, c.y + away * 0.45, c.z + away * 0.75);
      this.camera.near = Math.max(0.05, away / 2000);
      this.camera.far = away * 20;
      this.camera.updateProjectionMatrix();
      this.framed = true;
    }
    this.orbit.update();
    this.draw();
  }

  async showModel(glb: string) {
    const next = await load(glb);
    if (this.model) {
      this.scene.remove(this.model);
      free(this.model);
    }
    this.model = next;
    this.scene.add(next);
    this.place();
  }
  async showTemplate(glb: string | null) {
    if (this.template) {
      this.scene.remove(this.template);
      free(this.template);
      this.template = null;
    }
    if (glb) {
      this.template = await load(glb);
      this.scene.add(this.template);
      this.framed = false;  // (a new template: both in sight again)
    }
    this.place();
  }
  setBeside(on: boolean) {
    this.beside = on;
    this.framed = false;
    this.place();
  }

  // the points as markers; sizes by the ship's length
  setPoints(points: ShipPoint[], length: number) {
    this.gizmo.detach();
    for (const m of this.byName.values()) {
      this.markers.remove(m);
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
    }
    const m = this.byName.get(name);
    if (m) this.gizmo.attach(m);
    else this.gizmo.detach();
    this.draw();
  }

  // the ship alone from the front left above, for the menus' picture: PNG as base64
  picture(size = 256): string {
    const keep = { bg: this.scene.background, w: this.renderer.domElement.width, h: this.renderer.domElement.height, aspect: this.camera.aspect };
    const hidden = [this.template, this.floor, this.markers, this.gizmo.getHelper()].filter(Boolean) as Object3D[];
    const was = hidden.map((o) => o.visible);
    hidden.forEach((o) => (o.visible = false));
    const pos = this.camera.position.clone(), target = this.orbit.target.clone();
    if (this.model) {
      const box = new Box3().setFromObject(this.model), s = box.getSize(new Vector3()), c = box.getCenter(new Vector3());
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
    this.gizmo.detach();
    this.gizmo.dispose();
    if (this.model) free(this.model);
    if (this.template) free(this.template);
    cancelAnimationFrame(this.frame);
    this.resize.disconnect();
    this.orbit.dispose();
    this.environment.dispose();
    this.renderer.dispose();
    this.renderer.forceContextLoss();
    this.renderer.domElement.remove();
  }
}
