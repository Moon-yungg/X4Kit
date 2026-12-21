// The face tracker in a worker of its own: the page stays free while a picture is looked at (some ten milliseconds).
// Everything it needs comes from the app's own folder: nothing is fetched from elsewhere and no picture leaves it.
// MediaPipe 0.10.35 is the last version that reports nothing to Google (scripts/setup_deps.py)
import { FaceLandmarker } from "../../../third_party/mediapipe/vision_bundle.mjs";
import loader from "../../../third_party/mediapipe/vision_wasm_module_internal.js?url";
import wasm from "../../../third_party/mediapipe/vision_wasm_module_internal.wasm?url";
import model from "../../../third_party/mediapipe/face_landmarker.task?url";

export type Ask = { type: "frame"; picture: ImageBitmap; time: number; width: number; height: number } | { type: "reset" };
export type Answer =
  | { type: "ready"; ms: number }
  | { type: "face"; time: number; points: Float32Array; scores: { categoryName: string; score: number }[]; matrix: number[] | null; ms: number }
  | { type: "none"; time: number; ms: number }
  | { type: "error"; message: string };

const scope = self as unknown as { postMessage(m: Answer, t?: Transferable[]): void; onmessage: ((e: MessageEvent<Ask>) => void) | null };
const absolute = (u: string) => new URL(u, self.location.href).href;
let tracker: FaceLandmarker | null = null;
let last = -1;

async function start() {
  const began = performance.now();
  tracker = await FaceLandmarker.createFromOptions({ wasmLoaderPath: absolute(loader), wasmBinaryPath: absolute(wasm) }, {
    baseOptions: { modelAssetPath: absolute(model), delegate: "CPU" },
    runningMode: "VIDEO", numFaces: 1, outputFaceBlendshapes: true, outputFacialTransformationMatrixes: true,
  });
  scope.postMessage({ type: "ready", ms: performance.now() - began });
}
const ready = start().catch((e: Error) => scope.postMessage({ type: "error", message: e.message }));

scope.onmessage = async (e) => {
  await ready;
  const ask = e.data;
  if (ask.type === "reset") {
    last = -1;
    return;
  }
  if (!tracker) return ask.picture.close();
  const began = performance.now();
  // (the tracker wants rising times in milliseconds; a video looked at again starts anew)
  const time = Math.max(last + 1, Math.round(ask.time * 1000));
  last = time;
  try {
    const r = tracker.detectForVideo(ask.picture, time);
    const ms = performance.now() - began;
    if (!r.faceLandmarks.length) return scope.postMessage({ type: "none", time: ask.time, ms });
    const aspect = ask.width / ask.height, list = r.faceLandmarks[0], points = new Float32Array(list.length * 3);
    list.forEach((p, i) => points.set([p.x * aspect, p.y, p.z * aspect], i * 3));
    scope.postMessage({ type: "face", time: ask.time, points, scores: r.faceBlendshapes[0]?.categories.map((c) => ({ categoryName: c.categoryName, score: c.score })) ?? [], matrix: r.facialTransformationMatrixes?.[0]?.data ?? null, ms }, [points.buffer]);
  } catch (x) {
    scope.postMessage({ type: "error", message: (x as Error).message });
  } finally {
    ask.picture.close();
  }
};
