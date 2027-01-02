// The 3D view of a component, macro or .xmf/.xac file (host model.mesh / model.info), and the browser that opens one by
// name. three.js comes with this module only: the shell imports it lazily (React.lazy), so it loads on first use.
import { useEffect, useMemo, useRef, useState } from "react";
import { request } from "./bridge";
import { requestBuffers } from "./buffers";
import { changedSlots, chosen, fillEmpty, groupSlots, gunOf, plainSlots, starterFor, stillFitting, type Choices, type Slots } from "./equipment";
import { EquipmentPanel } from "./EquipmentPanel";
import type { Quat } from "./angles";
import { FireMap } from "./FireMap";
import { turning, type FiringRange } from "./fireAngles";
import type { Aim, Sight } from "./firingRange";
import { gameLanguage, t } from "./i18n";
import { useLargeView } from "./LargeView";
import { useAwake } from "./useAwake";
import { PlayPanel, type PlayValues } from "./PlayPanel";
import { loadTextures, type Paint } from "./gameMaterials";
import { boundsOf, hasLight, heldBy, ModelScene, readParts, startsHidden, type LightSetting, type Mark, type MeshData, type ShownPart, type Stand, type Turns } from "./modelScene";
import { Glyph } from "./icons";
import { IconButton, Spinner } from "./ui";
import { VirtualList } from "./VirtualList";
import type { Flight } from "./flightLines";
import "./ModelView.css";

interface Info {
  kind: "macro" | "component" | "file" | "character";
  name: string;
  display: string;
  class: string;
  component: string;
  names: string[];
  range?: FiringRange | null;
  inside?: [number, number, number];  // where the eyes are in a cockpit, on a bridge, in a room
  files: { role: "macro" | "component" | "geometry" | "mesh"; path: string; source: string }[];
}

// what is in the scene, and what it was asked with
interface Shown {
  view: string;    // the model: another one starts with a fresh camera
  key: string;     // the view and how it was read: a change reads it whole again
  equip: Choices;  // the slot choices it shows: a change reads only those slots
  parts: ShownPart[];
  unit: string;
  lod: number | null;
  reduced: boolean;
  left: string;    // what was too large to attach: "", "nested", "all"
  limit: number;
  drawnLimit: number;
  materials?: MeshData["materials"];
  maker: string;
  patternScale: number;
  paintable: boolean;  // some of it wears paint, a logo
  front: 1 | -1;
}

// host model.owners: the factions, and how they paint
interface Owner {
  id: string;
  name: string;
  logo: string;
  paints: Paint[];
}

const paintable = (d: MeshData) => d.masks !== null || Object.values(d.materials ?? {}).some((m) => m.kind === "logo");

const kNoChoices: Choices = {};
const slotOf = (p: ShownPart) => (p.slot ?? "").split("/")[0].toLowerCase();
const sum = (parts: ShownPart[], of: "vertices" | "triangles") => parts.reduce((n, p) => n + p[of], 0);

const number = (n: number, digits = 0) => n.toLocaleString(document.documentElement.lang || "en", { maximumFractionDigits: digits });

export interface Mount {
  name: string;
  at: [number, number, number];
  turn: Quat;
  still?: boolean;  // a point: moved, not turned
}

// a place that is not in the game, or not yet (host places_of)
export interface OwnPlace extends Mount { tags: string; group: string }
const kNoMarks: readonly OwnPlace[] = [];
const kNoGone: ReadonlySet<string> = new Set();
const kNoFlights: readonly Flight[] = [];

const kNoTurns: Turns = new Map();
const kLosses = 3;      // how often a view the graphics card dropped comes back by itself

// Whoever holds an arrow key in a list of ships passes dozens of them: one model on its own is read at once, one that
// follows another within a moment waits until the list stands still
let lastTurn = -Infinity;
function pause(): Promise<void> {
  const now = performance.now(), quick = now - lastTurn < 600;
  lastTurn = now;
  return quick ? new Promise((done) => setTimeout(done, 200)) : Promise.resolve();
}

export interface EffectLayer { macro: string; delay: number; duration: number; fadeout: number; scale: number; chance: number }

export interface ModelViewProps {
  name?: string;  // a macro or component, or a character macro (libraries/character_macros.xml)
  path?: string;  // or a virtual path: .xmf, .xac, or an XML file defining macros or components
  effect?: string;  // or an effect of libraries/effects.xml: a muzzle flash, a hit
  layers?: readonly EffectLayer[];  // the effect as entity.effect tells it, with unsaved changes (memoized)
  plan?: string;  // or a whole station: a construction plan's id (libraries/constructionplans.xml), its modules put together
  generation?: number;  // a new value reads the model again (the game was reloaded)
  inside?: boolean;  // begin inside: a cockpit, a bridge, a room
  sign?: boolean;  // an advertising sign: it looks the other way than a ship, and glows
  panel?: boolean;  // the side panel with the facts and the part list; default true
  range?: FiringRange | null;  // a gun's own page: how far it turns, with the unsaved changes; `at` comes from the host
  mount?: Mount | null;  // the place of a ship to show: which way it faces, how far its gun turns
  turns?: Turns;  // places turned by unsaved changes (memoized)
  gone?: ReadonlySet<string>;  // places taken out by them, in lower case (memoized)
  onSpot?: ((at: [number, number, number], normal: [number, number, number]) => void) | null;  // asks for a spot on the hull (memoized)
  places?: readonly OwnPlace[];  // the ship's places of X4Kit's own, saved or not (memoized)
  onPlace?: (name: string, to: { at?: Mount["at"]; turn?: Quat }) => void;  // moved or turned with the grips; without it there are none
  onDragged?: (name: string, to: { at?: Mount["at"]; turn?: Quat }) => Turns;  // while a grip is dragged: how all places stand then
  marks?: readonly Mark[];  // places shown with a ring (memoized)
  flights?: readonly Flight[];  // the ways to and from landing pads (memoized)
  onChoose?: (name: string, more: boolean) => void;  // one of them was clicked; more: with Ctrl
  play?: PlayValues | null;  // a ship's or gun's own page: its numbers with the unsaved changes, and those of the game (memoized)
  wearing?: Paint;  // a paint's own page: the ship wears it instead of its owner's (memoized)
  onScene?: (scene: ModelScene | null) => void;  // the scene whenever its model is another, for controls beside the view (memoized)
  pads?: Choices;  // landing pads of X4Kit's own among `places`, and what lies there (memoized)
  equip?: Choices;  // the page around it decides what hangs in the slots (memoized); then nothing is chosen here
}

// Stands alone: it asks the host itself, and fills the box it is put in, which has to have a height
export default function ModelView({ name, path, plan, effect, layers, generation = 0, inside = false, sign = false, panel = true, pads, equip: given, wearing, range, mount, gone = kNoGone, places, onPlace, onDragged, marks = kNoMarks, flights = kNoFlights, onChoose, play, onScene, onSpot = null, turns = kNoTurns }: ModelViewProps) {
  // an XML file may define several macros or components: the first unless another is picked
  const [picked, setPicked] = useState("");
  const [info, setInfo] = useState<Info | null>(null);
  const [model, setModel] = useState<Shown | null>(null);
  const [slots, setSlots] = useState<{ view: string; placesKey: string; data: Slots } | null>(null);
  const [connected, setConnected] = useState(true);
  const [folded, setFolded] = useState(false);  // turrets as they rest, not as they fire
  const [error, setError] = useState("");
  const [lod, setLod] = useState(0);
  const [hidden, setHidden] = useState<ReadonlySet<number>>(new Set());
  const [wireframe, setWireframe] = useState(false);
  const [grid, setGrid] = useState(true);
  const [effects, setEffects] = useState(!!effect);  // what the game draws as light
  const [textured, setTextured] = useState(true);
  const [light, setLight] = useState<LightSetting>(effect ? "space" : "neutral");
  const [pace, setPace] = useState(1);
  const [owners, setOwners] = useState<Owner[]>([]);
  const [owner, setOwner] = useState({ id: "", paint: 0 });  // "": the maker; the paint: one of the owner's
  const [walking, setWalking] = useState(false);
  const [noRoom, setNoRoom] = useState(false);
  const [opens, setOpens] = useState(false);  // on foot: something to open by hand is within reach
  const [large, sizeButton] = useLargeView(walking, opens);
  const [playing, setPlaying] = useState(false);
  const panelRoot = useRef<HTMLDivElement>(null);
  const canvas = useRef<HTMLDivElement>(null);
  const scene = useRef<ModelScene | null>(null);
  // Only a view that is seen reads its model and holds a WebGL context, of which the browser keeps few. A tab behind
  // another has no size; some time after that its scene goes, and comes back where the camera stood
  const root = useRef<HTMLElement>(null);
  const [awake, setAwake] = useAwake(root);
  const stood = useRef<{ view: string; stand: Stand } | null>(null);
  const losses = useRef(0);

  const unticked = useRef((p: ShownPart) => startsHidden(p));
  unticked.current = (p) => startsHidden(p) && !(effects && p.light && !p.hidden);

  useEffect(() => setPicked(""), [name, path]);
  const target = useMemo(() => ({ name: picked || name || "", path: path ?? "", plan: plan ?? "", effect: effect ?? "", ...(layers && { layers }) }), [picked, name, path, plan, effect, layers]);
  const view = JSON.stringify([target, generation]);
  const data = model?.view === view ? model : null;
  // choices belong to the model they were made for
  const [choices, setChoices] = useState<{ target: object; equip: Choices }>({ target, equip: kNoChoices });
  const dressing = given ?? (choices.target === target ? choices.equip : kNoChoices);
  const equip = useMemo(() => (pads && Object.keys(pads).length ? { ...dressing, ...pads } : dressing), [dressing, pads]);
  // Own places: which there are and what fits them asks the host again; where they are does not
  const latestPlaces = useRef(places);
  latestPlaces.current = places;
  const placesKey = places ? JSON.stringify(places.map((p) => [p.name, p.tags, p.group])) : "";
  const placed = useRef<Record<string, string>>({});
  const dressed = useRef(new Set<string>());  // those that were given something to show
  useEffect(() => {
    const before = placed.current, now = Object.fromEntries((latestPlaces.current ?? []).map((p) => [p.name, p.tags]));
    placed.current = now;
    for (const name of dressed.current) if (before[name] !== now[name]) dressed.current.delete(name);
    setChoices((c) => {
      const equip = stillFitting(c.equip, before, now);
      return equip === c.equip ? c : { ...c, equip };
    });
  }, [placesKey]);

  const seen = useRef(false);
  if (awake) seen.current = true;
  useEffect(() => {
    if (!seen.current) return;
    let live = true;
    setInfo(null);
    const lang = gameLanguage();
    // without the info the view still works; what is wrong with the target shows from model.mesh
    // (a moment later, so that running through a list does not ask about every ship passed)
    const soon = setTimeout(() => void request<Info>("model.info", { ...target, lang }).then((i) => live && setInfo(i), () => {}), 200);
    return () => {
      live = false;
      clearTimeout(soon);
    };
  }, [seen.current, target, generation]);

  const [slow, setSlow] = useState(false);
  useEffect(() => {
    if (!awake) return;
    const key = JSON.stringify([view, lod, connected, folded]);
    const same = model?.key === key ? model : null;
    const changed = same && connected ? changedSlots(same.equip, equip) : [];
    if (same && !changed.length) return;
    let live = true;
    setError("");
    const ask = (more: object) => requestBuffers<MeshData>("model.mesh", { ...target, lod, connected, folded, equip, places: latestPlaces.current, ...more });
    const patience = setTimeout(() => setSlow(true), 1500);
    const read = async () => {
      if (!same && model?.view !== view) await pause();
      if (!live) return;
      if (same && same.left !== "all") {
        const d = await ask({ lod: same.lod, only: changed });
        if (!live) return;
        const gone = new Set(changed.map((s) => s.toLowerCase()));
        const fresh = readParts(d);
        const parts = [...same.parts.filter((p) => !gone.has(slotOf(p))), ...fresh];
        // else the whole ship again, which picks a coarser detail
        if (!d.left && !d.reduced && heldBy(parts) <= same.limit && sum(parts, "triangles") <= same.drawnLimit) {
          setHidden((h) => new Set([...h, ...fresh.filter(unticked.current).map((p) => p.id)]));
          setModel({ ...same, equip, parts, materials: { ...same.materials, ...d.materials }, paintable: same.paintable || paintable(d) });
          return;
        }
      }
      const d = await ask({});
      if (!live) return;
      const parts = readParts(d);
      setHidden(new Set(parts.filter(unticked.current).map((p) => p.id)));
      setModel({ view, key, equip, parts, unit: d.unit, lod: d.lod, reduced: d.reduced, left: d.left ?? "", limit: d.limit ?? Infinity, drawnLimit: d.drawnLimit ?? Infinity, materials: d.materials, maker: d.maker ?? "", patternScale: d.patternScale ?? 1, paintable: paintable(d), front: d.front ?? -1 });
    };
    read().catch((e: Error) => live && setError(e.message));
    return () => {
      live = false;
      clearTimeout(patience);
      setSlow(false);
    };
  }, [awake, model, view, target, lod, connected, folded, equip]);

  // after the model, which should not wait for it (the first ship reads every piece of equipment in the game)
  const shownView = data?.view;
  useEffect(() => {
    if (!shownView) return;
    let live = true;
    const lang = gameLanguage();
    request<Slots>("model.slots", { ...target, lang, places: latestPlaces.current }).then(plainSlots).then((d) => live && setSlots({ view: shownView, placesKey, data: d }), () => {});
    return () => {
      live = false;
    };
  }, [shownView, target, placesKey]);
  const found = slots?.view === view && slots.data.slots.length ? slots.data : null;
  const equipment = useMemo(() => (found && gone.size ? { ...found, slots: found.slots.filter((s) => !gone.has(s.name.toLowerCase())) } : found), [found, gone]);

  // a new place shows something at once, or there would be nothing to see of it
  useEffect(() => {
    if (!equipment || !connected || given || slots?.placesKey !== placesKey) return;
    const bare = (latestPlaces.current ?? []).filter((p) => !dressed.current.has(p.name));
    if (!bare.length) return;
    const add: Record<string, string> = {};
    for (const { name } of bare) {
      dressed.current.add(name);
      const macro = name in dressing ? "" : starterFor(equipment, name);
      if (macro) add[name] = macro;
    }
    if (Object.keys(add).length) setChoices({ target, equip: { ...dressing, ...add } });
  }, [equipment, slots, placesKey, connected, dressing, target, given]);

  // the grips of the chosen place: the game's own can be turned only
  const placing = useRef({ onPlace, onDragged, onChoose });
  placing.current = { onPlace, onDragged, onChoose };

  const wears = !!data?.paintable && !!data.maker;
  useEffect(() => {
    if (!wears || owners.length) return;
    let live = true;
    const lang = gameLanguage();
    request<{ owners: Owner[] }>("model.owners", { lang }).then((d) => live && setOwners(d.owners.sort((a, b) => a.name.localeCompare(b.name))), () => {});
    return () => {
      live = false;
    };
  }, [wears, owners.length]);
  const maker = owners.find((o) => o.id === data?.maker);
  const worn = wears ? (owners.find((o) => o.id === owner.id) ?? maker) : undefined;

  const patternScale = data?.patternScale ?? 1;
  const paint = useMemo(() => {
    const p = wearing ?? worn?.paints[owner.paint] ?? worn?.paints[0];
    return p ? { ...p, scale: (p.scale ?? 1) * patternScale } : null;
  }, [wearing, worn, owner.paint, patternScale]);

  // the firing range: of the gun this page is about, or of the one at the chosen place
  const [ranged, setRanged] = useState(true);
  const [sight, setSight] = useState<Sight | null>(null);
  const gun = useMemo(() => (mount && equipment ? gunOf(equipment, mount.name, equip) : null), [mount, equipment, equip]);
  const infoRange = turning(info?.range);
  const aim = useMemo<Aim | null>(() => {
    if (mount) return { at: mount.at, turn: mount.turn, slot: mount.name, range: ranged ? turning(gun?.range) : null };
    return range && ranged && infoRange ? { at: [0, 0, 0], turn: [0, 0, 0, 1], slot: "", range: { ...range, at: infoRange.at, tiltAt: infoRange.tiltAt, muzzles: infoRange.muzzles } } : null;
  }, [mount, gun, range, infoRange, ranged]);

  const triangles = useMemo(() => sum(data?.parts ?? [], "triangles"), [data]);
  const materials = useRef<MeshData["materials"]>(undefined);  // those the scene has
  const laid = useRef({ view: "", key: "", effect: "" });  // what the camera and the floor were set for
  const told = useRef(onScene);
  told.current = onScene;
  const drop = useRef(() => {
    scene.current?.stopWalking();  // (what is kept is the view from before)
    if (scene.current && laid.current.view) stood.current = { view: laid.current.view, stand: scene.current.stand() };
    scene.current?.dispose();
    scene.current = null;
    told.current?.(null);
    setPlaying(false);
    laid.current = { view: "", key: "", effect: "" };
    materials.current = undefined;
  });
  useEffect(() => {
    if (!awake) return drop.current();
    if (!scene.current) {
      if (!triangles || !canvas.current) return;
      try {
        scene.current = new ModelScene(canvas.current);
        scene.current.onSight = setSight;
        scene.current.onMark = (name, more) => placing.current.onChoose?.(name, more);
        scene.current.onHandle = (name, to) => placing.current.onPlace?.(name, to);
        scene.current.onDrag = (name, to) => placing.current.onDragged?.(name, to) ?? new Map();
        scene.current.onLost = () => {
          drop.current();
          setAwake(false);
          setWireframe(false);  // (what was too much is not tried again)
          if (++losses.current > kLosses) setError(t("The graphics card stopped the 3D view several times. Close and open this page to try again."));
          else setTimeout(() => root.current?.clientWidth && setAwake(true), 500);
        };
      } catch (e) {
        setError(t("model.noWebgl", { error: (e as Error).message }));
        return;
      }
    }
    const s = scene.current;
    if (materials.current !== data?.materials) {
      s.setMaterials(data?.materials, !!data && laid.current.key === data.key);
      materials.current = data?.materials;
    }
    s.sync(data?.parts ?? []);
    s.setTurns(turns);
    s.setAim(data && !playing ? aim : null);
    if (data && laid.current.key !== data.key) s.floor(data.parts);
    s.setLight(light);
    s.setOwner(paint, worn?.logo ?? "");
    s.setGone(gone);
    s.show(hidden, effects, wireframe, grid, textured);
    // (an effect whose values are changed is seen from where it was: else a smaller one would look the same)
    if (data && laid.current.view !== data.view && !(effect && laid.current.effect === effect)) {
      s.fit(true, sign ? -data.front : data.front);  // the first look frames what is shown
      if (stood.current?.view === data.view) s.standAt(stood.current.stand);
      stood.current = null;
    }
    if (effect && data && laid.current.key !== data.key) setPace(s.setCues(data.parts));
    if (data) laid.current = { view: data.view, key: data.key, effect: effect ?? "" };
    s.setSpot(playing ? null : onSpot);
    s.setMarks(data && !playing ? marks : kNoMarks);
    s.setFlights(data && !playing ? flights : kNoFlights);
    s.setHandle(data && !playing && !onSpot && onPlace && mount ? mount : null);
  }, [awake, data, triangles, hidden, effects, wireframe, grid, textured, light, worn, paint, turns, gone, aim, playing, onSpot, marks, flights, mount, !onPlace]);
  useEffect(() => told.current?.(data ? scene.current : null), [awake, data, triangles]);
  const [painted, setPainted] = useState(1);  // how much of the model has its pictures
  // the shapes are there; their pictures follow, and finer ones when the view is large
  useEffect(() => {
    const s = scene.current;
    if (!awake || !data?.materials || !textured || !s) return setPainted(1);
    let live = true;
    const arrived = () => {
      s.refresh();
      const { ready, all } = s.progress();
      setPainted(all ? ready / all : 1);
    };
    const read = async () => {
      arrived();  // those that were there already
      await loadTextures(s.wanted(), 1024, () => live, arrived);
      if (!live) return;
      arrived();
      setPainted(1);
      if (s.wantsFine()) await loadTextures(s.wanted(), 2048, () => live, () => s.refresh());
    };
    read().catch(() => live && setPainted(1));  // without textures the shapes stay plain
    return () => {
      live = false;
    };
  }, [awake, data, textured, large, worn, paint]);
  useEffect(() => drop.current, []);

  // "Try out": a ship flies and fires, a gun fires. Places the game leaves empty are filled for it, or nothing would move
  const isGun = !!info && /^(weapon|turret|missilelauncher|missileturret|bomblauncher)$/.test(info.class);
  const playable = !!data && info?.kind === "macro" && (isGun || (info.class.startsWith("ship") && !!equipment?.slots.some((s) => s.kind === "engine")));
  const roomy = !!info?.inside || info?.class === "room";  // eyes have a place in it
  const startPlaying = () => {
    scene.current?.stopWalking();
    if (!playing && equipment && !given && !equipment.slots.some((s) => s.kind === "engine" && chosen(s, equip))) {
      setChoices({ target, equip: fillEmpty(groupSlots(equipment), equipment.macro, dressing) });
      setConnected(true);
    }
    setPlaying(!playing);
  };
  useEffect(() => (setPlaying(false), setNoRoom(false), scene.current?.stopWalking()), [view]);

  const toggle = (i: number) => {
    const next = new Set(hidden);
    if (!next.delete(i)) next.add(i);
    setHidden(next);
  };

  // the parts that are nothing but light go along with the light inside other parts
  const switchEffects = (on: boolean) => {
    setEffects(on);
    const next = new Set(hidden);
    for (const p of parts) if (p.light && !p.hidden) on ? next.delete(p.id) : next.add(p.id);
    setHidden(next);
  };

  const parts = data?.parts ?? [];
  // nothing the game shows: a line instead of an empty view
  const nothing = !!data && !parts.some((p) => p.count && !p.hidden);
  const lit = useMemo(() => !!data?.parts.some(hasLight), [data]);
  // a ship is shown as in the game, plumes and lights on; other models (stations, props) start without them. Once per
  // model, when both its info and its parts are in (they come in either order); after that the switch is the user's
  const effectsFor = useRef("");
  useEffect(() => {
    if (!info || !data || effectsFor.current === data.view) return;
    effectsFor.current = data.view;
    const on = sign || info.class.startsWith("ship");
    setEffects(on);
    setHidden((h) => {
      const next = new Set(h);
      for (const p of data.parts) if (p.light && !p.hidden) on ? next.delete(p.id) : next.add(p.id);
      return next;
    });
  }, [info, data, sign]);
  const chair = useRef<number[]>([]);  // hidden while somebody sits in it
  const enter = () => {
    const own = (scene.current?.enter(info?.inside ?? null, info?.class !== "room", /^ship_(xs|s|m)$/.test(info?.class ?? "")) ?? []).filter((id) => !hidden.has(id));
    chair.current = [...chair.current, ...own];
    if (own.length) setHidden((h) => new Set([...h, ...own]));
  };
  // on foot: beside the pilot's chair, which is there again
  const walk = () => {
    if (walking) return scene.current?.stopWalking();
    const before = scene.current?.stand(), seated = chair.current;
    const chairs = new Set([...chair.current, ...(scene.current?.enter(info?.inside ?? null, info?.class !== "room", /^ship_(xs|s|m)$/.test(info?.class ?? "")) ?? [])]);
    setHidden((h) => new Set([...h].filter((id) => !chairs.has(id))));
    chair.current = [];
    if (scene.current) scene.current.onHand = setOpens;
    const goes = !!scene.current?.walk([...chairs], !!info?.inside, () => {
      setWalking(false);
      // back to the view from before: what the camera turns about would else lie somewhere beside the one who walked
      if (before) scene.current?.standAt(before);
      scene.current?.shut();
      chair.current = seated;
      if (seated.length) setHidden((h) => new Set([...h, ...seated]));
    });
    setWalking(goes);
    setNoRoom(!goes);
    if (!goes) enter();
  };
  const leave = () => {
    scene.current?.stopWalking();
    setNoRoom(false);
    if (chair.current.length) setHidden((h) => new Set([...h].filter((id) => !chair.current.includes(id))));
    chair.current = [];
    scene.current?.fit(true);
  };
  // (once per model, when it is there and where the eyes are; a view that comes back stands where it stood)
  const entered = useRef("");
  useEffect(() => {
    if (!inside || !info || !data || !scene.current || entered.current === data.view) return;
    entered.current = data.view;
    enter();
  }, [inside, info, data, triangles]);
  const size = useMemo(() => {
    const b = boundsOf(data?.parts ?? []);
    return b && [b.max.x - b.min.x, b.max.y - b.min.y, b.max.z - b.min.z].map((v) => number(v, 2));
  }, [data]);

  return (
    <section ref={root} className={large ? "model-view view-large" : nothing && !panel ? "model-view model-view-empty" : "model-view"}>
      <div className="model-main">
        {!effect && <div className="model-tools">
          <button className="action" disabled={!triangles} onClick={leave}>{t("model.fit")}</button>
          <button className="action" disabled={!triangles} onClick={() => (scene.current?.stopWalking(), scene.current?.fit())} title={t("model.fitVisibleHint")}>{t("model.fitVisible")}</button>
          {(info?.inside || info?.class === "room") && <button className="action" data-inside disabled={!triangles || playing || walking} onClick={enter}>{t("From inside")}</button>}
          {roomy && <button className="action" data-walk aria-pressed={walking} disabled={!triangles || playing} onClick={walk}>{walking ? t("Stop walking") : t("Walk around")}</button>}
          <label className="model-check">
            <input type="checkbox" checked={wireframe} onChange={(e) => setWireframe(e.target.checked)} />
            {t("model.wireframe")}
          </label>
          <label className="model-check">
            <input type="checkbox" checked={grid} onChange={(e) => setGrid(e.target.checked)} />
            {t("model.grid")}
          </label>
          {data?.materials && (
            <label className="model-check">
              <input type="checkbox" checked={textured} onChange={(e) => setTextured(e.target.checked)} />
              {t("Textures")}
            </label>
          )}
          {lit && (
            <label className="model-check" title={t("Exhaust plumes, light cones and holograms, which the game draws as light")}>
              <input type="checkbox" checked={effects} onChange={(e) => switchEffects(e.target.checked)} />
              {t("Light effects")}
            </label>
          )}
          {(mount ? !!turning(gun?.range) : !!range && !!infoRange) && (
            <label className="model-check" title={t("Where the gun can fire, and where its own ship blocks it.")}>
              <input type="checkbox" checked={ranged} onChange={(e) => setRanged(e.target.checked)} />
              {t("Field of fire")}
            </label>
          )}
          {info?.kind === "macro" && (
            <label className="model-check" title={t("Engines, weapons, turrets, shields, bridge and docks")}>
              <input type="checkbox" checked={connected} onChange={(e) => setConnected(e.target.checked)} />
              {t("Show equipment")}
            </label>
          )}
          {((connected && !!equipment?.slots.some((s) => s.kind === "turret" && (equip[s.name] ?? s.macro))) || /turret$/.test(info?.class ?? "")) && (
            <label className="model-check" title={t("As turrets stand when there is nothing to shoot at. Not every turret folds in.")}>
              <input type="checkbox" checked={folded} onChange={(e) => setFolded(e.target.checked)} />
              {t("Turrets folded in")}
            </label>
          )}
          {info?.kind !== "file" && info?.kind !== "character" && (
            <select className="model-select" value={data?.reduced ? (data.lod ?? lod) : lod} onChange={(e) => setLod(Number(e.target.value))} aria-label={t("model.lod")} title={t("model.lod")}>
              {[0, 1, 2, 3].map((l) => <option key={l} value={l} disabled={!!data?.reduced && l < (data.lod ?? 0)}>{t("model.lodN", { lod: l })}</option>)}
            </select>
          )}
          {textured && data?.materials && (
            <select className="model-select" value={light} onChange={(e) => setLight(e.target.value as LightSetting)} aria-label={t("Lighting")} title={t("Lighting")}>
              <option value="neutral">{t("Neutral light")}</option>
              <option value="space">{t("Light as in space")}</option>
            </select>
          )}
          {textured && wears && !wearing && owners.length > 0 && (
            <select className="model-select" value={owner.id} onChange={(e) => setOwner({ id: e.target.value, paint: 0 })} aria-label={t("Owner")} title={t("Whose paint and logo the ship wears here. Your mod does not change.")}>
              <option value="">{maker ? t("Owner: %1 (maker)", maker.name) : t("Owner: none")}</option>
              {owners.map((o) => <option key={o.id} value={o.id}>{o.name}</option>)}
            </select>
          )}
          {textured && worn && !wearing && worn.paints.length > 1 && (
            <select className="model-select" value={owner.paint} onChange={(e) => setOwner({ ...owner, paint: Number(e.target.value) })} aria-label={t("Paint")} title={t("The game picks one of these at random for each ship.")}>
              {worn.paints.map((p, i) => <option key={p.id ?? i} value={i}>{i ? t("Paint %1", i + 1) : t("Usual paint")}</option>)}
            </select>
          )}
          {info && info.names.length > 1 && (
            <select className="model-select" value={target.name || info.names[0]} onChange={(e) => setPicked(e.target.value)} aria-label={t("model.pick")}>
              {info.names.map((n) => <option key={n} value={n}>{n}</option>)}
            </select>
          )}
        </div>}
        {error && <p className="error">{error}</p>}
        {nothing && <p className="note model-nothing">{effect ? t("This effect is only sparks, light or sound: X4Kit cannot show those.") : t("model.empty")}</p>}
        {effect && !nothing && pace < 1 && <p className="note">{t("Shown %1 times slower than in the game. Sparks, light and sound are missing.", Math.max(2, Math.round(1 / pace)))}</p>}
        {data?.reduced && <p className="note">{t("model.reduced", { lod: data.lod ?? 0 })}</p>}
        {data?.left === "all" && <p className="note">{t("Too large with everything attached: showing the hull alone.")}</p>}
        {data?.left === "nested" && <p className="note">{t("Too large with everything attached: the docking bays are left out.")}</p>}
        {connected && equipment && !equipment.loadout && !Object.keys(dressing).length && (
          <p className="note">{t("The game picks the equipment at run time, so the slots are empty here.")}</p>
        )}
        <div className="model-canvas" ref={canvas}>
          {noRoom && <p className="view-refusal" role="alert" data-no-room>{t("There is no room to stand in here.")}</p>}
          {!nothing && sizeButton}
          {playable && (
            <span className="view-play">
              <IconButton icon={playing ? Glyph.Stop : Glyph.Play} label={playing ? t("Stop trying out") : isGun ? t("Try out how it fires") : t("Try out how it flies and fires")} aria-pressed={playing} onClick={startPlaying} />
            </span>
          )}
          {roomy && !playable && (
            <span className="view-play">
              <IconButton icon={walking ? Glyph.Stop : Glyph.Play} label={walking ? t("Stop walking") : t("Walk around")} aria-pressed={walking} disabled={!triangles} onClick={walk} />
            </span>
          )}
          <div ref={panelRoot} />
          {!error && !data && <div className="model-wait"><Spinner />{slow ? t("Large ships and stations take a few seconds\u2026") : t("model.loading")}</div>}
          {data && painted < 1 && <div className="model-wait model-wait-corner"><Spinner />{t("Textures: %1 %", Math.round(painted * 100))}</div>}
          {data && !playing && aim?.range && sight && sight.aim.slot === aim.slot && (
            <FireMap sight={sight} name={gun?.name || gun?.macro || ""} onPoint={(way) => scene.current?.pointAt(way)} />
          )}
        </div>
        {playing && playable && scene.current && (
          <PlayPanel key={data.view} scene={scene.current} name={info.name} title={info.display || info.name} equipment={equipment} equip={equip} values={play ?? null} range={info.range ? { ...info.range, ...range } : (range ?? null)}
            over={panelRoot.current} root={root.current} />
        )}
      </div>
      {/* the equipment column, always beside a model that has slots, unless the page around it chooses */}
      {equipment && !given && !inside && (
        <EquipmentPanel
          data={equipment}
          choices={dressing}
          onChange={(next) => {
            setChoices({ target, equip: next });
            setConnected(true);
          }}
        />
      )}
      {panel && <aside className="model-side">
        {info && (
          <>
            <div className="model-name">{info.display || info.name}</div>
            <dl className="model-facts">
              {info.display && <><dt>{t("model.name")}</dt><dd>{info.name}</dd></>}
              {info.class && <><dt>{t("model.class")}</dt><dd>{info.class}</dd></>}
              {info.kind === "macro" && <><dt>{t("model.component")}</dt><dd>{info.component || "-"}</dd></>}
              {data && <><dt>{t("model.triangles")}</dt><dd className="model-triangles">{number(triangles)}</dd></>}
              {data && <><dt>{t("model.vertices")}</dt><dd>{number(sum(data.parts, "vertices"))}</dd></>}
              {data && size && <><dt>{t("model.size")}</dt><dd>{size.join(" \u00D7 ")} {data.unit}</dd></>}
              {info.files.map((f) => (
                <div key={f.role + f.path} className="model-file">
                  <dt>{t(`model.file.${f.role}`)}</dt>
                  <dd title={f.source}>{f.path}{f.source && ` (${f.source})`}</dd>
                </div>
              ))}
            </dl>
          </>
        )}
        {parts.length > 0 && (
          <>
            <div className="model-parts-head">
              <span>{t("model.parts", { n: parts.length })}</span>
              <span className="spacer" />
              <button className="action" disabled={!hidden.size && (effects || !lit)} onClick={() => {
                setHidden(new Set());
                setEffects(true);
              }}>{t("model.showAll")}</button>
              <button className="action" onClick={() => setHidden(new Set(parts.map((p) => p.id)))}>{t("model.hideAll")}</button>
            </div>
            <VirtualList
              items={parts}
              rowHeight={24}
              label={t("model.partList")}
              render={(p) => (
                <label
                  className={p.error ? "model-part failed" : "model-part"}
                  title={[p.name, p.slot, p.error, p.parent && t("model.partParent", { name: p.parent }), p.ref && t("model.partRef", { name: p.ref }), p.file, ...p.groups.map((g) => g.material)].filter(Boolean).join("\n")}
                >
                  <input type="checkbox" checked={!!p.count && !hidden.has(p.id)} disabled={!p.count} onChange={() => toggle(p.id)} />
                  <span className="model-part-name">{p.slot && <span className="equipment-parts-slot">{p.slot.split("/").pop()} {"\u203A "}</span>}{p.name}</span>
                  <span className="model-part-count">{number(p.triangles)}</span>
                </label>
              )}
            />
          </>
        )}
      </aside>}
    </section>
  );
}

interface Hit {
  kind: "macro" | "component";
  name: string;
  path: string;
  owner: string;
}

// macros and components by name (host model.search), the picked one shown beside the list
export function ModelBrowser({ generation = 0 }: { generation?: number }) {
  const [query, setQuery] = useState("");
  const [result, setResult] = useState<{ total: number; results: Hit[] } | null>(null);
  const [error, setError] = useState("");
  const [name, setName] = useState("");
  const [open, setOpen] = useState(true);  // the hits fold away once one is picked: the view needs the room

  useEffect(() => {
    if (!query.trim()) {
      setResult(null);
      return;
    }
    let live = true;
    const timer = setTimeout(() => {
      setError("");
      request<{ total: number; results: Hit[] }>("model.search", { query: query.trim() }).then(
        (r) => live && setResult(r),
        (e: Error) => live && setError(e.message),
      );
    }, 200);
    return () => {
      live = false;
      clearTimeout(timer);
    };
  }, [query, generation]);

  return (
    <section className="model-browser">
      <div className="model-search">
        <input
          className="search"
          value={query}
          onChange={(e) => {
            setQuery(e.target.value);
            setOpen(true);
          }}
          onFocus={() => setOpen(true)}
          placeholder={t("model.searchPlaceholder")}
          aria-label={t("model.search")}
        />
        {error && <p className="error">{error}</p>}
        {result && open && (
          <>
            <div className="tree-note">
              {result.total > result.results.length
                ? t("model.resultsLimited", { shown: result.results.length, total: result.total })
                : t("model.results", { total: result.total })}
            </div>
            <VirtualList
              items={result.results}
              rowHeight={24}
              label={t("model.search")}
              render={(h) => (
                <button className={"tree-row model-hit" + (h.name === name ? " selected" : "")} title={h.path} onClick={() => {
                  setName(h.name);
                  setOpen(false);
                }}>
                  <span className="tree-name">{h.name}</span>
                  <span className="model-part-count">{h.kind === "macro" ? t("hover.macro") : t("hover.component")}</span>
                </button>
              )}
            />
          </>
        )}
      </div>
      {name ? <ModelView name={name} generation={generation} /> : <p className="note">{t("model.hint")}</p>}
    </section>
  );
}
