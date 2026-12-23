// A character that moves: plays the game's motions or clips made in the page, and takes face shapes and turned bones from
// outside as fast as they come, without React rendering. docs/EDITOR.md "Animations"
import { useEffect, useImperativeHandle, useMemo, useRef, useState, type Ref } from "react";
import { Group } from "three";
import { GLTFLoader } from "three/addons/loaders/GLTFLoader.js";
import { request } from "../bridge";
import { isNothing, partModel, type Look } from "../characters/parts";
import { useGeneration } from "../game";
import { bytes } from "../gameMaterials";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { useLargeView } from "../LargeView";
import { cx, Checkbox, IconButton, Spinner } from "../ui";
import { Stage } from "./stage";
import { unpackClip, type MotionClip } from "./clip";
import "./animation.css";

export type { MotionClip } from "./clip";
// a turn as x y z w, in the axes of the picture: x to the person's left (the viewer's right), y up, z towards the viewer
export type Turn = readonly [number, number, number, number];

export interface PlayerInfo {
  morphs: string[];  // face shapes this character has, as its files write them
  bones: string[];
  duration: number;  // seconds, 0 without a motion
}
export interface AnimationPlayerHandle {
  // Live values, 0 to 1 by the shape's name (case does not count, unknown ones are passed over). They win over the motion
  // and replace what the last call said; null gives the face back to the motion. Costs no React rendering; the scene
  // takes the newest once a picture, however often it is called
  setMorphs(values: Record<string, number> | null): void;
  // bones turned on top of the motion, e.g. { "Bip01 Head": q }; null: none
  setTurns(turns: Record<string, Turn> | null): void;
  play(): void;
  pause(): void;
  seek(seconds: number): void;
  time(): number;
  info(): PlayerInfo;
}

export interface AnimationPlayerProps {
  character: string;  // a character macro, or a virtual path of an .xac
  // one motion or several laid over each other (body, then face): virtual paths of .xsm / .xpm files, or clips
  motion?: string | MotionClip | null | (string | MotionClip | null)[];
  morphs?: Record<string, number>;  // a resting face; for values that change all the time use the handle's setMorphs
  view?: "body" | "face";
  loop?: boolean;        // default true
  autoPlay?: boolean;    // default true
  speed?: number;        // default 1
  trim?: readonly [number, number];  // seconds: only this part of the motion
  controls?: boolean;    // play, scrub and bones under the picture; default true
  label?: string;        // over the picture
  follow?: boolean;      // the camera goes along with a walk over the floor; default true
  onReady?: (info: PlayerInfo) => void;  // after the character is there, and again after another motion
  onTime?: (seconds: number) => void;    // once a picture while it plays
  onError?: (message: string) => void;
  ref?: Ref<AnimationPlayerHandle>;
}

const clips = new Map<string, Promise<MotionClip>>();
// `character`: whose head the sounds of a lip sync file move (they are named by sound, not by shape)
export function loadClip(path: string, generation: number, character = ""): Promise<MotionClip> {
  const key = `${generation}|${path}|${character}`;
  let p = clips.get(key);
  if (!p) {
    p = request<Parameters<typeof unpackClip>[0]>("animation.clip", { path, character }).then(unpackClip);
    p.catch(() => clips.delete(key));
    clips.set(key, p);
    if (clips.size > 16) clips.delete(clips.keys().next().value!);
  }
  return p;
}

async function loadCharacter(character: string): Promise<Group> {
  let refs = [character];
  if (!/\.xac$/i.test(character)) {
    const d = await request<{ look: Look } | null>("character.get", { id: character });
    refs = (d?.look ?? []).map((s) => s.parts.find((p) => !isNothing(p.ref))?.ref ?? "none").filter((r) => !isNothing(r));
    if (!refs.length) throw new Error(t("The game shows nobody here: this one is only heard."));
  }
  const whole = new Group();
  for (const g of await Promise.all(refs.map(async (r) => new GLTFLoader().parseAsync(bytes(await partModel(r)), "")))) whole.add(g.scene);
  return whole;
}

const clock = (s: number) => s.toFixed(2);

export default function AnimationPlayer({ character, motion = null, morphs, view = "body", loop = true, autoPlay = true, speed = 1, trim, controls = true, label, follow = true, onReady, onTime, onError, ref }: AnimationPlayerProps) {
  const generation = useGeneration();
  const box = useRef<HTMLDivElement>(null);
  const bar = useRef<HTMLInputElement>(null);
  const text = useRef<HTMLSpanElement>(null);
  const stage = useRef<Stage | null>(null);
  const [there, setThere] = useState(0);
  const [failed, setFailed] = useState("");
  const [playing, setPlaying] = useState(autoPlay);
  const [bones, setBones] = useState(false);
  const [layers, setLayers] = useState<MotionClip[]>([]);
  const [large, sizeButton] = useLargeView();
  const wanted = useMemo(() => [motion].flat().filter((m) => m !== null), [motion]);
  const key = wanted.map((m) => (typeof m === "string" ? m : m.name)).join("|");
  const length = Math.max(0, ...layers.map((l) => l.duration));
  const from = Math.min(length, Math.max(0, trim?.[0] ?? 0)), to = Math.min(length, Math.max(from, trim?.[1] ?? length));
  // what the loop below reads: always the newest, without starting it anew
  const at = useRef({ time: 0, from, to, loop, speed, onTime });
  Object.assign(at.current, { from, to, loop, speed, onTime });
  const fail = (e: Error) => {
    setFailed(e.message);
    onError?.(e.message);
  };

  const show = (time: number) => {
    at.current.time = time;
    stage.current?.at(time);
    if (bar.current) bar.current.value = String(time);
    if (text.current) text.current.textContent = `${clock(time - at.current.from)} / ${clock(at.current.to - at.current.from)} s`;
  };
  const info = (): PlayerInfo => ({ morphs: stage.current?.morphNames() ?? [], bones: stage.current?.boneNames() ?? [], duration: length });

  useEffect(() => {
    try {
      stage.current = new Stage(box.current!);
    } catch (e) {
      fail(new Error(t("model.noWebgl", { error: (e as Error).message })));
    }
    return () => {
      stage.current?.dispose();
      stage.current = null;
    };
  }, []);  // eslint-disable-line react-hooks/exhaustive-deps
  useEffect(() => {
    let live = true;
    setThere(0);
    setFailed("");
    loadCharacter(character).then((g) => {
      if (!live || !stage.current) return;
      stage.current.show(g);
      setThere((n) => n + 1);
    }, (e: Error) => live && fail(e));
    return () => {
      live = false;
    };
  }, [character, generation]);  // eslint-disable-line react-hooks/exhaustive-deps
  useEffect(() => {
    let live = true;
    Promise.all(wanted.map((m) => (typeof m === "string" ? loadClip(m, generation, character) : m))).then((all) => {
      if (!live) return;
      setLayers(all);
      setFailed("");
      at.current.time = trim?.[0] ?? 0;
    }, (e: Error) => live && fail(e));
    return () => {
      live = false;
    };
  }, [wanted, generation, character]);  // eslint-disable-line react-hooks/exhaustive-deps
  useEffect(() => {
    if (!there) return;
    stage.current?.play(layers);
    show(at.current.time);
    onReady?.(info());
  }, [layers, there]);  // eslint-disable-line react-hooks/exhaustive-deps
  useEffect(() => stage.current?.setFixed(morphs ?? {}), [morphs, there]);
  useEffect(() => stage.current?.look(view === "face"), [view, there]);
  useEffect(() => stage.current?.follow(follow), [follow, there]);
  useEffect(() => stage.current?.skeleton(bones), [bones, there]);
  useEffect(() => {
    if (there) show(Math.min(to, Math.max(from, at.current.time)));
  }, [from, to]);  // eslint-disable-line react-hooks/exhaustive-deps
  useEffect(() => setPlaying(autoPlay), [autoPlay, key]);
  useEffect(() => {
    if (!playing || !there || to <= from) return;
    let last = performance.now(), frame = requestAnimationFrame(function step(now) {
      const s = at.current;
      let time = s.time + ((now - last) / 1000) * s.speed;
      last = now;
      if (time > s.to) {
        if (!s.loop) {
          show(s.to);
          return setPlaying(false);
        }
        time = s.from + ((time - s.from) % Math.max(1e-3, s.to - s.from));
      }
      show(time);
      s.onTime?.(time);
      frame = requestAnimationFrame(step);
    });
    return () => cancelAnimationFrame(frame);
  }, [playing, there, from, to]);  // eslint-disable-line react-hooks/exhaustive-deps

  const start = () => {
    if (at.current.time >= at.current.to - 1e-3) show(at.current.from);
    setPlaying(true);
  };
  useImperativeHandle(ref, () => ({
    setMorphs: (v) => stage.current?.setMorphs(v),
    setTurns: (v) => stage.current?.setTurns(v),
    play: start,
    pause: () => setPlaying(false),
    seek: show,
    time: () => at.current.time,
    info,
  }));
  useEffect(() => {
    // for the editor's automation (docs/EDITOR.md "Automation")
    const w = window as unknown as { __x4kitPlayers?: Set<unknown> };
    const me = { box: box.current, time: () => at.current.time, morph: (n: string) => stage.current?.morph(n), bone: (n: string) => stage.current?.bone(n), aim: () => stage.current?.aim(), seek: show, info, setMorphs: (v: Record<string, number> | null) => stage.current?.setMorphs(v) };
    (w.__x4kitPlayers ??= new Set()).add(me);
    return () => void w.__x4kitPlayers!.delete(me);
  });

  return (
    <div className={cx("animation-player", large && "view-large")} data-ready={there > 0 && !failed} data-layers={layers.length}>
      <div className="animation-canvas" ref={box}>
        {sizeButton}
        {label && <span className="animation-label">{label}</span>}
        {!there && !failed && <span className="animation-wait"><Spinner /></span>}
        {failed && <p className="form-warning">{failed}</p>}
      </div>
      {controls && (
        <div className="animation-bar">
          <IconButton icon={playing && length > 0 ? Glyph.Pause : Glyph.Play} label={playing ? t("Pause") : t("Play")} disabled={!length} onClick={() => (playing ? setPlaying(false) : start())} />
          <input ref={bar} type="range" aria-label={t("Position")} min={from} max={Math.max(from + 0.001, to)} step={0.001} defaultValue={from} disabled={!length}
            onInput={(e) => {
              setPlaying(false);
              show(Number(e.currentTarget.value));
            }} />
          <span ref={text} className="animation-time" />
          <Checkbox checked={bones} onChange={setBones} label={t("Bones")} />
        </div>
      )}
    </div>
  );
}
