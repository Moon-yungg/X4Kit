// The scene of the animation player: a character of several models, each with its own copy of the skeleton, moved by
// clips and by values set from outside. Draws only while something moves.
import { Box3, Quaternion, Vector3, type Mesh, type Object3D } from "three";
import { View } from "../characters/GlbView";
import { locate, sampleNumber, type MotionClip, type Track } from "./clip";

interface Joint {
  nodes: Object3D[];  // the bone in every model
  rest: { q: Quaternion; p: Vector3 }[];
}

const a = new Quaternion(), b = new Quaternion(), up = new Quaternion();

export class Stage extends View {
  private joints = new Map<string, Joint>();
  private faces = new Map<string, { influences: number[]; at: number }[]>();
  private names = new Map<string, string>();  // lower case -> as the file writes it
  private layers: MotionClip[] = [];
  private fixed: Record<string, number> = {};
  private live: Record<string, number> = {};
  private turns: Record<string, readonly [number, number, number, number]> = {};
  private now = 0;
  private pending = 0;
  private closeUp = false;
  // following the hips over the floor: where they were at rest, and how far the camera has gone with them
  private following = true;
  private home: Vector3 | null = null;
  private shift = new Vector3();
  private lastHips: Vector3 | null = null;
  private lastFollow = 0;

  override show(model: Object3D) {
    super.show(model);
    this.joints.clear();
    this.faces.clear();
    this.names.clear();
    model.traverse((o) => {
      const mesh = o as Mesh;
      if (mesh.isMesh) {
        if (mesh.morphTargetInfluences)
          for (const [name, at] of Object.entries(mesh.morphTargetDictionary ?? {})) {
            const key = name.toLowerCase();
            this.names.set(key, name);
            if (!this.faces.has(key)) this.faces.set(key, []);
            this.faces.get(key)!.push({ influences: mesh.morphTargetInfluences, at });
          }
        return;
      }
      // (GLTFLoader keeps the file's name in userData: "Bip01 Head" itself becomes "Bip01_Head")
      const name = (o.userData.name ?? o.name) as string;
      if (!name) return;
      const key = name.toLowerCase();
      if (!this.joints.has(key)) this.joints.set(key, { nodes: [], rest: [] });
      const j = this.joints.get(key)!;
      j.nodes.push(o);
      j.rest.push({ q: o.quaternion.clone(), p: o.position.clone() });
    });
    this.home = this.hips();
    this.shift.set(0, 0, 0);
    this.lastHips = null;
    this.frameView();
    this.apply();
  }
  // a walk goes over the floor: the camera goes along (the grid stays, so the ground moves), instead of letting it
  // walk out of view
  follow(on: boolean) {
    this.following = on;
    if (!on) this.move(this.shift.clone().negate());
    this.lastHips = null;
    this.draw();
  }
  private hips(): Vector3 | null {
    const n = (this.joints.get("bip01 pelvis") ?? this.joints.get("bip01"))?.nodes[0];
    return n ? n.getWorldPosition(new Vector3()) : null;
  }
  private move(by: Vector3) {
    if (by.lengthSq() === 0) return;
    this.camera.position.add(by);
    this.controls.target.add(by);
    this.shift.add(by);
    this.controls.update();
  }
  private keepUp() {
    if (!this.following || !this.home) return;
    const now = this.hips();
    if (!now) return;
    const want = new Vector3(now.x - this.home.x, 0, now.z - this.home.z);
    const time = performance.now();
    // a jump (a loop that starts again, a seek) is followed at once; a step with a little lag, which reads as walking
    const jump = !this.lastHips || this.lastHips.distanceTo(now) > 0.3 || time - this.lastFollow > 250;
    const k = jump ? 1 : 1 - Math.exp(-(time - this.lastFollow) / 120);
    this.lastHips = now;
    this.lastFollow = time;
    const left = want.sub(this.shift);
    this.move(left.clone().multiplyScalar(k));
    if (k < 1 && left.lengthSq() > 1e-6) this.later();  // (keeps closing in while nothing else moves)
    // the floor is 4 m: it goes along by whole cells, so its lines stand still under the feet
    if (this.floor) {
      const cell = 0.25;
      this.floor.position.x = Math.round(this.shift.x / cell) * cell;
      this.floor.position.z = Math.round(this.shift.z / cell) * cell;
    }
  }
  morphNames = () => [...this.names.values()];
  boneNames = () => [...this.joints.values()].map((j) => (j.nodes[0].userData.name ?? j.nodes[0].name) as string);

  look(closeUp: boolean) {
    this.closeUp = closeUp;
    this.frameView();
  }
  // the whole person, or head and shoulders. Measured in the bind pose
  private frameView() {
    if (!this.model) return;
    const head = this.joints.get("bip01 head");
    const box = new Box3().setFromObject(this.model), size = box.getSize(new Vector3()), mid = box.getCenter(new Vector3());
    // placed as at rest: a body that has walked off is measured back to its start, and following starts over
    let height = size.y * 1.15;
    if (this.closeUp) {
      height = 0.42;
      if (head) head.nodes[0].getWorldPosition(mid);
      else mid.y = box.max.y - 0.16;
      mid.y += 0.06;
    }
    const now = this.hips();
    if (now && this.home) mid.sub(new Vector3(now.x - this.home.x, 0, now.z - this.home.z));
    this.shift.set(0, 0, 0);
    this.lastHips = null;
    const away = height / 2 / Math.tan((this.camera.fov * Math.PI) / 360) / Math.min(1, this.camera.aspect * (this.closeUp ? 1 : 1.6)) + (this.closeUp ? 0.12 : size.z / 2);
    this.controls.target.copy(mid);
    this.camera.position.set(mid.x + away * (this.closeUp ? 0.12 : 0.3), mid.y + away * 0.04, mid.z + away * 0.95);
    this.controls.update();
    this.draw();
  }

  // later clips lie over earlier ones, by bone and by shape
  play(layers: MotionClip[]) {
    this.layers = layers;
    this.apply();
  }
  at(time: number) {
    this.now = time;
    this.apply();
  }
  setFixed(values: Record<string, number>) {
    this.fixed = values;
    this.later();
  }
  // `null`: the clips and the resting face again
  setMorphs(values: Record<string, number> | null) {
    this.live = values ?? {};
    this.later();
  }
  setTurns(turns: Record<string, readonly [number, number, number, number]> | null) {
    this.turns = turns ?? {};
    this.later();
  }
  // however often values come in, the scene takes them once a picture
  private later() {
    if (!this.pending) this.pending = requestAnimationFrame(() => {
      this.pending = 0;
      this.apply();
    });
  }

  private apply() {
    for (const j of this.joints.values()) j.nodes.forEach((n, i) => (n.quaternion.copy(j.rest[i].q), n.position.copy(j.rest[i].p)));
    for (const list of this.faces.values()) for (const f of list) f.influences[f.at] = 0;
    for (const clip of this.layers) {
      const time = Math.min(this.now, clip.duration);
      for (const t of clip.bones) {
        const j = this.joints.get(t.bone.toLowerCase());
        if (!j) continue;
        if (t.rotation?.times.length) {
          turnAt(t.rotation, time, a);
          for (const n of j.nodes) n.quaternion.copy(a);
        }
        if (t.position?.times.length) {
          const [i, f] = locate(t.position.times, time), v = t.position.values, k = f ? i + 1 : i;
          for (const n of j.nodes)
            n.position.set(v[i * 3] + (v[k * 3] - v[i * 3]) * f, v[i * 3 + 1] + (v[k * 3 + 1] - v[i * 3 + 1]) * f, v[i * 3 + 2] + (v[k * 3 + 2] - v[i * 3 + 2]) * f);
        }
      }
      for (const m of clip.morphs) this.face(m.morph, sampleNumber(m.times, m.weights, time));
    }
    for (const [name, w] of Object.entries(this.fixed)) this.face(name, w);
    for (const [name, w] of Object.entries(this.live)) this.face(name, w);
    this.model?.updateMatrixWorld(true);
    this.keepUp();
    // a turn is given in the axes of the scene (x: the person's left, y up, z to the viewer): in the parent's axes it
    // is P^-1 T P before the bone's own
    for (const [name, [x, y, z, w]] of Object.entries(this.turns)) {
      const j = this.joints.get(name.toLowerCase());
      j?.nodes.forEach((n) => {
        n.parent!.getWorldQuaternion(up);
        a.copy(up).invert().multiply(b.set(x, y, z, w)).multiply(up);
        n.quaternion.premultiply(a);
        n.updateMatrixWorld(true);
      });
    }
    this.draw();
  }
  private face(name: string, weight: number) {
    for (const f of this.faces.get(name.toLowerCase()) ?? []) f.influences[f.at] = weight;
  }
  morph = (name: string) => {
    const f = this.faces.get(name.toLowerCase())?.[0];
    return f ? f.influences[f.at] : 0;
  };
  aim = () => this.controls.target.toArray();  // where the camera looks (automation)
    bone(name: string): number[] | null {
    const n = this.joints.get(name.toLowerCase())?.nodes[0];
    return n ? n.getWorldPosition(new Vector3()).toArray() : null;
  }
  override dispose() {
    cancelAnimationFrame(this.pending);
    super.dispose();
  }
}

function turnAt(t: Track, time: number, out: Quaternion) {
  const [i, f] = locate(t.times, time), v = t.values;
  out.set(v[i * 4], v[i * 4 + 1], v[i * 4 + 2], v[i * 4 + 3]);
  if (f) out.slerp(b.set(v[i * 4 + 4], v[i * 4 + 5], v[i * 4 + 6], v[i * 4 + 7]), f);
}
