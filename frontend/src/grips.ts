// Grips that move and turn at once: arrows inside, rings around them. Two of three's TransformControls hold the same
// object; what they would both take goes to the arrows, and while one is dragged the other is out of the way.
import { CylinderGeometry, TorusGeometry, type BufferGeometry, type Camera, type Mesh, type Object3D, type Vector2Like } from "three";
import { TransformControls } from "three/addons/controls/TransformControls.js";

const kLine = 0.013;  // half a line's width: three draws 0.0075, thin on a bright hull

export class Grips {
  private move: TransformControls;
  private turn: TransformControls;
  private object: Object3D | null = null;
  private still = false;

  // changed: draw again; dragged: the object stands or faces elsewhere; held: a grip is taken (true) or let go
  constructor(camera: Camera, private dom: HTMLElement, on: { changed: () => void; dragged: (turned: boolean) => void; held: (on: boolean, turned: boolean) => void }) {
    // before the controls' own listeners: who may answer this pointer
    dom.addEventListener("pointermove", this.choose, true);
    dom.addEventListener("pointerdown", this.choose, true);
    this.move = new TransformControls(camera, dom);
    this.turn = new TransformControls(camera, dom);
    this.turn.setMode("rotate");
    this.turn.showE = this.turn.showXYZE = false;  // (the free turns lie over the arrows)
    this.move.setSize(0.75);
    this.turn.setSize(1.2);
    this.thicken();
    for (const c of [this.move, this.turn]) {
      c.setSpace("local");
      c.addEventListener("change", on.changed);
      c.addEventListener("objectChange", () => on.dragged(c === this.turn));
      c.addEventListener("dragging-changed", (e) => {
        const held = !!(e as unknown as { value: boolean }).value;
        this.show(held ? c : null);
        on.held(held, c === this.turn);
      });
    }
  }

  get helpers(): Object3D[] { return [this.move.getHelper(), this.turn.getHelper()]; }
  get dragging(): boolean { return this.move.dragging || this.turn.dragging; }
  // the grip under the mouse: "move X", "turn Y" ...
  get over(): string | null { return this.move.axis ? `move ${this.move.axis}` : this.turn.axis ? `turn ${this.turn.axis}` : null; }

  // the rings go by steps of so many degrees; 0: freely
  steps(degrees: number) { this.turn.setRotationSnap(degrees ? (degrees * Math.PI) / 180 : null); }
  // still: it has no direction, only a place
  hold(object: Object3D | null, still = false) {
    this.object = object;
    this.still = still;
    if (!object) this.move.detach(), this.turn.detach();
    else {
      if (still) this.turn.detach();
      else this.turn.attach(object);
      this.move.attach(object);
      if (!this.dragging) this.show(null);
      else this.show(this.move.dragging ? this.move : this.turn);
    }
  }
  dispose() {
    this.dom.removeEventListener("pointermove", this.choose, true);
    this.dom.removeEventListener("pointerdown", this.choose, true);
    this.move.dispose();
    this.turn.dispose();
  }

  // wider lines, and whole rings: three draws the half that faces the camera
  private thicken() {
    const lines = (c: TransformControls, mode: string, made: (was: BufferGeometry) => BufferGeometry | null) => {
      const drawn = (c as unknown as { _gizmo: { gizmo: Record<string, Object3D> } })._gizmo.gizmo[mode];
      for (const m of drawn.children as Mesh[]) {
        const to = m.name.length === 1 && m.name !== "E" ? made(m.geometry) : null;
        if (to) m.geometry.dispose(), m.geometry = to;
      }
    };
    lines(this.turn, "rotate", (was) => {
      was.computeBoundingBox();
      const b = was.boundingBox!, ring = new TorusGeometry(0.5, kLine / 1.2 * 0.95, 8, 96), flat = (["x", "y", "z"] as const).find((k) => b.max[k] - b.min[k] < 0.1);
      return flat === "x" ? ring.rotateY(Math.PI / 2) : flat === "y" ? ring.rotateX(Math.PI / 2) : ring;
    });
    lines(this.move, "translate", (was) => {
      was.computeBoundingBox();
      const b = was.boundingBox!, long = (["x", "y", "z"] as const).find((k) => b.max[k] - b.min[k] > 0.4);
      if (!long) return null;  // (an arrow's head)
      const line = new CylinderGeometry(kLine / 0.75, kLine / 0.75, 0.5, 8).translate(0, 0.25, 0);
      return long === "x" ? line.rotateZ(-Math.PI / 2) : long === "z" ? line.rotateX(Math.PI / 2) : line;
    });
  }
  private show(only: TransformControls | null) {
    this.move.getHelper().visible = !!this.object && (!only || only === this.move);
    this.turn.getHelper().visible = !!this.object && !this.still && (!only || only === this.turn);
  }
  private choose = (e: PointerEvent) => {
    if (!this.object || this.dragging) return;
    const r = this.dom.getBoundingClientRect();
    const at: Vector2Like = { x: ((e.clientX - r.left) / r.width) * 2 - 1, y: 1 - ((e.clientY - r.top) / r.height) * 2 };
    (this.move as unknown as { pointerHover(p: Vector2Like): void }).pointerHover(at);
    const past = e.ctrlKey || e.metaKey;  // (a click for one more goes through the grips)
    this.move.enabled = !past;
    if (past) this.move.axis = null;
    this.turn.enabled = !past && !this.move.axis && !this.still;
    if (past || this.move.axis) this.turn.axis = null;
  };
}
