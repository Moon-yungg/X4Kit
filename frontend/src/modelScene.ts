// The three.js side of the 3D view (ModelView.tsx): the parts a model.mesh answer describes, as meshes in one scene.
// Parts come and go one by one (a slot's equipment is exchanged); the camera stays where it is unless told to fit.
import {
  BackSide, Box3, BoxGeometry, BufferAttribute, BufferGeometry, CanvasTexture, Color, DirectionalLight, DoubleSide, EdgesGeometry, Float16BufferAttribute, GridHelper, HalfFloatType,
  HemisphereLight, LineBasicMaterial, LineSegments, Matrix4, Mesh, MeshBasicMaterial,
  MeshStandardMaterial, NeutralToneMapping, NoToneMapping, Object3D, PerspectiveCamera, Plane, PMREMGenerator, Quaternion, Raycaster, Scene, Sphere, SphereGeometry, Sprite, SpriteMaterial,
  Vector2, Vector3, WebGLRenderer, WebGLRenderTarget, type Material,
  type InterleavedBufferAttribute,
} from "three";
import { highestIn, type Space } from "./clearance";
import { EffectComposer } from "three/addons/postprocessing/EffectComposer.js";
import { OutputPass } from "three/addons/postprocessing/OutputPass.js";
import { RenderPass } from "three/addons/postprocessing/RenderPass.js";
import { UnrealBloomPass } from "three/addons/postprocessing/UnrealBloomPass.js";
import { RoomEnvironment } from "three/addons/environments/RoomEnvironment.js";
import { OrbitControls } from "three/addons/controls/OrbitControls.js";
import { FlightLines, type Flight } from "./flightLines";
import { Grips } from "./grips";
import { FreeFlight } from "./freeFlight";
import { Doors, doorMatrix, type MotionState, type PartDoor, type PartMotion } from "./doors";
import { Solid, Walker, type Piece } from "./walk";
import { wheelZoomsAlways } from "./orbitWheel";
import { inverse, rotate, times, type Quat } from "./angles";
import type { Answer as FireAnswer, Ask as FireQuestion } from "./fire.worker";
import { muzzlesOf, turnedMuzzle, type HullPart } from "./fireRays";
import { cellsOf, type FiringRange } from "./fireAngles";
import { RangeView, Sight, type Aim } from "./firingRange";
import { PlayStage, type Muzzle, type PlayGun, type PlaySetup } from "./playStage";
import { bytes, GameMaterials, textureBytes, type MaterialData, type Paint, type UvMove, type Wanted } from "./gameMaterials";

export interface Bounds {
  min: [number, number, number];
  max: [number, number, number];
}

export interface Part {
  name: string;
  first: number;
  count: number;
  vertices: number;
  triangles: number;
  // `effect`: drawn as light in the game (exhaust plumes, light cones, holograms)
  groups: { material: string; first: number; count: number; effect?: boolean }[];
  bounds: Bounds | null;
  moves?: UvMove[];  // its texture coordinates, over time
  solid?: Bounds | null;  // without its effect groups; null when nothing else is there
  parent?: string;
  ref?: string;
  file?: string;
  error?: string;
  slot?: string;     // where it is attached: "con_engine_01", nested "con_a/con_b"; empty for the model's own
  turn?: Quat;       // the rotation of the ship's place it hangs at, as it was read; game space
  at?: [number, number, number];  // and where that place was
  light?: boolean;   // every group is an effect
  hidden?: boolean;  // never drawn (collision, triggers)
  // the same mesh as an earlier part of the answer, whose range it draws: which one, and how that one is moved to become
  // this one; game space
  like?: number;
  door?: PartDoor;
  cue?: { delay: number; duration: number; fadeout: number; chance: number };  // of an effect: when it is seen, in seconds
  motions?: PartMotion[];
  place?: { at: [number, number, number]; turn: Quat };
  loose?: boolean;  // its bounds are its own: where it stands say the scene's turns alone (a station's modules)
}

type Packed = string | ArrayBuffer;  // base64, or as fetched (buffers.ts)

export interface MeshData {
  positions: Packed;
  normals: Packed | null;
  indices: Packed;
  uvs: Packed;
  skyUvs?: Packed | null;  // half floats, six a vertex: the second to fourth set, asked for with `sky`
  uvs2: Packed | null;  // half floats: a second set, for light and for the dirt laid over a hull
  colors: Packed | null;  // the tint, 4 bytes a vertex
  masks: Packed | null;   // paint, -, dirt, -
  materials?: Record<string, MaterialData>;
  maker?: string;  // the race that makes it
  patternScale?: number;  // how much larger a paint's pattern is on a ship of its class
  vertices: number;
  triangles: number;
  bounds: Bounds | null;
  parts: Part[];
  front?: 1 | -1;  // which way along z it faces: ships -1, characters 1
  unit: "m" | "cm";
  lod: number | null;
  reduced: boolean;
  left?: "" | "nested" | "all";  // too large with everything: what is attached to attached parts, or to the model
  limit?: number;   // vertices or triangles one answer may hold
  drawnLimit?: number;  // triangles to draw, repeated parts each time
}

// the buffers one answer brought; its parts draw ranges of them
class Buffers {
  users = 0;  // meshes in the scene
  readonly geometries: BufferGeometry[] = [];
  private lines?: { index: BufferAttribute; ranges: Map<string, [number, number]> };
  constructor(readonly attributes: Record<string, BufferAttribute>, readonly index: BufferAttribute, private runs: { first: number; count: number }[]) {}
  // The edges of all parts, in one buffer. Not three's `wireframe`: it makes its lines for each geometry from the whole
  // index, which hundreds of parts share here: gigabytes for a large ship, more than a computer has
  edges() {
    return (this.lines ??= edgesOf(this.index.array, this.runs));
  }
}

const rangeKey = (first: number, count: number) => `${first}/${count}`;
// each edge once, also of a range asked for several times
export function edgesOf(index: ArrayLike<number>, wanted: { first: number; count: number }[]) {
  const ranges = new Map<string, [number, number]>(), found: Uint32Array[] = [];
  let at = 0;
  for (const { first, count } of wanted) {
    const key = rangeKey(first, count), last = Math.min(first + count, index.length);
    if (ranges.has(key) || last - first < 3) continue;
    const triangles = Math.floor((last - first) / 3), keys = new Float64Array(triangles * 3);
    for (let i = 0; i < triangles; ++i)
      for (let e = 0; e < 3; ++e) {
        const a = index[first + 3 * i + e], b = index[first + 3 * i + ((e + 1) % 3)];
        keys[3 * i + e] = Math.min(a, b) * 0x1_0000_0000 + Math.max(a, b);
      }
    keys.sort();
    const out = new Uint32Array(keys.length * 2);
    let n = 0;
    for (let i = 0; i < keys.length; ++i) if (!i || keys[i] !== keys[i - 1]) out[n++] = Math.floor(keys[i] / 0x1_0000_0000), out[n++] = keys[i] % 0x1_0000_0000;
    found.push(out.slice(0, n));
    ranges.set(key, [at, n]);
    at += n;
  }
  const all = new Uint32Array(at);
  let to = 0;
  for (const f of found) all.set(f, to), (to += f.length);
  return { index: new BufferAttribute(all, 1), ranges };
}

export interface ShownPart extends Part {
  id: number;  // unique in the page
  buffers: Buffers;
  shape: Bounds | null;  // of its range as it lies in the buffers; `bounds` is where the part is
}

// how a ship's movements take its parts along, by part, and what hangs at a place, by connection (host "entity.motions")
export interface MotionWays { parts: Record<string, PartMotion[]>; slots: Record<string, PartMotion[]> }

// what UI automation reads (scripts/ui/drive.mjs: ["eval", "window.__x4kitModel.stats()"])
declare global {
  interface Window {
    __x4kitModel?: {
      // turns the camera: the direction it looks from (x right, y up, -z the ship's front)
      look(x: number, y: number, z: number): void;
      // stands at the shown gun's pivot and looks along a direction: what is red then is what is in the way
      sight(x: number, y: number, z: number): void;
      paint(p: Paint | null): void;
      sun(x: number, y: number, z: number): void;  // where it stands, for "space"
      // moves what moves to where it is after so many seconds, and keeps it there
      at(seconds: number | null): void;
      foot(): number[] | null;  // where somebody walks
      eyes(): number[] | null;  // and their eyes, with a jump, a crouch and the bobbing
      way(): number[];  // and the way they look
      doors(): { id: string; nearby: boolean; open: number; at: number[] }[];
      motions(): MotionState[];
      where(part: string): number[] | null;  // the middle of a part of the model as it stands now
      room(): number;  // how many square metres of it can be walked to
      ring(name: string): number[] | null;  // where a mark lies on the canvas, from its middle; "": the grips
      grip(): string | null;  // the grip of a place the mouse is over
      stats(): {
        meshes: number; visible: number; total: number; triangles: number; drawn: number; vertices: number;
        light: number; canvas: number[]; camera: number[]; size: number[] | null;
        materials: { ready: number; all: number }; textures: { used: number; spare: number; count: number };
        geometry: number; calls: number; frames: number; moving: boolean; looks: number;
      };
    };
  }
}

const kNearPixels = 45;
const kTextureBudget = 200_000_000;  // bytes of textures of one view on the graphics card

let nextPart = 1;

// takes an answer apart; what it came in can go afterwards
export function readParts(data: MeshData): ShownPart[] {
  const position = new BufferAttribute(new Float32Array(bytes(data.positions)), 3);
  const index = new BufferAttribute(new Uint32Array(bytes(data.indices)), 1);
  let normal: BufferAttribute;
  if (data.normals) {
    normal = new BufferAttribute(new Int8Array(bytes(data.normals)), 4, true);
  } else {
    const whole = new BufferGeometry().setAttribute("position", position).setIndex(index);
    whole.computeVertexNormals();
    normal = whole.getAttribute("normal") as BufferAttribute;
  }
  const attributes: Record<string, BufferAttribute> = { position, normal, uv: new BufferAttribute(new Float32Array(bytes(data.uvs)), 2) };
  // without a tint white, without masks nothing: a missing attribute would read as (0, 0, 0, 1)
  attributes.tint = new BufferAttribute(data.colors ? new Uint8Array(bytes(data.colors)) : new Uint8Array(position.count * 4).fill(255), 4, true);
  attributes.mask = new BufferAttribute(data.masks ? new Uint8Array(bytes(data.masks)) : new Uint8Array(position.count * 4), 4, true);
  if (data.uvs2) attributes.uv2nd = new Float16BufferAttribute(new Uint16Array(bytes(data.uvs2)), 2);
  if (data.skyUvs) {
    const all = new Uint16Array(bytes(data.skyUvs)), n = position.count;
    for (let set = 0; set < 3; ++set) {
      const own = new Uint16Array(n * 2);
      for (let v = 0; v < n; ++v) own[v * 2] = all[v * 6 + set * 2], own[v * 2 + 1] = all[v * 6 + set * 2 + 1];
      attributes[`uvSky${set + 1}`] = new Float16BufferAttribute(own, 2);
    }
  }
  const buffers = new Buffers(attributes, index, data.parts.flatMap((p) => p.groups));
  return data.parts.map((p) => ({ ...p, id: nextPart++, buffers, shape: p.like === undefined ? p.bounds : data.parts[p.like].bounds }));
}

// the same model once more, as what hangs at the place `slot`: it draws from the same buffers
export const copyAt = (parts: readonly ShownPart[], slot: string): ShownPart[] =>
  parts.map((p) => ({ ...p, id: nextPart++, slot, turn: [0, 0, 0, 1], at: [0, 0, 0], loose: true }));

// vertices or triangles, whichever are more, that the buffers of these parts hold: a repeated part adds none
export const heldBy = (parts: ShownPart[]) => {
  let vertices = 0, indices = 0;
  for (const b of new Set(parts.map((p) => p.buffers))) vertices += b.attributes.position.count, indices += b.index.count;
  return Math.max(vertices, indices / 3);
};

// effect groups beside hull in one part: the "Light effects" switch shows them. A part of nothing but light follows its
// tick instead, so that it can be looked at alone.
const mixed = (p: Part) => !p.light && !!p.solid && p.groups.some((g) => g.effect && g.count);
const lightTriangles = (p: Part) => (mixed(p) ? p.groups.reduce((n, g) => n + (g.effect ? g.count / 3 : 0), 0) : 0);
export const hasLight = (p: Part) => !!p.light || mixed(p);

const extent = (p: Part, effects: boolean) => box((!effects && mixed(p) && p.solid) || p.bounds!);

// the box around parts without light, those unticked at first left out unless there is nothing else
export function boundsOf(parts: Part[]): Box3 | null {
  for (const all of [false, true]) {
    const b = new Box3();
    for (const p of parts) if (p.bounds && p.count && (all || !startsHidden(p))) b.union(extent(p, false));
    if (!b.isEmpty()) return b;
  }
  return null;
}

// not seen as solid in the game, and often larger than the ship: listed, but unticked at first. By name also the
// engines' camera targets, a cube 15 m behind the ship.
export const startsHidden = (p: Part) => !!p.light || !!p.hidden || /lookat_target/i.test(p.name);

const cssColor = (name: string) => new Color(getComputedStyle(document.documentElement).getPropertyValue(name).trim());
const kFov = 45;
const box = (b: Bounds) => new Box3(new Vector3(...b.min), new Vector3(...b.max));

// 1, 2 or 5 times a power of ten: a grid cell the eye can count
function niceStep(size: number): number {
  const p = 10 ** Math.floor(Math.log10(size));
  return size / p >= 5 ? 5 * p : size / p >= 2 ? 2 * p : p;
}

// a place of a ship turned otherwise than when its model was read; game space, by the lower-case name of the slot
export type Turns = ReadonlyMap<string, { at: [number, number, number]; turn: Quat }>;

export type LightSetting = "neutral" | "space";

// what a hull reflects in space: near darkness, a wide dim glow above as of a nebula, and the sun
class DarkSky extends Scene {
  constructor() {
    super();
    const ball = (radius: number, at: Vector3, color: Color, inside: boolean) => {
      const m = new Mesh(new SphereGeometry(radius, 32, 16), new MeshBasicMaterial({ color, side: inside ? BackSide : DoubleSide }));
      m.position.copy(at);
      this.add(m);
    };
    ball(50, new Vector3(), new Color(0.03, 0.035, 0.05), true);
    ball(18, new Vector3(16, 26, 14), new Color(0.14, 0.2, 0.32), false);
    ball(9, new Vector3(-16, 21, -28), new Color(2.2, 2, 1.7), false);  // the sun's haze: the lamp itself gives the glint
  }
  dispose() {
    this.traverse((o) => {
      if (o instanceof Mesh) o.geometry.dispose(), (o.material as Material).dispose();
    });
  }
}

function ringOf(colour: Color, label = ""): SpriteMaterial {
  const c = document.createElement("canvas"), g = c.getContext("2d")!;
  c.width = c.height = 64;
  const circle = (radius: number, width: number, of: Color) => {
    g.beginPath();
    g.arc(32, 32, radius, 0, Math.PI * 2);
    g.lineWidth = width;
    g.strokeStyle = `#${of.getHexString()}`;
    g.stroke();
  };
  circle(22, 14, cssColor("--model-background"));
  circle(22, 7, colour);
  if (label) {
    g.beginPath(), g.arc(32, 32, 20, 0, Math.PI * 2), g.fillStyle = `#${cssColor("--model-background").getHexString()}`, g.fill();
    g.fillStyle = `#${colour.getHexString()}`, g.font = `${label.length > 1 ? 24 : 30}px sans-serif`, g.textAlign = "center", g.textBaseline = "middle";
    g.fillText(label, 32, 34);
  } else circle(3, 7, colour);
  const map = new CanvasTexture(c);
  map.colorSpace = "srgb";
  return new SpriteMaterial({ map, sizeAttenuation: false, depthTest: false, depthWrite: false, toneMapped: false });
}

// a place that can be taken hold of; game space
export interface Handle { name: string; at: [number, number, number]; turn: Quat; still?: boolean }  // still: moves, does not turn
export interface Mark { name: string; at: [number, number, number]; on?: boolean; label?: string }  // on: chosen along with the one in hand

export interface Stand { position: Vector3; target: Vector3; middle: Vector3; fov: number; pace: number; radius: number; spread: number }

// The scene of one mesh answer. Draws only when something changed; no animation loop.
export class ModelScene {
  private renderer: WebGLRenderer;
  private scene = new Scene();
  private camera = new PerspectiveCamera(45, 1, 0.1, 1000);
  private controls: OrbitControls;
  private flight: FreeFlight;
  private walker: Walker | null = null;
  private doors = new Map<string, number>();  // how far open; one that is not here is as its model has it
  private motionAt = new Map<string, number>();  // how far each movement is; one that is not here never ran
  private running = new Map<string, number>();   // and where it goes: 0 or 1
  private others: MotionWays | null = null;
  private motionFrame = 0;
  onMotion: (() => void) | null = null;
  onHand: ((reaches: boolean) => void) | null = null;  // on foot: something can be opened by hand
  private middle = new Vector3();  // of the model
  private material: MeshStandardMaterial;
  private waiting: MeshStandardMaterial;  // a part whose pictures are on their way
  private light: MeshStandardMaterial;  // the effect groups of mixed parts: invisible until switched on
  private none = new MeshStandardMaterial({ visible: false });
  private edges = new LineBasicMaterial({ color: cssColor("--model-surface"), transparent: true, depthWrite: false });
  private wireframe = false;  // the parts show as their edges
  private game: GameMaterials | null = null;
  private textured = false;
  private setting: LightSetting = "neutral";
  private environments: Partial<Record<LightSetting, WebGLRenderTarget>> = {};
  private composer: { all: EffectComposer; bloom: UnrealBloomPass } | null = null;
  private seconds = 0;     // of what moves
  private held: number | null = null;
  private last = 0;        // when the last moving frame was drawn, ms
  private ticking = 0;
  private frames = 0;
  private seen = true;     // some of the view is on the screen
  private watch: IntersectionObserver;
  private sky: HemisphereLight;
  private key: DirectionalLight;
  private sun: DirectionalLight;
  private grid: GridHelper | null = null;
  private meshes = new Map<number, { part: ShownPart; mesh: Mesh<BufferGeometry, Material | Material[]> }>();
  private resize: ResizeObserver;
  private frame = 0;
  private turning = 0;  // the camera on its way to a chosen place
  private radius = 1;
  private front = -1;
  private owner: { paint: Paint | null; logo: string } = { paint: null, logo: "" };
  private aim: Aim | null = null;
  private ranges: RangeView | null = null;
  private sight: Sight | null = null;
  onSight: ((sight: Sight | null) => void) | null = null;  // what the gun at the chosen place sees, whenever it changes
  onLost: (() => void) | null = null;  // the graphics card took the view away: a new scene is needed
  private gone = false;
  private stale = false;  // what the range is drawn from has changed
  private rays: Worker | null = null;
  private hullSent = false;
  private asking: (Aim & { range: FiringRange }) | null = null;
  private waitingAim: (Aim & { range: FiringRange }) | null = null;
  private looks = 0;      // how often it was drawn anew
  private turns: Turns = new Map();
  private playing: PlayStage | null = null;
  private gridOn = true;
  private spread = 0;  // the half angle the last frame had, see layout
  private hook = {
    stats: () => this.stats(),
    ring: (name: string) => {
      const at = this.marks.find((m) => m.name === name)?.at ?? (name ? undefined : this.handle?.at);
      if (!at) return null;
      const p = new Vector3(at[0], at[1], -at[2]).project(this.camera);
      return [(p.x * this.host.clientWidth) / 2, (-p.y * this.host.clientHeight) / 2];
    },
    look: (x: number, y: number, z: number) => {
      const d = this.camera.position.distanceTo(this.controls.target);
      this.camera.position.copy(this.controls.target).addScaledVector(new Vector3(x, y, z).normalize(), d);
      this.controls.update();
      this.draw();
    },
    sight: (x: number, y: number, z: number) => {
      const from = this.ranges?.pivotPoint();
      if (!from) return;
      this.controls.minDistance = 0;
      this.controls.target.copy(from).addScaledVector(new Vector3(x, y, z).normalize(), 0.01);
      this.camera.position.copy(from);
      this.controls.update();
      this.draw();
    },
    paint: (p: Paint | null) => {
      this.game?.setOwner(p, "");
      this.game?.refresh();
      this.draw();
    },
    sun: (x: number, y: number, z: number) => {
      this.sun.position.set(x, y, z);
      this.draw();
    },
    grip: () => this.grips?.over ?? null,
    foot: () => this.walker?.at.toArray() ?? null,
    eyes: () => (this.walker ? this.camera.position.toArray() : null),
    room: () => this.walker?.room() ?? 0,
    way: () => this.camera.getWorldDirection(new Vector3()).toArray(),
    doors: () => this.walker?.opened ?? [],
    motions: () => this.motions,
    where: (name: string) => {
      const m = [...this.meshes.values()].find(({ part }) => !part.slot && part.name === name);
      return m ? box(m.part.shape!).applyMatrix4(m.mesh.matrixWorld).getCenter(new Vector3()).toArray() : null;
    },
    at: (seconds: number | null) => {
      this.held = seconds;
      if (seconds !== null) this.game?.advance((this.seconds = seconds));
      this.draw();
      this.move();
    },
  };

  constructor(private host: HTMLElement) {
    this.renderer = new WebGLRenderer({ antialias: true });
    this.renderer.setPixelRatio(window.devicePixelRatio);
    this.scene.background = cssColor("--model-background");
    this.material = new MeshStandardMaterial({ color: cssColor("--model-surface"), roughness: 0.65, metalness: 0.15, side: DoubleSide });
    this.waiting = new MeshStandardMaterial({ color: cssColor("--model-waiting"), roughness: 0.9, metalness: 0, side: DoubleSide });
    this.light = this.material.clone();
    this.light.visible = false;
    this.sky = new HemisphereLight(cssColor("--model-sky"), cssColor("--model-ground"), 0.9);
    this.scene.add(this.sky);
    // the key light follows the camera: whatever side is looked at is lit
    this.key = new DirectionalLight(cssColor("--model-light"), 2.2);
    this.key.position.set(-0.9, 1.1, 0.7);
    this.camera.add(this.key, this.key.target);
    this.scene.add(this.camera);
    this.sun = new DirectionalLight(cssColor("--model-sun"), 4.5);
    this.sun.visible = false;
    this.scene.add(this.sun, this.sun.target);

    host.appendChild(this.renderer.domElement);
    this.renderer.domElement.addEventListener("webglcontextlost", () => !this.gone && this.onLost?.());
    for (const e of ["pointerdown", "pointerup"] as const) this.renderer.domElement.addEventListener(e, this.spot);
    // (the middle button moves the view: without this it scrolls the page as well)
    this.renderer.domElement.addEventListener("mousedown", (e) => e.button === 1 && e.preventDefault());
    this.controls = new OrbitControls(this.camera, this.renderer.domElement);
    wheelZoomsAlways(this.controls);
    this.flight = new FreeFlight(this.controls, { radius: () => this.radius, center: () => this.middle, allowed: () => !this.playing });
    this.controls.addEventListener("change", this.draw);
    this.controls.addEventListener("start", () => cancelAnimationFrame(this.turning));
    this.resize = new ResizeObserver(() => this.layout());
    this.resize.observe(host);
    this.watch = new IntersectionObserver((e) => {
      this.seen = e[e.length - 1].isIntersecting;
      this.move();
    });
    this.watch.observe(host);
    document.addEventListener("visibilitychange", this.move);
    this.layout();
    window.__x4kitModel = this.hook;  // of several views, the one shown last
  }

  // shows exactly these parts: new ones are added, missing ones leave
  sync(parts: ShownPart[]) {
    const keep = new Set(parts.map((p) => p.id));
    for (const [id, m] of this.meshes) if (!keep.has(id)) (this.hullChanged()), this.remove(id, m);
    for (const p of parts) {
      if (this.meshes.has(p.id) || !p.count || !p.bounds) continue;
      const { attributes, index, geometries } = p.buffers;
      const g = new BufferGeometry().setIndex(index);
      for (const [name, a] of Object.entries(attributes)) g.setAttribute(name, a);
      g.setDrawRange(p.first, p.count);
      g.boundingBox = box(p.shape!);
      g.boundingSphere = g.boundingBox.getBoundingSphere(new Sphere());  // else three measures the whole buffer
      const mesh = new Mesh<BufferGeometry, Material | Material[]>(g, this.material);
      mesh.name = p.name;
      this.scene.add(mesh);
      geometries.push(g);
      ++p.buffers.users;
      this.meshes.set(p.id, { part: p, mesh });
      this.dress(p, mesh);
      this.turnPart(p, mesh);
      this.hullChanged();
    }
    this.thin();
    this.placeFrame();
    this.draw();
  }

  // places turned by an unsaved change: what hangs there turns about them at once
  setTurns(turns: Turns) {
    if (turns === this.turns) return;
    this.turns = turns;
    for (const { part, mesh } of this.meshes.values()) this.turnPart(part, mesh);
    this.hullChanged();
    this.placeFrame();
    this.draw();
  }

  // a box of lines around what hangs at each of these places. `wrong`: places that get one in the colour of a mistake
  setFrame(slots: readonly string[], wrong: readonly string[] = []) {
    const wanted = [...wrong.map((s) => ({ slot: s, color: "--model-wrong" })), ...slots.map((s) => ({ slot: s, color: "--model-chosen" }))];
    if (JSON.stringify(wanted) === JSON.stringify(this.framed)) return;
    this.framed = wanted;
    this.placeFrame(true);
    this.draw();
  }
  private framed: { slot: string; color: string }[] = [];
  private frameBoxes: { lines: LineSegments; on: Mesh }[] = [];
  private frameParts = "";
  private placeFrame(anew = false) {
    if (!this.framed.length && !this.frameBoxes.length) return;
    const wanted = new Map(this.framed.map((f) => [f.slot, [] as { part: ShownPart; mesh: Mesh }[]]));
    for (const m of this.meshes.values()) if (m.part.shape && m.part.slot) wanted.get(m.part.slot)?.push(m);
    const parts = [...wanted.values()].map((l) => l.length).join();
    if (anew || parts !== this.frameParts) {
      for (const { lines } of this.frameBoxes) this.scene.remove(lines), lines.geometry.dispose(), (lines.material as Material).dispose();
      this.frameBoxes = [];
      this.frameParts = parts;
    }
    if (!this.frameBoxes.length) for (const { slot, color } of this.framed) {
      const own = wanted.get(slot)!;
      if (!own.length) continue;
      const b = new Box3();
      for (const { part } of own) b.union(box(part.shape!));
      const s = b.getSize(new Vector3()), c = b.getCenter(new Vector3()), solid = new BoxGeometry(s.x, s.y, s.z).translate(c.x, c.y, c.z);
      const lines = new LineSegments(new EdgesGeometry(solid), new LineBasicMaterial({ color: cssColor(color), depthTest: false, transparent: true, toneMapped: false }));
      lines.renderOrder = 19;
      solid.dispose();
      this.scene.add(lines);
      this.frameBoxes.push({ lines, on: own[0].mesh });
    }
    for (const { lines, on } of this.frameBoxes) lines.position.copy(on.position), lines.quaternion.copy(on.quaternion);
  }

  // the next clicks on the hull say where (game space: x to the right, z ahead) and which way the surface faces there
  setSpot(on: ((at: [number, number, number], normal: [number, number, number]) => void) | null) {
    this.onSpot = on;
    this.renderer.domElement.classList.toggle("model-spot", !!on);
  }
  private onSpot: ((at: [number, number, number], normal: [number, number, number]) => void) | null = null;
  private down: [number, number] | null = null;
  private spot = (e: PointerEvent) => {
    if (e.type === "pointerdown") return void (this.down = e.button === 0 && (this.onSpot || ((this.marks.length || this.onPart) && !this.grips?.over)) ? [e.clientX, e.clientY] : null);
    const from = this.down;
    this.down = null;
    if (!from || Math.hypot(e.clientX - from[0], e.clientY - from[1]) > 4) return;  // (a drag turns the view)
    const r = this.renderer.domElement.getBoundingClientRect(), ray = new Raycaster();
    this.camera.updateMatrixWorld();
    if (!this.onSpot) {
      const best = this.markAt(e.clientX, e.clientY, 14);
      if (best) return void this.onMark?.(best, e.ctrlKey || e.metaKey || e.shiftKey);
      if (!this.onPart) return;
    }
    ray.setFromCamera(new Vector2(((e.clientX - r.left) / r.width) * 2 - 1, 1 - ((e.clientY - r.top) / r.height) * 2), this.camera);
    if (!this.onSpot) {
      const all = [...this.meshes.values()].filter(({ mesh }) => mesh.visible), hit = ray.intersectObjects(all.map((m) => m.mesh), false)[0];
      return void this.onPart?.(all.find((m) => m.mesh === hit?.object)?.part.slot ?? "", e.ctrlKey || e.metaKey || e.shiftKey);
    }
    const hull = [...this.meshes.values()].filter(({ part, mesh }) => mesh.visible && !startsHidden(part) && !part.slot);
    const parts = new Map(hull.map(({ part, mesh }) => [mesh as unknown, part]));
    for (const hit of ray.intersectObjects(hull.map((h) => h.mesh), false)) {
      const first = (hit.faceIndex ?? 0) * 3, part = parts.get(hit.object);
      if (!hit.face || part?.groups.some((g) => g.effect && first >= g.first && first < g.first + g.count)) continue;  // (light)
      const n = hit.face.normal.clone().transformDirection(hit.object.matrixWorld);
      if (n.dot(ray.ray.direction) > 0) n.negate();
      this.onSpot([hit.point.x, hit.point.y, -hit.point.z], [n.x, n.y, -n.z]);
      return;
    }
  };

  // how far the ship, without its `pads`, reaches into the space over a landing pad at that place, in metres; 0: it is clear
  reachesInto(pads: ReadonlySet<string>, at: [number, number, number], turn: Quat, spaces: readonly Space[]): number {
    const pad = new Matrix4().compose(new Vector3(at[0], at[1], -at[2]), new Quaternion(-turn[0], -turn[1], turn[2], turn[3]).normalize(), new Vector3(1, 1, 1)).invert();
    const m = new Matrix4(), box = new Box3();
    let top = 0;
    for (const { part, mesh } of this.meshes.values()) {
      if (startsHidden(part) || pads.has((part.slot ?? "").split("/")[0].toLowerCase())) continue;
      mesh.updateMatrixWorld();
      m.multiplyMatrices(pad, mesh.matrixWorld);
      const { index } = mesh.geometry, from = mesh.geometry.getAttribute("position");
      if (!mesh.geometry.boundingBox) mesh.geometry.computeBoundingBox();
      box.copy(mesh.geometry.boundingBox!).applyMatrix4(m);
      const near = spaces.filter((s) => box.max.x > s.at[0] - s.half[0] && box.min.x < s.at[0] + s.half[0] && -box.min.z > s.at[1] - s.half[1] && -box.max.z < s.at[1] + s.half[1] && box.max.y > top && box.min.y < s.height);
      if (!near.length) continue;
      // (a large ship has a million corners: plain numbers, each asked for once)
      const e = m.elements, seen = new Float32Array(from.count * 3);
      for (let i = 0, k = 0; i < from.count; ++i, k += 3) {
        const x = from.getX(i), y = from.getY(i), z = from.getZ(i);
        seen[k] = e[0] * x + e[4] * y + e[8] * z + e[12], seen[k + 1] = e[1] * x + e[5] * y + e[9] * z + e[13], seen[k + 2] = -(e[2] * x + e[6] * y + e[10] * z + e[14]);
      }
      for (const g of part.groups.filter((g) => g.count && !g.effect))
        for (const s of near) top = Math.max(top, highestIn(seen, index?.array ?? null, g.first, g.count, s));
    }
    return top;
  }

  onPart: ((slot: string, more: boolean) => void) | null = null;  // a click on what hangs at a place, with Ctrl one more; "": beside everything
  // places marked with a ring, seen through the hull; a click chooses one, with Ctrl one more
  onMark: ((name: string, more: boolean) => void) | null = null;
  private marks: readonly Mark[] = [];
  private rings: Sprite[] = [];
  private labels: SpriteMaterial[] = [];
  private ring: { off: SpriteMaterial; on: SpriteMaterial } | null = null;
  setMarks(marks: readonly Mark[]) {
    if (marks === this.marks) return;
    this.marks = marks;
    this.scene.remove(...this.rings);
    if (marks.length) this.ring ??= { off: ringOf(cssColor("--model-mark")), on: ringOf(cssColor("--model-chosen")) };
    for (const m of this.labels) m.map?.dispose(), m.dispose();
    this.labels = [];
    this.rings = marks.map(({ at, on, label }) => {
      const own = label ? ringOf(cssColor(on ? "--model-chosen" : "--model-mark"), label) : null;
      if (own) this.labels.push(own);
      const s = new Sprite(own ?? (on ? this.ring!.on : this.ring!.off));
      s.position.set(at[0], at[1], -at[2]);
      s.scale.setScalar(0.045);
      s.renderOrder = 20;
      return s;
    });
    this.scene.add(...this.rings);
    this.draw();
  }

  // the ways to and from landing pads
  private flights: readonly Flight[] = [];
  private flightLines: FlightLines | null = null;
  setFlights(flights: readonly Flight[]) {
    if (flights === this.flights) return;
    this.flights = flights;
    if (this.flightLines) this.scene.remove(this.flightLines), this.flightLines.dispose();
    this.flightLines = flights.length ? new FlightLines(flights, { arrival: cssColor("--model-arrival"), departure: cssColor("--model-departure"), path: cssColor("--model-path"), pad: cssColor("--model-mark"), chosen: cssColor("--model-chosen") }) : null;
    if (this.flightLines) this.scene.add(this.flightLines);
    this.draw();
  }

  // grips at a place: what hangs there follows them at once, the page hears of it when they are let go
  onHandle: ((name: string, to: { at: [number, number, number] } | { turn: Quat }, near: number) => void) | null = null;
  // while a grip is dragged: where that puts the other places that go along, and its own if that is not where the grip is.
  // `near`: the metres there that look like a finger's width
  onDrag: ((name: string, to: { at: [number, number, number] } | { turn: Quat }, near: number) => Turns) | null = null;
  setSteps(degrees: number) {
    this.steps = degrees;
    this.grips?.steps(degrees);
  }
  private steps = 0;
  private handle: Handle | null = null;
  private held3d = new Object3D();
  private grips: Grips | null = null;
  setHandle(handle: Handle | null) {
    if (!handle && !this.grips) return;
    if (!this.grips) {
      this.grips = new Grips(this.camera, this.renderer.domElement, {
        changed: this.draw,
        dragged: (turned) => {
          if (!this.handle) return;
          const { at, turn } = this.grip(), was = this.turns;
          this.turns = new Map([[this.handle.name.toLowerCase(), { at, turn }], ...(this.onDrag?.(this.handle.name, turned ? { turn } : { at }, this.nearAt(at)) ?? was)]);
          for (const { part, mesh } of this.meshes.values()) {
            const key = (part.slot ?? "").split("/")[0].toLowerCase();
            if (key && this.turns.get(key) !== was.get(key)) this.turnPart(part, mesh);
          }
          this.placeFrame();
        },
        held: (on, turned) => {
          this.controls.enabled = !on;
          cancelAnimationFrame(this.turning);
          // (the range looks around for what is in the way: too much for every step)
          if (this.ranges) this.ranges.group.visible = !on;
          if (on || !this.handle) return;
          this.hullChanged();
          const { at, turn } = this.grip();
          this.onHandle?.(this.handle.name, turned ? { turn } : { at }, this.nearAt(at));
        },
      });
      this.grips.steps(this.steps);
      this.scene.add(this.held3d, ...this.grips.helpers);
    }
    this.handle = handle;
    if (handle && !this.grips.dragging) {
      this.held3d.position.set(handle.at[0], handle.at[1], -handle.at[2]);
      this.held3d.quaternion.set(-handle.turn[0], -handle.turn[1], handle.turn[2], handle.turn[3]).normalize();
      this.held3d.updateMatrixWorld();
    }
    this.grips.hold(handle && this.held3d, handle?.still);
    this.draw();
  }
  private nearAt(at: readonly number[]): number {
    const away = this.camera.position.distanceTo(new Vector3(at[0], at[1], -at[2]));
    return (kNearPixels * 2 * away * Math.tan((this.camera.fov * Math.PI) / 360)) / Math.max(1, this.host.clientHeight);
  }
  // what is dropped on the picture (page coordinates): the ring near it, else the place on the floor through the middle
  under(x: number, y: number): { mark: string; at: [number, number, number] | null } {
    const r = this.renderer.domElement.getBoundingClientRect(), ray = new Raycaster();
    this.camera.updateMatrixWorld();
    const mark = this.markAt(x, y, 2 * kNearPixels);
    ray.setFromCamera(new Vector2(((x - r.left) / r.width) * 2 - 1, 1 - ((y - r.top) / r.height) * 2), this.camera);
    const at = ray.ray.intersectPlane(new Plane(new Vector3(0, 1, 0), 0), new Vector3());
    return { mark, at: at && at.distanceTo(this.controls.target) < this.radius * 6 ? [at.x, 0, -at.z] : null };
  }
  private markAt(x: number, y: number, least: number): string {
    const r = this.renderer.domElement.getBoundingClientRect();
    let best = "";
    for (const { name, at } of this.marks) {
      const p = new Vector3(at[0], at[1], -at[2]).project(this.camera);
      const d = Math.hypot(((p.x + 1) / 2) * r.width + r.left - x, ((1 - p.y) / 2) * r.height + r.top - y);
      if (p.z < 1 && d < least) best = name, least = d;
    }
    return best;
  }
  private grip(): { at: [number, number, number]; turn: Quat } {
    const { position: p, quaternion: q } = this.held3d;
    return { at: [p.x, p.y, -p.z], turn: [-q.x, -q.y, q.z, q.w] };
  }

  private turnPart(p: ShownPart, mesh: Mesh) {
    const to = p.slot && p.turn ? this.turns.get(p.slot.split("/")[0].toLowerCase()) : undefined;
    if (to) {
      const [x, y, z, w] = times(to.turn, inverse(p.turn!));
      mesh.quaternion.set(-x, -y, z, w).normalize();  // (z is mirrored here)
      const at = new Vector3(to.at[0], to.at[1], -to.at[2]);
      const was = p.at ? new Vector3(p.at[0], p.at[1], -p.at[2]) : at.clone();
      mesh.position.copy(at).sub(was.applyQuaternion(mesh.quaternion));
    } else {
      mesh.quaternion.copy(new Quaternion());
      mesh.position.set(0, 0, 0);
    }
    if (p.place) {
      const { at: [x, y, z], turn: [i, j, k, w] } = p.place;
      mesh.position.add(new Vector3(x, y, -z).applyQuaternion(mesh.quaternion));
      mesh.quaternion.multiply(new Quaternion(-i, -j, k, w).normalize());
    }
    const open = p.door && this.doors.get(p.door.id);
    if (open !== undefined) {
      const at = doorMatrix(p.door!.way, open).multiply(new Matrix4().compose(mesh.position, mesh.quaternion, mesh.scale));
      mesh.position.setFromMatrixPosition(at);
      mesh.quaternion.setFromRotationMatrix(at);
    }
    for (const m of this.motionsOf(p)) {
      const far = this.motionAt.get(m.id);
      if (far === undefined) continue;
      const at = doorMatrix(m.way, far).multiply(new Matrix4().compose(mesh.position, mesh.quaternion, mesh.scale));
      mesh.position.setFromMatrixPosition(at);
      mesh.quaternion.setFromRotationMatrix(at);
    }
    mesh.updateMatrixWorld();
  }

  // The movements of the hull (landing gear, canopy, hatches), at the speed they have in the game
  private motionsOf(p: ShownPart): readonly PartMotion[] {
    if (!this.others) return p.motions ?? [];
    return (p.slot ? this.others.slots[p.slot.split("/")[0]] : this.others.parts[p.name]) ?? [];
  }
  // ways that are not saved yet, in place of those the parts came with
  setMotions(ways: MotionWays | null) {
    if (ways === this.others) return;
    this.others = ways;
    this.showMotions();
  }
  get motions(): MotionState[] {
    const out = new Map<string, MotionState>();
    for (const { part } of this.meshes.values())
      for (const m of this.motionsOf(part))
        if (!out.has(m.id)) out.set(m.id, { id: m.id, seconds: m.seconds, back: m.back, at: this.motionAt.get(m.id) ?? 0, runs: this.running.has(m.id) });
    return [...out.values()];
  }
  setMotion(id: string, at: number) {
    this.running.delete(id);
    this.motionAt.set(id, at);
    this.showMotions(id);
    this.onMotion?.();
  }
  // on its way there (1) or back (0); null: stops where it is
  runMotion(id: string, to: number | null) {
    if (to === null) this.running.delete(id);
    else this.running.set(id, to);
    this.onMotion?.();
    if (this.motionFrame || !this.running.size) return;
    let last = performance.now();
    const step = (now: number) => {
      this.motionFrame = 0;
      const seconds = Math.min(0.1, Math.max(0, now - last) / 1000), known = new Map(this.motions.map((m) => [m.id, m]));
      last = now;
      for (const [id, to] of [...this.running]) {
        const m = known.get(id);
        if (!m) {
          this.running.delete(id);
          continue;
        }
        let at = m.at + (to ? seconds / Math.max(0.05, m.seconds) : -seconds / Math.max(0.05, m.back));
        if (id === "loop") at %= 1;
        else if (to ? at >= 1 : at <= 0) at = to, this.running.delete(id);
        this.motionAt.set(id, at);
        this.showMotions(id);
      }
      this.onMotion?.();
      if (this.running.size) this.motionFrame = requestAnimationFrame(step);
      else this.hullChanged(), this.draw();
    };
    this.motionFrame = requestAnimationFrame(step);
  }
  private showMotions(id?: string) {
    for (const { part, mesh } of this.meshes.values())
      if (id === undefined ? part.motions?.length || part.slot || this.others : this.motionsOf(part).some((m) => m.id === id)) this.turnPart(part, mesh);
    this.draw();
  }

  private hullChanged() {
    this.stale = true;
    this.hullSent = false;
  }
  // the place whose way and firing range are drawn; null: none
  setAim(aim: Aim | null) {
    if (aim === this.aim) return;
    if (aim?.slot && aim.slot !== this.aim?.slot) this.lookOnto(aim);
    this.aim = aim;
    this.stale = true;
    this.draw();
  }

  // "Try out" (PlayPanel.tsx): dust and shots around the ship until the next run or null
  play(setup: Omit<PlaySetup, "radius"> | null): PlayStage | null {
    this.playing?.dispose();
    this.playing = null;
    if (setup) {
      cancelAnimationFrame(this.turning);
      const { camera, controls } = this;
      this.playing = new PlayStage(
        { camera, target: controls.target, muzzle: (g, unseen) => this.muzzleOf(g, unseen), redraw: () => (controls.update(), this.render()) },
        { ...setup, radius: this.radius }, { dust: cssColor("--model-dust"), shot: cssColor("--model-shot") });
      this.scene.add(this.playing.group);
      if (setup.view) {  // from behind and above, where the shots go
        const far = camera.position.distanceTo(controls.target);
        camera.position.copy(controls.target).addScaledVector(new Vector3(setup.view === "side" ? 0.6 : 0, 0.32, -this.front).normalize(), far);
      }
    }
    if (this.grid) this.grid.visible = this.gridOn && !this.playing;
    this.draw();
    return this.playing;
  }

  // where a gun's shots leave it and which way: ahead when it can point there and nothing of its ship is in between
  private muzzleOf({ slot, item, range }: PlayGun, unseen: boolean): Muzzle | null {
    const key = slot.toLowerCase(), b = new Box3(), turret = item.class.includes("turret"), place = this.turns.get(key);
    let turn: Quat | undefined = place?.turn;
    const others: Mesh[] = [];
    for (const { part, mesh } of this.meshes.values()) {
      if (startsHidden(part) || !mesh.visible || !part.bounds) continue;
      if (!slot || (part.slot ?? "").split("/")[0].toLowerCase() === key) {
        b.union(box(part.shape!).applyMatrix4(mesh.matrixWorld));
        turn ??= part.turn;
      } else others.push(mesh);
    }
    if (b.isEmpty() && !unseen) return null;
    // (a gun by itself is read as its ship would hold it: its barrels ahead, along -z too)
    const own = turn ? rotate(turn, [0, 0, 1]) : [0, 0, 1], way = new Vector3(own[0], own[1], -own[2]);
    let sideways = 0, up = 0, ahead = true;
    if (slot && turret) {
      const [x, y, z] = turn ? rotate(inverse(turn), [0, 0, 1]) : [0, 0, 1];
      const to = [(Math.atan2(x, z) * 180) / Math.PI, (Math.asin(Math.max(-1, Math.min(1, y))) * 180) / Math.PI];
      // (no limits: all around, for what turns at all; nothing to see of it: launchers inside the hull, which reach everywhere)
      const within = (deg: number, turns: boolean | undefined, limit?: readonly [number, number]) => (turns ? !limit || (deg >= limit[0] - 0.5 && deg <= limit[1] + 0.5) : Math.abs(deg) < 1);
      ahead = b.isEmpty() || (within(to[0], range?.turns, range?.yaw) && within(to[1], range?.tilts, range?.tilt));
      if (ahead) [sideways, up] = to, way.set(0, 0, -1);
    }
    let at: Vector3[];
    if (range?.muzzles?.length && (!slot || place)) {
      const base = place?.at ?? [0, 0, 0];
      at = muzzlesOf(range).map((m) => {
        const [x, y, z] = rotate(turn ?? [0, 0, 0, 1], turnedMuzzle(range, m, sideways, up));
        return new Vector3(x + base[0], y + base[1], -(z + base[2]));
      });
    } else if (b.isEmpty()) at = [new Vector3(place?.at[0] ?? 0, place?.at[1] ?? 0, -(place?.at[2] ?? 0))];
    else {
      const size = b.getSize(new Vector3());
      at = [b.getCenter(new Vector3()).addScaledVector(way, Math.max(size.x, size.y, size.z) / 2)];
    }
    if (ahead && slot && turret && !b.isEmpty()) ahead = !at.some((from) => new Raycaster(from, way, 0, this.radius * 4).intersectObjects(others, false).length);
    return { at, way, ahead };
  }

  // round the model to the side a place is on, from in front and a little beside, with the model kept whole in view
  private lookOnto({ turn, at }: Aim) {
    const up = rotate(turn, [0, 1, 0]), beside = at[0] < 0 ? -1 : 1;
    const to = new Vector3(up[0] + 0.45 * beside, up[1] + (Math.abs(up[1]) < 0.3 ? 0.4 : 0), -(up[2] + 0.55)).normalize();
    const from = this.camera.position.clone().sub(this.controls.target), far = from.length(), start = performance.now();
    from.normalize();
    // (straight across from it there is no shortest way round: a little to the side there is)
    if (from.dot(to) < -0.99) from.add(new Vector3(0.1 * beside, 0, 0.1)).normalize();
    cancelAnimationFrame(this.turning);
    const step = () => {
      const s = Math.min(1, (performance.now() - start) / 450), eased = s * s * (3 - 2 * s);
      this.camera.position.copy(from).lerp(to, eased).normalize().multiplyScalar(far).add(this.controls.target);
      this.controls.update();
      this.draw();
      if (s < 1) this.turning = requestAnimationFrame(step);
    };
    step();
  }

  // one shot of that gun, in degrees sideways and up; null: none
  pointAt(way: [number, number] | null) {
    if (!this.sight || !this.ranges) return;
    this.ranges.point(this.sight, way);
    this.draw();
  }

  // the rays are cast in a worker, one gun at a time: what is asked meanwhile waits, and only the newest of it
  private askSight(aim: Aim & { range: FiringRange }) {
    this.waitingAim = aim;
    if (this.asking) return;
    if (!this.rays) {
      this.rays = new Worker(new URL("./fire.worker.ts", import.meta.url), { type: "module" });
      this.rays.onmessage = ({ data }: MessageEvent<FireAnswer>) => {
        const asked = this.asking;
        this.asking = null;
        if ("error" in data) console.error("field of fire: " + data.error);
        else if (asked && this.aim?.range && this.aim.slot === asked.slot && this.ranges) {
          this.sight = new Sight(asked, data.field);
          this.ranges.show(this.sight);
          this.onSight?.(this.sight);
          this.draw();
        }
        if (this.waitingAim) this.askSight(this.waitingAim);
      };
      this.rays.onerror = () => (this.asking = null);
    }
    this.waitingAim = null;
    this.asking = aim;
    const hull = this.hullSent ? undefined : this.hullParts();
    this.hullSent = true;
    this.rays.postMessage({ id: 0, hull, gun: { at: aim.at, turn: aim.turn, slot: aim.slot, range: aim.range } } satisfies FireQuestion);
  }
  private hullParts(): HullPart[] {
    const out: HullPart[] = [];
    for (const { part, mesh } of this.meshes.values()) {
      const { index, attributes: { position } } = mesh.geometry;
      if (!mesh.visible || startsHidden(part) || !index || !position) continue;
      mesh.updateMatrixWorld();
      const packed = "isInterleavedBufferAttribute" in position && position.isInterleavedBufferAttribute ? (position as InterleavedBufferAttribute) : null;
      let array = packed ? packed.data.array : (position as BufferAttribute).array, stride = packed ? packed.data.stride : position.itemSize, offset = packed ? packed.offset : 0;
      if (!(array instanceof Float32Array)) {  // (packed into fewer bits)
        const plain = new Float32Array(position.count * 3);
        for (let i = 0; i < position.count; ++i) plain[i * 3] = position.getX(i), plain[i * 3 + 1] = position.getY(i), plain[i * 3 + 2] = position.getZ(i);
        array = plain, stride = 3, offset = 0;
      }
      out.push({
        array: array as Float32Array, stride, offset, index: index.array, matrix: mesh.matrixWorld.toArray(),
        ranges: part.groups.filter((g) => g.count && !g.effect).map(({ first, count }) => ({ first, count })),  // (light stops no shot)
        owner: (part.slot ?? "").split("/")[0].toLowerCase(),
      });
    }
    return out;
  }

  private drawRange() {
    this.stale = false;
    if (!this.aim && !this.ranges) return;
    ++this.looks;
    if (!this.ranges) {
      this.ranges = new RangeView(cssColor("--model-range"), cssColor("--model-range-blocked"));
      this.scene.add(this.ranges.group);
    }
    const own = this.aim?.slot.toLowerCase();
    // a gun by itself fills its view; on a ship large enough to see and small enough to see the ship
    // a narrow range reaches past the barrels, which would hide it
    const span = this.aim?.range ? cellsOf(this.aim.range).yaw : [0, 0];
    const reach = this.aim?.range && span[1] - span[0] < 90 ? (own ? 1.8 : 2.4) : 1;
    const size = reach * (own ? Math.min(this.radius * 0.4, Math.max(this.radius * 0.25, 25)) : this.radius * 0.75);
    this.ranges.update(this.aim, size);
    if (!own || !this.aim?.range) {
      this.sight = null;
      this.ranges.show(null);
      this.onSight?.(null);
      return;
    }
    // (while a place is dragged what was seen last stays until there is something newer; another gun's view is not its own)
    if (this.sight?.aim.slot !== this.aim.slot) this.ranges.show(this.sight = null);
    this.askSight({ ...this.aim, range: this.aim.range });
  }

  // a model's materials; null: it has none, everything stays plain. `more`: they join those of the model shown
  setMaterials(data: Record<string, MaterialData> | undefined, more = false) {
    if (more && this.game) {
      this.game.add(data ?? {});
      return;
    }
    this.game?.dispose();
    this.game = data ? new GameMaterials(data, this.owner.paint, this.owner.logo) : null;
    this.lighting();
    this.dressAll();
  }

  // whose paint and logo it wears; their pictures come with the next loadTextures(wanted())
  setOwner(paint: Paint | null, logo: string) {
    if (paint === this.owner.paint && logo === this.owner.logo) return;
    this.owner = { paint, logo };
    this.game?.setOwner(paint, logo);
    this.game?.refresh();
    this.dressAll();
  }

  setLight(setting: LightSetting) {
    if (setting === this.setting) return;
    this.setting = setting;
    this.lighting();
    this.draw();
  }

  wanted(): Wanted[] {
    return this.game?.wanted() ?? [];
  }

  // textures have arrived: the materials that are complete now show
  refresh() {
    if (this.game?.refresh()) this.dressAll();
  }

  // worth textures twice as fine: a large picture, and room for them (four times the bytes)
  wantsFine(): boolean {
    return Math.max(this.host.clientWidth, this.host.clientHeight) * window.devicePixelRatio > 1100 && textureBytes().used * 4 < kTextureBudget;
  }

  private dressAll() {
    for (const { part, mesh } of this.meshes.values()) this.dress(part, mesh);
    this.thin();
    this.draw();
    this.move();
  }

  // Plumes, holograms and screens move only while they are asked for ("Light effects"), textured, and to be seen; else
  // no frame is drawn that nothing asked for
  private moves(): boolean {
    if (this.cued && this.held === null && this.seen && !document.hidden && this.meshes.size) return true;
    if (this.wireframe) return false;  // (edges show no texture)
    if (this.held !== null || !this.seen || document.hidden || !this.textured || !this.light.visible || !this.game) return false;
    for (const { part, mesh } of this.meshes.values())
      if (mesh.visible && part.groups.some((g) => g.count && this.game!.moving(g.material, part.moves))) return true;
    return false;
  }

  // An effect (libraries/effects.xml) again and again, its parts coming and going. Most are over in a tenth of a second: those run slower.
  // `pace`: how much, 1 as in the game
  private cued: { pace: number; length: number; at: number; there: Map<number, boolean> } | null = null;
  setCues(parts: readonly ShownPart[] | null): number {
    const cues = parts?.flatMap((p) => (p.cue && p.count ? [p.cue] : [])) ?? [];
    const length = Math.max(0, ...cues.map((c) => c.delay + c.duration + c.fadeout));
    if (this.cued && !length) for (const [id, { mesh }] of this.meshes) mesh.visible = !this.hiddenNow.has(id);
    this.cued = length ? { pace: Math.min(1, length / 1.5), length, at: 0, there: new Map() } : null;
    this.cue(0);
    this.move();
    return this.cued?.pace ?? 1;
  }
  private hiddenNow: ReadonlySet<number> = new Set();
  private cue(dt: number) {
    const c = this.cued;
    if (!c) return;
    c.at += dt;
    if (c.at > c.length * 1.25) c.at = 0, c.there.clear();  // a short pause between two
    for (const [id, { part, mesh }] of this.meshes) {
      if (!part.cue) continue;
      if (!c.there.has(id)) c.there.set(id, Math.random() * 100 < part.cue.chance);
      mesh.visible = !this.hiddenNow.has(id) && c.there.get(id)! && c.at >= part.cue.delay && c.at < part.cue.delay + part.cue.duration + part.cue.fadeout;
    }
  }

  private move = () => {
    if (this.ticking || !this.moves()) return;
    this.last = performance.now();
    const tick = (now: number) => {
      this.ticking = 0;
      if (!this.moves()) return;
      // 30 frames a second, as the game's animations are keyed; a pause is not caught up with
      if (now - this.last >= 32) {
        const dt = Math.min((now - this.last) / 1000, 0.1) * (this.cued?.pace ?? 1);
        this.seconds += dt;
        this.game?.advance(this.seconds);
        if (this.cued) this.cue(dt);
        this.last = now;
        this.render();
      }
      this.ticking = requestAnimationFrame(tick);
    };
    this.ticking = requestAnimationFrame(tick);
  };

  // the groups of a mesh and what each is drawn with. Plain: hull and light, one draw call per run; textured: one per
  // material
  private dress(p: ShownPart, mesh: Mesh<BufferGeometry, Material | Material[]>) {
    const effects = this.light.visible, split = mixed(p);
    if (this.wireframe) return this.wire(p, mesh, effects);
    if (mesh.children.length) mesh.children[0].visible = false;
    const materials: Material[] = [];
    const groups: { start: number; count: number; materialIndex: number }[] = [];
    for (const { material, first, count, effect } of p.groups) {
      if (!count) continue;
      const plain = split && effect ? this.light : this.material;
      let m: Material = plain === this.material && this.textured && this.game ? this.waiting : plain;
      if (this.textured && this.game) {
        const own = this.game.get(material, p.moves);
        if (own) m = split && effect && !effects ? this.none : own;
      }
      let at = materials.indexOf(m);
      if (at < 0) at = materials.push(m) - 1;
      const run = groups[groups.length - 1];
      if (run && run.materialIndex === at && run.start + run.count === first) run.count += count;
      else groups.push({ start: first, count, materialIndex: at });
    }
    mesh.geometry.groups = groups;
    mesh.material = materials;
  }

  // so many edges that they would fill the picture show faintly: where many lie, it is brighter
  private thin() {
    if (!this.wireframe) return;
    let edges = 0;
    for (const { mesh } of this.meshes.values()) if (mesh.visible) edges += (mesh.children[0] as LineSegments).geometry.groups.reduce((n, g) => n + g.count / 2, 0);
    this.edges.opacity = Math.min(1, Math.max(0.05, (0.4 * this.host.clientWidth * this.host.clientHeight) / Math.max(edges, 1)));
  }

  // a part as its edges, in one colour: they hang at its mesh, which moves and hides them but draws nothing itself
  private wire(p: ShownPart, mesh: Mesh<BufferGeometry, Material | Material[]>, effects: boolean) {
    mesh.material = this.none;
    if (!mesh.children.length) {
      const { index } = p.buffers.edges(), g = new BufferGeometry().setIndex(index).setAttribute("position", p.buffers.attributes.position);
      g.boundingBox = mesh.geometry.boundingBox;
      g.boundingSphere = mesh.geometry.boundingSphere;
      p.buffers.geometries.push(g);
      mesh.add(new LineSegments(g, [this.edges, this.none]));
    }
    mesh.children[0].visible = true;
    const g = (mesh.children[0] as LineSegments).geometry, split = mixed(p), { ranges } = p.buffers.edges();
    g.groups = p.groups.flatMap(({ first, count, effect }) => {
      const r = ranges.get(rangeKey(first, count));
      return r ? [{ start: r[0], count: r[1], materialIndex: split && effect && !effects ? 1 : 0 }] : [];
    });
  }

  // disposing one geometry frees the buffers it shares with its siblings, which would then draw from nothing: they
  // go together, when the last part of their answer has left
  private remove(id: number, { part, mesh }: { part: ShownPart; mesh: Mesh<BufferGeometry, Material | Material[]> }) {
    this.scene.remove(mesh);
    this.meshes.delete(id);
    if (--part.buffers.users === 0) for (const g of part.buffers.geometries.splice(0)) g.dispose();
  }

  // the floor under these parts, sized to them
  floor(parts: Part[]) {
    if (this.grid) {
      this.scene.remove(this.grid);
      this.grid.dispose();
      this.grid = null;
    }
    const b = parts.some((p) => p.loose) ? this.around() : boundsOf(parts);
    if (!b || b.isEmpty()) return;
    const size = b.getSize(new Vector3());
    const span = Math.max(size.x, size.z, 1e-3);
    const step = niceStep(span / 8);
    const cells = 2 * Math.ceil((span * 0.75) / step);
    this.grid = new GridHelper(cells * step, cells, cssColor("--model-grid-axis"), cssColor("--model-grid"));
    this.grid.position.set(parts.some((p) => p.loose) ? (b.min.x + b.max.x) / 2 : 0, b.min.y, parts.some((p) => p.loose) ? (b.min.z + b.max.z) / 2 : 0);
    this.grid.material.transparent = true;
    this.scene.add(this.grid);
  }

  private around(): Box3 {
    const b = new Box3();
    for (const { part, mesh } of this.meshes.values()) if (mesh.visible) b.union(part.loose ? box(part.shape!).applyMatrix4(mesh.matrixWorld) : extent(part, this.light.visible));
    return b;
  }
  // The model became larger or smaller: how far one can go away and see follows, the camera stays
  grown() {
    const b = this.around();
    if (b.isEmpty()) return;
    const s = b.getBoundingSphere(new Sphere());
    this.radius = Math.max(s.radius, 1e-3);
    this.middle.copy(s.center);
    this.controls.minDistance = this.radius / 500;
    this.controls.maxDistance = this.radius * 20;
    this.floor([...this.meshes.values()].map((m) => m.part));
    if (this.grid) this.grid.visible = this.gridOn;
    this.draw();
  }

  // the visible parts fill the view; `reset` also looks from the front right again
  fit(reset = false, front = this.front) {
    if (reset && !this.walker) this.shut();
    cancelAnimationFrame(this.turning);
    this.front = front;
    this.placeSun();
    const b = this.around();
    if (!b.isEmpty() && !reset) for (const { points } of this.flights) for (const [x, y, z] of points) b.expandByPoint(new Vector3(x, y, -z));
    if (b.isEmpty()) return;
    const s = b.getBoundingSphere(new Sphere());
    this.radius = Math.max(s.radius, 1e-3);
    this.hullChanged();
    // the game's forward (+z) is -z here (docs/formats/xmf.md, "To OBJ")
    const dir = reset ? new Vector3(0.75, 0.5, front) : this.camera.position.clone().sub(this.controls.target);
    this.camera.fov = kFov;
    this.camera.updateProjectionMatrix();
    const tight = (this.spread = this.tight());
    this.middle.copy(s.center);
    this.controls.target.copy(s.center);
    this.camera.position.copy(s.center).addScaledVector(dir.normalize(), (this.radius / Math.sin(tight)) * 0.9);
    this.controls.minDistance = this.radius / 500;
    this.controls.maxDistance = this.radius * 20;
    if (reset) this.flight.usual();
    this.controls.update();
    this.draw();
  }

  // into the model, with the eyes at a place of the game (z ahead) and a wider look; without one in its middle, as tall
  // as a person. `ahead`: as the pilot looks, else at the middle of the room, or down the corridor. Returns what is in the way:
  // the pilot's own chair, which faces whoever comes in until they sit down
  enter(at: readonly number[] | null, ahead: boolean, seated: boolean): number[] {
    this.fit(true);
    const b = new Box3();
    for (const { part, mesh } of this.meshes.values()) if (mesh.visible) b.union(extent(part, false));
    const eyes = at ? new Vector3(at[0], at[1], -at[2]) : new Vector3(this.middle.x, b.min.y + 1.7, this.middle.z);
    const chairs = seated ? [...this.meshes].filter(([, { part }]) => /^part_(chair|trackball)/i.test(part.name)).map(([id, { part }]) => ({ id, back: /^part_chair_06/i.test(part.name), at: extent(part, false).getCenter(new Vector3()) })) : [];
    // the eyes are 0.6 m above the middle of the chair's back and 0.8 m behind it (101 of 141 ships). 17 ships, most of them
    // Boron, hang the cockpit metres above the hull: there the chair in the middle of the ship says where the pilot is
    const backs = chairs.filter((c) => c.back);
    let chair = backs.sort((a, b) => a.at.distanceTo(eyes) - b.at.distanceTo(eyes))[0];
    if (chair && eyes.y - chair.at.y > 1) {
      chair = backs.sort((a, b) => Math.abs(a.at.x) - Math.abs(b.at.x))[0];
      eyes.set(chair.at.x, chair.at.y + 0.6, chair.at.z + 0.8);
    }
    const way = this.middle.clone().sub(eyes).setY(0);
    const size = b.getSize(new Vector3());
    if (ahead) way.set(0, 0, -1);
    else if (way.lengthSq() < 0.25) way.set(size.x > size.z ? 1 : 0, 0, size.x > size.z ? 0 : -1);
    this.camera.fov = 70;
    this.camera.updateProjectionMatrix();
    this.spread = this.tight();
    this.camera.position.copy(eyes);
    this.controls.target.copy(eyes).addScaledVector(way.normalize(), Math.max(1, this.controls.minDistance * 1.5));
    this.flight.pace = 3;
    this.controls.update();
    this.draw();
    return chair ? chairs.filter((c) => c.at.distanceTo(chair.at) < 1.2).map((c) => c.id) : [];
  }

  // the doors as the model has them
  shut() {
    if (!this.doors.size) return;
    this.doors.clear();
    for (const { part, mesh } of this.meshes.values()) if (part.door) this.turnPart(part, mesh);
    this.draw();
  }

  // on foot from where the camera stands (enter); `there`: parts about to be shown. False where nobody can stand
  walk(there: readonly number[], sure: boolean, ended: () => void): boolean {
    this.walker?.dispose();
    cancelAnimationFrame(this.turning);
    const eyes = this.camera.position.clone(), pieces: Piece[] = [];
    const moving = [...this.meshes.values()].filter(({ part }) => part.door);
    for (const { part, mesh } of moving) {
      this.doors.set(part.door!.id, 0);
      this.turnPart(part, mesh);
    }
    const doors = new Doors(
      moving.filter(({ part }) => part.shape).map(({ part, mesh }) => ({ door: part.door!, box: box(part.shape!).applyMatrix4(mesh.matrixWorld) })),
      (id, open) => {
        this.doors.set(id, open);
        for (const { part, mesh } of moving) if (part.door!.id === id) this.turnPart(part, mesh);
      },
    );
    for (const [id, { part, mesh }] of this.meshes) {
      const { index, attributes: { position } } = mesh.geometry;
      if (!index || !position || (!mesh.visible && !there.includes(id)) || startsHidden(part) || part.light) continue;
      mesh.updateMatrixWorld();
      const ranges = part.groups.filter((g) => g.count && !g.effect);  // (light is no wall)
      const door = part.door ? doors.index(part.door.id) : -1;
      pieces.push({ position, index: index.array, ranges, matrix: mesh.matrixWorld, door: door < 0 ? undefined : { index: door, open: false }, seat: there.includes(id) });
      if (door < 0) continue;
      const { way } = part.door!;
      pieces.push({ position, index: index.array, ranges, matrix: doorMatrix(way, 1).multiply(doorMatrix(way, 0).invert()).multiply(mesh.matrixWorld), door: { index: door, open: true } });
    }
    const solid = new Solid(pieces, eyes, (i) => doors.passable(i)), foot = solid.stand(eyes, sure);
    if (!foot) return false;
    const way = this.controls.target.clone().sub(eyes).setY(0).normalize();
    this.walker = new Walker(solid, foot, way, this.controls, this.draw, () => {
      this.walker = null;
      ended();
    }, doors, (reaches) => this.onHand?.(reaches));
    return true;
  }
  stopWalking() {
    this.walker?.dispose();
  }

  // places taken out and not saved yet: what hangs there is not shown
  setGone(gone: ReadonlySet<string>) {
    this.takenOut = gone;
  }
  private takenOut: ReadonlySet<string> = new Set();

  show(hidden: ReadonlySet<number>, effects: boolean, wireframe: boolean, grid: boolean, textured: boolean) {
    this.hiddenNow = hidden;
    // (the range asks what is in the way, which costs a look around: only when that changed)
    for (const [id, { part, mesh }] of this.meshes) {
      const on = !hidden.has(id) && !(part.slot && this.takenOut.has(part.slot.split("/")[0].toLowerCase()));
      if (on === mesh.visible) continue;
      mesh.visible = on;
      if (!startsHidden(part)) this.hullChanged();  // (light and stand-ins are in nobody's way)
    }
    const other = wireframe !== this.wireframe;
    this.wireframe = wireframe;
    if (effects !== this.light.visible || textured !== this.textured) {
      this.light.visible = effects;
      this.textured = textured;
      this.lighting();
      this.dressAll();
    } else if (other) this.dressAll();
    this.gridOn = grid;
    if (this.grid) this.grid.visible = grid && !this.playing;
    this.draw();
    this.move();
  }

  // the sun stands ahead of the model, above and to one side, in the lamp as in the reflections
  private placeSun() {
    this.sun.position.set(0.55 * this.front, 0.75, this.front);
    this.scene.environmentRotation.y = this.front > 0 ? Math.PI : 0;
  }

  // Plain: two lamps. Textured, metal needs surroundings to reflect: a neutral room with a lamp at the camera, or
  // space: a sun that stands still ahead of the ship, a dark sky with a faint glow, and bloom around what shines
  private lighting() {
    const space = this.textured && this.setting === "space";
    if (this.textured && !this.environments[this.setting]) {
      const pmrem = new PMREMGenerator(this.renderer);
      const around = space ? new DarkSky() : new RoomEnvironment();
      this.environments[this.setting] = pmrem.fromScene(around, space ? 0.02 : 0.04);
      around.dispose();
      pmrem.dispose();
    }
    this.scene.environment = this.textured ? this.environments[this.setting]!.texture : null;
    this.scene.environmentIntensity = space ? 1 : 0.55;
    this.scene.background = cssColor(space ? "--model-space" : "--model-background");
    this.sky.intensity = space ? 0.1 : this.textured ? 0.25 : 0.9;
    this.key.visible = !space;
    this.key.intensity = this.textured ? 2.4 : 2.2;
    this.sun.visible = space;
    this.placeSun();
    this.renderer.toneMapping = this.textured ? NeutralToneMapping : NoToneMapping;
    this.game?.setLight(1, space);
    if (!space) this.dropComposer();
  }

  private compose() {
    if (this.composer) return this.composer;
    const w = Math.max(1, this.host.clientWidth), h = Math.max(1, this.host.clientHeight);
    // brighter than white stays so until the end; four samples, as the plain picture has
    const target = new WebGLRenderTarget(w, h, { type: HalfFloatType, samples: 4 });
    const all = new EffectComposer(this.renderer, target);
    all.setPixelRatio(window.devicePixelRatio);
    all.setSize(w, h);
    all.addPass(new RenderPass(this.scene, this.camera));
    // only from above white on: a lit hull does not glow
    const bloom = new UnrealBloomPass(new Vector2(w, h), 0.22, 0.4, 1);
    all.addPass(bloom);
    all.addPass(new OutputPass());
    return (this.composer = { all, bloom });
  }

  private dropComposer() {
    if (!this.composer) return;
    for (const pass of this.composer.all.passes) pass.dispose();
    this.composer.all.dispose();
    this.composer = null;
  }

  stats() {
    const all = [...this.meshes.values()];
    const visible = all.filter((m) => m.mesh.visible);
    this.render();
    const sum = (list: typeof all, of: (p: Part) => number) => list.reduce((n, m) => n + of(m.part), 0);
    return {
      meshes: all.length,
      visible: visible.length,
      total: sum(all, (p) => p.triangles),
      triangles: sum(visible, (p) => p.triangles - (this.light.visible ? 0 : lightTriangles(p))),
      light: sum(all, lightTriangles),  // in mixed parts
      canvas: [this.host.clientWidth, this.host.clientHeight],
      drawn: this.renderer.info.render.triangles,  // what the last frame gave the GPU (parts out of view are culled)
      vertices: sum(all, (p) => p.vertices),
      camera: this.camera.position.toArray(),
      size: boundsOf(all.map((m) => m.part))?.getSize(new Vector3()).toArray() ?? null,
      materials: this.progress(),
      textures: textureBytes(),
      geometry: [...new Set(all.map((m) => m.part.buffers))].reduce((n, b) =>
        n + b.index.array.byteLength + Object.values(b.attributes).reduce((k, a) => k + a.array.byteLength, 0), 0),
      calls: this.renderer.info.render.calls,
      frames: this.frames,
      moving: !!this.ticking,
      looks: this.looks,
    };
  }

  // where the camera stands, for a scene that takes this one's place
  stand(): Stand {
    return { position: this.camera.position.clone(), target: this.controls.target.clone(), middle: this.middle.clone(), radius: this.radius, spread: this.spread, fov: this.camera.fov, pace: this.flight.pace };
  }
  standAt(s: Stand) {
    cancelAnimationFrame(this.turning);
    this.radius = s.radius;
    this.controls.minDistance = s.radius / 500;
    this.controls.maxDistance = s.radius * 20;
    this.middle.copy(s.middle);
    this.controls.target.copy(s.target);
    this.camera.position.copy(s.position);
    this.camera.fov = s.fov;
    this.flight.pace = s.pace;
    this.camera.updateProjectionMatrix();
    this.spread = s.spread;
    this.hullChanged();
    this.controls.update();
    this.layout();
  }

  // materials whose pictures are there, of all
  progress() {
    return this.game?.progress() ?? { ready: 0, all: 0 };
  }

  dispose() {
    this.gone = true;
    this.walker?.dispose();
    this.playing?.dispose();
    cancelAnimationFrame(this.frame);
    cancelAnimationFrame(this.turning);
    cancelAnimationFrame(this.ticking);
    cancelAnimationFrame(this.motionFrame);
    this.watch.disconnect();
    document.removeEventListener("visibilitychange", this.move);
    this.resize.disconnect();
    this.flight.dispose();
    this.controls.dispose();
    this.grips?.dispose();
    this.setFrame([]);
    for (const m of this.ring ? [this.ring.off, this.ring.on] : []) m.map?.dispose(), m.dispose();
    for (const [id, m] of this.meshes) this.remove(id, m);
    this.grid?.dispose();
    this.ranges?.dispose();
    this.rays?.terminate();
    this.material.dispose();
    this.waiting.dispose();
    this.light.dispose();
    this.none.dispose();
    this.edges.dispose();
    this.game?.dispose();
    for (const e of Object.values(this.environments)) e.dispose();
    this.dropComposer();
    this.renderer.dispose();
    this.renderer.forceContextLoss();  // the browser keeps only a few WebGL contexts
    this.renderer.domElement.remove();
    if (window.__x4kitModel === this.hook) delete window.__x4kitModel;
  }

  // the smaller half angle of the view: what a sphere has to fit into
  private tight(): number {
    const half = (this.camera.fov * Math.PI) / 360;
    return Math.min(half, Math.atan(Math.tan(half) * this.camera.aspect));
  }

  // The box changes its shape when the equipment column or the large view opens: direction and target stay, and the
  // distance follows, so that what was in the frame still is (and closing it brings back the same picture).
  private layout() {
    const w = Math.max(1, this.host.clientWidth);
    const h = Math.max(1, this.host.clientHeight);
    this.renderer.setSize(w, h);
    this.composer?.all.setSize(w, h);
    this.camera.aspect = w / h;
    const tight = this.tight();
    if (this.spread) {
      const { target } = this.controls;
      this.camera.position.sub(target).multiplyScalar(Math.sin(this.spread) / Math.sin(tight)).add(target);
      this.controls.update();
    }
    this.spread = tight;
    this.walker?.place();
    this.draw();
  }

  private draw = () => {
    if (!this.frame) this.frame = requestAnimationFrame(() => this.render());
  };

  private render() {
    if (this.grid) {
      // from below it would lie across the model
      this.grid.material.opacity = this.camera.position.y < this.grid.position.y ? 0.12 : 1;
    }
    cancelAnimationFrame(this.frame);
    this.frame = 0;
    // near and far follow the zoom: a cockpit and a kilometre-long station in the same 24-bit depth buffer
    const d = this.camera.position.distanceTo(this.controls.target);
    // (and, flown away from what it turns about, the model itself)
    const away = this.camera.position.distanceTo(this.middle);
    this.camera.near = Math.max(Math.min(d, away) / 500, this.radius / 5000);
    if (this.walker) this.camera.near = 0.05;  // (nearer than a wall ever is)
    this.camera.far = Math.max(Math.max(d, away) + this.radius * 6, this.playing ? d + this.playing.reach : 0);
    this.camera.updateProjectionMatrix();
    ++this.frames;
    if (this.stale) this.drawRange();
    if (this.textured && this.setting === "space") this.compose().all.render();
    else this.renderer.render(this.scene, this.camera);
  }
}
