// The 3D view of a component, macro or .xmf/.xac file (host model.mesh / model.info), and the browser that opens one by
// name. three.js comes with this module only: the shell imports it lazily (React.lazy), so it loads on first use.
import { useEffect, useMemo, useRef, useState } from "react";
import { request } from "./bridge";
import { changedSlots, plainSlots, type Choices, type Slots } from "./equipment";
import { EquipmentPanel } from "./EquipmentPanel";
import { t } from "./i18n";
import { kBackdrops } from "./useEscape";
import { loadTextures, type Paint } from "./gameMaterials";
import { boundsOf, hasLight, ModelScene, readParts, startsHidden, type LightSetting, type MeshData, type ShownPart } from "./modelScene";
import { Button } from "./ui";
import { VirtualList } from "./VirtualList";
import "./ModelView.css";

interface Info {
  kind: "macro" | "component" | "file" | "character";
  name: string;
  display: string;
  class: string;
  component: string;
  names: string[];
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

export interface ModelViewProps {
  name?: string;  // a macro or component, or a character macro (libraries/character_macros.xml)
  path?: string;  // or a virtual path: .xmf, .xac, or an XML file defining macros or components
  plan?: string;  // or a whole station: a construction plan's id (libraries/constructionplans.xml), its modules put together
  generation?: number;  // a new value reads the model again (the game was reloaded)
  panel?: boolean;  // the side panel with the facts and the part list; default true
  equip?: Choices;  // the page around it decides what hangs in the slots (memoized); then nothing is chosen here
}

// Stands alone: it asks the host itself, and fills the box it is put in, which has to have a height
export default function ModelView({ name, path, plan, generation = 0, panel = true, equip: given }: ModelViewProps) {
  // an XML file may define several macros or components: the first unless another is picked
  const [picked, setPicked] = useState("");
  const [info, setInfo] = useState<Info | null>(null);
  const [model, setModel] = useState<Shown | null>(null);
  const [slots, setSlots] = useState<{ view: string; data: Slots } | null>(null);
  const [connected, setConnected] = useState(true);
  const [error, setError] = useState("");
  const [lod, setLod] = useState(0);
  const [hidden, setHidden] = useState<ReadonlySet<number>>(new Set());
  const [wireframe, setWireframe] = useState(false);
  const [grid, setGrid] = useState(true);
  const [effects, setEffects] = useState(false);  // what the game draws as light
  const [textured, setTextured] = useState(true);
  const [light, setLight] = useState<LightSetting>("neutral");
  const [owners, setOwners] = useState<Owner[]>([]);
  const [owner, setOwner] = useState({ id: "", paint: 0 });  // "": the maker; the paint: one of the owner's
  const [large, setLarge] = useState(false);  // over the whole window
  const canvas = useRef<HTMLDivElement>(null);
  const scene = useRef<ModelScene | null>(null);

  const unticked = useRef((p: ShownPart) => startsHidden(p));
  unticked.current = (p) => startsHidden(p) && !(effects && p.light && !p.hidden);

  useEffect(() => setPicked(""), [name, path]);
  useEffect(() => {
    if (!large) return;
    const key = (e: KeyboardEvent) => {
      if (e.key !== "Escape" || e.defaultPrevented || document.querySelector(kBackdrops)) return;  // (a dialog answers first)
      e.preventDefault();
      setLarge(false);
    };
    window.addEventListener("keydown", key);
    return () => window.removeEventListener("keydown", key);
  }, [large]);
  const target = useMemo(() => ({ name: picked || name || "", path: path ?? "", plan: plan ?? "" }), [picked, name, path, plan]);
  const view = JSON.stringify([target, generation]);
  const data = model?.view === view ? model : null;
  // choices belong to the model they were made for
  const [choices, setChoices] = useState<{ target: object; equip: Choices }>({ target, equip: kNoChoices });
  const equip = given ?? (choices.target === target ? choices.equip : kNoChoices);

  useEffect(() => {
    let live = true;
    setInfo(null);
    const lang = document.documentElement.lang === "de" ? 49 : 44;
    // without the info the view still works; what is wrong with the target shows from model.mesh
    request<Info>("model.info", { ...target, lang }).then((i) => live && setInfo(i), () => {});
    return () => {
      live = false;
    };
  }, [target, generation]);

  useEffect(() => {
    const key = JSON.stringify([view, lod, connected]);
    const same = model?.key === key ? model : null;
    const changed = same ? changedSlots(same.equip, equip) : [];
    if (same && !changed.length) return;
    let live = true;
    setError("");
    const ask = (more: object) => request<MeshData>("model.mesh", { ...target, lod, connected, equip, ...more });
    const read = async () => {
      if (same && same.left !== "all") {
        const d = await ask({ lod: same.lod, only: changed });
        if (!live) return;
        const gone = new Set(changed.map((s) => s.toLowerCase()));
        const fresh = readParts(d);
        const parts = [...same.parts.filter((p) => !gone.has(slotOf(p))), ...fresh];
        // else the whole ship again, which picks a coarser detail
        if (!d.left && !d.reduced && Math.max(sum(parts, "vertices"), sum(parts, "triangles")) <= same.limit) {
          setHidden((h) => new Set([...h, ...fresh.filter(unticked.current).map((p) => p.id)]));
          setModel({ ...same, equip, parts, materials: { ...same.materials, ...d.materials }, paintable: same.paintable || paintable(d) });
          return;
        }
      }
      const d = await ask({});
      if (!live) return;
      const parts = readParts(d);
      setHidden(new Set(parts.filter(unticked.current).map((p) => p.id)));
      setModel({ view, key, equip, parts, unit: d.unit, lod: d.lod, reduced: d.reduced, left: d.left ?? "", limit: d.limit ?? Infinity, materials: d.materials, maker: d.maker ?? "", patternScale: d.patternScale ?? 1, paintable: paintable(d), front: d.front ?? -1 });
    };
    read().catch((e: Error) => live && setError(e.message));
    return () => {
      live = false;
    };
  }, [model, view, target, lod, connected, equip]);

  // after the model, which should not wait for it (the first ship reads every piece of equipment in the game)
  const shownView = data?.view;
  useEffect(() => {
    if (!shownView) return;
    let live = true;
    const lang = document.documentElement.lang === "de" ? 49 : 44;
    request<Slots>("model.slots", { ...target, lang }).then(plainSlots).then((d) => live && setSlots({ view: shownView, data: d }), () => {});
    return () => {
      live = false;
    };
  }, [shownView, target]);
  const equipment = slots?.view === view && slots.data.slots.length ? slots.data : null;

  const wears = !!data?.paintable && !!data.maker;
  useEffect(() => {
    if (!wears || owners.length) return;
    let live = true;
    const lang = document.documentElement.lang === "de" ? 49 : 44;
    request<{ owners: Owner[] }>("model.owners", { lang }).then((d) => live && setOwners(d.owners.sort((a, b) => a.name.localeCompare(b.name))), () => {});
    return () => {
      live = false;
    };
  }, [wears, owners.length]);
  const maker = owners.find((o) => o.id === data?.maker);
  const worn = wears ? (owners.find((o) => o.id === owner.id) ?? maker) : undefined;

  const patternScale = data?.patternScale ?? 1;
  const paint = useMemo(() => {
    const p = worn?.paints[owner.paint] ?? worn?.paints[0];
    return p ? { ...p, scale: (p.scale ?? 1) * patternScale } : null;
  }, [worn, owner.paint, patternScale]);

  const triangles = useMemo(() => sum(data?.parts ?? [], "triangles"), [data]);
  const materials = useRef<MeshData["materials"]>(undefined);  // those the scene has
  const laid = useRef({ view: "", key: "" });  // what the camera and the floor were set for
  useEffect(() => {
    if (!scene.current) {
      if (!triangles || !canvas.current) return;
      try {
        scene.current = new ModelScene(canvas.current);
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
    if (data && laid.current.key !== data.key) s.floor(data.parts);
    s.setLight(light);
    s.setOwner(paint, worn?.logo ?? "");
    s.show(hidden, effects, wireframe, grid, textured);
    if (data && laid.current.view !== data.view) s.fit(true, data.front);  // the first look frames what is shown
    if (data) laid.current = { view: data.view, key: data.key };
  }, [data, triangles, hidden, effects, wireframe, grid, textured, light, worn, paint]);
  // the shapes are there; their pictures follow, and finer ones when the view is large
  useEffect(() => {
    const s = scene.current;
    if (!data?.materials || !textured || !s) return;
    let live = true;
    const read = async () => {
      await loadTextures(s.wanted(), 1024, () => live, () => s.refresh());
      if (!live) return;
      s.refresh();  // those that were there already
      if (s.wantsFine()) await loadTextures(s.wanted(), 2048, () => live, () => s.refresh());
    };
    read().catch(() => {});  // without textures the shapes stay plain
    return () => {
      live = false;
    };
  }, [data, textured, large, worn, paint]);
  useEffect(() => () => {
    scene.current?.dispose();
    scene.current = null;
    laid.current = { view: "", key: "" };
    materials.current = undefined;
  }, []);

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
  const lit = useMemo(() => !!data?.parts.some(hasLight), [data]);
  // a ship is shown as in the game, plumes and lights on; other models (stations, props) start without them. Once per
  // model, when both its info and its parts are in (they come in either order); after that the switch is the user's
  const effectsFor = useRef("");
  useEffect(() => {
    if (!info || !data || effectsFor.current === data.view) return;
    effectsFor.current = data.view;
    const on = info.class.startsWith("ship");
    setEffects(on);
    setHidden((h) => {
      const next = new Set(h);
      for (const p of data.parts) if (p.light && !p.hidden) on ? next.delete(p.id) : next.add(p.id);
      return next;
    });
  }, [info, data]);
  const size = useMemo(() => {
    const b = boundsOf(data?.parts ?? []);
    return b && [b.max.x - b.min.x, b.max.y - b.min.y, b.max.z - b.min.z].map((v) => number(v, 2));
  }, [data]);

  return (
    <section className={large ? "model-view model-view-large" : "model-view"}>
      <div className="model-main">
        <div className="model-tools">
          <button className="action" disabled={!triangles} onClick={() => scene.current?.fit(true)}>{t("model.fit")}</button>
          <button className="action" disabled={!triangles} onClick={() => scene.current?.fit()} title={t("model.fitVisibleHint")}>{t("model.fitVisible")}</button>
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
          {info?.kind === "macro" && (
            <label className="model-check" title={t("Engines, weapons, turrets, shields, bridge and docks")}>
              <input type="checkbox" checked={connected} onChange={(e) => setConnected(e.target.checked)} />
              {t("Show equipment")}
            </label>
          )}
          {info?.kind !== "file" && info?.kind !== "character" && (
            <select className="model-select" value={lod} onChange={(e) => setLod(Number(e.target.value))} aria-label={t("model.lod")}>
              {[0, 1, 2, 3].map((l) => <option key={l} value={l}>{t("model.lodN", { lod: l })}</option>)}
            </select>
          )}
          {textured && data?.materials && (
            <select className="model-select" value={light} onChange={(e) => setLight(e.target.value as LightSetting)} aria-label={t("Lighting")} title={t("Lighting")}>
              <option value="neutral">{t("Neutral light")}</option>
              <option value="space">{t("Light as in space")}</option>
            </select>
          )}
          {textured && wears && owners.length > 0 && (
            <select className="model-select" value={owner.id} onChange={(e) => setOwner({ id: e.target.value, paint: 0 })} aria-label={t("Owner")} title={t("Whose paint and logo the ship wears here. Your mod does not change.")}>
              <option value="">{maker ? t("Owner: %1 (maker)", maker.name) : t("Owner: none")}</option>
              {owners.map((o) => <option key={o.id} value={o.id}>{o.name}</option>)}
            </select>
          )}
          {textured && worn && worn.paints.length > 1 && (
            <select className="model-select" value={owner.paint} onChange={(e) => setOwner({ ...owner, paint: Number(e.target.value) })} aria-label={t("Paint")} title={t("The game picks one of these at random for each ship.")}>
              {worn.paints.map((p, i) => <option key={p.id ?? i} value={i}>{i ? t("Paint %1", i + 1) : t("Usual paint")}</option>)}
            </select>
          )}
          {info && info.names.length > 1 && (
            <select className="model-select" value={target.name || info.names[0]} onChange={(e) => setPicked(e.target.value)} aria-label={t("model.pick")}>
              {info.names.map((n) => <option key={n} value={n}>{n}</option>)}
            </select>
          )}
          <Button aria-pressed={large} disabled={!data} onClick={() => setLarge(!large)}>{large ? t("Normal size") : t("Large view")}</Button>
        </div>
        {error && <p className="error">{error}</p>}
        {!error && !data && <p className="note">{t("model.loading")}</p>}
        {data && !triangles && <p className="note">{t("model.empty")}</p>}
        {data?.reduced && <p className="note">{t("model.reduced", { lod: data.lod ?? 0 })}</p>}
        {data?.left === "all" && <p className="note">{t("Too large with everything attached: showing the hull alone.")}</p>}
        {data?.left === "nested" && <p className="note">{t("Too large with everything attached: the docking bays are left out.")}</p>}
        {connected && equipment && !equipment.loadout && !Object.keys(equip).length && (
          <p className="note">{t("The game picks the equipment at run time, so the slots are empty here.")}</p>
        )}
        <div className="model-canvas" ref={canvas} />
      </div>
      {/* the equipment column, always beside a model that has slots, unless the page around it chooses */}
      {equipment && !given && (
        <EquipmentPanel
          data={equipment}
          choices={equip}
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
