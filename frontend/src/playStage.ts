// The moving part of "Try out" in the 3D view: the ship stays where it is, dust and shots pass it by. Its place in space
// is what the numbers of play.ts make of the controls.
import { BufferAttribute, BufferGeometry, Color, DynamicDrawUsage, Group, LineBasicMaterial, LineSegments, Points, PointsMaterial, Quaternion, Vector3 } from "three";
import type { FiringRange } from "./fireAngles";
import { atRest, drift, fly, Firing, type Fire, type Flight, type Motion, type PlayItem, type Steer } from "./play";

export interface PlayGun {
  slot: string;  // "" on a gun's own page
  item: PlayItem;
  fire: Fire;
  range?: FiringRange | null;  // how far it turns
}
export interface Muzzle {
  at: Vector3[];      // all of them, in the order they fire in
  way: Vector3;       // the scene's directions: ahead is -z on a ship
  ahead: boolean;     // it can point ahead
}
export interface Controls extends Steer {
  fire: boolean;
  done?: boolean;     // the programme is over
}
// loads: a launcher, which does not get hot; its share is how far the next missile is loaded
export interface Heat { share: number; overheated: boolean; loads?: boolean }
export interface PlayState {
  time: number;
  distance: number;
  turned: number;     // degrees, sideways
  motion: Motion | null;
  heat: ReadonlyMap<string, Heat>;  // by macro: the hottest of its kind
  shots: number;
  silent: number;     // guns that cannot fire ahead
  damage: number;
}
export interface PlaySetup {
  flight: Flight | null;
  guns: PlayGun[];
  radius: number;
  view?: "behind" | "side";  // where the camera goes to begin with; else it stays
  chase: boolean;     // the camera turns with the ship
  haste: number;      // how many seconds pass in one
  control: (s: PlayState) => Controls;
  onState: (s: PlayState) => void;
}
export interface PlayHost {
  camera: { position: Vector3 };
  target: Vector3;
  muzzle: (gun: PlayGun, unseen: boolean) => Muzzle | null;  // unseen: it has no model of its own (launchers inside a hull)
  redraw: () => void;
}

const kDust = 420, kShots = 1500, kBeams = 200;
const kFlash = 0.05;  // seconds a muzzle flashes
const kStep = 1 / 60;
const kPatience = 1;  // seconds a gun's model may take

export class PlayStage {
  readonly group = new Group();
  readonly reach: number;  // how far something is drawn
  private dust: LineSegments<BufferGeometry, LineBasicMaterial>;
  private lines: LineSegments<BufferGeometry, LineBasicMaterial>;
  private heads: Points<BufferGeometry, PointsMaterial>;  // a line is a pixel wide: the shots' heads and the flashes are not
  private flashes: Points<BufferGeometry, PointsMaterial>;
  private lit: { at: Vector3; left: number }[] = [];
  private specks: Vector3[] = [];
  private shots: { at: Vector3; speed: Vector3; left: number; long: number }[] = [];
  private beams: { from: Vector3; way: Vector3; range: number }[] = [];
  private guns: { gun: PlayGun; firing: Firing; muzzle?: Muzzle; next: number }[];
  private motion: Motion | null;
  private state: PlayState;
  private frame = 0;
  private last = 0;
  private told = 0;
  private half: number;  // of the cube of dust

  constructor(private host: PlayHost, private setup: PlaySetup, colours: { dust: Color; shot: Color }) {
    this.half = Math.max(setup.radius * 5, 30);
    this.reach = Math.max(this.half * 3, ...setup.guns.map((g) => g.fire.range * 1.1));
    this.guns = setup.guns.map((gun) => ({ gun, firing: new Firing(gun.item, gun.fire), muzzle: undefined, next: 0 }));
    this.motion = setup.flight && atRest(setup.flight);
    this.state = { time: 0, distance: 0, turned: 0, motion: this.motion, heat: new Map(), shots: 0, silent: 0, damage: 0 };
    const lines = (n: number, color: Color, opacity: number) => {
      const g = new BufferGeometry().setAttribute("position", new BufferAttribute(new Float32Array(n * 6), 3).setUsage(DynamicDrawUsage));
      g.setDrawRange(0, 0);
      const l = new LineSegments(g, new LineBasicMaterial({ color, transparent: true, opacity, depthWrite: false }));
      l.frustumCulled = false;
      this.group.add(l);
      return l;
    };
    this.dust = lines(kDust, colours.dust, 0.6);
    this.lines = lines(kShots + kBeams, colours.shot, 1);
    const points = (n: number, size: number) => {
      const g = new BufferGeometry().setAttribute("position", new BufferAttribute(new Float32Array(n * 3), 3).setUsage(DynamicDrawUsage));
      g.setDrawRange(0, 0);
      const p = new Points(g, new PointsMaterial({ color: colours.shot, size: size * window.devicePixelRatio, sizeAttenuation: false, transparent: true, depthWrite: false }));
      p.frustumCulled = false;
      this.group.add(p);
      return p;
    };
    this.heads = points(kShots, 3);
    this.flashes = points(kBeams, 9);
    const any = () => (Math.random() * 2 - 1) * this.half;
    if (setup.flight) for (let i = 0; i < kDust; ++i) this.specks.push(new Vector3(any(), any(), any()));
    this.last = performance.now();
    this.frame = requestAnimationFrame(this.tick);
  }

  // other numbers for the same run (a change in the form, other equipment)
  renew(flight: Flight | null) {
    if (flight && this.motion) this.setup.flight = flight;
  }

  dispose() {
    cancelAnimationFrame(this.frame);
    this.group.removeFromParent();
    for (const l of [this.dust, this.lines, this.heads, this.flashes]) l.geometry.dispose(), l.material.dispose();
  }

  private tick = (now: number) => {
    // (a pause, as of a tab in the background, is not caught up with)
    let rest = Math.min(0.1, (now - this.last) / 1000) * this.setup.haste;
    this.last = now;
    // whether a gun is free ahead costs a look through the whole hull: one gun a frame
    const unknown = this.guns.find((g) => g.muzzle === undefined);
    if (unknown) {
      unknown.muzzle = this.host.muzzle(unknown.gun, this.state.time > kPatience) ?? undefined;
      // (its model may still be on the way: the others first)
      if (!unknown.muzzle) this.guns.push(...this.guns.splice(this.guns.indexOf(unknown), 1));
      this.state.silent = this.guns.filter((g) => g.muzzle && !g.muzzle.ahead).length;
    }
    let over = false;
    while (rest > 1e-6 && !over) {
      const dt = Math.min(rest, kStep);
      rest -= dt;
      over = this.step(dt);
    }
    this.write();
    this.host.redraw();
    if (over || now - this.told > 90) {
      this.told = now;
      this.setup.onState({ ...this.state });
    }
    if (!over) this.frame = requestAnimationFrame(this.tick);
  };

  private step(dt: number): boolean {
    const c = this.setup.control(this.state), { flight } = this.setup, s = this.state;
    if (c.done) return true;
    s.time += dt;
    if (flight && this.motion) {
      const m = (this.motion = s.motion = fly(flight, this.motion, c, dt));
      s.distance += m.speed * dt;
      s.turned += m.yaw * dt;
      this.pass(m, dt);
    }
    this.fire(c.fire, dt);
    return false;
  }

  private passing = (m: Motion) => drift(m.speed, this.setup.flight?.speed ?? 0, this.setup.radius);

  // the ship turns and moves on: all around it does the opposite
  private pass(m: Motion, dt: number) {
    const rad = (Math.PI / 180) * dt, h = this.half;
    const q = new Quaternion().setFromAxisAngle(new Vector3(0, 1, 0), m.yaw * rad)
      .multiply(new Quaternion().setFromAxisAngle(new Vector3(1, 0, 0), -m.pitch * rad))
      .multiply(new Quaternion().setFromAxisAngle(new Vector3(0, 0, 1), m.roll * rad));
    const along = (this.passing(m) * dt) / this.setup.haste;  // (a run shown faster does not flicker either)
    const turning = Math.abs(m.yaw) + Math.abs(m.pitch) + Math.abs(m.roll) > 1e-6;
    const wrap = (v: number) => (v > h ? v - 2 * h * Math.ceil((v - h) / (2 * h)) : v < -h ? v + 2 * h * Math.ceil((-h - v) / (2 * h)) : v);
    for (const p of this.specks) {
      if (turning) p.applyQuaternion(q);
      p.set(wrap(p.x), wrap(p.y), wrap(p.z + along));
    }
    if (!turning) return;
    for (const b of this.shots) b.at.applyQuaternion(q), b.speed.applyQuaternion(q);
    if (!this.setup.chase) {  // the camera stays where it is in space
      const { position } = this.host.camera, t = this.host.target;
      position.sub(t).applyAxisAngle(new Vector3(0, 1, 0), m.yaw * rad).add(t);
    }
  }

  private fire(trigger: boolean, dt: number) {
    this.beams = [];
    for (const b of this.shots) b.at.addScaledVector(b.speed, dt), (b.left -= dt);
    this.shots = this.shots.filter((b) => b.left > 0);
    for (const f of this.lit) f.left -= dt;
    this.lit = this.lit.filter((f) => f.left > 0);
    const heat = new Map<string, Heat>();
    for (const g of this.guns) {
      const { gun, firing, muzzle } = g, { fire } = gun;
      const n = firing.shots;
      const out = firing.step(dt, trigger && !!muzzle?.ahead);
      this.state.damage += (firing.shots - n) * fire.damage;
      this.state.shots += out.length && !fire.beam ? out.length : 0;
      if (firing.limit) {
        const share = firing.heat / firing.limit, known = heat.get(gun.item.macro);
        if (!known || share > known.share || firing.overheated) heat.set(gun.item.macro, { share, overheated: firing.overheated || !!known?.overheated });
      }
      if (fire.missile && !firing.limit && firing.ready < (heat.get(gun.item.macro)?.share ?? 2)) heat.set(gun.item.macro, { share: firing.ready, overheated: false, loads: true });
      if (!muzzle || !out.length) continue;
      // each shot from the next muzzle, or from as many at once as the gun has barrels
      const n0 = muzzle.at.length, barrels = Math.min(n0, Math.max(1, gun.item.shot?.barrelamount ?? 1));
      const fired = (at: Vector3) => this.lit.length < kBeams && this.lit.push({ at, left: fire.beam ? dt / 2 : kFlash });
      if (fire.beam)
        for (let i = 0; i < barrels; ++i) fired(muzzle.at[i]), this.beams.push({ from: muzzle.at[i], way: muzzle.way, range: fire.range });
      else
        for (const late of out)
          for (let i = 0; i < barrels; ++i) {
            const from = muzzle.at[g.next++ % n0];
            fired(from);
            if (this.shots.length >= kShots || !fire.speed) continue;
            const speed = muzzle.way.clone().multiplyScalar(fire.speed);
            this.shots.push({ at: from.clone().addScaledVector(speed, late), speed, left: Math.max(0.02, fire.flight - late), long: Math.max(0.02, (this.setup.radius * 0.25) / fire.speed) });
          }
    }
    this.state.heat = heat;
  }

  private write() {
    const dots = (p: Points<BufferGeometry, PointsMaterial>, at: Vector3[]) => {
      const a = p.geometry.getAttribute("position") as BufferAttribute;
      at.forEach((v, i) => a.setXYZ(i, v.x, v.y, v.z));
      p.geometry.setDrawRange(0, at.length);
      a.needsUpdate = true;
    };
    dots(this.heads, this.shots.map((b) => b.at));
    dots(this.flashes, this.lit.map((f) => f.at));
    const put = (l: LineSegments<BufferGeometry, LineBasicMaterial>, n: number, each: (i: number, to: Float32Array, at: number) => void) => {
      const a = l.geometry.getAttribute("position") as BufferAttribute, to = a.array as Float32Array;
      for (let i = 0; i < n; ++i) each(i, to, i * 6);
      l.geometry.setDrawRange(0, n * 2);
      a.needsUpdate = true;
    };
    // a speck at rest is a dot, a passing one a streak that shows its speed
    const long = Math.max(this.setup.radius * 0.008, Math.min(this.half * 0.8, this.motion ? Math.abs(this.passing(this.motion)) * 0.06 : 0));
    put(this.dust, this.specks.length, (i, to, at) => {
      const p = this.specks[i];
      to.set([p.x, p.y, p.z, p.x, p.y, p.z - long], at);
    });
    const beams = this.beams.slice(0, kBeams);
    put(this.lines, this.shots.length + beams.length, (i, to, at) => {
      if (i < beams.length) {
        const { from, way, range } = beams[i];
        to.set([from.x, from.y, from.z, from.x + way.x * range, from.y + way.y * range, from.z + way.z * range], at);
      } else {
        const { at: p, speed, long: l } = this.shots[i - beams.length];
        to.set([p.x, p.y, p.z, p.x + speed.x * l, p.y + speed.y * l, p.z + speed.z * l], at);
      }
    });
  }
}
