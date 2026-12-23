// Where a gun can fire, drawn into the 3D view (modelScene.ts): one glass shell about the gun's pivot, blue where a shot gets
// away, red where its own ship is in the way further out, and ending at the ship where that is nearer than the shell. So its
// size does not have to match the ship's. The same directions, laid flat, are FireMap.tsx.
// What is in the way is looked at from the pivot: a cube map of the distances to the hull, read back once per change.
import {
  BufferAttribute, BufferGeometry, Color, CubeCamera, DoubleSide, FloatType, Group, LineBasicMaterial, LineSegments, Mesh,
  NearestFilter, RGBAFormat, Scene, ShaderMaterial, Vector3, WebGLCubeRenderTarget, type WebGLRenderer, type Material,
} from "three";
import { inverse, rotate, type Quat } from "./angles";

// host model.slots / model.info: degrees from straight ahead, up and to the right positive; no limits: all around
export interface FiringRange {
  turns: boolean;
  tilts: boolean;
  yaw?: [number, number];
  tilt?: [number, number];
  at?: [number, number, number];  // the pivot, from where the gun is fixed
}

// what to show of one mount; game space
export interface Aim {
  at: [number, number, number];
  turn: Quat;
  range: FiringRange | null;  // null: only which way it faces
  slot: string;               // its own parts do not stand in its way; "": a gun by itself, with nothing around it
}

// a solid part around it, and which of its indices are solid
export interface Hull {
  mesh: Mesh<BufferGeometry, Material | Material[]>;
  solid: { first: number; count: number }[];
}

const rad = Math.PI / 180;
export const directionOf = (yaw: number, tilt: number): [number, number, number] =>
  [Math.sin(yaw * rad) * Math.cos(tilt * rad), Math.sin(tilt * rad), Math.cos(yaw * rad) * Math.cos(tilt * rad)];

// what does not move at all is a narrow strip, so that it still shows
export function cellsOf(r: FiringRange): { yaw: [number, number]; tilt: [number, number] } {
  const wide = ([a, b]: [number, number]): [number, number] => (b - a < 2 ? [(a + b) / 2 - 1, (a + b) / 2 + 1] : [a, b]);
  return { yaw: wide(r.turns ? (r.yaw ?? [-180, 180]) : [0, 0]), tilt: wide(r.tilts ? (r.tilt ?? [-90, 90]) : [0, 0]) };
}

const scenePlace = (v: readonly number[]) => new Vector3(v[0], v[1], -v[2]);  // the view mirrors the game's z

const kCube = 512;  // pixels of a side
const kNothing = 60000;
const kFar = kNothing - 1000;

// where a direction lies in a cube map, as WebGL has it: the face, and across and up it from 0 to 1
export function cubePlace([x, y, z]: readonly number[]): [number, number, number] {
  const X = Math.abs(x), Y = Math.abs(y), Z = Math.abs(z);
  const on = (face: number, s: number, t: number, far: number): [number, number, number] => [face, (s / far + 1) / 2, (t / far + 1) / 2];
  if (X >= Y && X >= Z) return x > 0 ? on(0, -z, -y, X) : on(1, z, -y, X);
  if (Y >= Z) return y > 0 ? on(2, x, z, Y) : on(3, x, -z, Y);
  return z > 0 ? on(4, x, -y, Z) : on(5, -x, -y, Z);
}

// what a gun sees of its ship
export class Sight {
  readonly free: number;  // the share of its range without the ship in the way
  readonly nose: number;  // where the ship's front is, in degrees sideways as the gun counts them
  constructor(readonly aim: Aim & { range: FiringRange }, private size: number, private faces: Float32Array[]) {
    const { yaw, tilt } = cellsOf(aim.range);
    let clear = 0, all = 0;
    const across = Math.max(8, Math.ceil((yaw[1] - yaw[0]) / 2)), high = Math.max(8, Math.ceil((tilt[1] - tilt[0]) / 2));
    for (let i = 0; i < high; ++i) {
      const up = tilt[0] + ((tilt[1] - tilt[0]) * (i + 0.5)) / high, weight = Math.cos(up * rad);  // (rings get smaller towards the top)
      for (let k = 0; k < across; ++k) {
        all += weight;
        if (this.distance(yaw[0] + ((yaw[1] - yaw[0]) * (k + 0.5)) / across, up) === null) clear += weight;
      }
    }
    this.free = all ? clear / all : 1;
    const front = rotate(inverse(aim.turn), [0, 0, 1]);
    this.nose = Math.atan2(front[0], front[2]) / rad;
  }

  // how far a shot that way gets before it meets the ship; null: past it
  distance(yaw: number, tilt: number): number | null {
    const w = rotate(this.aim.turn, directionOf(yaw, tilt));
    const [face, s, t] = cubePlace([w[0], w[1], -w[2]]);
    const px = (v: number) => Math.min(this.size - 1, Math.max(0, Math.floor(v * this.size)));
    const far = this.faces[face][(px(t) * this.size + px(s)) * 4];
    return far < kFar ? far : null;
  }
}

const vertex = /* glsl */ `
  varying vec3 at;
  void main() {
    vec4 w = modelMatrix * vec4(position, 1.0);
    at = w.xyz;
    gl_Position = projectionMatrix * viewMatrix * w;
  }`;
// how much of the directions around this one is blocked, 0 to 1: soft edges instead of the cube map's pixels
const blockedShare = /* glsl */ `
  uniform vec3 pivot;
  uniform samplerCube distances;
  uniform float alone;
  float blockedAt(vec3 way) { return step(textureCube(distances, way).r, ${kFar}.0); }
  float blockedShare(vec3 way, float wide) {
    if (alone > 0.5) return 0.0;
    vec3 side = normalize(abs(way.y) > 0.9 ? cross(way, vec3(1.0, 0.0, 0.0)) : cross(way, vec3(0.0, 1.0, 0.0))), up = cross(side, way);
    float sum = blockedAt(way);
    for (int i = 0; i < 8; ++i) {
      float a = float(i) * 0.785398;
      sum += blockedAt(way + (side * cos(a) + up * sin(a)) * wide) + blockedAt(way + (side * cos(a + 0.39) + up * sin(a + 0.39)) * wide * 0.5);
    }
    return sum / 17.0;
  }`;

export class RangeView {
  readonly group = new Group();
  private target = new WebGLCubeRenderTarget(kCube, { format: RGBAFormat, type: FloatType, minFilter: NearestFilter, magFilter: NearestFilter, generateMipmaps: false });
  private pivot = { value: new Vector3() };
  private alone = { value: 0 };
  private distance = new ShaderMaterial({
    side: DoubleSide, uniforms: { pivot: this.pivot }, vertexShader: vertex,
    fragmentShader: "varying vec3 at; uniform vec3 pivot; void main() { gl_FragColor = vec4(distance(at, pivot), 0.0, 0.0, 1.0); }",
  });
  private shell: ShaderMaterial;
  private lines: ShaderMaterial;
  private arrow: LineBasicMaterial;
  private ray: LineBasicMaterial;
  private pointer: LineSegments | null = null;
  private size = 1;
  private faces: Float32Array[] = [];  // read back into the same arrays each time: 24 MB
  private colours: { free: Color; blocked: Color };

  constructor(free: Color, blocked: Color) {
    this.colours = { free, blocked };
    const uniforms = { pivot: this.pivot, distances: { value: this.target.texture }, alone: this.alone, blocked: { value: blocked }, free: { value: free } };
    const see = { side: DoubleSide, transparent: true, depthWrite: false, uniforms, vertexShader: vertex };
    this.shell = new ShaderMaterial({
      ...see,
      fragmentShader: /* glsl */ `
        varying vec3 at;
        uniform vec3 free, blocked;
        ${blockedShare}
        void main() {
          vec3 way = normalize(at - pivot);
          float share = blockedShare(way, 0.02);
          // the ship is nearer than the shell: here it ends
          if (alone < 0.5 && textureCube(distances, way).r < distance(at, pivot)) discard;
          // like glass: clear where it is looked through, bright at its rim and where free and blocked meet
          float rim = pow(1.0 - abs(dot(way, normalize(cameraPosition - at))), 3.0), seam = 1.0 - abs(share * 2.0 - 1.0);
          gl_FragColor = share > 0.5 ? vec4(blocked, 0.38 + 0.2 * rim + 0.4 * seam) : vec4(free, 0.08 + 0.3 * rim + 0.4 * seam);
          #include <colorspace_fragment>
        }`,
    });
    this.lines = new ShaderMaterial({
      ...see,
      fragmentShader: /* glsl */ `
        varying vec3 at;
        uniform vec3 free, blocked;
        ${blockedShare}
        void main() {
          vec3 way = normalize(at - pivot);
          if (alone < 0.5 && textureCube(distances, way).r < distance(at, pivot)) discard;
          gl_FragColor = vec4(alone < 0.5 && blockedAt(way) > 0.5 ? blocked : free, 0.6);
          #include <colorspace_fragment>
        }`,
    });
    this.arrow = new LineBasicMaterial({ color: free, transparent: true, depthTest: false });
    this.ray = new LineBasicMaterial({ color: free, transparent: true, depthTest: false });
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

  private add(positions: number[], how: Material, index?: number[]) {
    const g = new BufferGeometry().setAttribute("position", new BufferAttribute(new Float32Array(positions), 3));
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

  // `hull`: the solid parts around it; `size`: the radius of what is drawn. null: nothing to say about free and blocked
  update(renderer: WebGLRenderer, aim: Aim | null, hull: Hull[], size: number): Sight | null {
    this.clear();
    this.size = size;
    if (!aim) return null;
    const point = this.place(aim);
    this.pivot.value.fromArray(point([0, 0, 1], 0));
    // which way it faces, and which way is up for it
    const tip = [0, 0, 1], line: number[] = [...point(tip, 0), ...point(tip, size * 1.12)];
    for (const [x, y] of [[0.05, 0], [-0.05, 0], [0, 0.05], [0, -0.05]]) line.push(...point(tip, size * 1.12), ...point([x, y, 1], size * 1.02));
    this.add(line, this.arrow);
    if (!aim.range) return null;

    const { yaw, tilt } = cellsOf(aim.range);
    this.alone.value = aim.slot ? 0 : 1;
    const sight = aim.slot ? new Sight({ ...aim, range: aim.range }, kCube, this.look(renderer, hull)) : null;

    const around = Math.max(2, Math.ceil((yaw[1] - yaw[0]) / 2)), high = Math.max(2, Math.ceil((tilt[1] - tilt[0]) / 2));
    const shell: number[] = [], index: number[] = [];
    for (let i = 0; i <= high; ++i)
      for (let k = 0; k <= around; ++k) {
        shell.push(...point(directionOf(yaw[0] + ((yaw[1] - yaw[0]) * k) / around, tilt[0] + ((tilt[1] - tilt[0]) * i) / high), size));
        if (i === high || k === around) continue;
        const a = i * (around + 1) + k, b = a + around + 1;
        index.push(a, a + 1, b, b, a + 1, b + 1);
      }
    this.add(shell, this.shell, index);

    // only the outline: its limits, and the way from the gun to their corners
    const edges: number[] = [];
    const on = (y: number, x: number) => point(directionOf(y, x), size);
    const arc = (of: (s: number) => number[], n: number) => {
      for (let i = 0; i < n; ++i) edges.push(...of(i / n), ...of((i + 1) / n));
    };
    for (const x of tilt) if (Math.abs(x) < 89) arc((s) => on(yaw[0] + (yaw[1] - yaw[0]) * s, x), around);
    if (yaw[1] - yaw[0] < 359)
      for (const y of yaw) {
        arc((s) => on(y, tilt[0] + (tilt[1] - tilt[0]) * s), high);
        for (const x of tilt) edges.push(...point(directionOf(y, x), size * 0.02), ...on(y, x));
      }
    this.add(edges, this.lines);
    return sight;
  }

  // one shot, from the gun to the ship or past it; null: none
  point(sight: Sight, way: [number, number] | null) {
    if (this.pointer) {
      this.group.remove(this.pointer);
      this.pointer.geometry.dispose();
      this.pointer = null;
    }
    if (!way) return;
    const far = sight.distance(...way), to = this.place(sight.aim), d = directionOf(...way);
    this.ray.color.copy(far === null ? this.colours.free : this.colours.blocked);
    this.pointer = this.add([...to(d, 0), ...to(d, far ?? this.size * 4)], this.ray) as LineSegments;
  }

  // the distances to the hull in all directions from the pivot
  private look(renderer: WebGLRenderer, hull: Hull[]): Float32Array[] {
    const scene = new Scene(), camera = new CubeCamera(0.1, 50000, this.target);
    scene.background = new Color(kNothing, 0, 0);
    camera.position.copy(this.pivot.value);
    scene.add(camera);
    // without the groups drawn as light, which stop no shot
    const groups = hull.map(({ mesh }) => mesh.geometry.groups);
    for (const { mesh: m, solid } of hull) {
      m.geometry.groups = solid.map((g) => ({ start: g.first, count: g.count, materialIndex: 0 }));
      const o = new Mesh(m.geometry, [this.distance]);
      o.matrixAutoUpdate = false;
      o.matrix.copy(m.matrixWorld);
      scene.add(o);
    }
    camera.update(renderer, scene);
    hull.forEach(({ mesh }, i) => (mesh.geometry.groups = groups[i]));
    for (let face = 0; face < 6; ++face)
      renderer.readRenderTargetPixels(this.target, 0, 0, kCube, kCube, (this.faces[face] ??= new Float32Array(kCube * kCube * 4)), face);
    return this.faces;
  }

  dispose() {
    this.clear();
    this.target.dispose();
    for (const m of [this.distance, this.shell, this.lines, this.arrow, this.ray]) m.dispose();
  }
}
