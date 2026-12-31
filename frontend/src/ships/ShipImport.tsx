// "Import a ship", "a station module", "a weapon", "a cockpit, bridge or room", "New landing pad": a model of one's own (.glb, .gltf, .fbx, .obj, or X4's .xmf and component .xml) becomes the hull of a
// thing of the game. One page for the five: the file, the template it borrows everything else from, front, top and size,
// a 3D view beside the template with the points to drag, a weapon's moving parts, checks in plain words, and the name.
// host ship.* (docs/SHIPS.md, docs/MODELS.md)
import { useEffect, useMemo, useRef, useState } from "react";
import { openInBlender, useBlender } from "../blender";
import { on, request } from "../bridge";
import { madeNew } from "../entities/making";
import { MakingBanner } from "../entities/MakingBanner";
import { entityDoc, setUnfinished } from "../entities/drafts";
import { gameLanguage, gameState, useGeneration } from "../game";
import { GameIcon } from "../GameIcon";
import { anglesOf, mirrored, rotationOf, type Angles } from "../angles";
import { AngleFields, SpotFields } from "../entities/Mounts";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { askForMod } from "../shell/ModDialogs";
import { fail, requestClose } from "../shell/documents";
import { closeDocument, openDocument } from "../shell/workbench";
import { Button, Checkbox, cx, formatDecimal, IconButton, EmptyState, ErrorState, NumberField, Picker, Section, SelectField, Skeleton, Slider, Spinner, Switch, TextField, toast, Toolbar, ToolbarSpacer } from "../ui";
import { useLargeView } from "../LargeView";
import { motionLabel } from "./motions";
import { OwnMoves, type FileClip, type Moves } from "./OwnMoves";
import { ShipStage, type OwnWay, type ShipPoint, type ShipZone } from "./shipStage";
import "./ships.css";

export type OwnKind = "ship" | "module" | "weapon" | "cockpit" | "pad" | "gatemodel";  // the entity kinds' ids; a cockpit, bridge or room is none, nor is a landing pad or the look of a gate
export const importDoc = (kind: OwnKind, id: string) => `new${kind}:${id}`;
export const importPicture = (kind: OwnKind, macro: string) => ({ ship: "ship_", module: "module_", weapon: "upgrade_", cockpit: macro.startsWith("ship_") ? "ship_" : "", pad: "", gatemodel: "" })[kind] + macro;

interface Message {
  text: string;
  args: string[];
}
const say = (m: Message) => t(m.text, ...m.args);

interface Template {
  ware: string;
  macro: string;
  size: string;
  name: string;
  class: string;
}
interface Part {
  name: string;
  role: "still" | "turns" | "tilts" | "recoils" | "moves";
  motion?: string;  // moves: with which animation
}
interface Preview {
  pieces?: { name: string; part: string; triangles: number }[];
  parts?: Part[];
  clips?: FileClip[];  // of a ship: the animations of the file, and its own moving parts
  own?: OwnWay[];
  onlyFloors?: boolean;  // of a dock's model: the template's skin stays then
  glb?: string;
  zones?: ShipZone[];  // of a pad without the game's platform
  turned?: number[];  // and how its template stands then
  points?: ShipPoint[];
  fromModel?: string[];
  checks?: Message[];
  notes?: Message[];
  triangles?: number;
  scale?: number;
  bounds?: { min: [number, number, number]; max: [number, number, number] };
  format?: string;
  skeleton?: boolean;
  error?: Message;
}
type Fate = "keep" | "solid" | "drop";
interface ShellPart {
  name: string;
  what: "skin" | "paint" | "glass" | "screen" | "light" | "moving";
  fate: Fate;  // unless chosen otherwise
  collides: boolean;
  triangles: number;
}
interface Shell {
  parts: ShellPart[];
  works: number;  // how many always stay
  zones: ShipZone[];
}
interface TemplateView {
  glb?: string;
  pointsStay?: boolean;
  around?: boolean;
  hasCockpit?: boolean;
  places?: number;  // of a landing pad
  sizes?: ("s" | "m")[];  // its landing places that can do without the game's platform
  skin?: boolean;  // it draws something of its own round the platforms
  shell?: Shell;
  ships?: { macro: string; name: string }[];
  macro: string;
}
interface Options extends Moves {
  shell: Record<string, Fate>;
  cockpit: boolean;
  bare: boolean;
  invisible: boolean;
  size: string;  // of a bare pad: "s", "m", or the template's smallest
  ships: string[];
  id: string;
  like: string;
  forward: string;
  up: string;
  fit: boolean;
  scale: number;
  centre: boolean;
  points: Record<string, number[]>;  // x, y, z, and its rotation when a direction was chosen
  name: string;
  description: string;
  allowOutside: boolean;
  pieces: Record<string, string>;
  bullet: string;
  factions: boolean;
  resetPlaces?: boolean;  // a ship again: what was changed at its places for equipment goes, with this import
}

// a fighter, a storage and a gun most know
const kFirst: Record<OwnKind, string> = { ship: "ship_arg_s_fighter_01_a", module: "module_arg_stor_container_s_01", weapon: "weapon_gen_s_laser_01_mk1", cockpit: "bridge_arg_l_01_macro", pad: "dockarea_arg_s_ship_01_macro", gatemodel: "props_gates_anc_gate_macro" };
const fallback: Record<OwnKind, number> = { ship: Glyph.Ship, module: Glyph.Factory, weapon: Glyph.Ship, cockpit: Glyph.Ship, pad: Glyph.Download, gatemodel: Glyph.Routes };
const words = (kind: OwnKind) => ({
  ship: {
    title: t("Import a ship"), search: t("Search ships"), loading: t("Reading the ships"), example: t("e.g. Kestrel"), length: t("As long as the template"),
    skeleton: t("its skeleton is not needed for a ship and left out"),
    about: t("A model from Blender or any other 3D program becomes the hull of a new ship. Everything else, cockpit, docks, engines, weapons, flight, comes from a ship of the game you choose."),
    like: t("Cockpit, docks, cargo, flight, engines, weapons and shields come from this ship of the game; its hull is replaced by your model."),
    after: t("After adding, the ship opens as a page of its own: there you set its price, who builds and sells it, hull, speed and cargo, as for any ship."),
  },
  module: {
    title: t("Import a station module"), search: t("Search modules"), loading: t("Reading the modules"), example: t("e.g. Lantern Depot"), length: t("As large as the template"),
    skeleton: t("its skeleton is not needed for a module and left out"),
    about: t("A model from Blender or any other 3D program becomes a new station module. What it does, where other modules join, its turrets and its price come from a module of the game you choose."),
    like: t("What it makes, stores or houses, its connection points, turrets and building cost come from this module of the game; its hull is replaced by your model."),
    after: t("After adding, the module opens as a page of its own: there you set its price, what building it takes and who sells the blueprint, as for any module."),
  },
  weapon: {
    title: t("Import a weapon"), search: t("Search weapons and turrets"), loading: t("Reading the weapons"), example: t("e.g. Thorn"), length: t("As large as the template"),
    skeleton: t("its skeleton is not needed for a weapon and left out"),
    about: t("A model from Blender or any other 3D program becomes a new weapon or turret. Its shots, heat, turning speed and price come from a weapon of the game you choose."),
    like: t("Shots, damage, turning speed, moving parts and the slots it fits come from this weapon of the game; its hull is replaced by your model."),
    after: t("After adding, the weapon opens as a page of its own: there you set its price, who sells it and what it does, as for any weapon."),
  },
  cockpit: {
    title: t("Import a cockpit, bridge or room"), search: t("Search bridges, cockpits and rooms"), loading: t("Reading the bridges, cockpits and rooms"), example: t("e.g. Star Bridge"), length: t("As large as the template"),
    skeleton: t("its skeleton is not needed for a room and left out"),
    about: t("A model from Blender or any other 3D program becomes the walls of a bridge, a cockpit or a room. Seats, controls, screens, doors and where people walk come from one of the game's you choose."),
    like: t("Seats, controls, screens, doors, cameras and where people walk stay where they are in this one of the game; your model takes the place of its walls."),
    after: "",
  },
  pad: {
    title: t("New landing pad"), search: t("Search by ship"), loading: t("Reading the landing pads"), example: t("e.g. Hangar bay"), length: t("As large as the template"),
    skeleton: t("its skeleton is not needed for a landing pad and left out"),
    about: t("For the hull of a ship: with a model of your own, or invisible."),
    like: t("How many ships of which size land there, their lights, lift and flight paths come from this pad of the game."),
    after: "",
  },
  gatemodel: {
    title: t("Import a gate or highway model"), search: t("Search gates and highway models"), loading: t("Reading the gates"), example: t("e.g. Star Ring"), length: t("As wide as the template"),
    skeleton: t("its skeleton is not needed for a gate and left out"),
    about: t("A model from Blender or any other 3D program becomes the frame of a jump gate or an accelerator, or a sign, entrance or exit of highways. What it is for comes from the template. Afterwards you choose where it stands."),
    like: t("The opening ships fly through, the effects and the places of advertising pictures come from this one of the game and keep their size; your model takes the place of the frame."),
    after: "",
  },
})[kind];
const classLabel = (x: Template) => ({
  production: t("Production"), storage: t("Storage"), habitation: t("Habitation"), connectionmodule: t("Connection module"), defencemodule: t("Defence module"),
  dockarea: t("Dock"), buildmodule: t("Shipyard"), processingmodule: t("Processing module"), cockpit: t("Bridge"), room: t("Room"), ship_s: t("Cockpit"), ship_m: t("Cockpit"),
  pier: t("Pier"), radar: t("Radar"), welfaremodule: t("Welfare module"), weapon: t("Weapon"), missilelauncher: t("Missile launcher"), turret: t("Turret"), missileturret: t("Missile turret"),
} as Record<string, string>)[x.class] ?? "";
const kindOfTemplate = (kind: OwnKind, x: Template) => kind === "gatemodel" ? "" : [  // (a gate's name says it)
  kind === "ship" || kind === "pad" ? "" : classLabel(x), kind === "module" ? "" : x.size === "int" ? "" : t(sizes[x.size] ?? x.size)].filter(Boolean).join(" \u00B7 ");
const whatLabel = (w: ShellPart["what"]) => ({ skin: t("Hull"), paint: t("Paint and signs"), glass: t("Glass"), screen: t("Screen"), light: t("Light effect"), moving: t("Moves") })[w];
const zoneLabel = (z: ShipZone["kind"]) => ({ pad: t("Landing place"), approach: t("Way to it"), bay: t("Building place"), person: t("Someone stands or sits here"), eye: t("The pilot looks from here"), opening: t("Ships fly through here") })[z];
const roleLabel = (r: Exclude<Part["role"], "moves">) => ({ still: t("stands still"), turns: t("turns sideways"), tilts: t("tilts up and down"), recoils: t("recoils when firing") })[r];
const missiles = (x?: Template) => x?.class === "missilelauncher" || x?.class === "missileturret";
// the way a connection point looks, as the rotation that turns the game's +z there (x4::looking_along)
const h = Math.SQRT1_2;
const ways: Record<string, number[]> = { "+z": [0, 0, 0, -1], "-z": [0, 1, 0, 0], "+x": [0, h, 0, h], "-x": [0, -h, 0, h], "+y": [-h, 0, 0, h], "-y": [h, 0, 0, h] };
const wayLabel = (w: string) => ({ "+z": t("To the front"), "-z": t("To the back"), "+x": t("To the right"), "-x": t("To the left"), "+y": t("Upwards"), "-y": t("Downwards") } as Record<string, string>)[w];
const wayOf = (point?: number[]) => (point && point.length === 7 ? Object.keys(ways).find((w) => ways[w].every((v, i) => Math.abs(v - point[3 + i]) < 1e-3)) ?? "" : "");
const other: Record<string, string> = { "+x": "-x", "-x": "+x" };  // on the other side of the ship

const axes = ["+z", "-z", "+x", "-x", "+y", "-y"];
const sizes: Record<string, string> = { s: "Small (S)", m: "Medium (M)", l: "Large (L)", xl: "Very large (XL)" };
const kinds = ["engine", "weapon", "turret", "shield", "dock", "cockpit", "camera", "exhaust", "storage", "snap", "muzzle", "joint", "other"];
const kindLabel = (k: string) => ({
  engine: t("Engines"), weapon: t("Weapons"), turret: t("Turrets"), shield: t("Shields"), dock: t("Docks"), cockpit: t("Cockpit"),
  camera: t("Camera and pilot"), exhaust: t("Exhaust trails"), storage: t("Storage"), other: t("Other points"),
  snap: t("Connection points"), muzzle: t("Muzzles"), joint: t("Turning points"),
} as Record<string, string>)[k] ?? k;
const fileName = (path: string) => path.replace(/\\/g, "/").split("/").pop() ?? "";
// a ship is as long as its hull, a gate as wide as its frame; the others may stand or lie: their longest side
const extent = (kind: OwnKind, b: NonNullable<Preview["bounds"]>) => (kind === "ship" ? b.max[2] - b.min[2] : kind === "gatemodel" ? Math.max(b.max[0] - b.min[0], b.max[1] - b.min[1]) : Math.max(...b.max.map((v, i) => v - b.min[i])));
const percentOf = (scale: number) => Math.round(scale * 1e6) / 1e4;
const idFrom = (s: string) => s.toLowerCase().normalize("NFKD").replace(/[^a-z0-9]+/g, "_").replace(/^_+|_+$/g, "").replace(/^([0-9])/, "s$1").slice(0, 30);
const pointLabel = (p: ShipPoint) => (p.name.startsWith("trail:") ? t("Trail %1", Number(p.name.slice(6)) + 1) : p.name.startsWith("part:") ? p.name.slice(5) : p.name.replace(/^con_/, "").replace(/_/g, " "));

// a landing pad's three points, always in this order (core/src/pad.cpp)
const padPoint = (i: number) => [t("Landing place"), t("Approach point"), t("Departure point")][i];

export function ShipImport({ id: page, kind = "ship" }: { id: string; kind?: OwnKind }) {
  const doc = importDoc(kind, page);
  const text = words(kind);
  const first = page.startsWith("new@") ? page.slice(4) : "";  // built like this one
  const again = page !== "new" && !first;
  const pad = kind === "pad", gate = kind === "gatemodel";
  const [source, setSource] = useState("");
  const [typed, setTyped] = useState("");
  const [o, setO] = useState<Options>({ id: "", like: first || kFirst[kind], forward: "+z", up: "+y", fit: true, scale: 1, centre: true, points: {}, name: "", description: "", allowOutside: false, pieces: {}, bullet: "", factions: true, clips: {}, poses: {}, shell: {}, cockpit: false, bare: false, invisible: false, size: "", ships: [] });
  const change = (next: Partial<Options>) => setO((old) => ({ ...old, ...next }));
  const [templates, setTemplates] = useState<Template[] | null>(null);
  const [picking, setPicking] = useState<"" | "like" | "bullet">("");
  const [view, setView] = useState<TemplateView | null>(null);
  const [seat, setSeat] = useState<Shell | null>(null);  // what a small ship keeps with its cockpit
  const [zones, setZones] = useState(true);
  const bare = o.bare || o.invisible;
  const stays = !!view?.pointsStay && !bare;  // (a pier, a dock: its points belong to what stays)
  const [preview, setPreview] = useState<Preview | null>(null);
  const [reading, setReading] = useState(false);
  const [trouble, setTrouble] = useState("");
  const [gone, setGone] = useState("");  // the template is not in this mod (a tab left open from another one): why
  const [tries, setTries] = useState(0);
  const generation = useGeneration();
  useEffect(() => {
    if (gone) setTries((n) => n + 1);
  }, [generation]);  // eslint-disable-line react-hooks/exhaustive-deps
  const [selected, setSelected] = useState("");
  const [mirror, setMirror] = useState(true);
  const [beside, setBeside] = useState(true);
  const [playing, setPlaying] = useState(false);
  const [busy, setBusy] = useState(false);
  const [step, setStep] = useState("");
  const box = useRef<HTMLDivElement>(null);
  const [large, sizeButton] = useLargeView();
  const stage = useRef<ShipStage | null>(null);
  const [noGl, setNoGl] = useState("");
  // filled in but not made yet: closing asks (entities/drafts.ts setUnfinished)
  const begun = useRef(JSON.stringify([source, o]));
  const now = JSON.stringify([source, o]);
  useEffect(() => setUnfinished(doc, now !== begun.current ? () => {} : null), [doc, now]);
  useEffect(() => () => setUnfinished(doc, null), [doc]);

  useEffect(() => {
    request<Template[]>("ship.templates", { kind, lang: gameLanguage() }).then((all) => setTemplates(gate ? all.map((x) => ({ ...x, name: t(x.name) })) : all), (e: Error) => setTrouble(e.message));
    if (again)
      request<{ id: string; source: string; options: Options }[]>("ship.list", { kind }).then((all) => {
        const mine = all.find((s) => s.id === page);
        if (!mine) return;
        // (the identity means "looks as the template's")
        const points: Record<string, number[]> = {};
        for (const [k, v] of Object.entries(mine.options.points)) points[k] = v[6] === 1 ? v.slice(0, 3) : v;
        const options = { ...mine.options, points, allowOutside: false };
        begun.current = JSON.stringify([mine.source, options]);
        setO(options);
        setSource(mine.source);
        setTyped(mine.source);
      }, fail);
  }, [again, page, kind]);
  useEffect(() => {
    if (!box.current || noGl) return;
    try {
      stage.current = new ShipStage(box.current);
    } catch (e) {
      setNoGl((e as Error).message);
    }
    return () => {
      stage.current?.dispose();
      stage.current = null;
    };
  }, [box.current]);  // eslint-disable-line react-hooks/exhaustive-deps
  // (the ways to a landing place are the game's for that size: from another pad, if this one has none)
  const sizeTo = (size: string) => change({ size, points: {}, ...(!view?.sizes?.includes(size as "s") && { like: size === "s" ? kFirst.pad : (templates?.find((x) => x.size === size)?.ware ?? o.like) }) });
  // dragged in the view or typed (its partner on the other side goes along)
  const movePoint = (name: string, position: readonly [number, number, number]) =>
    setO((old) => {
      const points = { ...old.points, [name]: [...position, ...(old.points[name]?.slice(3) ?? [])] };
      const p = preview?.points?.find((x) => x.name === name);
      if (mirror && p?.partner) points[p.partner] = [-position[0], position[1], position[2], ...(old.points[p.partner]?.slice(3) ?? [])];
      return { ...old, points };
    });
  useEffect(() => {
    if (!stage.current) return;
    stage.current.onSelect = setSelected;
    stage.current.onMove = movePoint;
  }, [preview, mirror]);  // eslint-disable-line react-hooks/exhaustive-deps
  useEffect(() => stage.current?.select(selected), [selected]);
  useEffect(() => stage.current?.setBeside(beside), [beside]);
  const moving = playing && !!preview?.own?.length;
  useEffect(() => stage.current?.play(moving), [moving]);

  // the template in 3D: once per choice
  useEffect(() => {
    if (!o.like) return;
    let stale = false;
    setView(null);
    setGone("");
    request<TemplateView>("ship.template", { kind, ware: o.like, lang: gameLanguage() }).then(async (r) => {
      if (stale) return;
      await stage.current?.showTemplate(r.glb || null);
      if (stale) return;
      if (r.around && !pad) await stage.current?.showKept(null, true);
      setView(r);
    }, (e: Error) => !stale && setGone(e.message));
    return () => { stale = true; };
  }, [o.like, kind, tries]);
  useEffect(() => {
    if (pad && view) void stage.current?.showKept(null, !bare);
  }, [pad, view, bare]);
  useEffect(() => {
    setSeat(null);
    if (kind !== "ship" || !o.cockpit || !view?.hasCockpit) return void (view && !view.around && stage.current?.showKept(null));
    let stale = false;
    request<TemplateView>("ship.template", { kind, ware: o.like, seat: true }).then((r) => {
      if (stale) return;
      setSeat(r.shell ?? null);
      void stage.current?.showKept(r.glb || null);
    }, fail);
    return () => { stale = true; };
  }, [view, o.cockpit]);  // eslint-disable-line react-hooks/exhaustive-deps
  const shell = view?.around && !bare ? view.shell : undefined;
  const onlyFloors = !!preview?.onlyFloors;
  const usual = (p: ShellPart): Fate => (onlyFloors ? "keep" : p.fate);
  const fateOf = (p: ShellPart): Fate => o.shell[p.name] ?? usual(p);
  useEffect(() => {
    const own = new Map((shell?.parts ?? []).map((p) => [p.name, o.shell[p.name] ?? (onlyFloors ? "keep" : p.fate)]));
    stage.current?.setKeeps((name) => (own.get(name) ?? "keep") === "keep");
  }, [shell, o.shell, onlyFloors]);
  useEffect(() => stage.current?.turnTemplate(bare ? preview?.turned : undefined), [view, bare, preview?.turned]);
  const needed = (bare ? preview?.zones : (view?.around ? view.shell : seat)?.zones) ?? [];
  useEffect(() => stage.current?.setZones(needed, zones), [view, seat, zones, bare, preview?.zones]);  // eslint-disable-line react-hooks/exhaustive-deps

  // the preview after every change (points moved by hand included), the newest answer only
  const asked = useRef(0);
  const [saves, setSaves] = useState(0);  // how often Blender has written the file since
  useBlender(source, (file) => {
    setSource(file);
    setTyped(file);
    setSaves((n) => n + 1);
  });
  const question = JSON.stringify([saves, source, o.like, o.forward, o.up, o.fit, o.scale, o.centre, o.points, o.allowOutside, o.pieces, o.clips, o.poses, o.shell, o.cockpit, o.bare, o.invisible]);
  useEffect(() => {
    const mine = ++asked.current;
    if (!source && !o.invisible) {
      setPreview(null);
      return;
    }
    setReading(true);
    const timer = setTimeout(() => {
      setTrouble("");
      request<Preview>("ship.preview", { kind, path: o.invisible ? "" : source, options: o }).then((p) => {
        if (asked.current !== mine) return;
        setPreview(p);
        setReading(false);
        stage.current?.setOwn(p.own ?? []);
        if (p.glb || o.invisible) void stage.current?.showModel(p.glb ?? null);
        if (p.points && p.bounds) stage.current?.setPoints(p.points, extent(kind, p.bounds), stays);
      }, (e: Error) => {
        if (asked.current !== mine) return;
        setTrouble(e.message);
        setReading(false);
      });
    }, 200);
    return () => clearTimeout(timer);
  }, [question, stays]);  // eslint-disable-line react-hooks/exhaustive-deps

  const like = templates?.find((x) => x.ware === o.like);
  const id = again ? page : o.id || idFrom(o.name || fileName(source).replace(/\.[^.]*$/, ""));
  const ready = !!preview && !preview.error && !!id && !reading && !busy;
  const groups = useMemo(() => kinds.map((k) => [k, (preview?.points ?? []).filter((p) => p.kind === k)] as const).filter(([, l]) => l.length), [preview?.points]);

  const landHelp = [t("The game's platform: your model lies around it, and lights, lift and way out keep working."), t("My model: ships stand on its floor, and you move the approach. The game's lift goes, so nobody can get out there on foot."), t("Nothing visible: for an opening the hull already has.")].join("\n\n");
  const lacks = !source && !o.invisible ? t("Choose a model first.") : !id ? t("Give it a name first.") : "";

  const choose = (file: string) => {
    if (file === source) return;
    setSource(file);
    setTyped(file);
    if (!o.name) {
      const title = fileName(file).replace(/\.[^.]*$/, "").replace(/[_-]+/g, " ");
      change({ name: title.charAt(0).toUpperCase() + title.slice(1) });
    }
  };
  // a connection point looks another way (and its partner the mirrored one); "" gives back the template's
  const look = (p: ShipPoint, way: string) => {
    const points = { ...o.points };
    const set = (q: ShipPoint | undefined, w: string) => {
      if (!q) return;
      if (w || o.points[q.name]) points[q.name] = [...q.position, ...(w ? ways[w] : [])];
    };
    set(p, way);
    if (mirror && p.partner) set(preview?.points?.find((x) => x.name === p.partner), other[way] ?? way);
    change({ points });
  };
  // turned by degrees; straight ahead is written as 0 0 0 -1, since the identity means "as the template's"
  const turned = new Set(["engine", "weapon", "turret", "shield", "dock", "snap"]);
  const turn = (p: ShipPoint, a: Angles) => {
    const points = { ...o.points };
    const set = (q: ShipPoint | undefined, to: Angles) => {
      if (!q) return;
      const r = rotationOf(to);
      points[q.name] = [...(o.points[q.name]?.slice(0, 3) ?? q.position), ...(r[3] === 1 ? [0, 0, 0, -1] : r)];
    };
    set(p, a);
    if (mirror && p.partner) set(preview?.points?.find((x) => x.name === p.partner), mirrored(a));
    change({ points });
  };
  // (`kept`: the points as they were, for "Undo")
  const [kept, setKept] = useState<Options["points"] | null>(null);
  const resetPlaces = () => {
    const theirs = new Set((preview?.points ?? []).filter((p) => ["engine", "weapon", "turret", "shield"].includes(p.kind)).map((p) => p.name));
    setKept(o.points);
    change({ points: Object.fromEntries(Object.entries(o.points).filter(([name]) => !theirs.has(name))), resetPlaces: true });
  };
  const pick = async () => {
    const file = await request<string | null>("dialog.pickFile", { title: t("Choose your model"), kind: t("3D models (glTF, FBX, OBJ, X4)"), patterns: "*.glb;*.gltf;*.fbx;*.obj;*.xmf;*.xml" });
    if (file) choose(file);
  };
  const save = async () => {
    const folder = await request<string | null>("dialog.pickFolder", { title: t("Where should the model go?") });
    if (!folder) return "";
    const r = await request<{ file: string }>("ship.export", { kind, ware: o.like, folder, whole: pad && (o.bare || !view?.skin) });
    toast(t("Saved: %1", r.file), { severity: "success", duration: 0 });
    return r.file;
  };
  // the template itself as the model, open in Blender
  const reshape = async () => {
    const file = await save();
    if (!file) return;
    choose(file);
    change({ fit: false, scale: 1, centre: false, ...(pad && !view?.skin ? { bare: true } : {}) });  // (its size and place are right already: a longer nose must not shrink the rest)
    await openInBlender(file);
  };
  const run = async () => {
    if (!gameState().project && !(await askForMod())) return;
    setBusy(true);
    const off = on<{ step: string; done: number; all: number }>("ship", (s) => setStep(s.step));
    try {
      const picture = stage.current?.picture() ?? undefined;
      const r = await request<{ id: string; ware: string; notes: Message[] }>("ship.import",
        { kind, again, path: o.invisible ? "" : source, options: { ...o, id }, picture, lang: gameLanguage() });
      for (const n of r.notes) toast(say(n), { severity: "info" });
      toast(t("%1 is in your mod now", o.name || id), { severity: "success" });
      madeNew(kind, r.ware, entityDoc(kind, r.ware), doc);
      closeDocument(doc);
      if (pad || gate) openDocument(`${pad ? "landingpad" : "gatemodel"}:${r.ware}_macro`);
      else if (kind !== "cockpit") openDocument(entityDoc(kind, r.ware));
      else if (!again) openDocument(importDoc(kind, r.id));
    } catch (e) {
      fail(e as Error);
      setBusy(false);
    } finally {
      off();
    }
  };

  const length = preview?.bounds ? extent(kind, preview.bounds) : 0;
  const labelOf = (p: ShipPoint) => (pad && preview?.points?.length === 3 ? padPoint(preview.points.indexOf(p)) : pointLabel(p));
  const chosen = preview?.points?.find((p) => p.name === selected);
  const own = preview?.own ?? [], moves = new Set(own.map((p) => p.part));
  const parts = (preview?.parts ?? []).filter((p) => !moves.has(p.name));  // the template's
  const pieces = (preview?.pieces ?? []).filter((p) => !moves.has(p.part));
  return (
    <div className="entity-page">
      <Toolbar label={text.title} className="entity-toolbar">
        <Button icon={Glyph.Import} variant="primary" disabled={!ready} title={lacks || undefined} onClick={() => void run()}>{again ? t("Import again") : t("Add to my mod")}</Button>
        {(reading || busy) && <span className="ship-reading"><Spinner />{busy ? ({ read: t("Reading the model"), fit: t("Fitting it to the template"), pictures: t("Converting the pictures"), write: t("Writing into your mod") } as Record<string, string>)[step] ?? t("Working") : t("Trying it on")}</span>}
        <ToolbarSpacer />
        <Button variant="quiet" icon={Glyph.Discard} disabled={busy} onClick={() => void requestClose(doc)}>{t("Discard")}</Button>
      </Toolbar>
      <div className="entity-scroll">
        <MakingBanner doc={doc} />
        <header className="entity-head">
          <div className="entity-title">
            <h1>{again ? t("Change %1", o.name || page) : text.title}</h1>
            <div className="entity-sub">{text.about}</div>
          </div>
        </header>
        <fieldset className="entity-sections ship-import" disabled={busy}>
          <Section title={pad ? t("Your landing pad") : t("Your model")} className="entity-section entity-section-wide">
            {pad && (
              <div className="form-row"><span className="form-label">{t("Ships land on")}</span><div className="form-control">
                <SelectField ariaLabel={t("Ships land on")} value={o.invisible ? "invisible" : o.bare ? "bare" : ""} onChange={(v) => change({ bare: v === "bare", invisible: v === "invisible", points: {} })}
                  options={[{ value: "", label: t("the game's platform") }, ...(view?.sizes?.length || bare ? [{ value: "bare", label: t("my model") }, { value: "invisible", label: t("nothing visible") }] : [])]} />
                <span className="ui-glyph fold-help" role="img" aria-label={landHelp} title={landHelp}>{glyph(Glyph.Help)}</span>
              </div></div>
            )}
            {pad && bare && (
              <div className="form-row"><span className="form-label">{t("For ships of size")}</span><div className="form-control">
                <SelectField ariaLabel={t("For ships of size")} value={o.size || (!view?.sizes || view.sizes.includes("s") ? "s" : "m")} onChange={sizeTo} options={["s", "m"].map((s) => ({ value: s, label: s.toUpperCase() }))} />
              </div></div>
            )}
            {!o.invisible && <div className="form-row"><span className="form-label">{t("File")}</span><div className="form-control">
              <TextField value={typed} onChange={setTyped} ariaLabel={t("File")} placeholder={t("a .glb, .gltf, .fbx, .obj, .xmf or .xml file")} disabled={again && !pad && !gate}
                onBlur={() => choose(typed.trim())} onKeyDown={(e) => e.key === "Enter" && choose(typed.trim())} />
              {(!again || pad || gate) && <Button icon={Glyph.Folder} onClick={() => void pick().catch(fail)}>{t("Choose\u2026")}</Button>}
              <Button icon={Glyph.Cube} disabled={!source || /\.(xmf|xml)$/i.test(source)} title={t("Every save there shows here at once")} onClick={() => void openInBlender(source).catch(fail)}>{t("Open in Blender")}</Button>
            </div></div>}
            <div className="form-row"><span className="form-label">{t("Name")}</span><div className="form-control">
              <TextField value={o.name} onChange={(name) => change({ name })} ariaLabel={t("Name")} placeholder={text.example} disabled={again && !pad && !gate} />
            </div></div>
            {!pad && !gate && <div className="form-row"><span className="form-label">{t("Description")}</span><div className="form-control">
              <TextField multiline rows={3} value={o.description} onChange={(description) => change({ description })} ariaLabel={t("Description")} placeholder={t("What the encyclopedia says about it")} disabled={again} />
            </div></div>}
            {preview?.notes?.some((n) => n.text.includes("outside its folder")) && (
              <div className="form-row"><span className="form-label">{t("Other folders")}</span><div className="form-control">
                <Checkbox checked={o.allowOutside} onChange={(allowOutside) => change({ allowOutside })} label={t("Read the pictures the model names in other folders")} />
              </div></div>
            )}
          </Section>

          <Section title={t("Built like")} className="entity-section entity-section-wide"
            hint={bare ? undefined : text.like}>
            <div className="ship-template">
              <GameIcon name={like ? importPicture(kind, like.macro) : null} size={96} fallbackGlyph={like?.class === "room" ? Glyph.Home : fallback[kind]} />
              <div>
                <div>{like?.name ?? o.like}</div>
                <div className="form-note">{like ? kindOfTemplate(kind, like) : ""}</div>
              </div>
              <Button icon={Glyph.Save} variant="quiet" title={t("To build your model around it in your 3D program")} onClick={() => void save().catch(fail)}>{t("Save as a 3D model\u2026")}</Button>
              {!again && !o.invisible && !(pad && view && !view.skin && view.places !== 1) && <Button icon={Glyph.Cube} variant="quiet" title={t("Saves the template as your model and opens it: change its hull instead of beginning from nothing")} onClick={() => void reshape().catch(fail)}>{t("Rework it in Blender\u2026")}</Button>}
              <Button onClick={() => setPicking("like")} disabled={again}>{t("Choose another")}</Button>
            </div>
            {kind === "ship" && view?.hasCockpit && (
              <div className="form-row"><span className="form-label">{t("Cockpit")}</span><div className="form-control">
                <Checkbox checked={o.cockpit} onChange={(cockpit) => change({ cockpit })} label={t("Keep the template's cockpit with its seat, controls and screens")} />
              </div></div>
            )}
            {!!view?.ships?.length && (
              <div className="form-row"><span className="form-label">{t("For these ships")}</span><div className="form-control ship-for">
                {view.ships.map((s) => {
                  const on = o.ships.length ? o.ships : [view.macro];
                  return <Checkbox key={s.macro} checked={on.includes(s.macro)} disabled={on.length === 1 && on[0] === s.macro} label={s.name}
                    onChange={(yes) => change({ ships: yes ? [...on, s.macro] : on.filter((m) => m !== s.macro) })} />;
                })}
              </div></div>
            )}
            {kind === "cockpit" && like?.class === "cockpit" && <p className="form-note ship-hint">{t("After adding, choose it on a large ship's page under Bridge.")}</p>}
            {kind === "cockpit" && like?.class === "room" && (
              <div className="form-row"><span className="form-label">{t("Where it appears")}</span><div className="form-control">
                <Checkbox checked={o.factions} onChange={(factions) => change({ factions })} label={t("The game may use this room wherever it uses the template")} />
              </div></div>
            )}
            {kind === "weapon" && !again && (
              <div className="form-row"><span className="form-label">{t("Fires the shots of")}</span><div className="form-control">
                <span>{o.bullet ? templates?.find((x) => x.ware === o.bullet)?.name || o.bullet : t("The template")}</span>
                <Button onClick={() => setPicking("bullet")}>{t("Choose another")}</Button>
                {o.bullet && <IconButton icon={Glyph.Reset} label={t("The template's shots")} onClick={() => change({ bullet: "" })} />}
              </div></div>
            )}
            {kind === "module" && !again && (
              <div className="form-row"><span className="form-label">{t("Factions")}</span><div className="form-control">
                <Checkbox checked={o.factions} onChange={(factions) => change({ factions })} label={t("Those who build stations with the template use this module, too")} />
              </div></div>
            )}
          </Section>

          <Section title={t("How it will look")} className="entity-section entity-section-wide"
            actions={!o.invisible && <Checkbox checked={beside} onChange={setBeside} label={t("Beside the template")} />}>
            {!o.invisible && <>
            <div className="form-row"><span className="form-label">{t("Front of the model")}</span><div className="form-control">
              <SelectField ariaLabel={t("Front of the model")} value={o.forward} onChange={(forward) => change({ forward, up: forward[1] === o.up[1] ? o.forward : o.up })} options={axes.map((a) => ({ value: a, label: a }))} />
              <span className="form-label ship-inline">{t("Top")}</span>
              <SelectField ariaLabel={t("Top")} value={o.up} onChange={(up) => change({ up })} options={axes.filter((a) => a[1] !== o.forward[1] || a === o.up).map((a) => ({ value: a, label: a }))} />
            </div></div>
            <div className="form-row"><span className="form-label">{t("Size")}</span><div className="form-control">
              <Switch checked={o.fit} onChange={(fit) => change({ fit })} label={o.fit ? text.length : t("As the file says (metres)")} />
            </div></div>
            {kind !== "ship" && (
              <div className="form-row"><span className="form-label">{t("Place")}</span><div className="form-control">
                <Switch checked={o.centre} onChange={(centre) => change({ centre })} label={o.centre ? t("Where the template is") : t("As in the file, around its zero point")} />
              </div></div>
            )}
            {/* (the box goes further than the slider: a file in centimetres is a hundred times too large) */}
            <div className="form-row"><span className="form-label">{t("Larger or smaller")}</span><div className="form-control">
              <span className="number-bar">
                <Slider label={t("Larger or smaller")} min={25} max={400} whole value={percentOf(o.scale)} onSlide={(v) => change({ scale: v / 100 })} onCommit={(v) => change({ scale: v / 100 })} />
                <NumberField ariaLabel={t("Larger or smaller")} min={0.1} max={100000} step={1} value={percentOf(o.scale)} onCommit={(v) => change({ scale: v / 100 })} />
              </span>
              <span className="form-unit">%</span>
              {length > 0 && <span className="form-note">{gate ? t("%1 m wide", formatDecimal(length, 1)) : t("%1 m long", formatDecimal(length, length < 10 ? 2 : 1))}</span>}
            </div></div>
            </>}
            {gone ? <ErrorState title={t("This could not be opened")} error={gone} />
              : trouble ? <ErrorState title={t("This model could not be read")} error={trouble} />
              : preview?.error ? <p className="form-warning" role="alert">{say(preview.error)}</p>
              : !source && !o.invisible ? <EmptyState icon={fallback[kind]} title={t("Choose a model to see it here")} />
              : null}
            {needed.length > 0 && (!!source || o.invisible) && (
              <div className="ship-zones">
                <Checkbox checked={zones} onChange={setZones} label={t("Show the room that has to stay free")} />
                {[...new Set(needed.map((z) => z.kind))].map((k) => <span key={k} className="ship-zone"><span className="ship-dot" data-zone={k} />{zoneLabel(k)}</span>)}
              </div>
            )}
            <div className={cx("ship-stage", !source && !o.invisible && "ship-stage-empty", large && "view-large")} ref={box}>{sizeButton}{noGl && <ErrorState title={t("No 3D view")} error={noGl} />}</div>
            {preview && !preview.error && !o.invisible && (
              <p className="ship-facts">{t("%1 triangles", (preview.triangles ?? 0).toLocaleString(document.documentElement.lang || undefined))}{", "}{preview.format}
                {preview.skeleton && <>{", "}{text.skeleton}</>}</p>
            )}
            {!!preview?.checks?.length && <ul className="ship-checks">{preview.checks.map((c, i) => <li key={i} className="form-warning">{say(c)}</li>)}</ul>}
            {!!preview?.notes?.length && <ul className="ship-notes">{preview.notes.map((n, i) => <li key={i}>{say(n)}</li>)}</ul>}
          </Section>

          {!!shell?.parts.length && (
            <Section title={t("What stays of the template")} className="entity-section entity-section-wide"
              actions={Object.keys(o.shell).length > 0 && <Button variant="quiet" icon={Glyph.Reset} onClick={() => change({ shell: {} })}>{t("As suggested")}</Button>}
              hint={kind === "module"
                ? t("Landing places, building places, doors, connection points and everything that moves always stay as they are. You choose what happens to the outer shell.")
                : pad ? t("The platforms with lights and lift always stay.")
                : gate ? t("What takes ships to the other end always stays. You choose what happens to the frame and the effects.")
                : t("Seats, controls, doors and walkways always stay. You choose what happens to the walls and what hangs on them.")}>
              <div className="ship-shell">
                {shell.parts.map((p) => (
                  <div key={p.name} className="form-row"><span className="form-label" title={p.name}>{p.name}</span><div className="form-control">
                    <SelectField ariaLabel={t("What happens to %1", p.name)} value={fateOf(p)} onChange={(f) => {
                      const next = { ...o.shell };
                      if (f === usual(p)) delete next[p.name];
                      else next[p.name] = f as Fate;
                      change({ shell: next });
                    }} options={[{ value: "keep", label: t("Stays") }, ...(p.collides ? [{ value: "solid", label: t("Unseen, but still solid") }] : []), { value: "drop", label: t("Your model takes its place") }]} />
                    <span className="form-note">{whatLabel(p.what)}{", "}{t("%1 triangles", p.triangles.toLocaleString(document.documentElement.lang || undefined))}</span>
                  </div></div>
                ))}
              </div>
            </Section>
          )}
          {kind === "module" && view?.around && !!preview?.pieces?.length && (
            <Section title={t("Floors to walk on")} className="entity-section entity-section-wide"
              hint={t("What people and the player can walk on. Objects whose name begins with \"floor\" are floors by themselves. A floor has to touch the walkways of the template; a model of floors alone keeps its size and place, and the template keeps its shell. Empties named npc_stand or npc_sit are places for people.")}>
              <div className="ship-pieces">
                {preview.pieces.map((p) => (
                  <div key={p.name} className="form-row"><span className="form-label" title={p.name}>{p.name || t("without a name")}</span><div className="form-control">
                    <SelectField ariaLabel={t("Part of %1", p.name)} value={p.part} onChange={(part) => change({ pieces: { ...o.pieces, [p.name]: part } })}
                      options={[{ value: "hull", label: t("Hull") }, { value: "floor", label: t("Floor to walk on") }]} />
                    <span className="form-note">{t("%1 triangles", p.triangles.toLocaleString(document.documentElement.lang || undefined))}</span>
                  </div></div>
                ))}
              </div>
            </Section>
          )}
          {parts.length > 1 && pieces.length > 0 && (
            <Section title={t("Moving parts")} className="entity-section entity-section-wide"
              hint={kind === "ship" ? t("Which moving part of the template each piece of your model takes over. Objects named like a part go there by themselves and turn about their own origin. Build them as they are in flight: landing gear in, hatches closed.") : t("Which part of the weapon each piece of your model belongs to. Objects named like a part go there by themselves and turn about their own origin.")}>
              <div className="ship-pieces">
                {pieces.map((p) => (
                  <div key={p.name} className="form-row"><span className="form-label" title={p.name}>{p.name || t("without a name")}</span><div className="form-control">
                    <SelectField ariaLabel={t("Part of %1", p.name)} value={p.part} onChange={(part) => change({ pieces: { ...o.pieces, [p.name]: part } })}
                      options={parts.map((x) => ({ value: x.name, label: `${x.name} (${x.role === "moves" ? (motionLabel(x.motion) ?? t("moves")) : roleLabel(x.role)})` }))} />
                    <span className="form-note">{t("%1 triangles", p.triangles.toLocaleString(document.documentElement.lang || undefined))}</span>
                    {o.pieces[p.name] && (
                      <IconButton icon={Glyph.Reset} label={t("Choose by the name again")} onClick={() => {
                        const pieces = { ...o.pieces };
                        delete pieces[p.name];
                        change({ pieces });
                      }} />
                    )}
                  </div></div>
                ))}
              </div>
            </Section>
          )}
          {kind === "ship" && !!preview?.pieces?.length && (!(o.cockpit && view?.hasCockpit) || Object.keys({ ...o.clips, ...o.poses }).length > 0) && (
            <OwnMoves clips={preview.clips ?? []} objects={[...new Set(preview.pieces.map((p) => p.name))]} own={own} moves={o} playing={moving} onPlay={setPlaying} onChange={change}
              onPoint={(part) => { setPlaying(false); setSelected("part:" + part); }} />
          )}
          {groups.length > 0 && (
            <Section title={t("Points")} className="entity-section entity-section-wide"
              actions={!stays && !pad && <Checkbox checked={mirror} onChange={setMirror} label={t("Move both sides together")} />}
              hint={bare ? t("Choose a point and drag it in the view. The ways have to be free.")
                : view?.around ? t("The connection points belong to the template and stay: your model has to reach them.")
                : stays ? t("A pier keeps the arms, landing places and connection points of its template: build your model around them.")
                : kind === "weapon" && preview?.fromModel?.length ? t("%1 points were placed by objects of the same name in your model.", preview.fromModel.length)
                : preview?.fromModel?.length ? t("%1 points were placed by empties of the same name in your model.", preview.fromModel.length)
                : t("The template's points were moved onto your hull. Choose one and drag it in the view; name an empty in your model like a point to place it exactly.")}>
              {kind === "module" && chosen?.kind === "snap" && (
                <div className="form-row"><span className="form-label">{t("The next module joins")}</span><div className="form-control">
                  <SelectField ariaLabel={t("The next module joins")} value={wayOf(o.points[chosen.name])} onChange={(w) => look(chosen, w)}
                    options={[{ value: "", label: t("As at the template") }, ...Object.keys(ways).map((w) => ({ value: w, label: wayLabel(w) }))]} />
                </div></div>
              )}
              {chosen && !stays && (!view?.around || chosen === preview?.points?.[0]) && turned.has(chosen.kind) && (
                <div className="form-row"><span className="form-label">{t("Which way %1 faces", labelOf(chosen))}</span><div className="form-control">
                  <AngleFields value={anglesOf(chosen.rotation)} onChange={(a) => turn(chosen, a)} />
                </div></div>
              )}
              {chosen && !stays && (!view?.around || bare) && (
                <div className="form-row"><span className="form-label">{t("Where %1 is", labelOf(chosen))}</span><div className="form-control">
                  <SpotFields at={chosen.position} onMove={(at) => movePoint(chosen.name, at)} />
                </div></div>
              )}
              {again && kind === "ship" && (o.resetPlaces
                ? <div className="ship-reset"><span className="form-note">{t("The places for equipment are as the template has them again. When you import, places you added go and those you removed come back.")}</span>
                    <Button icon={Glyph.Undo} variant="quiet" onClick={() => change({ points: { ...kept, ...o.points }, resetPlaces: undefined })}>{t("Undo")}</Button></div>
                : <div className="ship-reset"><Button icon={Glyph.Reset} data-reset-places disabled={!preview?.points} title={t("For a model that has changed a lot. Nothing changes in your mod until you import again.")} onClick={resetPlaces}>{t("Reset the places for equipment")}</Button></div>)}
              <div className="ship-points">
                {groups.map(([k, list]) => (
                  <div key={k} className="ship-point-group">
                    <div className="ship-point-kind"><span className="ship-dot" data-kind={k} />{kindLabel(k)}</div>
                    {list.map((p) => (
                      <div key={p.name} className={cx("ship-point", selected === p.name && "ship-point-on")} role="button" tabIndex={0}
                        onClick={() => setSelected(selected === p.name ? "" : p.name)} onKeyDown={(e) => e.key === "Enter" && setSelected(p.name)}>
                        <span>{labelOf(p)}</span>
                        <span className="form-note">{p.position.map((v) => formatDecimal(v, 1)).join(" / ")}</span>
                        {o.points[p.name] && (
                          <IconButton icon={Glyph.Reset} label={t("Back to where the template has it")} onClick={(e) => {
                            e.stopPropagation();
                            const points = { ...o.points };
                            delete points[p.name];
                            if (mirror && p.partner) delete points[p.partner];
                            change({ points });
                          }} />
                        )}
                      </div>
                    ))}
                  </div>
                ))}
              </div>
            </Section>
          )}
          {text.after && <Section title={t("Prices and who builds it")} className="entity-section entity-section-wide"
            hint={text.after} />}
        </fieldset>
      </div>
      {picking && (
        <Picker title={picking === "like" ? t("Built like") : t("Fires the shots of")} placeholder={text.search} current={picking === "like" ? o.like : o.bullet} loading={text.loading}
          entries={templates ? templates.filter((x) => picking === "like" || missiles(x) === missiles(like)).map((x) => ({ key: x.ware, label: x.name || x.ware, hint: [kindOfTemplate(kind, x), x.ware].filter(Boolean).join(" \u00B7 "), icon: <GameIcon name={importPicture(kind, x.macro)} size={20} fallbackGlyph={fallback[kind]} /> })) : null}
          preview={(e) => <div className="ship-pick-preview"><GameIcon name={importPicture(kind, templates?.find((x) => x.ware === e.key)?.macro ?? "")} size={160} fallbackGlyph={templates?.find((x) => x.ware === e.key)?.class === "room" ? Glyph.Home : fallback[kind]} /></div>}
          onPick={(ware) => { change(picking === "like" ? { like: ware, points: {}, pieces: {}, bullet: "", shell: {}, cockpit: false, bare: false, invisible: false, size: "", ships: [] } : { bullet: ware }); setPicking(""); }} onCancel={() => setPicking("")} />
      )}
      {!templates && !trouble && <Skeleton />}
    </div>
  );
}
