// The page's side of the tracker worker: one picture at a time, the newest wins
import { arkitScores } from "./arkit.ts";
import { canon } from "./mapping.ts";
import { placed } from "./features.ts";
import type { Frame, Turn } from "./model.ts";
import type { Answer, Ask } from "./track.worker.ts";

export interface Look extends Frame {
  points: Float32Array;  // all 478, for the picture over the camera
  ms: number;            // how long the tracker took
}

export class Tracker {
  private worker = new Worker(new URL("./track.worker.ts", import.meta.url), { type: "module" });
  private waiting: ((a: Answer) => void) | null = null;
  readonly ready: Promise<number>;
  constructor() {
    this.ready = new Promise((resolve, reject) => {
      this.worker.onmessage = (e: MessageEvent<Answer>) => {
        const a = e.data;
        if (a.type === "ready") resolve(a.ms);
        else if (a.type === "error" && !this.waiting) reject(new Error(a.message));
        const w = this.waiting;
        this.waiting = null;
        w?.(a);
      };
    });
  }
  get busy() {
    return this.waiting !== null;
  }
  // a picture of a video or canvas at `time` seconds; null: no face in it
  async look(source: CanvasImageSource & { videoWidth?: number; width?: number }, time: number): Promise<Look | null> {
    await this.ready;
    const picture = await createImageBitmap(source as ImageBitmapSource);
    const answer = new Promise<Answer>((r) => (this.waiting = r));
    this.worker.postMessage({ type: "frame", picture, time, width: picture.width, height: picture.height } satisfies Ask, [picture]);
    const a = await answer;
    if (a.type === "error") throw new Error(a.message);
    if (a.type !== "face") return null;
    return { time, points: a.points, face: placed(a.points, canon), scores: arkitScores(a.scores), turn: turnOf(a.matrix), ms: a.ms };
  }
  reset() {
    this.worker.postMessage({ type: "reset" } satisfies Ask);
  }
  close() {
    this.worker.terminate();
  }
}

// the head against the camera, from the tracker's 4 x 4 matrix (by columns; x to the right of the picture, which is the
// person's left, y up, z towards the camera: the axes Turn uses)
export function turnOf(m: ArrayLike<number> | null): Turn {
  if (!m || m.length < 16) return [0, 0, 0, 1];
  const c = [0, 1, 2].map((k) => Math.hypot(m[k * 4], m[k * 4 + 1], m[k * 4 + 2]) || 1);
  const r = (row: number, col: number) => m[col * 4 + row] / c[col];
  const tr = r(0, 0) + r(1, 1) + r(2, 2);
  let q: Turn;
  if (tr > 0) {
    const s = Math.sqrt(tr + 1) * 2;
    q = [(r(2, 1) - r(1, 2)) / s, (r(0, 2) - r(2, 0)) / s, (r(1, 0) - r(0, 1)) / s, s / 4];
  } else if (r(0, 0) > r(1, 1) && r(0, 0) > r(2, 2)) {
    const s = Math.sqrt(1 + r(0, 0) - r(1, 1) - r(2, 2)) * 2;
    q = [s / 4, (r(0, 1) + r(1, 0)) / s, (r(0, 2) + r(2, 0)) / s, (r(2, 1) - r(1, 2)) / s];
  } else if (r(1, 1) > r(2, 2)) {
    const s = Math.sqrt(1 + r(1, 1) - r(0, 0) - r(2, 2)) * 2;
    q = [(r(0, 1) + r(1, 0)) / s, s / 4, (r(1, 2) + r(2, 1)) / s, (r(0, 2) - r(2, 0)) / s];
  } else {
    const s = Math.sqrt(1 + r(2, 2) - r(0, 0) - r(1, 1)) * 2;
    q = [(r(0, 2) + r(2, 0)) / s, (r(1, 2) + r(2, 1)) / s, s / 4, (r(1, 0) - r(0, 1)) / s];
  }
  return q[3] < 0 ? (q.map((v) => -v) as Turn) : q;
}
// a turn relative to another (the neutral look): q * rest^-1
export function relative(q: Turn, rest: Turn): Turn {
  const [x, y, z, w] = q, [a, b, c, d] = [-rest[0], -rest[1], -rest[2], rest[3]];
  return [w * a + x * d + y * c - z * b, w * b - x * c + y * d + z * a, w * c + x * b - y * a + z * d, w * d - x * a - y * b - z * c];
}
