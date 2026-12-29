// Building a station: modules at the left, the station in 3D, the chosen module and the list of all at the right. What is
// changed is the plan's list of modules (plan.ts), saved with the page like any other value.
import { useEffect, useMemo, useRef, useState } from "react";
import { anglesOf, rotationOf } from "../angles";
import { request } from "../bridge";
import { EntityIcon } from "../entities/EntityIcon";
import { entityDoc } from "../entities/drafts";
import { AngleFields, SpotFields } from "../entities/Mounts";
import { useEntities, type Row, type Summary } from "../entities/model";
import type { WidgetProps } from "../entities/widgets";
import { folded } from "../folded";
import { EquipmentPanel } from "../EquipmentPanel";
import { plainSlots, type Slots } from "../equipment";
import { gameLanguage, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { useLargeView } from "../LargeView";
import type { Mark } from "../modelScene";
import { fail } from "../shell/documents";
import { useViewState } from "../services/viewState";
import { openDocument } from "../shell/workbench";
import { Button, Checkbox, cx, EntityLink, IconButton, plainText, SearchField, Select, NumberField, Skeleton } from "../ui";
import { kBackdrops } from "../useEscape";
import { VirtualList } from "../VirtualList";
import { added, copied, dockedElsewhere, duplicated, fits, freePoints, groupFrom, groupTurned, hangingAt, infoOf, keyOf, macroOf, markOf, mirrored, movedByHand, movedTo, openPoints, otherSide, placeOf, quarterTurned, withoutAll, type Infos, type ModuleInfo, type Place } from "./plan";
import { choicesOf, groupsOf, hungAt, shownSlots, withChoices } from "./equip";
import { StationFigures, useFigures } from "./StationFigures";
import { kModuleDrag, StationView, type Standing } from "./StationView";
import "./stations.css";

const kReach = [80, 1500] as const;  // metres: a module that near to a free point docks there; between them what looks near
const kSteps = 15;  // degrees the grips turn by while modules snap, until another number is entered
const kRow = 30, kStockRow = 36;  // pixels
const kNoMarks: readonly Mark[] = [];
const kNoRows: Row[] = [];
type AllSlots = Readonly<Record<string, Slots | null>>;
const equipOf = (r: Row, slots: AllSlots) => {
  const hung = hungAt(r), of = hung.length ? slots[macroOf(r)] : null, shown = of ? shownSlots(of, hung) : {};
  return Object.keys(shown).length ? JSON.stringify(shown) : undefined;
};
const standing = (rows: readonly Row[], slots: AllSlots): Standing[] => rows.map((r) => ({ key: keyOf(r), macro: macroOf(r), equip: equipOf(r, slots), ...placeOf(r) }));
const isDock = (i: ModuleInfo | null) => i?.class === "dockarea" || i?.class === "pier";

// what is asked of the host once per module and load of the game
function useOnce<T>(macros: readonly string[], ask: (macros: string[]) => Promise<Record<string, T>>): Readonly<Record<string, T>> {
  const generation = useGeneration();
  const [infos, setInfos] = useState<Readonly<Record<string, T>>>({}), asks = useRef(ask);
  const asked = useRef({ generation, macros: new Set<string>() });
  const key = JSON.stringify(macros);
  useEffect(() => {
    if (asked.current.generation !== generation) asked.current = { generation, macros: new Set() };
    const mine = asked.current, wanted = (JSON.parse(key) as string[]).filter((m) => m && !mine.macros.has(m));
    if (!wanted.length) return;
    wanted.forEach((m) => mine.macros.add(m));
    asks.current(wanted).then((r) => asked.current === mine && setInfos((was) => ({ ...was, ...r })), (e: Error) => {
      wanted.forEach((m) => mine.macros.delete(m));
      fail(e);
    });
  }, [key, generation]);
  return infos;
}
const askInfos = (macros: string[]) => request<Record<string, ModuleInfo | null>>("model.snaps", { macros, lang: gameLanguage() });
// (a module of a mod that is gone has none)
const askSlots = async (macros: string[]) => Object.fromEntries(await Promise.all(macros.map(async (name) => [name, await request<Slots>("model.slots", { name, lang: gameLanguage() }).then(plainSlots, () => null)] as const)));

export default function StationDesigner({ value, onChange, dirty }: WidgetProps) {
  const list = value("modules"), rows = list.rows ?? kNoRows;
  const { rows: all } = useEntities("module");
  const [picks, setPicks] = useState<readonly string[]>([]);   // the chosen modules; the grips are at the last one
  const setSelected = (key: string) => setPicks(key ? [key] : []);
  const [picked, setPicked] = useState<Summary | null>(null);  // the module to add
  const [mode, setMode] = useState<"" | "move" | "copy">("");   // the chosen one is to dock elsewhere, or once more
  const [snap, setSnap] = useViewState("stationSnap", true);
  const [steps, setSteps] = useViewState("stationSteps", kSteps);
  const [over, setOver] = useState("");  // the ring a dragged module is near
  const [equipping, setEquipping] = useState(false);
  const [query, setQuery] = useState("");
  const [group, setGroup] = useState("");
  const [large, sizeButton] = useLargeView();
  const pickedMacro = picked?.macro?.toLowerCase() ?? "";
  const macros = useMemo(() => [...new Set([...rows.map(macroOf), pickedMacro])].filter(Boolean).sort(), [rows, pickedMacro]);
  const infos: Infos = useOnce(macros, askInfos);
  const set = (next: Row[]) => onChange("modules", { ...list, rows: next });

  // saving numbers the modules anew: the one in hand may be another then
  const edited = dirty("modules"), was = useRef(edited);
  useEffect(() => {
    if (was.current && !edited) setSelected(""), setMode("");
    was.current = edited;
  }, [edited]);
  const there = useMemo(() => picks.filter((k) => rows.some((r) => keyOf(r) === k)), [picks, rows]);  // (undoing may take one away)
  const selected = there[there.length - 1] ?? "", many = useMemo(() => (there.length > 1 ? new Set(there) : undefined), [there]);
  const chosen = rows.find((r) => keyOf(r) === selected), chosenMacro = chosen ? macroOf(chosen) : "";
  const armed = useMemo(() => [...new Set([...rows.filter((r) => hungAt(r).length).map(macroOf), chosenMacro])].filter(Boolean).sort(), [rows, chosenMacro]);
  const slots = useOnce(armed, askSlots);
  const ownSlots = slots[chosenMacro], groupSlots = useMemo(() => (ownSlots ? groupsOf(ownSlots) : null), [ownSlots]);
  const figures = useFigures(rows);
  // (the figures come a moment later: until then what they say of modules that moved since is left out)
  const clashes = useMemo(() => (figures?.clashes ?? []).flatMap(([a, b]) => {
    const [x, y] = [a, b].map((i) => rows.find((r) => r === figures!.of[i]));
    return x && y ? [[x, y] as const] : [];
  }), [figures, rows]);
  const wrong = useMemo(() => [...new Set(clashes.flat().map(keyOf))], [clashes]);

  const byMacro = useMemo(() => new Map((all ?? []).map((s) => [(s.macro ?? "").toLowerCase(), s])), [all]);
  const nameOf = (r: Row) => byMacro.get(macroOf(r))?.name ?? (plainText(infoOf(r, infos)?.name ?? "") || macroOf(r));
  // (names the game gives twice: the id tells the two apart)
  const twice = useMemo(() => {
    const seen = new Set<string>(), out = new Set<string>();
    for (const s of all ?? []) (seen.has(s.name) ? out : seen).add(s.name);
    return out;
  }, [all]);
  const groups = useMemo(() => [...new Set((all ?? []).map((s) => s.groupName ?? ""))].filter(Boolean).sort((a, b) => t(a).localeCompare(t(b))), [all]);
  const shown = useMemo(() => {
    const words = folded(query).split(/\s+/).filter(Boolean);
    return (all ?? []).filter((s) => s.macro && (!group || s.groupName === group) && words.every((w) => folded(`${s.name} ${s.id}`).includes(w))).sort((a, b) => a.name.localeCompare(b.name));
  }, [all, query, group]);

  const modules = useMemo(() => standing(rows, slots), [rows, slots]);
  const free = useMemo(() => freePoints(rows, infos), [rows, infos]);
  // the points the module in hand fits at
  const offered = useMemo(() => {
    const own = picked ? infos[pickedMacro]?.points : mode === "move" && chosen ? infoOf(chosen, infos)?.points : mode === "copy" && chosen ? openPoints(groupFrom(rows, selected, many), selected, infos) : null;
    if (!own) return [];
    const along = mode === "move" && !picked ? hangingAt(rows, selected) : new Set<string>();
    return free.filter((f) => !along.has(f.module) && own.some((p) => fits(p, f.point)));
  }, [picked, pickedMacro, mode, chosen, rows, infos, free, selected, many]);
  const marks = useMemo<readonly Mark[]>(() => (offered.length ? offered.map((f) => ({ name: markOf(f), at: f.world.at, on: markOf(f) === over })) : kNoMarks), [offered, over]);

  // The first module, and one nothing docks with, stand by themselves: the latter beside the station
  const addFree = (s: Summary, to?: Place["at"] | null) => {
    const macro = (s.macro ?? "").toLowerCase(), next = added(rows, macro, s.name, null, infos), key = keyOf(next[next.length - 1]);
    const right = Math.max(...modules.map((m) => m.at[0]));
    set(modules.length ? movedTo(next, key, { at: to ?? [right + 1000, 0, 0], turn: [0, 0, 0, 1] }) : next);
    setPicked(null);
    setSelected(key);
  };
  const pick = (s: Summary) => {
    setMode("");
    if (picked?.id === s.id) return setPicked(null);
    if (!rows.length) return addFree(s);
    setPicked(s);
  };
  // let go over the picture: at the ring near it, else where it was let go
  const dropped = (mark: string, at: Place["at"] | null) => {
    setOver("");
    if (!picked) return;
    if (mark) dock(mark), setPicked(null);
    else addFree(picked, at);
  };
  const reached = (near: number) => Math.min(kReach[1], Math.max(kReach[0], near));
  const dock = (name: string) => {
    const at = offered.find((f) => markOf(f) === name);
    if (!at) return;
    if (picked) {
      const next = added(rows, pickedMacro, picked.name, at, infos);
      if (next.length === rows.length) return;
      set(next);
      return setSelected(keyOf(next[next.length - 1]));  // (and one more can follow)
    }
    if (mode === "copy") return set(copied(rows, selected, at, infos, many));  // (and one more can follow)
    set(dockedElsewhere(rows, selected, at, infos));
    setMode("");
  };
  const choose = (key: string, more: boolean) => {
    if (!more) return setSelected(key);
    if (key) setPicks(there.includes(key) ? there.filter((k) => k !== key) : [...there, key]);
  };
  const select = (key: string, more: boolean) => {
    if (picked || mode) return;  // (beside a ring: the choice stays)
    choose(key, more);
  };
  const full = (key: string, to: Partial<Place>): Place => ({ ...placeOf(rows.find((r) => keyOf(r) === key)!), ...to });
  const place = chosen && placeOf(chosen);
  const info = chosen ? infoOf(chosen, infos) : null;
  const at = chosen?.to?.text ? rows.find((r) => keyOf(r) === chosen.to.text) : undefined;
  const alike = rows.filter((r) => macroOf(r) === chosenMacro).length;
  const read = rows.every((r) => macroOf(r) in infos);
  const hint = picked ? (!infos[pickedMacro] ? "" : offered.length ? t("Click a ring to dock it there.") : t("No free point fits this module.")) : !mode ? "" : !offered.length ? t("No free point fits this module.") : mode === "copy" ? t("Click a ring to dock a copy there.") : t("Click a ring to dock it there.");
  const stop = () => (setPicked(null), setMode(""));
  const remove = () => (set(withoutAll(rows, there)), stop(), setSelected(""));
  const turn = () => set(many ? groupTurned(rows, selected, many, infos) : quarterTurned(rows, selected, infos));
  const duplicate = () => {
    const next = duplicated(rows, new Set(there), infos);
    stop();
    set(next);
    setPicks(next.slice(rows.length).map(keyOf));
  };
  const mirror = (axis: "x" | "z") => {
    const next = mirrored(rows, selected, axis, infos, many);
    if (!next) return;
    set(next);
    setPicks(many ? next.slice(rows.length).map(keyOf) : [keyOf(next[rows.length])]);
  };
  const section = many ? many.size : chosen ? hangingAt(rows, selected).size : 0;

  // the keys work wherever the mouse is while the designer is in view (W, A, S, D, Q and E fly)
  const root = useRef<HTMLDivElement>(null);
  const onKey = useRef((_: KeyboardEvent) => {});
  onKey.current = (e) => {
    const twice = (e.ctrlKey || e.metaKey) && !e.altKey && !e.shiftKey && e.key.toLowerCase() === "d";
    if ((!twice && (e.ctrlKey || e.metaKey)) || e.altKey || e.defaultPrevented || !root.current?.getClientRects().length || document.querySelector(kBackdrops)) return;
    if ((e.target as HTMLElement | null)?.closest?.("input:not([type=checkbox]), textarea, select, [contenteditable]")) return;
    const key = e.key.toLowerCase();
    if (twice) {
      if (chosen && !e.repeat) duplicate();
    } else if (key === "escape" && (picked || mode)) stop();
    else if (key === "escape" && many) setSelected("");
    else if (key === "x" && !e.repeat) setSnap(!snap);
    else if (key === "r" && chosen) turn();
    else if (key === "delete" && chosen) remove();
    else return;
    e.preventDefault();
    e.stopPropagation();
  };
  useEffect(() => {
    const listen = (e: KeyboardEvent) => onKey.current(e);
    window.addEventListener("keydown", listen, true);  // (before the large view takes Escape)
    return () => window.removeEventListener("keydown", listen, true);
  }, []);

  return (
    <>
    <div className={cx("station-designer", large && "view-large")} ref={root}>
      <div className="station-stock">
        <SearchField value={query} onChange={setQuery} placeholder={t("Search %1", t("Station modules"))} />
        <Select className="model-select" value={group} aria-label={t("Kind")} onChange={(e) => setGroup(e.target.value)}>
          <option value="">{t("All kinds")}</option>
          {groups.map((g) => <option key={g} value={g}>{t(g)}</option>)}
        </Select>
        {!all ? <Skeleton /> : (
          <VirtualList items={shown} rowHeight={kStockRow} label={t("Station modules")} render={(s) => (
            <button type="button" className={cx("station-row", picked?.id === s.id && "station-row-on")} aria-pressed={picked?.id === s.id} data-stock={s.id} title={twice.has(s.name) ? `${s.name} \u00B7 ${s.id}` : s.name} onClick={() => pick(s)} draggable
              onDragStart={(e) => {
                e.dataTransfer.setData(kModuleDrag, s.id);
                e.dataTransfer.effectAllowed = "copy";
                setTimeout(() => (setMode(""), setPicked(s)));  // (the page may not change while a drag begins)
              }}
              onDragEnd={() => (setOver(""), setPicked(null))}>
              <EntityIcon kind="module" icon={s.icon} /><span>{s.name}{twice.has(s.name) && <small>{s.id.replace(/^module_/, "")}</small>}</span>
            </button>
          )} />
        )}
      </div>
      <StationView modules={modules} selected={selected} also={there} wrong={wrong} steps={snap ? steps : 0} onSelect={select} marks={marks} onMark={dock}
        onPlace={(key, to, near) => set(movedByHand(rows, key, full(key, to), infos, to.at && snap ? reached(near) : 0, many))}
        onDragged={(key, to, near) => standing(movedByHand(rows, key, full(key, to), infos, to.at && snap ? reached(near) : 0, many), slots)}
        onOver={setOver} onDropped={dropped}
        tools={<><Checkbox checked={snap} onChange={setSnap} label={t("Snap (X)")} title={t("Modules dock by themselves near a free point and turn in steps of %1 degrees. The X key switches it.", steps)} />
          <label className="station-steps" title={t("Degrees the rings turn by at once")}><NumberField value={steps} min={1} max={180} digits={1} disabled={!snap} onCommit={setSteps} ariaLabel={t("Degrees the rings turn by at once")} /><span>{"\u00B0"}</span></label></>}>
        {sizeButton}
        {!rows.length && <p className="station-empty">{t("Choose the first module at the left.")}</p>}
        {(picked || mode) && (
          <div className="station-hint" role="status">
            <span>{hint}</span>
            {picked && !!infos[pickedMacro] && !offered.length && <Button data-add-free onClick={() => addFree(picked)}>{t("Put it beside the station")}</Button>}
            <Button variant="quiet" data-stop onClick={stop}>{t("Cancel")}</Button>
          </div>
        )}
      </StationView>
      <div className="station-side">
        {chosen && place ? (
          <div className="station-chosen" data-chosen={selected}>
            {many ? <div className="station-name">
              <span data-many={many.size}>{t("Chosen modules: %1", many.size)}</span>
              <span className="spacer" />
              <IconButton icon={Glyph.Delete} label={t("Remove these modules (Del)")} onClick={remove} />
            </div> : <div className="station-name">
              <EntityIcon kind="module" icon={byMacro.get(macroOf(chosen))?.icon} />
              {byMacro.has(macroOf(chosen)) ? <EntityLink onClick={() => openDocument(entityDoc("module", byMacro.get(macroOf(chosen))!.id))}>{nameOf(chosen)}</EntityLink> : <span>{nameOf(chosen)}</span>}
              <span className="spacer" />
              <IconButton icon={Glyph.Delete} label={t("Remove this module (Del)")} onClick={remove} />
            </div>}
            <p className="form-note">{many ? t("They move together. What else hangs at them stays where it is.") : at ? <>{t("Docked at:")} <EntityLink onClick={() => setSelected(keyOf(at))}>{nameOf(at)}</EntityLink></> : t("Stands by itself")}</p>
            <div className="station-does">
              <Button icon={Glyph.Refresh} data-quarter title={many ? t("A quarter about their middle (R)") : t("A quarter about the point it docks at (R)")} onClick={turn}>{t("Turn")}</Button>
              {!many && at && (info?.points.length ?? 0) > 1 && <Button data-side title={t("Docks with another of its points")} onClick={() => set(otherSide(rows, selected, infos))}>{t("Other side")}</Button>}
              {!many && rows.length > 1 && !!info?.points.length && <Button data-elsewhere aria-pressed={mode === "move"} onClick={() => (setPicked(null), setMode(mode === "move" ? "" : "move"))}>{t("Dock elsewhere")}</Button>}
              {!!info?.points.length && <Button icon={Glyph.Copy} data-copy aria-pressed={mode === "copy"} title={!many && section > 1 ? t("With what hangs at it: %1 modules", section) : undefined} onClick={() => (setPicked(null), setMode(mode === "copy" ? "" : "copy"))}>{t("Copy")}</Button>}
              <Button data-duplicate title={t("Puts the same once more beside it, without what else hangs there (Ctrl+D)")} onClick={duplicate}>{t("Duplicate")}</Button>
              {rows.length > section && (["x", "z"] as const).map((axis) => (
                <Button key={axis} data-mirror={axis} title={many ? t("Builds them once more on the other side, seen from the module they dock at") : t("Builds it with all that hangs at it once more on the other side, seen from the module it docks at")} onClick={() => mirror(axis)}>{axis === "x" ? t("Mirror left/right") : t("Mirror front/back")}</Button>
              ))}
              {!many && !!groupSlots?.slots.length && <Button data-equip aria-pressed={equipping} onClick={() => setEquipping(!equipping)}>{t("Turrets and shields")}</Button>}
            </div>
            <SpotFields at={place.at} onMove={(to) => set(movedByHand(rows, selected, { ...place, at: [to[0], to[1], to[2]] }, infos, 0, many))} />
            <AngleFields value={anglesOf(place.turn)} onChange={(a) => set(movedByHand(rows, selected, { ...place, turn: rotationOf(a) }, infos, 0, many))} />
          </div>
        ) : <p className="form-note">{rows.length ? t("Click a module to turn, move or remove it. With Ctrl you choose several.") : ""}</p>}
        <div className="station-count">{t("Modules in the station: %1", rows.length)}</div>
        {read && rows.length > 0 && !rows.some((r) => isDock(infoOf(r, infos))) && <p className="station-warning"><span className="ui-glyph" aria-hidden>{glyph(Glyph.Warning)}</span>{t("No dock: ships cannot land here.")}</p>}
        {clashes.length > 0 && <p className="station-warning" data-clashes={clashes.length} title={clashes.slice(0, 12).map(([a, b]) => `${nameOf(a)} \u2013 ${nameOf(b)}`).join("\n")}>
          <span className="ui-glyph" aria-hidden>{glyph(Glyph.Warning)}</span><EntityLink onClick={() => setSelected(keyOf(clashes[0][0]))}>{t("Modules that run into each other: %1", wrong.length)}</EntityLink></p>}
        {equipping && !many && chosen && groupSlots?.slots.length ? <div className="station-equipment">
          {alike > 1 && <Button data-equip-alike title={t("All modules of this kind get the same turrets and shields")} onClick={() => set(rows.map((r) => (macroOf(r) === chosenMacro ? { ...r, turrets: chosen.turrets, shields: chosen.shields } : r)))}>{t("The same for all %1 of this kind", alike)}</Button>}
          <EquipmentPanel saved data={groupSlots} choices={choicesOf(groupSlots, chosen)} onChange={(c) => set(rows.map((r) => (r === chosen ? withChoices(groupSlots, r, c) : r)))} />
        </div> : <VirtualList items={rows} rowHeight={kRow} label={t("Modules")} render={(r) => (
          <button type="button" className={cx("station-row", there.includes(keyOf(r)) && "station-row-on")} aria-pressed={there.includes(keyOf(r))} data-module={keyOf(r)} title={nameOf(r)} onClick={(e) => (stop(), choose(!many && keyOf(r) === selected && !e.ctrlKey ? "" : keyOf(r), e.ctrlKey || e.metaKey || e.shiftKey))}>
            <EntityIcon kind="module" icon={byMacro.get(macroOf(r))?.icon} /><span>{nameOf(r)}</span>
          </button>
        )} />}
      </div>
    </div>
    {figures && rows.length > 0 && <StationFigures figures={figures} />}
    </>
  );
}
