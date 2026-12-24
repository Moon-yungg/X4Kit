// Moving through every 3D view as in Unreal Engine and Unity: the left button turns the model, the middle one shifts it,
// and while the right one is held the mouse looks around and W A S D Q E fly. LargeView.tsx shows the keys.
import { MOUSE, Vector3 } from "three";
import type { OrbitControls } from "three/addons/controls/OrbitControls.js";
import { readView, writeView } from "./services/viewState";

// by the place of the key, not its letter: the same fingers on every keyboard
const ways: Record<string, [number, number, number]> = {  // right, up, ahead
  KeyW: [0, 0, 1], ArrowUp: [0, 0, 1], KeyS: [0, 0, -1], ArrowDown: [0, 0, -1], KeyA: [-1, 0, 0], ArrowLeft: [-1, 0, 0], KeyD: [1, 0, 0], ArrowRight: [1, 0, 0],
  KeyE: [0, 1, 0], KeyQ: [0, -1, 0],
};
const kFast = new Set(["ShiftLeft", "ShiftRight"]);
const kPace = 0.6;  // of the model's radius in a second
const kUp = new Vector3(0, 1, 0), kSteepest = (89 * Math.PI) / 180;

// --- the hint in the view goes once somebody has flown

const kFlown = "flown";
let flown: boolean | undefined;
const listeners = new Set<() => void>();
export const hasFlown = () => (flown ??= readView(kFlown, false));
export const onFlown = (listener: () => void) => {
  listeners.add(listener);
  return () => void listeners.delete(listener);
};
function sayFlown() {
  if (hasFlown()) return;
  flown = true;
  writeView(kFlown, true);
  listeners.forEach((l) => l());
}

// the camera's direction after the mouse went by (x, y) pixels; never quite up or down, where left and right would swap
export function turned(direction: Vector3, x: number, y: number, perPixel = 0.0025): Vector3 {
  const out = direction.clone().normalize().applyAxisAngle(kUp, -x * perPixel);
  const right = out.clone().cross(kUp).normalize();
  const now = Math.asin(Math.min(1, Math.max(-1, out.y)));
  return out.applyAxisAngle(right, Math.min(kSteepest, Math.max(-kSteepest, now - y * perPixel)) - now);
}
// where the held keys lead, in the camera's own directions; of length 1 or 0
export function heading(keys: Iterable<string>, direction: Vector3): Vector3 {
  const out = new Vector3(), ahead = direction.clone().normalize(), right = ahead.clone().cross(kUp).normalize();
  for (const k of keys) {
    const way = ways[k];
    if (way) out.addScaledVector(right, way[0]).addScaledVector(kUp, way[1]).addScaledVector(ahead, way[2]);
  }
  return out.lengthSq() > 1e-6 ? out.normalize() : out.set(0, 0, 0);
}

interface Options {
  radius: () => number;  // of what is shown: a cockpit and a station want other speeds
  center: () => Vector3;
  allowed?: () => boolean;
}

export class FreeFlight {
  private keys = new Set<string>();
  private at: [number, number] | null = null;  // the mouse, while the right button is held
  private frame = 0;
  private last = 0;
  private factor = 1;  // by the wheel
  private moved = false;

  constructor(private controls: OrbitControls, private options: Options) {
    controls.mouseButtons = { LEFT: MOUSE.ROTATE, MIDDLE: MOUSE.PAN, RIGHT: null };
    const el = this.element;
    // (before OrbitControls: what flies is not turned or zoomed as well)
    el.addEventListener("pointerdown", this.down, true);
    el.addEventListener("pointermove", this.look, true);
    el.addEventListener("pointerup", this.up, true);
    el.addEventListener("pointercancel", this.stop, true);
    el.addEventListener("lostpointercapture", this.stop, true);
    el.addEventListener("wheel", this.wheel, { capture: true, passive: false });
    el.addEventListener("contextmenu", this.menu);
  }
  // metres a second, until the wheel says something else (inside a carrier's bridge the carrier is no measure)
  set pace(speed: number) {
    this.factor = speed / (this.options.radius() * kPace);
  }
  private get element() {
    return this.controls.domElement as HTMLElement;
  }
  dispose() {
    this.stop();
    const el = this.element;
    el.removeEventListener("pointerdown", this.down, true);
    el.removeEventListener("pointermove", this.look, true);
    el.removeEventListener("pointerup", this.up, true);
    el.removeEventListener("pointercancel", this.stop, true);
    el.removeEventListener("lostpointercapture", this.stop, true);
    el.removeEventListener("wheel", this.wheel, true);
    el.removeEventListener("contextmenu", this.menu);
  }
  private menu = (e: Event) => e.preventDefault();

  private down = (e: PointerEvent) => {
    if (e.button !== 2 || this.at || !this.controls.enabled || !(this.options.allowed?.() ?? true)) return;
    e.stopImmediatePropagation();
    e.preventDefault();
    this.controls.dispatchEvent({ type: "start" });  // (a camera on its way to a place stops)
    this.element.setPointerCapture(e.pointerId);
    this.element.style.cursor = "crosshair";
    this.at = [e.clientX, e.clientY];
    this.moved = false;
    window.addEventListener("keydown", this.press, true);
    window.addEventListener("keyup", this.release, true);
    window.addEventListener("blur", this.stop);
  };
  private look = (e: PointerEvent) => {
    if (!this.at) return;
    e.stopImmediatePropagation();
    const { object: camera, target } = this.controls, away = target.clone().sub(camera.position), far = away.length();
    target.copy(camera.position).addScaledVector(turned(away, e.clientX - this.at[0], e.clientY - this.at[1]), far);
    this.at = [e.clientX, e.clientY];
    this.moved = true;
    this.controls.update();
  };
  private up = (e: PointerEvent) => {
    if (!this.at || e.button !== 2) return;
    e.stopImmediatePropagation();
    this.stop();
  };
  private stop = () => {
    if (!this.at) return;
    this.at = null;
    this.keys.clear();
    cancelAnimationFrame(this.frame);
    this.frame = 0;
    this.element.style.cursor = "";
    window.removeEventListener("keydown", this.press, true);
    window.removeEventListener("keyup", this.release, true);
    window.removeEventListener("blur", this.stop);
    if (!this.moved) return;
    // from here on the left button turns around what lies ahead: the point of the view's line nearest to the model
    const { object: camera, target } = this.controls, ahead = target.clone().sub(camera.position).normalize();
    const reach = this.options.center().clone().sub(camera.position).dot(ahead), radius = this.options.radius();
    target.copy(camera.position).addScaledVector(ahead, Math.max(reach, radius * 0.1, this.controls.minDistance * 2));
    this.controls.update();
  };

  private press = (e: KeyboardEvent) => {
    if (!ways[e.code] && !kFast.has(e.code)) return;
    e.preventDefault();
    e.stopImmediatePropagation();
    this.keys.add(e.code);
    if (!this.frame && ways[e.code]) {
      this.last = performance.now();
      this.frame = requestAnimationFrame(this.step);
    }
  };
  private release = (e: KeyboardEvent) => {
    if (this.keys.delete(e.code)) e.stopImmediatePropagation();
  };
  private wheel = (e: WheelEvent) => {
    if (!this.at) return;
    e.preventDefault();
    e.stopImmediatePropagation();
    this.factor = Math.min(50, Math.max(0.02, this.factor * Math.pow(1.2, -Math.sign(e.deltaY))));
  };
  private step = (now: number) => {
    this.frame = 0;
    const { object: camera, target } = this.controls;
    const way = heading(this.keys, target.clone().sub(camera.position));
    if (way.lengthSq() === 0) return;
    const seconds = Math.min(0.1, (now - this.last) / 1000);  // (a view that hung does not leap)
    this.last = now;
    way.multiplyScalar(this.options.radius() * kPace * this.factor * ([...kFast].some((k) => this.keys.has(k)) ? 4 : 1) * seconds);
    camera.position.add(way);
    target.add(way);
    this.moved = true;
    sayFlown();
    this.controls.update();
    this.frame = requestAnimationFrame(this.step);
  };
}
