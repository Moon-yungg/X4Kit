// Walking through a bridge or a room at eye height: the triangles around are the floor and the walls. Metres, y up.
import { Triangle, Vector3, type BufferAttribute, type InterleavedBufferAttribute, type Matrix4 } from "three";
import type { OrbitControls } from "three/addons/controls/OrbitControls.js";
import type { Doors } from "./doors";
import { heading, turned } from "./freeFlight";

// what the game says about the player on foot: libraries/parameters.xml, <playerfirstperson> (9.00)
const kGame = {
  wide: 0.25, tall: 1.7, crouched: 0.9, eyes: 0.1,  // `eyeoffset`: below the top of the head
  ahead: 4, back: 2, aside: 2, run: 2, crouch: 0.5,  // m/s, and times that
  speedUp: 50, gravity: 9.81, jump: 0.5, crouching: 0.2,
  yaw: 7, pitch: 5,  // at most, radians a second
  bob: 0.01, bobPeriod: 0.3,
};
const kStart = 1.7;    // the eyes of `enter` above the floor
const kStep = 0.41;    // what a foot gets onto: `maxclimb` of <navmesh>
const kDrop = 1.2;     // what one goes down at once; further down is an edge
const kBody = kGame.wide;
const kFlat = Math.cos((60 * Math.PI) / 180) ** 2;  // <maxslope normal="60">
const kCell = 0.5;     // of the grid the triangles lie in
const kClosed = 20;    // as far as a wall may be to close somebody in
const kReach = 60, kHeight = 12;  // what is taken along around the start
// the body above the foot: balls from the knee to the head
const bodyOf = (tall: number) => [kStep + kBody, (kStep + tall) / 2, tall - kBody].filter((h, i, all) => i === 0 || h > all[i - 1] + 0.01);

export interface Piece {
  position: BufferAttribute | InterleavedBufferAttribute;
  index: ArrayLike<number>;
  ranges: { first: number; count: number }[];
  matrix: Matrix4;
  door?: { index: number; open: boolean };  // there only while that door is shut, or while it is open
  seat?: boolean;  // of the pilot: solid, but nothing that parts one place from another
}

// what stands around a place, in a grid seen from above
export class Solid {
  private corners: number[] = [];  // nine a triangle
  private owner: number[] = [];    // of a triangle: twice the door it belongs to, and one more where that stands open; else -1, a seat -2
  private cells = new Map<number, number[]>();
  private mark = new Uint32Array(0);
  private round = 0;
  private triangle = new Triangle();
  private point = new Vector3();
  private near = new Vector3();

  // `passable`: whether one gets through that door now
  constructor(pieces: readonly Piece[], private around: Vector3, private passable: (door: number) => boolean = () => false) {
    const a = new Vector3(), b = new Vector3(), c = new Vector3();
    for (const { position, index, ranges, matrix, door, seat } of pieces)
      for (const { first, count } of ranges)
        for (let i = first; i + 2 < first + count; i += 3) {
          a.fromBufferAttribute(position, index[i]).applyMatrix4(matrix);
          b.fromBufferAttribute(position, index[i + 1]).applyMatrix4(matrix);
          c.fromBufferAttribute(position, index[i + 2]).applyMatrix4(matrix);
          this.add(a, b, c, door ? door.index * 2 + (door.open ? 1 : 0) : seat ? -2 : -1);
        }
    this.mark = new Uint32Array(this.corners.length / 9);
  }
  get size() {
    return this.corners.length / 9;
  }
  private key = (x: number, z: number) => x * 4096 + z;
  private add(a: Vector3, b: Vector3, c: Vector3, owner: number) {
    const { x, y, z } = this.around;
    if (Math.max(a.y, b.y, c.y) < y - kHeight || Math.min(a.y, b.y, c.y) > y + kHeight) return;
    const cell = (v: number, middle: number) => Math.min((2 * kReach) / kCell, Math.max(0, Math.floor((v - middle + kReach) / kCell)));
    const x0 = Math.min(a.x, b.x, c.x), x1 = Math.max(a.x, b.x, c.x), z0 = Math.min(a.z, b.z, c.z), z1 = Math.max(a.z, b.z, c.z);
    if (!(x1 >= x - kReach && x0 <= x + kReach && z1 >= z - kReach && z0 <= z + kReach)) return;  // (nor what is no number)
    const id = this.corners.length / 9;
    this.owner.push(owner);
    this.corners.push(a.x, a.y, a.z, b.x, b.y, b.z, c.x, c.y, c.z);
    for (let i = cell(x0, x); i <= cell(x1, x); i++)
      for (let k = cell(z0, z); k <= cell(z1, z); k++) {
        const at = this.key(i, k), list = this.cells.get(at);
        list ? list.push(id) : this.cells.set(at, [id]);
      }
  }
  // (an open door is ground, like a ramp let down, but no wall: it would hold whoever it swings against)
  private each(x: number, z: number, reach: number, ground: boolean, take: (first: number) => void) {
    const cell = (v: number, middle: number) => Math.floor((v - middle + kReach) / kCell);
    ++this.round;
    for (let i = cell(x - reach, this.around.x); i <= cell(x + reach, this.around.x); i++)
      for (let k = cell(z - reach, this.around.z); k <= cell(z + reach, this.around.z); k++)
        for (const id of this.cells.get(this.key(i, k)) ?? []) {
          if (this.mark[id] === this.round) continue;
          this.mark[id] = this.round;
          const owner = this.owner[id];
          if (owner >= 0 && (owner & 1 ? !ground || !this.passable(owner >> 1) : this.passable(owner >> 1))) continue;
          take(id * 9);
        }
  }

  // (most of a cell is further away than that: a cockpit has thousands of triangles on a square metre)
  private beside(o: number, x: number, z: number, reach: number): boolean {
    const p = this.corners, a = p[o], b = p[o + 3], c = p[o + 6], d = p[o + 2], e = p[o + 5], f = p[o + 8];
    return (a > x + reach && b > x + reach && c > x + reach) || (a < x - reach && b < x - reach && c < x - reach) ||
      (d > z + reach && e > z + reach && f > z + reach) || (d < z - reach && e < z - reach && f < z - reach);
  }

  // the highest floor below a point that is no deeper than `bottom`; a floor is what is flatter than 60 degrees, from either
  // side: the game's meshes do not all face the same way
  floor(x: number, z: number, top: number, bottom: number): number | null {
    const p = this.corners;
    let best: number | null = null;
    this.each(x, z, 0, true, (o) => {
      if (this.beside(o, x, z, 1e-6)) return;
      const ux = p[o + 3] - p[o], uy = p[o + 4] - p[o + 1], uz = p[o + 5] - p[o + 2];
      const vx = p[o + 6] - p[o], vy = p[o + 7] - p[o + 1], vz = p[o + 8] - p[o + 2];
      const ny = uz * vx - ux * vz;
      const nx = uy * vz - uz * vy, nz = ux * vy - uy * vx;
      if (ny * ny < kFlat * (nx * nx + ny * ny + nz * nz) || ny === 0) return;
      const dx = x - p[o], dz = z - p[o + 2];
      const u = (dz * vx - dx * vz) / ny, v = (dx * uz - dz * ux) / ny;
      if (u < -1e-6 || v < -1e-6 || u + v > 1 + 1e-6) return;
      const y = p[o + 1] + u * uy + v * vy;
      if (y <= top && y >= bottom && (best === null || y > best)) best = y;
    });
    return best;
  }

  // out of the walls, sideways only; null where a body does not fit
  free(foot: Vector3, tall = kGame.tall): Vector3 | null {
    const balls = bodyOf(tall), p = this.corners, out = foot.clone();
    for (let turn = 0; turn < 6; turn++) {
      let deepest = 0, px = 0, pz = 0;
      this.each(out.x, out.z, kBody, false, (o) => {
        if (this.beside(o, out.x, out.z, kBody)) return;
        const low = Math.min(p[o + 1], p[o + 4], p[o + 7]), high = Math.max(p[o + 1], p[o + 4], p[o + 7]);
        if (high < out.y + kStep || low > out.y + tall) return;
        this.triangle.a.fromArray(p, o);
        this.triangle.b.fromArray(p, o + 3);
        this.triangle.c.fromArray(p, o + 6);
        for (const h of balls) {
          this.point.set(out.x, out.y + h, out.z);
          this.triangle.closestPointToPoint(this.point, this.near);
          const dx = out.x - this.near.x, dy = this.point.y - this.near.y, dz = out.z - this.near.z;
          const wide = Math.sqrt(Math.max(0, kBody * kBody - dy * dy)), far = Math.hypot(dx, dz), depth = wide - far;
          if (depth <= deepest) continue;
          deepest = depth;
          px = far > 1e-6 ? dx / far : 0;
          pz = far > 1e-6 ? dz / far : 0;
        }
      });
      if (deepest < 0.005) return out;
      if (!px && !pz) return null;  // (right in it: no way is the way out)
      out.x += px * (deepest + 0.001);
      out.z += pz * (deepest + 0.001);
    }
    return null;
  }

  // whether the shut doors would leave room for a body
  fits(foot: Vector3, tall = kGame.tall): boolean {
    const passable = this.passable;
    this.passable = () => false;
    const at = this.free(foot, tall);
    this.passable = passable;
    return !!at && at.distanceTo(foot) < 0.02;
  }

  // one step at most kBody / 2 long; along the wall where there is one. Where there is no floor nobody goes
  step(foot: Vector3, dx: number, dz: number, tall = kGame.tall, lift = 0): Vector3 {  // `lift`: in a jump, above the floor
    for (const [x, z] of [[dx, dz], [dx, 0], [0, dz]]) {
      if (!x && !z) continue;
      const to = this.free(new Vector3(foot.x + x, foot.y + lift, foot.z + z), tall);
      if (!to || Math.hypot(to.x - foot.x, to.z - foot.z) > kBody) continue;
      const y = this.floor(to.x, to.z, foot.y + kStep + lift, foot.y - kDrop);
      if (y === null) continue;
      to.y = y;
      if (y > foot.y + 0.02 && !this.free(to, tall)) continue;  // (up there the ceiling is too low)
      return to;
    }
    return foot;
  }

  // the nearest place around the eyes where somebody can stand and walk about: on the deck the eyes belong to if it has one,
  // and rather with some room than between a seat and its desk
  // `sure`: the eyes are where the game has them, and only what they see counts: in a narrow cockpit the next floor with room is
  // the hull outside. Else they are only somewhere in a room
  stand(eyes: Vector3, sure = true): Vector3 | null {
    const y = eyes.y - kStart, small = new Set<string>(), tried = new Map<string, Vector3 | null>();  // (the same place comes up in every round)
    for (const [off, room, rings] of [[0.3, 3, 16], [kDrop, 3, 16], [kDrop, 0.75, 16], ...(sure ? [] : [[3, 3, 60]])])  // (a corridor round a corner)
      for (let ring = 0; ring <= rings; ring++)
        for (let k = 0, n = Math.max(1, ring * 6); k < n; k++) {
          const w = (k / n) * 2 * Math.PI + Math.PI / 2, r = ring * 0.3;  // (behind the seat first)
          const x = eyes.x + Math.cos(w) * r, z = eyes.z + Math.sin(w) * r;
          const floor = this.floor(x, z, y + (off > kDrop ? off : Math.min(off, 0.6)), y - off);
          if (floor === null) continue;
          const key = `${ring} ${k} ${floor}`;
          let at = tried.get(key);
          if (at === undefined) {
            at = !sure || this.sees(eyes, new Vector3(x, floor, z)) ? this.free(new Vector3(x, floor, z)) : null;
            if (at && sure && !(this.sees(eyes, at) && this.inside(at))) at = null;
            tried.set(key, at);
          }
          if (at && this.reach(at, room, small) >= room) return at;
        }
    return null;
  }
  // whether nothing but doors and the seat is between the eyes and somebody who stands there: their head, or their chest
  private sees(eyes: Vector3, foot: Vector3): boolean {
    return [kGame.tall - kGame.eyes, 1].some((h) => !this.between(eyes, new Vector3(foot.x, foot.y + h, foot.z)));
  }
  // whether what is around the head closes it in: 1 in a room, less than half on a hull or below a wing (measured on 196 ships and
  // bridges)
  inside(foot: Vector3): boolean {
    const from = new Vector3(foot.x, foot.y + kGame.tall - kGame.eyes, foot.z);
    let shut = 0, open = 0;
    for (const up of [0.8, 0.35, 0, -0.3])
      for (let k = 0; k < 12; k++) {
        const w = (k * Math.PI) / 6, flat = Math.sqrt(1 - up * up);
        this.between(from, new Vector3(Math.cos(w) * flat, up, Math.sin(w) * flat).multiplyScalar(kClosed).add(from), false) ? shut++ : open++;
        if (open > 24) return false;
        if (shut > 24) return true;
      }
    return true;
  }
  // `through`: doors and the seat do not count
  private between(from: Vector3, to: Vector3, through = true): boolean {
    const p = this.corners, dx = to.x - from.x, dy = to.y - from.y, dz = to.z - from.z;
    const place = (v: number, middle: number) => (v - middle + kReach) / kCell;
    let i = Math.floor(place(from.x, this.around.x)), k = Math.floor(place(from.z, this.around.z));
    const i1 = Math.floor(place(to.x, this.around.x)), k1 = Math.floor(place(to.z, this.around.z)), di = Math.sign(dx), dk = Math.sign(dz);
    // when the line leaves the cell it is in, from 0 to 1
    let ti = di ? ((i + (di > 0 ? 1 : 0)) - place(from.x, this.around.x)) * (kCell / dx) : Infinity;
    let tk = dk ? ((k + (dk > 0 ? 1 : 0)) - place(from.z, this.around.z)) * (kCell / dz) : Infinity;
    ++this.round;
    for (let left = Math.abs(i1 - i) + Math.abs(k1 - k); left >= 0; left--) {
      for (const id of this.cells.get(this.key(i, k)) ?? []) {
        if (this.mark[id] === this.round) continue;
        this.mark[id] = this.round;
        const owner = this.owner[id], o = id * 9;
        if (through ? owner !== -1 : owner >= 0 && (owner & 1) === 1) continue;
        // where the line meets the plane of the three, and whether that is between them (Moller and Trumbore)
        const ux = p[o + 3] - p[o], uy = p[o + 4] - p[o + 1], uz = p[o + 5] - p[o + 2], vx = p[o + 6] - p[o], vy = p[o + 7] - p[o + 1], vz = p[o + 8] - p[o + 2];
        const nx = dy * vz - dz * vy, ny = dz * vx - dx * vz, nz = dx * vy - dy * vx, d = ux * nx + uy * ny + uz * nz;
        if (Math.abs(d) < 1e-12) continue;
        const ax = from.x - p[o], ay = from.y - p[o + 1], az = from.z - p[o + 2], s = (ax * nx + ay * ny + az * nz) / d;
        if (s < 0 || s > 1) continue;
        const qx = ay * uz - az * uy, qy = az * ux - ax * uz, qz = ax * uy - ay * ux, r = (dx * qx + dy * qy + dz * qz) / d;
        if (r < 0 || r + s > 1) continue;
        const t = (vx * qx + vy * qy + vz * qz) / d;
        if (t > 0 && t < 1) return true;
      }
      if (ti < tk) (i += di), (ti += (di * kCell) / dx);
      else (k += dk), (tk += (dk * kCell) / dz);
    }
    return false;
  }
  // how many square metres can be walked to from here, as far as `most`; `small`: places known to have less, 0 there
  reach(from: Vector3, most: number, small?: Set<string>): number {
    const wide = 0.25, seen = new Set<string>(), open = [from];
    const place = (p: Vector3) => `${Math.round(p.x / wide)} ${Math.round(p.z / wide)} ${Math.round(p.y)}`;
    if (small?.has(place(from))) return 0;
    seen.add(place(from));
    while (open.length && seen.size * wide * wide < most) {
      const at = open.shift()!;
      for (const [x, z] of [[1, 0], [-1, 0], [0, 1], [0, -1]]) {
        const to = this.step(this.step(at, (x * wide) / 2, (z * wide) / 2), (x * wide) / 2, (z * wide) / 2), key = place(to);
        if (!seen.has(key)) seen.add(key), open.push(to);
      }
    }
    if (small && seen.size * wide * wide < most) for (const key of seen) small.add(key);
    return seen.size * wide * wide;
  }
}

const kPerPixel = 0.0025;
const approach = (from: number, to: number, by: number) => (from < to ? Math.min(to, from + by) : Math.max(to, from - by));

// The one who walks: the mouse looks around, held by the view (or, where that is refused, while a button is down)
export class Walker {
  private keys = new Set<string>();
  private frame = 0;
  private last = 0;
  private height: number;  // of the floor below the eyes, which they follow smoothly, up a stair as down
  private tall = kGame.tall;
  private speed = new Vector3();
  private lift = 0;   // in a jump, above the floor
  private rise = 0;   // m/s
  private bob = 0;    // seconds on foot
  private looked = 0;
  private drag: [number, number] | null = null;
  private locked = false;
  private over = false;
  private reaches = false;

  // `hand`: something that opens with a key has come within reach, or is no longer
  constructor(private solid: Solid, private foot: Vector3, private way: Vector3, private controls: OrbitControls, private draw: () => void, private ended: () => void,
              private doors: Doors | null = null, private hand: (reaches: boolean) => void = () => {}) {
    this.height = foot.y;
    controls.enabled = false;
    const el = this.element;
    el.addEventListener("pointerdown", this.down);
    el.addEventListener("pointermove", this.look);
    el.addEventListener("pointerup", this.up);
    el.addEventListener("contextmenu", this.menu);
    document.addEventListener("pointerlockchange", this.lock);
    window.addEventListener("keydown", this.press, true);
    window.addEventListener("keyup", this.release, true);
    window.addEventListener("blur", this.still);
    this.hold();
    this.place();
    this.run();  // (a door may be near)
  }
  private get element() {
    return this.controls.domElement as HTMLElement;
  }
  get at() {
    return this.foot;
  }
  dispose() {
    if (this.over) return;
    this.over = true;
    cancelAnimationFrame(this.frame);
    const el = this.element;
    el.removeEventListener("pointerdown", this.down);
    el.removeEventListener("pointermove", this.look);
    el.removeEventListener("pointerup", this.up);
    el.removeEventListener("contextmenu", this.menu);
    document.removeEventListener("pointerlockchange", this.lock);
    window.removeEventListener("keydown", this.press, true);
    window.removeEventListener("keyup", this.release, true);
    window.removeEventListener("blur", this.still);
    if (document.pointerLockElement === el) document.exitPointerLock();
    this.controls.enabled = true;
    this.controls.update();
    this.hand(false);
    this.ended();
  }
  // open or shut what the eyes are on
  private use() {
    if (this.doors?.use(this.controls.object.position, this.way)) this.run();
  }
  // (UI automation)
  get opened() {
    return this.doors?.states ?? [];
  }
  // square metres within reach (UI automation)
  room() {
    return this.solid.reach(this.foot, 500);
  }
  // the camera where the eyes are
  place() {
    const { object: camera, target } = this.controls;
    const bob = kGame.bob * Math.sin((this.bob * 2 * Math.PI) / kGame.bobPeriod);
    camera.position.set(this.foot.x, this.height + this.lift + this.tall - kGame.eyes + bob, this.foot.z);
    target.copy(camera.position).addScaledVector(this.way, Math.max(1, this.controls.minDistance * 1.5));
    camera.lookAt(target);
    const reaches = (this.doors?.reach(camera.position, this.way) ?? -1) >= 0;
    if (reaches !== this.reaches) this.hand((this.reaches = reaches));
    this.draw();
  }
  private hold() {
    // (refused without a click just before, or right after Escape: then dragging looks around)
    try {
      void Promise.resolve(this.element.requestPointerLock() as unknown).catch(() => {});
    } catch { /* (the same) */ }
  }
  private lock = () => {
    const now = document.pointerLockElement === this.element;
    if (this.locked && !now) this.dispose();  // Escape: the browser keeps the key to itself
    this.locked = now;
  };
  private menu = (e: Event) => e.preventDefault();
  private down = (e: PointerEvent) => {
    if (this.locked) return this.use();
    this.drag = [e.clientX, e.clientY];
    this.element.setPointerCapture(e.pointerId);
    this.hold();
  };
  private up = () => void (this.drag = null);
  private look = (e: PointerEvent) => {
    if (!this.locked && !this.drag) return;
    const x = this.locked ? e.movementX : e.clientX - this.drag![0], y = this.locked ? e.movementY : e.clientY - this.drag![1];
    if (this.drag) this.drag = [e.clientX, e.clientY];
    // no faster than the game turns; one pixel is as far as in flight, since the game's own measure is a setting of the player
    const seconds = Math.min(0.1, Math.max(0.004, (e.timeStamp - this.looked) / 1000)), most = (v: number, rate: number) => Math.sign(v) * Math.min(Math.abs(v), (rate * seconds) / kPerPixel);
    this.looked = e.timeStamp;
    this.way = turned(this.way, most(x, kGame.yaw), most(y, kGame.pitch), kPerPixel);
    this.place();
  };
  private press = (e: KeyboardEvent) => {
    if (e.target instanceof Element && e.target.closest("input, textarea, select, [contenteditable]") || e.ctrlKey || e.metaKey || e.altKey) return;
    if (e.code === "Escape") {
      e.preventDefault();
      e.stopImmediatePropagation();
      return this.dispose();
    }
    if (e.code === "KeyE" || e.code === "KeyF") {
      e.preventDefault();
      e.stopImmediatePropagation();
      return e.repeat ? undefined : this.use();
    }
    if (!/^(Key[WASD]|Arrow(Up|Down|Left|Right)|Shift(Left|Right)|Space|KeyC)$/.test(e.code)) return;
    e.preventDefault();
    e.stopImmediatePropagation();
    if (e.code === "Space" && !e.repeat && !this.lift && !this.rise) this.rise = Math.sqrt(2 * kGame.gravity * kGame.jump);
    this.keys.add(e.code);
    this.run();
  };
  private release = (e: KeyboardEvent) => {
    if (this.keys.delete(e.code)) e.stopImmediatePropagation();
  };
  private still = () => {
    this.keys.clear();
    this.drag = null;
  };
  private run() {
    if (this.frame) return;
    this.last = performance.now();
    this.frame = requestAnimationFrame(this.step);
  }
  private step = (now: number) => {
    this.frame = 0;
    const seconds = Math.min(0.1, Math.max(0, now - this.last) / 1000);
    this.last = now;
    const held = (...codes: string[]) => codes.some((c) => this.keys.has(c));
    const down = held("KeyC") || (this.tall < kGame.tall && !this.solid.free(this.foot));  // (under a low ceiling one stays down)
    this.tall = approach(this.tall, down ? kGame.crouched : kGame.tall, ((kGame.tall - kGame.crouched) / kGame.crouching) * seconds);
    // ahead, back and aside have a speed each; what is asked for is reached within a tenth of a second
    const to = new Vector3(), straight = heading(this.keys, new Vector3(0, 0, -1)), flat = this.way.clone().setY(0).normalize();
    const factor = down ? kGame.crouch : held("ShiftLeft", "ShiftRight") ? kGame.run : 1;
    to.addScaledVector(flat, -straight.z * (straight.z < 0 ? kGame.ahead : kGame.back) * factor);
    to.addScaledVector(new Vector3(-flat.z, 0, flat.x), straight.x * kGame.aside * factor);
    const change = to.sub(this.speed);
    this.speed.addScaledVector(change, change.length() ? Math.min(1, (kGame.speedUp * seconds) / change.length()) : 0);
    const far = this.speed.length() * seconds, floor = this.foot.y;
    for (let left = far; left > 1e-6; left -= kBody / 2) {
      const d = Math.min(left, kBody / 2) / far;
      this.foot = this.solid.step(this.foot, this.speed.x * seconds * d, this.speed.z * seconds * d, this.tall, this.lift);
    }
    if (this.lift || this.rise) {
      this.lift += floor - this.foot.y;  // (the floor changed below the jump, not the one who jumps)
      this.height = this.foot.y;
      this.lift += this.rise * seconds - (kGame.gravity * seconds * seconds) / 2;
      this.rise -= kGame.gravity * seconds;
      if (this.lift <= 0 && this.rise <= 0) this.lift = this.rise = 0;  // (the first frame may last 0 s: still on the floor, but rising)
    }
    this.height += (this.foot.y - this.height) * (1 - Math.exp(-seconds * 12));
    if (Math.abs(this.foot.y - this.height) < 0.001) this.height = this.foot.y;
    this.bob = far > 1e-4 && !this.lift ? this.bob + seconds : 0;
    const moves = this.doors?.step(seconds, this.foot, this.tall, () => !this.solid.fits(this.foot, this.tall)) ?? false;
    this.place();
    if (moves || far > 1e-4 || this.keys.size || this.height !== this.foot.y || this.lift || this.rise || this.tall !== kGame.tall) this.frame = requestAnimationFrame(this.step);
  };
}
