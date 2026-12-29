// The 3D view of a station plan being edited: each kind of module is read once and drawn wherever the plan has one, so that
// moving or adding a module reads nothing again
import { useEffect, useMemo, useRef, useState } from "react";
import { requestBuffers } from "../buffers";
import { loadTextures } from "../gameMaterials";
import { t } from "../i18n";
import { copyAt, ModelScene, readParts, startsHidden, type Handle, type Mark, type MeshData, type ShownPart, type Stand, type Turns } from "../modelScene";
import { Checkbox, Spinner, Button } from "../ui";
import { Glyph } from "../icons";
import { useAwake } from "../useAwake";
import type { Place } from "./plan";
import "../ModelView.css";

export interface Standing extends Place { key: string; macro: string; equip?: string }  // equip: JSON of slot -> macro
type To = { at?: Place["at"]; turn?: Place["turn"] };

const kMostDrawn = 6_000_000;  // triangles: beyond, everything is read in a coarser detail
const kAtOnce = 4;
export const kModuleDrag = "application/x-x4kit-module";
// the detail to begin with, by the number of modules
const detailFor = (modules: number) => (modules > 60 ? 2 : modules > 20 ? 1 : 0);
const slotOf = (key: string) => `module${key}`;
const keyOfSlot = (slot: string) => slot.slice("module".length);
const kNothing = new Map<string, ShownPart[]>();
const kNone: readonly string[] = [];
// what is read: a module's hull, or what hangs at it, by both together
const equipKey = (m: Standing) => (m.equip ? `${m.macro} ${m.equip}` : "");

export function StationView({ modules, selected, also = kNone, wrong = kNone, steps = 0, tools, onSelect, marks, onMark, onPlace, onDragged, onOver, onDropped, children }: {
  modules: readonly Standing[];  // (memoized)
  selected: string;  // the grips are at it
  also?: readonly string[];  // all that are chosen with it
  wrong?: readonly string[];  // modules to frame as a mistake
  steps?: number;  // degrees the grips turn by at once
  tools?: React.ReactNode;
  onSelect: (key: string, more: boolean) => void;
  marks: readonly Mark[];
  onMark: (name: string) => void;
  onPlace: (key: string, to: To, near: number) => void;  // with the grips, let go
  onDragged: (key: string, to: To, near: number) => readonly Standing[];  // while they are held: where all stand then
  onOver: (mark: string) => void;  // something is dragged over the picture, near this ring; "": near none
  onDropped: (mark: string, at: Place["at"] | null) => void;
  children?: React.ReactNode;
}) {
  const canvas = useRef<HTMLDivElement>(null);
  const scene = useRef<ModelScene | null>(null);
  const [awake, setAwake] = useAwake(canvas);
  const [lod, setLod] = useState(() => detailFor(modules.length));
  const [read, setRead] = useState<{ lod: number; parts: ReadonlyMap<string, ShownPart[]>; failed: ReadonlySet<string> }>({ lod, parts: kNothing, failed: new Set() });
  const [textured, setTextured] = useState(true);
  const [error, setError] = useState("");
  const materials = useRef<MeshData["materials"]>({});
  const asked = useRef({ lod: -1, macros: new Set<string>() });
  const stood = useRef<Stand | null>(null);
  const latest = useRef({ onSelect, onMark, onPlace, onDragged });
  latest.current = { onSelect, onMark, onPlace, onDragged };

  // the models, a few at a time
  const macros = JSON.stringify([...new Set([...modules.map((m) => m.macro), ...modules.map(equipKey)])].filter(Boolean));
  useEffect(() => {
    if (!awake) return;
    if (asked.current.lod !== lod) asked.current = { lod, macros: new Set() };
    const mine = asked.current, wanted = (JSON.parse(macros) as string[]).filter((m) => m && !mine.macros.has(m));
    wanted.forEach((m) => mine.macros.add(m));
    const next = async () => {
      for (let macro = wanted.shift(); macro; macro = wanted.shift()) {
        const name = macro, space = macro.indexOf(" "), equip = space < 0 ? null : (JSON.parse(macro.slice(space)) as Record<string, string>);
        let parts: ShownPart[] | null = null;
        try {
          const d = await requestBuffers<MeshData>("model.mesh", equip ? { name: name.slice(0, space), lod, connected: true, equip, only: Object.keys(equip) } : { name, lod, connected: false });
          parts = readParts(d).filter((p) => p.count && p.bounds && !startsHidden(p));
          materials.current = { ...materials.current, ...d.materials };
        } catch {
          // (said beside the view; the module keeps its place in the list)
        }
        if (asked.current !== mine) return;
        setRead((r) => {
          const all = r.lod === lod ? r : { lod, parts: kNothing, failed: new Set<string>() };
          return parts ? { ...all, parts: new Map(all.parts).set(name, parts) } : { ...all, failed: new Set(all.failed).add(name) };
        });
      }
    };
    for (let i = 0; i < kAtOnce; ++i) void next();
  }, [awake, macros, lod]);
  const known = read.lod === lod ? read : null;
  const waiting = (key: string) => !!key && !known?.parts.has(key) && !known?.failed.has(key);
  const missing = modules.filter((m) => waiting(m.macro) || waiting(equipKey(m))).length;

  // the parts of each module: made once, and again only when it is another module
  const made = useRef(new Map<string, { from: ShownPart[]; hung?: ShownPart[]; parts: ShownPart[] }>());
  const parts = useMemo(() => {
    const now: typeof made.current = new Map();
    for (const m of modules) {
      const from = read.parts.get(m.macro), was = made.current.get(m.key);
      const hung = read.parts.get(equipKey(m));
      if (from) now.set(m.key, was?.from === from && was.hung === hung ? was : { from, hung, parts: copyAt(hung ? [...from, ...hung] : from, slotOf(m.key)) });
    }
    made.current = now;
    return [...now.values()].flatMap((x) => x.parts);
  }, [modules, read]);
  const drawn = useMemo(() => parts.reduce((n, p) => n + p.triangles, 0), [parts]);
  useEffect(() => {
    if (!missing && drawn > kMostDrawn && lod < 3) setLod(lod + 1);
  }, [missing, drawn, lod]);

  const turnsOf = (list: readonly Standing[]): Turns => new Map(list.map((m) => [slotOf(m.key), { at: m.at, turn: m.turn }]));
  const turns = useMemo(() => turnsOf(modules), [modules]);
  const held = modules.find((m) => m.key === selected);
  const handle = useMemo<Handle | null>(() => (held ? { name: slotOf(held.key), at: held.at, turn: held.turn } : null), [held]);

  const drop = useRef(() => {
    stood.current = scene.current?.stand() ?? stood.current;
    scene.current?.dispose();
    scene.current = null;
  });
  const [there, setThere] = useState(0);  // another scene: everything is put into it again
  useEffect(() => {
    if (!awake || !canvas.current) return drop.current();
    try {
      const s = (scene.current = new ModelScene(canvas.current));
      s.onPart = (slot, more) => latest.current.onSelect(slot && keyOfSlot(slot), more);
      s.onMark = (name) => latest.current.onMark(name);
      s.onHandle = (name, to, near) => latest.current.onPlace(keyOfSlot(name), to, near);
      s.onDrag = (name, to, near) => turnsOf(latest.current.onDragged(keyOfSlot(name), to, near));
      s.onLost = () => {
        drop.current();
        setError(t("The graphics card stopped the 3D view several times. Close and open this page to try again."));
        setAwake(false);
      };
      setThere((n) => n + 1);
    } catch (e) {
      setError(t("model.noWebgl", { error: (e as Error).message }));
    }
    return () => drop.current();
  }, [awake, setAwake]);

  const fitted = useRef(false), size = useRef(0);  // how large the station was when it was last shown whole
  const dressedWith = useRef<{ there: number; of: MeshData["materials"] }>({ there: 0, of: undefined });
  useEffect(() => {
    const s = scene.current;
    if (!s) return;
    const fresh = dressedWith.current.there !== there;
    if (fresh || dressedWith.current.of !== materials.current) {
      s.setMaterials(materials.current, !fresh);
      dressedWith.current = { there, of: materials.current };
    }
    s.setTurns(turns);
    s.sync(parts);
    s.show(new Set(), false, false, true, textured);
    s.setFrame(also.map(slotOf), wrong.map(slotOf));
    s.setSteps(steps);
    s.setMarks(marks);
    s.setHandle(marks.length ? null : handle);  // (choosing a point: the grips would lie over the rings)
  }, [there, parts, turns, textured, also, wrong, steps, marks, handle]);
  useEffect(() => {
    const s = scene.current;
    if (!s || !parts.length) return;
    s.grown();
    if (stood.current) s.standAt(stood.current), (stood.current = null), (fitted.current = true);
    else if (!fitted.current) s.fit(true, -1), (fitted.current = !missing), (size.current = s.stand().radius);
    else if (!missing && s.stand().radius > size.current * 1.5) s.fit(), (size.current = s.stand().radius);  // (it grew out of the view)
  }, [there, parts, turns, missing]);

  useEffect(() => {
    const s = scene.current;
    if (!s || !textured || missing || !parts.length) return;
    let live = true;
    void loadTextures(s.wanted(), 512, () => live, () => live && s.refresh()).then(() => live && s.refresh(), () => {});
    return () => {
      live = false;
    };
  }, [there, parts, textured, missing]);

  const failed = modules.filter((m) => read.failed.has(m.macro)).length;
  return (
    <div className="station-view">
      <div className="model-tools">
        <Button variant="quiet" icon={Glyph.FullScreen} data-fit onClick={() => scene.current?.fit(true, -1)}>{t("Show everything")}</Button>
        <Checkbox checked={textured} onChange={setTextured} label={t("Textures")} />
        {tools}
      </div>
      {error && <p className="error">{error}</p>}
      <div className="model-canvas" ref={canvas}
        onDragOver={(e) => {
          if (!e.dataTransfer.types.includes(kModuleDrag)) return;
          e.preventDefault();
          e.dataTransfer.dropEffect = "copy";
          onOver(scene.current?.under(e.clientX, e.clientY).mark ?? "");
        }}
        onDragLeave={() => onOver("")}
        onDrop={(e) => {
          if (!e.dataTransfer.types.includes(kModuleDrag)) return;
          e.preventDefault();
          const { mark, at } = scene.current?.under(e.clientX, e.clientY) ?? { mark: "", at: null };
          onDropped(mark, at);
        }}>
        {children}
        {missing > 0 && <div className="model-wait model-wait-corner"><Spinner />{t("Modules still to read: %1", missing)}</div>}
        {!missing && failed > 0 && <div className="model-wait model-wait-corner">{t("Modules without a model: %1", failed)}</div>}
      </div>
    </div>
  );
}
