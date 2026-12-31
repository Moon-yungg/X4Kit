// Where a gun can fire, drawn into the 3D view (modelScene.ts): one glass shell about the gun's pivot, blue where a shot gets
// away, red where its own ship is in the way further out, and ending at the ship where that is nearer than the shell. So its
// size does not have to match the ship's. The same directions, laid flat, are FireMap.tsx.
// What is in the way is looked at from the muzzles, as the game does (fireRays.ts), in a worker: until it answers all is blue.
import {
  BufferAttribute, BufferGeometry, ClampToEdgeWrapping, Color, DataTexture, DoubleSide, FloatType, Group, LinearFilter, LineBasicMaterial, LineSegments, Mesh,
  RedFormat, RepeatWrapping, ShaderMaterial, UnsignedByteType, Vector3, type Material,
} from "three";
import { inverse, rotate, type Quat } from "./angles";
import { cellsOf, directionOf, type FiringRange } from "./fireAngles";
import { kFree, muzzlesOf, turnedMuzzle, type FireField } from "./fireRays";

// what to show of one mount; game space
export interface Aim {
  at: [number, number, number];
  turn: Quat;
  range: FiringRange | null;  // null: only which way it faces
  slot: string;               // its own parts do not stand in its way; "": a gun by itself, with nothing around it
}

const rad = Math.PI / 180;
const scenePlace = (v: readonly number[]) => new Vector3(v[0], v[1], -v[2]);  // the view mirrors the game's z

// what a gun sees of its ship
export class Sight {
  readonly free: number;  // the share of its range without the ship in the way
  readonly nose: number;  // where the ship's front is, in degrees sideways as the gun counts them
  constructor(readonly aim: Aim & { range: FiringRange }, readonly field: FireField) {
    const { tilt } = cellsOf(aim.range), { across, high, far } = field;
    let clear = 0, all = 0;
    for (let i = 0; i < high; ++i) {
      const weight = Math.cos((tilt[0] + ((tilt[1] - tilt[0]) * (i + 0.5)) / high) * rad);  // (rings get smaller towards the top)
      for (let k = 0; k < across; ++k) all += weight, far[i * across + k] < kFree && (clear -= weight);
    }
    this.free = all ? 1 + clear / all : 1;
    const front = rotate(inverse(aim.turn), [0, 0, 1]);
    this.nose = Math.atan2(front[0], front[2]) / rad;
  }

  private cell(yaw: number, tilt: number): number {
    const r = cellsOf(this.aim.range), { across, high } = this.field;
    const turned = yaw < r.yaw[0] - 1e-6 ? yaw + 360 : yaw > r.yaw[1] + 1e-6 ? yaw - 360 : yaw;
    const on = (v: number, [a, b]: [number, number], n: number) => Math.min(n - 1, Math.max(0, Math.floor(((v - a) / (b - a)) * n)));
    return on(tilt, r.tilt, high) * across + on(turned, r.yaw, across);
  }
  // how far a shot that way gets from its muzzle before it meets the ship; null: past it
  distance(yaw: number, tilt: number): number | null {
    const far = this.field.far[this.cell(yaw, tilt)];
    return far < kFree ? far : null;
  }
  // where that shot leaves the gun, in the gun's space
  from(yaw: number, tilt: number): [number, number, number] {
    return turnedMuzzle(this.aim.range, muzzlesOf(this.aim.range)[this.field.muzzle[this.cell(yaw, tilt)]], yaw, tilt);
  }
}

const vertex = /* glsl */ `
  attribute vec2 cell;
  varying vec3 at;
  varying vec2 on;
  void main() {
    vec4 w = modelMatrix * vec4(position, 1.0);
    at = w.xyz, on = cell;
    gl_Position = projectionMatrix * viewMatrix * w;
  }`;
// `blockedMap`: 1 where the ship is in the way, smooth between the cells; `farMap`: how far from the pivot it is there
const seen = /* glsl */ `
  varying vec3 at;
  varying vec2 on;
  uniform vec3 pivot, free, blocked;
  uniform sampler2D blockedMap, farMap;
  uniform float alone;
  float share() { return alone > 0.5 ? 0.0 : texture2D(blockedMap, on).r; }
  bool past() { return alone < 0.5 && texture2D(farMap, on).r < distance(at, pivot); }`;

export class RangeView {
  readonly group = new Group();
  private pivot = { value: new Vector3() };
  private alone = { value: 1 };
  private blockedMap = { value: null as DataTexture | null };
  private farMap = { value: null as DataTexture | null };
  private shell: ShaderMaterial;
  private lines: ShaderMaterial;
  private arrow: LineBasicMaterial;
  private ray: LineBasicMaterial;
  private pointer: LineSegments | null = null;
  private size = 1;
  private colours: { free: Color; blocked: Color };

  constructor(free: Color, blocked: Color) {
    this.colours = { free, blocked };
    const uniforms = { pivot: this.pivot, blockedMap: this.blockedMap, farMap: this.farMap, alone: this.alone, blocked: { value: blocked }, free: { value: free } };
    const see = { side: DoubleSide, transparent: true, depthWrite: false, uniforms, vertexShader: vertex };
    this.shell = new ShaderMaterial({
      ...see,
      fragmentShader: /* glsl */ `
        ${seen}
        void main() {
          // the ship is nearer than the shell: here it ends
          if (past()) discard;
          float part = share();
          // like glass: clear where it is looked through, bright at its rim and where free and blocked meet
          float rim = pow(1.0 - abs(dot(normalize(at - pivot), normalize(cameraPosition - at))), 3.0), seam = 1.0 - abs(part * 2.0 - 1.0);
          gl_FragColor = part > 0.5 ? vec4(blocked, 0.38 + 0.2 * rim + 0.4 * seam) : vec4(free, 0.08 + 0.3 * rim + 0.4 * seam);
          #include <colorspace_fragment>
        }`,
    });
    this.lines = new ShaderMaterial({
      ...see,
      fragmentShader: /* glsl */ `
        ${seen}
        void main() {
          if (past()) discard;
          gl_FragColor = vec4(share() > 0.5 ? blocked : free, 0.6);
          #include <colorspace_fragment>
        }`,
    });
    this.arrow = new LineBasicMaterial({ color: free, transparent: true, depthTest: false });
    this.ray = new LineBasicMaterial({ color: free, transparent: true, depthTest: false });
  }

  // what the gun sees, once the worker has said; null: nothing to say about free and blocked
  show(sight: Sight | null) {
    this.forget();
    this.alone.value = sight ? 0 : 1;
    if (!sight) return;
    const { across, high, far, pivotFar } = sight.field, { yaw } = cellsOf(sight.aim.range);
    this.blockedMap.value = new DataTexture(Uint8Array.from(far, (v) => (v < kFree ? 255 : 0)), across, high, RedFormat, UnsignedByteType);
    this.blockedMap.value.magFilter = this.blockedMap.value.minFilter = LinearFilter;
    this.blockedMap.value.unpackAlignment = 1;
    this.farMap.value = new DataTexture(pivotFar, across, high, RedFormat, FloatType);
    for (const m of [this.blockedMap.value, this.farMap.value]) {
      m.wrapS = yaw[1] - yaw[0] > 359 ? RepeatWrapping : ClampToEdgeWrapping;
      m.needsUpdate = true;
    }
  }
  private forget() {
    for (const m of [this.blockedMap, this.farMap]) m.value?.dispose(), (m.value = null);
  }

  pivotPoint(): Vector3 | null {
    return this.group.children.length ? this.pivot.value.clone() : null;
  }

  private clear() {
    for (const o of [...this.group.children]) {
      this.group.remove(o);
      (o as Mesh).geometry.dispose();
    }
    this.pointer = null;
  }

  private add(positions: number[], how: Material, cells?: number[], index?: number[]) {
    const g = new BufferGeometry().setAttribute("position", new BufferAttribute(new Float32Array(positions), 3));
    if (cells) g.setAttribute("cell", new BufferAttribute(new Float32Array(cells), 2));
    if (index) g.setIndex(index);
    const o = index ? new Mesh(g, how) : new LineSegments(g, how);
    o.renderOrder = index ? 10 : how === this.lines ? 11 : 12;
    o.frustumCulled = false;
    this.group.add(o);
    return o;
  }

  private place(aim: Aim) {
    const off = rotate(aim.turn, aim.range?.at ?? [0, 0, 0]), pivot = aim.at.map((v, i) => v + off[i]);
    return (way: readonly number[], far: number) => {
      const w = rotate(aim.turn, way);
      return scenePlace(pivot.map((v, i) => v + w[i] * far)).toArray();
    };
  }

  // `size`: the radius of what is drawn; what is in the way comes by show()
  update(aim: Aim | null, size: number) {
    this.clear();
    this.size = size;
    if (!aim) return;
    const point = this.place(aim);
    this.pivot.value.fromArray(point([0, 0, 1], 0));
    // which way it faces, and which way is up for it
    const tip = [0, 0, 1], line: number[] = [...point(tip, 0), ...point(tip, size * 1.12)];
    for (const [x, y] of [[0.05, 0], [-0.05, 0], [0, 0.05], [0, -0.05]]) line.push(...point(tip, size * 1.12), ...point([x, y, 1], size * 1.02));
    this.add(line, this.arrow);
    if (!aim.range) return;

    const { yaw, tilt } = cellsOf(aim.range);
    const cell = (y: number, x: number) => [(y - yaw[0]) / (yaw[1] - yaw[0]), (x - tilt[0]) / (tilt[1] - tilt[0])];

    const around = Math.max(2, Math.ceil((yaw[1] - yaw[0]) / 2)), high = Math.max(2, Math.ceil((tilt[1] - tilt[0]) / 2));
    const shell: number[] = [], cells: number[] = [], index: number[] = [];
    for (let i = 0; i <= high; ++i)
      for (let k = 0; k <= around; ++k) {
        shell.push(...point(directionOf(yaw[0] + ((yaw[1] - yaw[0]) * k) / around, tilt[0] + ((tilt[1] - tilt[0]) * i) / high), size));
        cells.push(k / around, i / high);
        if (i === high || k === around) continue;
        const a = i * (around + 1) + k, b = a + around + 1;
        index.push(a, a + 1, b, b, a + 1, b + 1);
      }
    this.add(shell, this.shell, cells, index);

    // only the outline: its limits, and the way from the gun to their corners
    const edges: number[] = [], edgeCells: number[] = [];
    const line2 = (from: [number, number], to: [number, number], near = size) => {
      edges.push(...point(directionOf(...from), near), ...point(directionOf(...to), size));
      edgeCells.push(...cell(...from), ...cell(...to));
    };
    const arc = (of: (s: number) => [number, number], n: number) => {
      for (let i = 0; i < n; ++i) line2(of(i / n), of((i + 1) / n));
    };
    for (const x of tilt) if (Math.abs(x) < 89) arc((s) => [yaw[0] + (yaw[1] - yaw[0]) * s, x], around);
    if (yaw[1] - yaw[0] < 359)
      for (const y of yaw) {
        arc((s) => [y, tilt[0] + (tilt[1] - tilt[0]) * s], high);
        for (const x of tilt) line2([y, x], [y, x], size * 0.02);
      }
    this.add(edges, this.lines, edgeCells);
  }

  // one shot, from the gun to the ship or past it; null: none
  point(sight: Sight, way: [number, number] | null) {
    if (this.pointer) {
      this.group.remove(this.pointer);
      this.pointer.geometry.dispose();
      this.pointer = null;
    }
    if (!way) return;
    const { at, turn } = sight.aim, far = sight.distance(...way), w = rotate(turn, directionOf(...way)), off = rotate(turn, sight.from(...way));
    const to = (m: number) => scenePlace(at.map((v, i) => v + off[i] + w[i] * m)).toArray();
    this.ray.color.copy(far === null ? this.colours.free : this.colours.blocked);
    this.pointer = this.add([...to(0), ...to(far ?? this.size * 4)], this.ray) as LineSegments;
  }

  dispose() {
    this.clear();
    this.forget();
    for (const m of [this.shell, this.lines, this.arrow, this.ray]) m.dispose();
  }
}
