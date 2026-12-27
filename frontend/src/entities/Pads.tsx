// Where other ships land on this one: pads set down on the hull in the 3D view, what lies there, and the hangar that goes with them.
import { lazy, Suspense, useDeferredValue, useEffect, useMemo, useState, type ReactNode } from "react";
import { readAngles, rotationOf } from "../angles";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import type { ModelScene } from "../modelScene";
import { Button, Checkbox, cx, formatDecimal, IconButton, Picker, Select, Skeleton } from "../ui";
import { FoldHead, useFold } from "./Fold";
import { AngleFields, GoneRow, SpotFields } from "./Mounts";
import { broughtBack, goneRows, partnerOf, placed, without, type Point } from "./mountRows";
import { sameValue, textValue, type Row, type Value } from "./model";
import { baysOf, canPoint, forAll, hasOwnWays, hasSize, isOwnPad, kNewHangar, keyParts, lookOf, movedTo, padAt, padsAt, padsFor, padSizes, pointAdded, pointRemoved, slotOf, spacesOf, waysOf, withPath, withPathOf, withWays, type Pad, type PadSize, type PointKey, type Ways } from "./padRows";
import { useViewState } from "../services/viewState";
import { padHolds as inside, padTitle, usePadList } from "./usePadList";
import "../EquipmentPanel.css";
import "../characters/characters.css";

const ModelView = lazy(() => import("../ModelView"));

export interface Docks {
  value: Value;
  game?: Value;  // undefined: the mod's own ship
  hangars: Record<PadSize, { value: Value; game?: Value }>;
  small: boolean;  // a ship of size S or XS
  onChange: (rows: Value, hangars: Partial<Record<PadSize, Value>>) => void;
}

const nameOf = (r: Row) => r.name?.text ?? "";
const spot = (r: Row): [number, number, number] => [Number(r.x?.text) || 0, Number(r.y?.text) || 0, Number(r.z?.text) || 0];
const sizeName = (s: PadSize) => s.toUpperCase();
const kPadCells = ["x", "y", "z", "turn", "line", "leave", "path", "whole"];
const kNoPads: Pad[] = [];
const kRises = 0.75;  // metres: less is plating the pad covers

// what is in hand of a pad's points: the landing place, one point of it, and whether the others go along
export function useHold() {
  const [bay, setBay] = useState(-1);
  const [point, setPoint] = useState<PointKey | "">("");
  const [all, setAll] = useViewState("landingpad.all", true);
  const take = (key: PointKey) => {
    const { kind, n } = keyParts(key);
    if (kind !== "path") setBay(n);
    setPoint(kind === "bay" ? "" : key);
  };
  // the only place of a pad is always the one
  const of = (pad: Pad | undefined) => (pad && pad.bays.length === 1 ? 0 : pad?.bays[bay]?.points ? bay : -1);
  return { of, setBay: (n: number) => (setBay(n), setPoint("")), point, setPoint, all, setAll, take, let: () => (setBay(-1), setPoint("")) };
}
export type Hold = ReturnType<typeof useHold>;

export function usePads(id: string, docks: Docks | undefined, both: boolean) {
  const rows = useMemo(() => docks?.value.rows ?? [], [docks?.value]);
  const [selected, select] = useState("");
  const hold = useHold();
  const setSelected = (name: string) => (select(name), hold.let());
  const [adding, setAdding] = useState<{ size: PadSize; macro: string } | null>(null);
  const pads = usePadList(!!docks).pads ?? kNoPads;  // (without it none can be added)
  // a ship gets a hangar along with its first pad of a size, and loses one that came that way with the last
  const put = (next: Row[]) => {
    if (!docks) return;
    const hangars: Partial<Record<PadSize, Value>> = {};
    for (const s of padSizes) {
      const { value, game } = docks.hangars[s], before = hasSize(rows, s, pads), now = hasSize(next, s, pads);
      if (now && !before && !value.text) hangars[s] = textValue(kNewHangar[s]);
      if (!now && before && value.text && game && !game.text) hangars[s] = textValue("");
    }
    docks.onChange({ ...docks.value, rows: next }, hangars);
  };
  return { id, docks, rows, pads, selected, setSelected, hold, adding, setAdding, put, both, chosen: rows.find((r) => nameOf(r) === selected) };
}
export type PadState = ReturnType<typeof usePads>;

export const addedAt = (p: PadState, at: Point) => {
  const made = padsAt(p.id, p.adding!.macro, p.rows, at, p.both, p.pads, p.docks?.small);
  p.put([...p.rows, ...made]);
  p.setAdding(null);
  p.setSelected(nameOf(made[0]));
};

// how far the ship reaches into the space over each pad of one's own. Every triangle of it is looked at: not while something is dragged
function useReach(scene: ModelScene | null, rows: Row[], pads: Pad[]): ReadonlyMap<string, number> {
  const [reach, setReach] = useState<ReadonlyMap<string, number>>(new Map());
  useEffect(() => {
    const own = rows.filter((r) => isOwnPad(r) && padAt(r, pads)?.seen !== false);  // (one without a shape lies in an opening of the hull)
    if (!scene || !own.length || !pads.length) return setReach(new Map());
    const all = new Set(rows.map((r) => nameOf(r).toLowerCase()));
    const soon = setTimeout(() => setReach(new Map(own.map((r) => [nameOf(r), scene.reachesInto(all, spot(r), rotationOf(readAngles(r.turn?.text)), spacesOf(padAt(r, pads)))]))), 250);
    return () => clearTimeout(soon);
  }, [scene, rows, pads]);
  return reach;
}

const Hint = ({ children, ...rest }: { children: ReactNode }) => <p className="pad-hint" {...rest}><span className="ui-glyph" aria-hidden>{glyph(Glyph.Warning)}</span>{children}</p>;

// what pads look like: the model beside the list, as for equipment (the arrow keys run through the list faster than models load)
function PadLook({ macro, seen }: { macro: string; seen: boolean }) {
  const name = useDeferredValue(macro);
  return seen
    ? <div className="character-look"><Suspense fallback={<Skeleton />}><ModelView name={name} panel={false} /></Suspense></div>
    : <p className="form-note" data-unseen>{t("This pad has no shape of its own, in the game neither: it belongs into an opening of the hull. In the 3D view of the ship a frame shows where ships stand.")}</p>;
}
function PadPicker({ list, value, onPick, label }: { list: Pad[]; value: string; onPick: (macro: string) => void; label: string }) {
  const [open, setOpen] = useState(false);
  const now = list.find((x) => x.macro.toLowerCase() === value.toLowerCase());
  const title = (x: Pad) => `${inside(x)}, ${padTitle(x)}`;
  return (
    <>
      <Button className="equipment-pick pad-pick" data-look aria-label={label} title={value} onClick={() => setOpen(true)}><span>{now ? title(now) : value}</span>{now && !now.seen && <span className="form-note">{t("Invisible")}</span>}</Button>
      {open && <Picker<{ key: string; label: string; hint?: string; pad: Pad }> title={t("Landing pad")} placeholder={t("Search by ship")} current={now?.macro}
        entries={list.map((x) => ({ key: x.macro, label: title(x), hint: x.seen ? undefined : t("Invisible"), pad: x }))}
        preview={(e) => <PadLook macro={e.key} seen={e.pad.seen} />} onPick={(key) => (setOpen(false), onPick(key))} onCancel={() => setOpen(false)} />}
    </>
  );
}

// how ships come to a pad and leave it: the two points of a landing place, and the path between other ships that large carriers have
export function WayFields({ hold: h, pad, ways: w, put, children }: { hold: Hold; pad: Pad; ways: Ways; put: (next: Ways) => void; children?: ReactNode }) {
  const bay = h.of(pad), slot = bay < 0 ? -1 : slotOf(pad, bay), path = w.paths[slot] ?? [], several = pad.bays.length > 1;
  const line = (key: PointKey, sign: string, label: string, at: Point, move: (at: Point) => Ways, more?: ReactNode) => {
    const on = h.point === key;
    return (
      <div key={key} data-point={key}>
        <div className={cx("ship-point", on && "ship-point-on")} role="button" tabIndex={0} aria-expanded={on} onClick={() => h.setPoint(on ? "" : key)} onKeyDown={(e) => {
          if ((e.key !== "Enter" && e.key !== " ") || e.target !== e.currentTarget) return;
          e.preventDefault();
          h.setPoint(on ? "" : key);
        }}><span><span className="pad-sign" aria-hidden>{sign}</span>{label}</span><span className="form-note">{at.map((v) => formatDecimal(Math.round(v * 10) / 10)).join(" / ")}</span>{more}</div>
        {on && <SpotFields at={at} onMove={(to) => put(move(to))} />}
      </div>
    );
  };
  const moved = (key: PointKey) => (at: Point) => movedTo(w, pad, key, [at[0] + pad.bays[bay].at[0], at[1] + pad.bays[bay].at[1], at[2] + pad.bays[bay].at[2]], h.all);
  const onPath = (next: Point[]) => put(withPathOf(w, slot, next));
  return (
    <div className="pad-ways" data-ways>
      {several && <div className="mount-group">
        <Select className="model-select" data-bay value={bay < 0 ? "" : String(bay)} aria-label={t("Landing place")} onChange={(e) => h.setBay(e.target.value ? Number(e.target.value) : -1)}>
          <option value="">{t("Choose a landing place")}</option>
          {pad.bays.map((b, i) => b.points && <option key={i} value={i}>{`${t("Landing place")} ${i + 1} (${b.size.replace("dock_", "").toUpperCase()})`}</option>)}
        </Select>
        <Checkbox checked={h.all} onChange={h.setAll} label={t("For all places")} title={t("The approach and departure points of the other landing places move along.")} />
      </div>}
      {bay >= 0 && <>
        {line(`line${bay}`, "\u2193", t("Approach point"), w.bays[bay].line, moved(`line${bay}`))}
        {line(`leave${bay}`, "\u2191", t("Departure point"), w.bays[bay].leave, moved(`leave${bay}`))}
        {path.length > 0 && <span className="form-note" title={t("Flight path: ships follow the points in this order, 1 is where they come in.")}>{t("Flight path")}</span>}
        {path.map((at, i) => line(`path${slot}.${i}`, String(i + 1), i === 0 ? t("Start") : i === path.length - 1 ? t("End") : t("Point"), at, (to) => withPathOf(w, slot, path.map((x, k) => (k === i ? to : x))), <>
          <IconButton icon={Glyph.Add} label={t("Insert a point after this one")} onClick={(e) => (e.stopPropagation(), onPath(pointAdded(path, i)), h.setPoint(`path${slot}.${i + 1}`))} />
          {path.length > 2 && <IconButton icon={Glyph.Delete} label={t("Remove this point")} onClick={(e) => (e.stopPropagation(), h.setPoint(""), onPath(pointRemoved(path, i)))} />}
        </>))}
      </>}
      <div className="mount-group">
        {bay >= 0 && !path.length && <Button data-add-path onClick={() => (put(withPath(w, pad, bay)), h.setPoint(`path${slot}.0`))}>{t("Add a flight path")}</Button>}
        {path.length > 0 && !pad.paths[slot]?.length && <Button data-drop-path onClick={() => (h.setPoint(""), onPath([]))}>{t("Remove the flight path")}</Button>}
        {children}
      </div>
    </div>
  );
}
function ShipWays({ state: p, row, pad }: { state: PadState; row: Row; pad: Pad }) {
  const w = waysOf(row, pad), whole = forAll(row), own = hasOwnWays(row);
  const put = (next: Ways | null, all = whole) => p.put(withWays(p.rows, row, pad, next, all, p.both));
  return (
    <WayFields hold={p.hold} pad={pad} ways={w} put={put}>
      {own && !pad.own && <Select className="model-select" data-whole title={whole ? undefined : t("This ship has its own copy of the pad now. Other ships keep theirs as it was.")} value={whole ? "1" : ""} aria-label={t("Applies to")} onChange={(e) => put(w, e.target.value === "1")}>
        <option value="">{t("Only this ship")}</option>
        <option value="1">{t("All ships with this pad (%1)", pad.ships)}</option>
      </Select>}
      {own && <Button icon={Glyph.Reset} data-reset-ways onClick={() => (p.hold.setPoint(""), put(null, false))}>{t("As the pad has it")}</Button>}
    </WayFields>
  );
}

export function Pads({ state: p, scene, onAdd }: { state: PadState; scene: ModelScene | null; onAdd: () => void }) {
  const { docks, rows, pads, both } = p;
  const [unfolded, setUnfolded] = useFold("pads");
  const open = unfolded || !!p.selected || !!p.adding;
  const reach = useReach(open ? scene : null, rows, pads);
  const start = (size: PadSize) => p.setAdding({ size, macro: padsFor(size, pads)[0]?.macro ?? "" });
  if (!docks || (!rows.length && !pads.length)) return null;
  const gameRow = (r: Row) => docks.game?.rows?.find((g) => nameOf(g) === nameOf(r));
  const changed = (r: Row) => {
    const g = gameRow(r);
    return isOwnPad(r) || (!!g && kPadCells.some((k) => !sameValue(r[k], g[k])));
  };
  const help = [t("Other ships land here. When a pad is needed again, the game moves a landed ship into the hangar of its size."),
    t("All variants of the ship with the same hull share the spots of its own pads."),
    docks.small && t("The game's orders for docking leave out ships this small as a destination. X4Kit adds them to those orders in your mod.")].filter(Boolean).join("\n\n");
  const sizes = padSizes.filter((s) => padsFor(s, pads).length);
  // each keeps its number, whichever of the game's is taken out
  const game = docks.game?.rows, taken = goneRows(rows, game), all = [...(game ?? []).map((g) => rows.find((r) => nameOf(r) === nameOf(g)) ?? g), ...rows.filter((r) => !gameRow(r))];
  return (
    <div className="mounts" data-pads>
      <FoldHead id="pads" title={t("Landing pads")} count={rows.length} changed={taken.length > 0 || rows.some(changed)} open={open} help={help} onOpen={(to) => {
        if (!to) p.setSelected(""), p.setAdding(null);
        setUnfolded(to);
      }}>
        {!p.adding && sizes.length > 0 && <Button icon={Glyph.Add} data-add-pad onClick={() => (onAdd(), start(sizes[0]))}>{t("Add a landing pad")}</Button>}
      </FoldHead>
      {open && <>
        {p.adding && (
          <div className="mounts-add" role="group" aria-label={t("Add a landing pad")}>
            <Select className="model-select" value={p.adding.size} aria-label={t("Size")} onChange={(e) => start(e.target.value as PadSize)}>
              {sizes.map((s) => <option key={s} value={s}>{sizeName(s)}</option>)}
            </Select>
            <PadPicker list={padsFor(p.adding.size, pads)} value={p.adding.macro} label={t("Landing pad")} onPick={(macro) => p.setAdding({ ...p.adding!, macro })} />
            <span>{t("Click the spot on the hull in the 3D view.")}</span>
            <Button variant="quiet" onClick={() => p.setAdding(null)}>{t("Cancel")}</Button>
          </div>
        )}
        {pads.length > 0 && padSizes.map((s) => {
          const { value, game } = docks.hangars[s], has = hasSize(rows, s, pads);
          if (has && !value.text && rows.some((r) => isOwnPad(r) && baysOf(padAt(r, pads), s)))
            return <Hint key={s} data-no-hangar={s}><span>{t("There is no hangar for %1 ships: they can only stay on the pads.", sizeName(s))}</span><Button onClick={() => docks.onChange(docks.value, { [s]: textValue(kNewHangar[s]) })}>{t("Add a hangar")}</Button></Hint>;
          if (!has && value.text && game && (!game.text || hasSize(docks.game?.rows ?? [], s, pads))) return <Hint key={s} data-no-pad={s}>{t("There is a hangar for %1 ships but no pad of that size, so none can get in.", sizeName(s))}</Hint>;
          if (has && value.text && game && !game.text) return <p key={s} className="form-note" data-hangar={s}>{t("Hangar: %1 × %2", Number(value.text) === 0 ? "∞" : value.text, sizeName(s))}</p>;
          return null;
        })}
        <div className="mounts-lists">
          {all.map((r, i) => {
            const name = nameOf(r);
            if (taken.includes(r)) return <GoneRow key={name} name={name} label={`${t("Landing pad")} ${i + 1}`} onBack={() => p.put(broughtBack(rows, game ?? [], r, both))} />;
            const on = p.selected === name, pad = padAt(r, pads), high = reach.get(name) ?? 0;
            const toggle = () => p.setSelected(on ? "" : name);
            return (
              <div key={name} data-mount={name}>
                <div className={cx("ship-point", on && "ship-point-on", changed(r) && "mount-changed")} role="button" tabIndex={0} title={name} aria-expanded={on} onClick={toggle} onKeyDown={(e) => {
                  if ((e.key !== "Enter" && e.key !== " ") || e.target !== e.currentTarget) return;
                  e.preventDefault();  // Space would scroll
                  toggle();
                }}>
                  <span>{`${t("Landing pad")} ${i + 1}`}</span>
                  {high > kRises && <span className="ui-glyph mount-oversized" aria-hidden>{glyph(Glyph.Warning)}</span>}
                  {pad && !pad.seen && <span className="form-note" data-unseen title={t("This pad has no shape of its own, in the game neither: it belongs into an opening of the hull. In the 3D view of the ship a frame shows where ships stand.")}>{t("Invisible")}</span>}
                  <span className="form-note">{pad ? (pad.own ? `${inside(pad)}, ${padTitle(pad)}` : inside(pad)) : r.macro?.text}</span>
                  {changed(r) && !isOwnPad(r) && <IconButton icon={Glyph.Reset} label={t("As in the game")} onClick={(e) => {
                    e.stopPropagation();
                    // (moved together, back together: the twin is the one it has in the game)
                    const g = gameRow(r)!, other = both ? partnerOf(g, docks.game?.rows ?? []) : undefined, back = new Set([nameOf(r), other && nameOf(other)]);
                    p.put(rows.map((x) => (back.has(nameOf(x)) ? gameRow(x) ?? x : x)));
                  }} />}
                  <IconButton icon={Glyph.Delete} label={t("Remove this place")} disabled={!pads.length} onClick={(e) => {
                    e.stopPropagation();
                    const left = without(rows, r, both);
                    p.put(left);
                    if (p.selected && !left.some((x) => nameOf(x) === p.selected)) p.setSelected("");
                  }} />
                </div>
                {high > kRises && (
                  <Hint data-inside><span>{t("The ship reaches %1 m into the space where others land.", formatDecimal(Math.round(high * 10) / 10))}</span>
                    <Button onClick={() => {
                      const [x, y, z] = spot(r);
                      p.put(placed(rows, r, { at: [x, y + Math.ceil(high), z] }, both));
                    }}>{t("Raise the pad")}</Button></Hint>
                )}
                {on && <AngleFields value={readAngles(r.turn?.text)} onChange={(a) => p.put(placed(rows, r, { turn: a }, both))} />}
                {on && <SpotFields at={spot(r)} onMove={(at) => p.put(placed(rows, r, { at }, both))} />}
                {on && isOwnPad(r) && pads.length > 0 && (
                  <div className="mount-group">
                    <span className="form-note">{t("Looks like")}</span>
                    <PadPicker list={[...new Set(padSizes.flatMap((s) => padsFor(s, pads)))]} value={pad?.macro ?? r.macro.text} label={t("Looks like")} onPick={(macro) => (p.hold.let(), p.put(lookOf(rows, r, macro, both)))} />
                  </div>
                )}
                {on && canPoint(pad) && <ShipWays state={p} row={r} pad={pad} />}
              </div>
            );
          })}
        </div>
      </>}
    </div>
  );
}
