// The face recorder: a face from the webcam, a video file or another program's recording onto an NPC, for a spoken line
// of the game (its lip sync, in the open mod) or as an animation of its own. The pictures never leave the page: the face
// is followed here (track.worker.ts) and only the curves are kept. docs/ANIMATIONS.md "Webcam"
import { lazy, Suspense, useCallback, useEffect, useMemo, useRef, useState } from "react";
import type { AnimationPlayerHandle, PlayerInfo } from "../animation/AnimationPlayer";
import { startAnimation } from "../animation/importState";
import { request } from "../bridge";
import { discard, ownSteps, setField, useSaving } from "../entities/drafts";
import { gameLanguage, gameState, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { CharacterPicker } from "../characters/CharacterPickers";
import { characterName, useCharacters } from "../characters/model";
import { isNothing, partModel, type Look as Body } from "../characters/parts";
import { pickFolder } from "../project";
import { askForMod } from "../shell/ModDialogs";
import { fail, saveDocument } from "../shell/documents";
import { askRemoval } from "../shell/questions";
import { untilReloaded, useWorking } from "../shell/reload";
import { pinDocument, useWorkbench } from "../shell/workbench";
import { readView, writeView } from "../services/viewState";
import { NumberBar } from "../NumberBar";
import { Banner, Button, Checkbox, IconButton, Section, Select, toast, Toolbar, ToolbarSpacer } from "../ui";
import { arkit, readCsv, writeCsv, type ArkitTake } from "./arkit";
import { cameras, closeCamera, openCamera, type Camera } from "./camera";
import { clipOf, restOf } from "./clip";
import { median, moved, shut } from "./features";
import { arkitOf, readGltf, writeGlb } from "./files";
import { kindLabel, kindOrder } from "./labels";
import { LinePicker, languageName, voiceName } from "./LinePicker";
import { FaceMapping, isMeasured, measuredHeads, shutBy, targets, toMix } from "./mapping";
import type { Frame, Mix, Turn } from "./model";
import { recorderStart, setRecorderSave } from "./recorderState";
import { fromArkit, fromFrames, fromNamed, quietest, type Match } from "./session";
import { shapeKind, sounds, type Region } from "./shapes";
import { OneEuro } from "./solve";
import { apply, defaultSettings, dress, duration, fps, resample, sample, type Curves, type Edit, type Settings } from "./timeline";
import { CurveView, type Selection } from "./CurveView";
import { relative, Tracker, type Look } from "./tracker";
import "./capture.css";

const AnimationPlayer = lazy(() => import("../animation/AnimationPlayer"));

interface Line {
  key: string;
  page: number;
  id: number;
  text: string;
  title: string;
  sound: string | null;  // the clean recording as .ogg, base64
  game: { sound: number; shape: string; times: number[]; weights: number[] }[] | null;
  mine: Line["game"];
}
type Phase = "idle" | "camera" | "countdown" | "recording" | "reading";
const kLongest = 120;  // seconds a take may last

// the game's curves of a line, as kinds
function lineCurves(list: Line["game"]): Curves | null {
  if (!list?.length) return null;
  const end = Math.max(...list.map((c) => c.times[c.times.length - 1] ?? 0)), grid = Array.from({ length: Math.round(end * fps) + 1 }, (_, i) => i / fps);
  const values: Record<string, number[]> = {};
  for (const c of list) {
    const key = c.shape ? shapeKind(c.shape)?.key : "p:" + (sounds.find((s) => s.bit === c.sound)?.key ?? "");
    if (!key || key === "p:") continue;
    values[key] = grid.map((g) => {
      let i = 0;
      while (i + 1 < c.times.length && c.times[i + 1] < g) ++i;
      if (i + 1 >= c.times.length || g <= c.times[0]) return c.weights[i];
      return c.weights[i] + ((c.weights[i + 1] - c.weights[i]) * (g - c.times[i])) / (c.times[i + 1] - c.times[i]);
    });
  }
  return resample(grid, values);
}
const regionOf = (key: string): Region => shapeKind(key.startsWith("p:") ? "phon_" + key.slice(2) : "emote_" + key.slice(2).replace(".left", "").replace(".right", ""))?.region ?? (key.startsWith("p:") ? "mouth" : "eyes");
// yaw, pitch, roll of a turn (as Live Link Face writes them; the reverse of session.ts fromArkit)
function angles([x, y, z, w]: Turn): [number, number, number] {
  return [Math.atan2(2 * (w * y + x * z), 1 - 2 * (x * x + y * y)), Math.asin(Math.max(-1, Math.min(1, 2 * (w * x - y * z)))), Math.atan2(2 * (w * z + x * y), 1 - 2 * (x * x + z * z))];
}

export function FaceRecorder({ doc }: { doc: string }) {
  const start = recorderStart(doc);
  const generation = useGeneration();
  const { active } = useWorkbench();
  const people = useCharacters().data;
  // the one asked for, else the last one chosen, else the first whose face can be seen with the mods that are on
  // (host capture.faces: a mod may well put a helmet on everybody)
  const [npc, setNpcNow] = useState(start.npc ?? readView("captureNpc", ""));
  const setNpc = (id: string) => {
    writeView("captureNpc", id);
    setNpcNow(id);
  };
  useEffect(() => {
    if (npc) return;
    let alive = true;
    request<string | null>("capture.faces", { prefer: ["character_argon_female_civilian_01_macro"], heads: measuredHeads }).then((id) => alive && id && setNpcNow(id), fail);
    return () => {
      alive = false;
    };
  }, [npc, generation]);
  const [lineKey, setLineKey] = useState(start.line ?? (doc.startsWith("facerecorder:l") ? doc.slice(13) : ""));
  const [lang, setLang] = useState(() => Number(/^l(\d+)\//.exec(lineKey)?.[1] ?? gameLanguage()));
  const [line, setLine] = useState<Line | null>(null);
  const [head, setHead] = useState("");
  const [info, setInfo] = useState<PlayerInfo | null>(null);
  const [phase, setPhase] = useState<Phase>("idle");
  const [count, setCount] = useState(0);
  const [trouble, setTrouble] = useState("");
  const [devices, setDevices] = useState<{ id: string; label: string }[]>([]);
  const [camera, setCamera] = useState<Camera | null>(null);
  const [raw, setRaw] = useState<Curves | null>(null);
  const [take, setTake] = useState<ArkitTake | null>(null);
  const [settings, setSettings] = useState<Settings>(defaultSettings);
  const [edits, setEdits] = useState<Edit[]>([]);
  const [undone, setUndone] = useState<Edit[]>([]);
  const [selection, setSelection] = useState<Selection>({ keys: [], from: 0, to: 0 });
  const [compare, setCompare] = useState(false);
  const [withFace, setWithFace] = useState(false);
  const [picking, setPicking] = useState<"" | "npc" | "line">("");
  const [playing, setPlaying] = useState(false);
  const [progress, setProgress] = useState(0);
  const [neutralSet, setNeutralSet] = useState(false);
  const [neutralGuessed, setNeutralGuessed] = useState(false);  // taken by itself when the camera came on, not by the button
  const [fresh, setFresh] = useState(false);  // recorded or changed since the last save

  const player = useRef<AnimationPlayerHandle>(null);
  const other = useRef<AnimationPlayerHandle>(null);
  const video = useRef<HTMLVideoElement>(null);
  const picture = useRef<HTMLCanvasElement>(null);
  const audio = useRef<HTMLAudioElement>(null);
  const file = useRef<HTMLInputElement>(null);
  const playhead = useRef<((s: number) => void) | null>(null);
  const tracker = useRef<Tracker | null>(null);
  const live = useRef({ neutral: null as { face: Float32Array; turn: Turn } | null, calibrating: [] as Look[], filters: new Map<string, OneEuro>(), last: undefined as Float64Array | undefined, frames: [] as Frame[], grab: false, began: 0, looks: 0, ms: 0, since: 0, stop: 0 });
  const time = useRef(0);
  const guessing = useRef(false);

  // ---- what is chosen ----
  useEffect(() => {
    if (!npc) return;
    let alive = true;
    request<{ look: Body } | null>("character.get", { id: npc }).then((d) => {
      const slot = d?.look.find((s) => s.slot.toLowerCase() === "head") ?? d?.look[0];
      alive && setHead(slot?.parts.find((p) => !isNothing(p.ref))?.ref ?? "");
    }, () => alive && setHead(""));
    return () => {
      alive = false;
    };
  }, [npc, generation]);
  useEffect(() => {
    if (!lineKey) return setLine(null);
    let alive = true;
    request<Line>("voice.line", { key: lineKey }).then((l) => alive && setLine(l), (e: Error) => alive && (fail(e), setLine(null)));
    return () => {
      alive = false;
    };
  }, [lineKey, generation]);
  const sound = useMemo(() => (line?.sound ? `data:audio/ogg;base64,${line.sound}` : ""), [line]);
  const original = useMemo(() => lineCurves(line?.game ?? null), [line]);
  const saved = useMemo(() => lineCurves(line?.mine ?? null), [line]);

  // the mapping: a line's lip sync suits every head (the measured average), a free recording this NPC's own shapes
  const mapping = useMemo(() => new FaceMapping(lineKey ? targets(null) : targets(info?.morphs ?? [], head)), [lineKey, info, head]);
  const blinkBy = useCallback((kind: string) => shutBy(kind, lineKey ? "" : head), [lineKey, head]);
  // a kind's names on this head; a line's blink goes to both eyes of a head that has them apart
  const names = useCallback((key: string): string[] => {
    const all = info?.morphs ?? [];
    const exact = all.filter((n) => shapeKind(n)?.key === key);
    return exact.length ? exact : all.filter((n) => [key + ".left", key + ".right"].includes(shapeKind(n)?.key ?? ""));
  }, [info]);
  const toHead = useCallback((mix: Mix) => {
    const out: Record<string, number> = {};
    for (const [k, w] of Object.entries(mix)) for (const n of names(k)) out[n] = Math.max(out[n] ?? 0, w);
    return out;
  }, [names]);

  const dressed = useMemo(() => raw && dress(raw, settings, regionOf), [raw, settings]);
  const curves = useMemo(() => dressed && apply(dressed, edits), [dressed, edits]);
  const shown = curves ?? saved;
  const rows = useMemo(() => {
    const keys = new Set([...Object.keys(shown?.values ?? {}), ...(compare ? Object.keys(original?.values ?? {}) : [])]);
    return [...keys].sort(kindOrder).map((key) => ({ key, label: kindLabel(key) }));
  }, [shown, compare, original]);
  const dirty = fresh && !!curves;
  const states = useRef(0);
  const newest = useRef(curves);
  newest.current = curves;
  useEffect(() => {
    // the tab's "*" and the question before closing (entities/drafts.ts); each state its own number, so that what is
    // changed while a save runs stays unsaved
    if (dirty) setField(doc, "recording", { text: String(++states.current) }, { text: "" });
    else discard(doc);
  }, [dirty, curves, doc]);
  useEffect(() => () => discard(doc), [doc]);

  // ---- showing a moment ----
  const show = useCallback((s: number) => {
    time.current = s;
    playhead.current?.(s);
    const pick = (c: Curves | null | undefined) => c && Object.fromEntries(Object.entries(c.values).map(([k, v]) => [k, sample(v, s)]));
    const now = pick(shown);
    if (now) player.current?.setMorphs(toHead(now));
    if (shown?.turns) {
      const i = Math.min(shown.length - 1, Math.round(s * fps));
      player.current?.setTurns({ "Bip01 Head": Array.from(shown.turns.subarray(i * 4, i * 4 + 4)) as Turn });
    }
    const was = pick(original);
    if (was) other.current?.setMorphs(toHead(was));
  }, [shown, original, toHead]);
  useEffect(() => {
    if (phase === "idle" || phase === "reading") show(time.current);
  }, [show, phase]);

  useEffect(() => {
    if (!playing) return;
    const length = duration(shown ?? original ?? { length: 1, values: {}, turns: null });
    const a = audio.current;
    const from = time.current >= length - 0.01 ? 0 : time.current, began = performance.now();
    if (a && sound) {
      a.currentTime = from;
      void a.play().catch(() => {});
    }
    let frame = requestAnimationFrame(function step() {
      const s = a && sound && !a.paused ? a.currentTime : from + (performance.now() - began) / 1000;
      if (s >= length) {
        show(length);
        setPlaying(false);
        return;
      }
      show(s);
      frame = requestAnimationFrame(step);
    });
    return () => {
      cancelAnimationFrame(frame);
      a?.pause();
    };
  }, [playing]);  // eslint-disable-line react-hooks/exhaustive-deps

  // ---- the camera ----
  const draw = (look: Look | null) => {
    const v = video.current, c = picture.current;
    if (!v || !c || !v.videoWidth) return;
    if (c.width !== v.videoWidth) (c.width = v.videoWidth), (c.height = v.videoHeight);
    const g = c.getContext("2d")!;
    // like a mirror for the person in front of it; the NPC moves the side that really moved
    g.setTransform(-1, 0, 0, 1, c.width, 0);
    g.drawImage(v, 0, 0);
    if (!look) return;
    g.fillStyle = getComputedStyle(c).getPropertyValue("--capture-point").trim();
    const aspect = c.width / c.height;
    for (let i = 0; i < 468; i += 3) g.fillRect((look.points[i * 3] / aspect) * c.width - 1, look.points[i * 3 + 1] * c.height - 1, 2, 2);
  };
  const preview = (look: Look) => {
    const l = live.current;
    if (!l.neutral) return;
    l.last = mapping.weights(moved(look.face, l.neutral.face), l.last, shut(look.face, l.neutral.face), blinkBy);
    const mix = toMix(mapping.shapes, l.last), now = performance.now() / 1000;
    for (const [k, w] of Object.entries(mix)) {
      if (!l.filters.has(k)) l.filters.set(k, new OneEuro(3, k.includes("blink") ? 40 : 8));
      mix[k] = Math.min(1, l.filters.get(k)!.next(w, now) * settings.strength[regionOf(k)]);
    }
    player.current?.setMorphs(toHead(mix));
    player.current?.setTurns({ "Bip01 Head": relative(look.turn, l.neutral.turn) });
  };
  const calibrate = (looks: Look[]) => {
    if (!looks.length) return;
    const turn = looks[looks.length >> 1].turn;
    live.current.neutral = { face: median(looks.map((l) => l.face)), turn };
    live.current.last = undefined;
    setNeutralSet(true);
    setNeutralGuessed(guessing.current);
    guessing.current = false;
  };

  // the camera that runs, and the number of the start that may still bring one: a stop or the page's end overtakes it
  const running = useRef<Camera | null>(null), turn = useRef(0), starting = useRef(false);
  const off = () => {
    turn.current++;
    starting.current = false;
    closeCamera(running.current);
    running.current = null;
    // (a countdown or a recording ends with it)
    window.clearTimeout(live.current.stop);
    if (audio.current) {
      audio.current.onended = null;
      audio.current.pause();
    }
  };
  const stopCamera = useCallback(() => {
    off();
    setCamera(null);
    if (video.current) video.current.srcObject = null;
    setPhase((p) => (p === "reading" ? p : "idle"));
  }, []);
  // off as soon as the tab is not in front, and when the page goes
  useEffect(() => {
    if (active !== doc && (camera || starting.current)) stopCamera();
  }, [active, doc, camera, stopCamera]);
  useEffect(() => () => {
    off();
    tracker.current?.close();
  }, []);

  const startCamera = async (id?: string) => {
    setTrouble("");
    const mine = ++turn.current, over = () => turn.current !== mine;
    starting.current = true;
    try {
      tracker.current ??= new Tracker();
      const c = await openCamera(id);
      if (over()) return closeCamera(c);
      running.current = c;
      setCamera(c);
      const found = await cameras();
      if (over()) return;
      setDevices(found);
      const v = video.current!;
      v.srcObject = c.stream;
      await v.play();
      if (over()) return;
      tracker.current.reset();
      setPhase("camera");
    } catch (e) {
      if (!over()) setTrouble((e as Error).message);
    } finally {
      if (!over()) starting.current = false;
    }
  };
  // one picture after the other, as fast as the tracker takes them
  useEffect(() => {
    if (!camera || !tracker.current) return;
    let stopped = false;
    const v = video.current!, tr = tracker.current, l = live.current;
    // the NPC follows at once: the first pictures stand for the neutral face until "Look neutral" or the countdown takes a
    // better one
    if (!l.neutral) {
      l.calibrating = [];
      l.grab = true;
      guessing.current = true;
    }
    const next = () => !stopped && v.requestVideoFrameCallback(async () => {
      if (stopped) return;
      try {
        const look = await tr.look(v, performance.now() / 1000);
        l.looks++;
        l.ms += look?.ms ?? 0;
        draw(look);
        if (look) {
          if (l.calibrating.length < 15 && (phaseRef.current === "countdown" || l.grab)) l.calibrating.push(look);
          if (l.grab && l.calibrating.length >= 15) {
            l.grab = false;
            calibrate(l.calibrating);
          }
          if (phaseRef.current === "recording") {
            const at = performance.now() / 1000 - l.began;
            l.frames.push({ time: at, face: look.face, scores: look.scores, turn: look.turn });
            if (at > kLongest) finish();
          }
          preview(look);
        }
      } catch (e) {
        setTrouble((e as Error).message);
      }
      next();
    });
    next();
    return () => {
      stopped = true;
    };
  }, [camera, mapping, settings]);  // eslint-disable-line react-hooks/exhaustive-deps
  const phaseRef = useRef(phase);
  phaseRef.current = phase;

  const record = () => {
    const l = live.current;
    l.calibrating = [];
    setPhase("countdown");
    setPlaying(false);
    let n = 3;
    setCount(n);
    const tick = () => {
      if (--n > 0) return setCount(n), void (l.stop = window.setTimeout(tick, 1000));
      if (!l.neutral) calibrate(l.calibrating);
      l.frames = [];
      l.began = performance.now() / 1000;
      setPhase("recording");
      const a = audio.current;
      if (a && sound) {
        a.currentTime = 0;
        a.onended = () => window.setTimeout(finish, 300);
        void a.play().catch(() => {});
      }
    };
    l.stop = window.setTimeout(tick, 1000);
  };
  const finish = () => {
    const l = live.current;
    window.clearTimeout(l.stop);
    audio.current?.pause();
    if (audio.current) audio.current.onended = null;
    if (phaseRef.current !== "recording") return setPhase(camera ? "camera" : "idle");
    setPhase("camera");
    if (l.frames.length < 3 || !l.neutral) return setTrouble(t("No face was seen while recording. Sit facing the camera, with light on your face."));
    use(fromFrames(l.frames, l.neutral, mapping, blinkBy), arkitTake(l.frames));
  };
  const arkitTake = (frames: Frame[]): ArkitTake => ({ times: frames.map((f) => f.time - frames[0].time), values: frames.map((f) => f.scores), head: frames.map((f) => angles(relative(f.turn, live.current.neutral?.turn ?? [0, 0, 0, 1]))) });
  const use = (c: Curves, k: ArkitTake | null) => {
    setRaw(c);
    setTake(k);
    setEdits([]);
    setUndone([]);
    setSelection({ keys: [], from: 0, to: 0 });
    setFresh(true);
    time.current = 0;
    pinDocument(doc);
  };

  // ---- files ----
  const matches = async (): Promise<Match[]> => (head ? request<Match[]>("capture.shapes", { head, arkit }) : []);
  const bring = async (f: File) => {
    setTrouble("");
    try {
      if (/\.(glb|gltf)$/i.test(f.name)) {
        const m = readGltf(new Uint8Array(await f.arrayBuffer()));
        const ar = arkitOf(m);
        const named = fromNamed(m.times, m.names, m.values);
        if (named && Object.keys(named.values).length >= (ar ? 3 : 1)) return use(named, ar);
        if (!ar) throw new Error(t("The file names no face shapes of the game or of ARKit."));
        return use(fromArkit(ar, await matches()), ar);
      }
      if (/\.csv$/i.test(f.name)) {
        const ar = readCsv(await f.text());
        return use(fromArkit(ar, await matches()), ar);
      }
      await readVideo(f);
    } catch (e) {
      const m = (e as Error).message;
      setTrouble({ "csv.empty": t("The file holds no recording."), "csv.names": t("The file has no columns with ARKit's names (eyeBlinkLeft ...)."), "gltf.broken": t("The file is not a glTF file that can be read."), "gltf.outside": t("The file keeps its data in another file. Export it as .glb."), "gltf.nothing": t("The file has no animation of face shapes.") }[m] ?? m);
      setPhase(camera ? "camera" : "idle");
    }
  };
  // a video, picture by picture at 30 a second: as exact as the camera, however slow the computer
  const readVideo = async (f: File) => {
    const v = document.createElement("video"), url = URL.createObjectURL(f);
    v.muted = true;
    v.src = url;
    try {
      await new Promise((r, j) => {
        v.onloadedmetadata = r;
        v.onerror = () => j(new Error(t("This video cannot be played here. MP4 (H.264) and WebM work.")));
      });
      tracker.current ??= new Tracker();
      tracker.current.reset();
      setPhase("reading");
      const frames: Frame[] = [], end = Math.min(v.duration, kLongest);
      live.current.stop = 0;
      for (let s = 0; s <= end && live.current.stop !== -1; s += 1 / fps) {
        v.currentTime = s;
        await new Promise((r) => (v.onseeked = r));
        const look = await tracker.current.look(v, s);
        if (look) frames.push({ time: s, face: look.face, scores: look.scores, turn: look.turn });
        setProgress(s / end);
      }
      if (frames.length < 3) throw new Error(t("No face was found in the video."));
      const quiet = quietest(frames);
      const neutral = { face: median(quiet.map((q) => q.face)), turn: quiet[quiet.length >> 1].turn };
      live.current.neutral = neutral;
      use(fromFrames(frames, neutral, mapping, blinkBy), arkitTake(frames));
    } finally {
      URL.revokeObjectURL(url);
      setPhase(camera ? "camera" : "idle");
    }
  };
  const exportAs = async (kind: "gltf" | "csv", to?: string) => {
    if (!curves) return;
    const folder = to ?? (await pickFolder(t("Where should the recording go?")));
    if (!folder) return;
    const base = (line ? `${line.page}_${line.id}` : "face") + (kind === "csv" ? ".csv" : ".glb");
    let data: string;
    if (kind === "csv") data = btoa(unescape(encodeURIComponent(writeCsv(take!))));
    else {
      // the game's shapes, and ARKit's where the recording has them (both at 30 a second)
      const keys = Object.keys(curves.values), times = Array.from({ length: curves.length }, (_, i) => i / fps);
      const sampled = take ? resample(take.times, Object.fromEntries(arkit.map((n, i) => [n, take.values.map((v) => v[i])]))) : null;
      const all = [...keys.map((k) => "x4kit:" + k), ...(sampled ? [...arkit] : [])];
      const values = times.map((_, i) => Float32Array.from([...keys.map((k) => curves.values[k][i]), ...(sampled ? arkit.map((n) => sampled.values[n][Math.min(i, sampled.length - 1)]) : [])]));
      const bytes = writeGlb({ times, names: all, values });
      let s = "";
      for (let i = 0; i < bytes.length; i += 0x8000) s += String.fromCharCode(...bytes.subarray(i, i + 0x8000));
      data = btoa(s);
    }
    const r = await request<{ file: string }>("capture.export", { folder, name: base, data });
    toast(t("Saved as %1", r.file), { severity: "success", duration: 0 });
    return r.file;
  };

  // ---- into the mod ----
  const save = async (): Promise<boolean> => {
    if (!curves) return true;
    const done = () => newest.current === curves && setFresh(false);  // (changed meanwhile: that is not saved)
    try {
      if (!lineKey) {
        const rest = head ? restOf(await partModel(head), "Bip01 Head") : null;
        if (!(await startAnimation({ clip: clipOf(t("Face of %1", npcName), curves, names, rest), like: npc }))) return false;
        done();
        return true;
      }
      if (!gameState().project && !(await askForMod())) return false;
      const times = Array.from({ length: curves.length }, (_, i) => +(i / fps).toFixed(4));
      const list = Object.entries(curves.values).flatMap(([key, v]) => {
        const s = sounds.find((x) => "p:" + x.key === key);
        if (s) return [{ sound: s.bit, shape: "", times, weights: Array.from(v) }];
        return withFace ? names(key).map((shape) => ({ sound: 0, shape, times, weights: Array.from(v) })) : [];
      });
      await request("voice.save", { key: lineKey, curves: list });
      done();
      toast(t("Saved to your mod"), { severity: "success" });
      return true;
    } catch (e) {
      fail(e as Error);
      return false;
    }
  };
  // (the newest save each time: the close question and Ctrl+S call it from the shell)
  const saving = useRef(save);
  saving.current = save;
  useEffect(() => {
    setRecorderSave(doc, () => (dirty ? saving.current() : Promise.resolve(true)));
    return () => void setRecorderSave(doc, null);
  }, [doc, dirty]);
  const remove = async () => {
    if (!(await askRemoval(t("your lip sync of \u201C%1\u201D", line?.text ?? lineKey)))) return;
    await untilReloaded(doc, () => request("voice.remove", { key: lineKey })).then(() => {
      setRaw(null);
      setFresh(false);
      toast(t("The line moves as in the game again"), { severity: "success" });
    }, fail);
  };

  // ---- editing ----
  const edit = (e: Edit) => {
    setEdits((list) => [...list, e]);
    setUndone([]);
    setFresh(true);
  };
  const undoEdit = () => {
    if (!edits.length) return;
    setUndone((u) => [edits[edits.length - 1], ...u]);
    setEdits((e) => e.slice(0, -1));
    setFresh(true);
  };
  const redoEdit = () => {
    if (!undone.length) return;
    setEdits((e) => [...e, undone[0]]);
    setUndone((u) => u.slice(1));
    setFresh(true);
  };
  const steps = useRef({ undo: undoEdit, redo: redoEdit });
  steps.current = { undo: undoEdit, redo: redoEdit };
  // (Ctrl+Z and Ctrl+Y come from the shell and mean the edits on the timeline)
  useEffect(() => ownSteps(doc, { undo: () => steps.current.undo(), redo: () => steps.current.redo() }), [doc]);
  const span = selection.to > selection.from ? selection : { ...selection, from: 0, to: curves?.length ?? 0 };
  const chosen = selection.keys.length ? selection.keys : Object.keys(curves?.values ?? {});
  const npcName = useMemo(() => {
    const c = people?.characters.find((x) => x.id === npc);
    return c ? characterName(c) : npc;
  }, [people, npc]);

  useEffect(() => {
    // for the editor's automation (docs/EDITOR.md "Automation"): no camera needed to look inside
    (window as unknown as { __x4kitRecorder?: unknown }).__x4kitRecorder = {
      phase: () => phaseRef.current,
      stats: () => ({ looks: live.current.looks, ms: live.current.ms / Math.max(1, live.current.looks), frames: live.current.frames.length, neutral: !!live.current.neutral, label: camera?.label ?? "" }),
      curves: () => curves && Object.fromEntries(Object.entries(curves.values).map(([k, v]) => [k, Array.from(v, (x) => +x.toFixed(3))])),
      turns: () => curves?.turns && Array.from(curves.turns, (x) => +x.toFixed(4)),
      shapes: () => mapping.shapes.map((s) => s.kind.key),
      at: (s: number) => show(s),
      bring: (name: string, base64: string) => bring(new File([Uint8Array.from(atob(base64), (c) => c.charCodeAt(0))], name)),
      take: () => take && take.times.length,
      exportTo: (folder: string, kind: "gltf" | "csv") => exportAs(kind, folder),
      measured: () => isMeasured(head),
      head: () => head,
      npc: () => npc,
      check: (id: string) => request("capture.faces", { check: id }),
      morph: (n: string) => (window as unknown as { __x4kitPlayers?: Set<{ morph(n: string): number }> }).__x4kitPlayers && [...(window as unknown as { __x4kitPlayers: Set<{ morph(n: string): number }> }).__x4kitPlayers].map((p) => p.morph(n)),
    };
  });

  const saveRuns = useSaving(), working = useWorking(doc);
  const busy = phase === "countdown" || phase === "recording" || phase === "reading";
  const length = duration(shown ?? original ?? { length: 1, values: {}, turns: null });
  const percent = (label: string, value: number, max: number, set: (v: number) => void) => (
    <div className="ui-range-field">
      <span>{label}</span>
      <NumberBar live label={label} value={Math.round(value * 100)} min={0} max={max} digits={0} step={5} unit="%" onCommit={(v) => set(v / 100)} />
    </div>
  );
  const region = (r: Region | "head", label: string) => percent(label, settings.strength[r], 200, (v) => setSettings((s) => ({ ...s, strength: { ...s.strength, [r]: v } })));

  return (
    <div className="entity-page capture-page" data-phase={phase}>
      <Toolbar label={t("Face recorder")} className="entity-toolbar">
        <Button icon={Glyph.Save} variant={dirty ? "primary" : "default"} disabled={!curves || busy || saveRuns || working} onClick={() => void (dirty ? saveDocument(doc) : save())}
          title={lineKey ? t("Writes the lip sync of this line into your mod") : t("Opens it as a new animation of this NPC")}>{lineKey ? t("Save") : t("Make an animation of it")}</Button>
        <IconButton icon={Glyph.Undo} label={t("Undo")} disabled={!edits.length} onClick={undoEdit} />
        <IconButton icon={Glyph.Redo} label={t("Redo")} disabled={!undone.length} onClick={redoEdit} />
        <ToolbarSpacer />
        <Button icon={Glyph.Import} variant="quiet" disabled={busy} onClick={() => file.current?.click()} title={t("A video of a face, or a recording of Live Link Face (CSV) or a 3D program (glTF)")}>{t("Bring in a file")}</Button>
        <Button icon={Glyph.Export} variant="quiet" disabled={!curves || busy} onClick={() => void exportAs("gltf").catch(fail)}>{t("Export as glTF")}</Button>
        <Button icon={Glyph.DocumentCsv} variant="quiet" disabled={!take || busy} onClick={() => void exportAs("csv").catch(fail)} title={t("ARKit's 52 values, as Live Link Face writes them")}>{t("Export as CSV")}</Button>
        {lineKey && line?.mine && <Button icon={Glyph.Delete} variant="quiet" disabled={busy || working} onClick={() => void remove()}>{t("Remove from mod")}</Button>}
      </Toolbar>
      <input ref={file} type="file" hidden accept="video/*,.csv,.glb,.gltf" onChange={(e) => {
        const f = e.target.files?.[0];
        e.target.value = "";
        if (f) void bring(f);
      }} />
      <audio ref={audio} src={sound || undefined} preload="auto" />
      <div className="entity-scroll">
        <p className="capture-privacy">{t("The pictures stay on this PC: the face is followed here and only its movement is kept. No picture and no video is saved, and nothing is sent anywhere.")}</p>
        <div className="capture-top">
          <Section title={t("Camera")} className="entity-section capture-camera">
            <div className="capture-screen">
              <video ref={video} muted playsInline hidden />
              <canvas ref={picture} className="capture-picture" hidden={!camera} />
              {!camera && phase !== "reading" && <div className="capture-off"><Button icon={Glyph.Camera} variant="primary" onClick={() => void startCamera()}>{t("Turn the camera on")}</Button></div>}
              {phase === "countdown" && <div className="capture-count" aria-live="assertive">{count}</div>}
              {phase === "reading" && <div className="capture-off"><span>{t("Reading the video: %1 %", Math.round(progress * 100))}</span><Button onClick={() => (live.current.stop = -1)}>{t("Cancel")}</Button></div>}
            </div>
            {trouble && <Banner severity="warning" onDismiss={() => setTrouble("")}>{trouble}</Banner>}
            {camera && (
              <div className="capture-controls">
                {phase === "recording" ? <Button icon={Glyph.Stop} variant="danger" onClick={finish}>{t("Stop")}</Button>
                  : <Button icon={Glyph.Video} variant="primary" disabled={busy} onClick={record}>{raw ? t("Record again") : t("Record")}</Button>}
                <Button disabled={busy} onClick={() => {
                  live.current.calibrating = [];
                  live.current.grab = true;  // (the next 15 pictures, about half a second)
                }} title={t("Look into the camera with a relaxed face and closed mouth")}>{t("Look neutral")}</Button>
                {devices.length > 1 && (
                  <Select value={camera.id} aria-label={t("Camera")} onChange={(e) => (stopCamera(), void startCamera(e.target.value))}>
                    {devices.map((d) => <option key={d.id} value={d.id}>{d.label}</option>)}
                  </Select>
                )}
                <IconButton icon={Glyph.Power} label={t("Turn the camera off")} disabled={phase === "recording"} onClick={stopCamera} />
              </div>
            )}
            {camera && <p className="form-note">{!neutralSet ? t("Look into the camera for a moment: relaxed, mouth closed.") : neutralGuessed ? t("The NPC follows your face. For finer movements, look relaxed with your mouth closed and press \u201CLook neutral\u201D.") : t("Mirrored, like a mirror: the NPC moves the side you really move.")}</p>}
          </Section>
          <Section title={npcName} className="entity-section capture-stage" actions={<Button variant="quiet" icon={Glyph.People} disabled={busy} onClick={() => setPicking("npc")}>{t("Another NPC")}</Button>}>
            <div className={compare && original ? "capture-players capture-players-two" : "capture-players"}>
              <Suspense fallback={null}>
                {npc && <AnimationPlayer ref={player} character={npc} view="face" controls={false} label={compare && original ? t("Yours") : undefined} onReady={setInfo} onError={setTrouble} />}
                {npc && compare && original && <AnimationPlayer ref={other} character={npc} view="face" controls={false} label={t("In the game")} />}
              </Suspense>
            </div>
            {info && !info.morphs.some((n) => shapeKind(n)) && <p className="form-note">{t("This NPC's head has no face shapes: nothing moves. Choose another to look at.")}</p>}
            {info && !lineKey && head && !isMeasured(head) && <p className="form-note">{t("This head was not measured: the mapping takes the average of the game's heads.")}</p>}
          </Section>
        </div>
        <Section title={t("Spoken line")} className="entity-section entity-section-wide"
          actions={<><Button disabled={busy} onClick={() => setPicking("line")}>{lineKey ? t("Another line") : t("Choose a line")}</Button>{lineKey && <Button variant="quiet" disabled={busy} onClick={() => (setLineKey(""), setCompare(false))}>{t("Free recording")}</Button>}</>}>
          {!lineKey ? <p className="form-note">{t("A free recording becomes an animation of this NPC. For a line of the game, choose it: you hear it while recording, and the mod's lip sync replaces the game's.")}</p>
            : !line ? null : (
              <div className="capture-line-now">
                <p className="capture-said">{line.text}</p>
                <p className="form-note">{t("%1, in %2, line %3", voiceName(line.title) || String(line.page), languageName(lang), line.id)}{line.mine && " \u00b7 " + t("your mod changes its lip sync")}</p>
                {!line.sound && <p className="form-note">{t("The game has no recording of it to listen to.")}</p>}
                <div className="capture-controls">
                  <Checkbox checked={compare} onChange={setCompare} disabled={!original} label={t("Beside the game's own")} />
                  <Checkbox checked={withFace} onChange={setWithFace} label={t("Also save blink, brows and smile")} />
                  {saved && <Button variant="quiet" disabled={busy} onClick={() => use(saved, null)}>{t("Change the one in your mod")}</Button>}
                  <Button variant="quiet" disabled={!original || busy} onClick={() => original && use(original, null)}>{t("Start from the game's own")}</Button>
                </div>
                {withFace && <p className="form-note">{t("The game's own lip sync files hold only the mouth. These shapes go in under this NPC's names; whether the game plays them was not tried.")}</p>}
              </div>
            )}
        </Section>
        <Section title={t("Timeline")} className="entity-section entity-section-wide" actions={
          <div className="capture-controls">
            <IconButton icon={playing ? Glyph.Pause : Glyph.Play} label={playing ? t("Pause") : t("Play")} disabled={busy || !(shown || original)} onClick={() => setPlaying(!playing)} />
            <span className="nav-id">{length.toFixed(2)} s</span>
            <Button variant="quiet" disabled={!curves} onClick={() => edit({ op: "clear", keys: chosen, from: span.from, to: span.to })} title={t("Sets the chosen curves to nothing there")}>{t("Delete")}</Button>
            <Button variant="quiet" disabled={!curves} onClick={() => edit({ op: "scale", keys: chosen, from: span.from, to: span.to, by: 1.25 })}>{t("Stronger")}</Button>
            <Button variant="quiet" disabled={!curves} onClick={() => edit({ op: "scale", keys: chosen, from: span.from, to: span.to, by: 0.8 })}>{t("Weaker")}</Button>
            <IconButton icon={Glyph.ArrowPrevious} label={t("Earlier")} disabled={!curves} onClick={() => edit({ op: "move", keys: chosen, from: span.from, to: span.to, by: -2 })} />
            <IconButton icon={Glyph.ArrowNext} label={t("Later")} disabled={!curves} onClick={() => edit({ op: "move", keys: chosen, from: span.from, to: span.to, by: 2 })} />
            <Button variant="quiet" disabled={!curves || selection.to <= selection.from} onClick={() => (edit({ op: "trim", from: selection.from, to: selection.to }), setSelection({ keys: [], from: 0, to: 0 }))}>{t("Keep only the chosen part")}</Button>
          </div>}
          hint={t("Click places the time, dragging chooses a part, a click on a name chooses a curve (Ctrl: several), a double click pulls a curve to that height. Without a choice, a change is for all curves over the whole time.")}>
          {shown || original ? (
            <CurveView rows={rows} curves={shown ?? original!} original={compare ? original : null} selection={selection} onSelect={setSelection} playhead={playhead}
              onSeek={(s) => (setPlaying(false), show(s))} onPull={(key, at, value) => curves && edit({ op: "pull", key, at, value, reach: 4 })} />
          ) : <p className="form-note">{t("Nothing recorded yet.")}</p>}
        </Section>
        <Section title={t("Strength and smoothness")} className="entity-section entity-section-wide" hint={t("Changes the whole recording; your changes on the timeline stay.")}>
          <div className="capture-sliders">
            {region("mouth", t("Mouth"))}
            {region("eyes", t("Eyes"))}
            {region("brows", t("Brows"))}
            {region("head", t("Turning the head"))}
            {percent(t("Smoothness"), settings.calm, 100, (calm) => setSettings((s) => ({ ...s, calm })))}
          </div>
          {lineKey && <p className="form-note">{t("A spoken line moves only the mouth in the game, whoever says it; turning the head stays in free recordings.")}</p>}
        </Section>
      </div>
      {picking === "npc" && <CharacterPicker title={t("Whose face?")} current={npc} filter={(c) => !!c.models} onCancel={() => setPicking("")} onPick={(id) => (setNpc(id), setPicking(""))} />}
      {picking === "line" && <LinePicker lang={lang} onLang={setLang} onCancel={() => setPicking("")} onPick={(key) => (setLineKey(key), setPicking(""), pinDocument(doc))} />}
    </div>
  );
}
