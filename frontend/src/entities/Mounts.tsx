// A ship's 3D view with the places its equipment hangs at: chosen in the list, a place shows which way it faces and
// where its gun can fire, and is turned in degrees.
import { lazy, Suspense, useEffect, useMemo, useRef, useState } from "react";
import { anglesOf, readAngles, rotationOf, type Angles, type Quat } from "../angles";
import { byLabel, sizeShort, slotLabels } from "../equipment";
import type { Mark, Turns } from "../modelScene";
import type { PlayValues } from "../PlayPanel";
import { request } from "../bridge";
import { plainText } from "../ui/GameText";
import { gameLanguage, t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { Button, Checkbox, cx, formatDecimal, IconButton, NumberField, Select, Skeleton } from "../ui";
import { fittedAsOne, alignedWith, broughtBack, canGo, goneRows, groupsFor, without, isOwnPlace, kOwnPlace, grouped, likePlaces, membersOf, mountKind, mountSize, needsGroup, offersFor, oversized, partnerOf, placed, placedTogether, placesAt, sizesFor, takes, taking, type Gear, type MountKind, type Offer, type Point } from "./mountRows";
import { FoldHead, useFold } from "./Fold";
import { Motions, useMotions } from "./Motions";
import { addedAt, Pads, usePads, type Docks } from "./Pads";
import { canPoint, flightsOf, forAll, isOwnPad, movedPoint, padAt, pointAt, pointName, spotsOn, withWays, type PointKey } from "./padRows";
import { sameValue, textValue, type Row, type Value } from "./model";
import "../ships/ships.css";

const ModelView = lazy(() => import("../ModelView"));

const kinds: MountKind[] = ["turret", "weapon", "engine", "shield"];
const kindLabel = (k: MountKind) => ({ turret: t("Turrets"), weapon: t("Weapons"), engine: t("Engines"), shield: t("Shields") })[k];
const nameOf = (r: Row) => r.name?.text ?? "";
const number = (v: Value | undefined) => Number(v?.text) || 0;
const shown = (r: Row) => readAngles(r.turn?.text).map((v) => `${formatDecimal(v)}\u00B0`).join(" / ");
const turnsOf = (rows: Row[]): Turns => new Map(rows.map((r) => [nameOf(r).toLowerCase(), { at: placeOf(r), turn: rotationOf(readAngles(r.turn?.text)) }]));
const kStand = ["x", "y", "z", "turn"] as const;  // where a place is and how it faces
const kNone: ReadonlySet<string> = new Set();
const kStraight: Quat = [0, 0, 0, 1];
const placeOf = (r: Row): [number, number, number] => [number(r.x), number(r.y), number(r.z)];

export function AngleFields({ value, onChange }: { value: Angles; onChange: (next: Angles) => void }) {
  const label = [t("Turn (left/right)"), t("Tilt (up/down)"), t("Roll (own axis)")];
  const help = [t("Sideways; to the right is positive."), t("Up is positive, down negative."), t("About its own axis: 180 hangs upside down.")];
  return (
    <div className="mount-angles">
      {label.map((l, i) => (
        <label key={l} title={help[i]}>
          <span className="form-note">{l}</span>
          <NumberField value={value[i]} min={-360} max={360} digits={2} step={5} ariaLabel={l} onCommit={(v) => onChange(value.map((old, k) => (k === i ? v : old)) as Angles)} />
          <span className="form-unit">{"\u00B0"}</span>
        </label>
      ))}
    </div>
  );
}

// where a place is
export function SpotFields({ at, onMove }: { at: Point; onMove: (at: Point) => void }) {
  return (
    <div className="mount-angles">
      {[t("To the right"), t("Height"), t("To the front")].map((label, i) => (
        <label key={label}>
          <span className="form-note">{label}</span>
          <NumberField value={at[i]} min={-100000} max={100000} digits={2} step={0.5} ariaLabel={label} onCommit={(v) => onMove([i === 0 ? v : at[0], i === 1 ? v : at[1], i === 2 ? v : at[2]])} />
          <span className="form-unit">{t("m")}</span>
        </label>
      ))}
    </div>
  );
}

// a place of one's own: what it takes, and what it is fitted together with
function PlaceFields({ row, rows, labels, gear, onTake, onGroup }: { row: Row; rows: Row[]; labels: Map<string, string>; gear: Gear[]; onTake: (tags: string) => void; onGroup: (group: string) => void }) {
  const group = row.group?.text.trim() ?? "", joins = groupsFor(row, rows);
  const members = (g: string) => membersOf(g, rows, row).sort((a, b) => kinds.indexOf(mountKind(a) as MountKind) - kinds.indexOf(mountKind(b) as MountKind)).map((r) => labels.get(nameOf(r)) ?? nameOf(r));
  const alone = !members(group).length;
  // what it takes, told by what fits: the words themselves say nothing to anybody
  const key = (o: Offer) => o.gear.map((g) => g.macro).join(), kind = mountKind(row);
  const offers = useMemo(() => (kind ? offersFor(kind, mountSize(row), gear) : { all: null, guns: null, each: [] }), [kind, row.tags?.text, gear]);
  const now: Offer = { tags: row.tags?.text ?? "", gear: takes(row.tags?.text ?? "", gear) };
  const more = offers.guns && !offers.each.some((o) => key(o) === key(offers.guns!)) ? [offers.guns] : [], asOne = fittedAsOne(rows);
  const choices = [...offers.each, ...more, ...(offers.all && !offers.each.some((o) => key(o) === key(offers.all!)) ? [offers.all] : [])];
  if (!choices.some((o) => key(o) === key(now))) choices.unshift(now);
  const told = (o: Offer) => {
    const names = [...new Set(o.gear.map((g) => g.name || g.macro))];
    if (!names.length) return t("nothing on sale");
    if (offers.all && key(o) === key(offers.all)) return t("everything of this size (%1)", names.length);
    if (offers.guns && key(o) === key(offers.guns)) return t("all guns, no launchers (%1)", names.length);
    return names.length > 2 ? t("%1 and %2 more", names.slice(0, 2).join(", "), names.length - 2) : names.join(", ");
  };
  return (
    <>
      {gear.length > 0 && (
        <label className="mount-group" title={t("Which equipment the ship menu offers for this place.")}>
          <span className="form-note">{t("What fits here")}</span>
          <Select className="model-select" data-takes value={key(now)} aria-label={t("What fits here")} onChange={(e) => onTake(choices.find((o) => key(o) === e.target.value)!.tags)}>
            {choices.map((o) => ({ o, name: told(o) })).sort((a, b) => Number(b.o === offers.all) - Number(a.o === offers.all) || Number(b.o === offers.guns) - Number(a.o === offers.guns) || a.name.localeCompare(b.name)).map(({ o, name }) => <option key={key(o)} value={key(o)}>{name}</option>)}
          </Select>
        </label>
      )}
      {asOne.length > 1 && asOne.includes(row) && (
        <p className="form-note mount-as-one" data-as-one>{t("In the game these %1 places get the same weapon, because all of them take missile launchers. For different weapons choose guns only at the others.", asOne.length)}</p>
      )}
      {needsGroup(row, rows) && (
        <label className="mount-group" title={t("On large ships the game takes the places of a group together: turrets of a group get the same equipment, and a medium shield belongs to the turrets or engines in its group.")}>
          <span className="form-note">{t("Same group as")}</span>
          <Select className="model-select" value={alone ? "" : group} aria-label={t("Same group as")} onChange={(e) => onGroup(e.target.value)}>
            <option value="">{t("nothing, on its own")}</option>
            {joins.map((g) => <option key={g} value={g}>{members(g).slice(0, 3).join(", ") + (members(g).length > 3 ? " \u2026" : "")}</option>)}
          </Select>
        </label>
      )}
    </>
  );
}

// a place of the game's that was taken out
export const GoneRow = ({ name, label, onBack }: { name: string; label: string; onBack: () => void }) => (
  <div className="ship-point mount-gone" data-gone={name} title={name}>
    <span>{label}</span>
    <span className="form-note">{t("taken out")}</span>
    <IconButton icon={Glyph.Undo} label={t("Put back")} onClick={onBack} />
  </div>
);

// a place or a size made for larger ships: said, never forbidden
const TooLarge = ({ size }: { size: string }) => (
  <span className="mount-oversized" data-oversized title={t("Size %1 is made for larger ships: on this one the model may stand out far. You can add it all the same.", sizeShort(size))}>
    <span className="ui-glyph" aria-hidden>{glyph(Glyph.Warning)}</span>{t("may be too large")}
  </span>
);

export function ShipView({ id, macro, group, value, game, onChange, play, motions, docks }: {
  id: string;
  macro: string;
  group?: string;  // the ship's size, "Large (L)"
  value: Value;
  game?: Value;  // undefined: the mod's own ship
  onChange: (v: Value) => void;
  play?: PlayValues | null;
  motions?: { value: Value; game?: Value; onChange: (v: Value) => void };  // the movements of its parts
  docks?: Docks;  // its landing pads
}) {
  const moving = useMotions(id, motions?.value);
  const rows = useMemo(() => value.rows ?? [], [value]);
  const [selected, setSelected] = useState("");
  const [also, setAlso] = useState(kNone);  // chosen along with it: they turn together
  const select = (name: string, more = false) => {
    if (name) pads.setSelected("");  // one pair of grips
    if (!more || !selected) return void (setSelected(name), setAlso(kNone));
    const next = new Set(also);
    if (name !== selected) {
      if (!next.delete(name)) next.add(name);
    } else {  // the one in hand leaves, the next takes its part
      const [first = ""] = next;
      next.delete(first);
      setSelected(first);
    }
    setAlso(next);
  };
  const [both, setBoth] = useState(true);
  const [gear, setGear] = useState<Gear[]>([]);
  useEffect(() => {
    let live = true;
    request<Gear[]>("model.equipment", { lang: gameLanguage() }).then((g) => live && setGear(g.map((x) => ({ ...x, name: plainText(x.name) }))), () => {});  // (without it a place is made as the game's are)
    return () => {
      live = false;
    };
  }, [macro]);
  const taken = useMemo(() => goneRows(rows, game?.rows), [rows, game]);  // (they keep their names, and the others theirs)
  const labels = slotLabels([...rows, ...taken].map((r) => ({ name: nameOf(r), kind: mountKind(r), size: mountSize(r) })));
  const groups = kinds.map((k) => [k, byLabel([...rows, ...taken].filter((r) => mountKind(r) === k).map((row) => ({ name: nameOf(row), row })), labels)] as const).filter(([, l]) => l.length);
  const pads = usePads(id, docks, both);
  const padRows = pads.rows, pad = pads.chosen;
  const gone = useMemo(() => new Set([...taken, ...goneRows(padRows, docks?.game?.rows)].map((r) => nameOf(r).toLowerCase())), [taken, padRows, docks?.game]);
  const turns = useMemo(() => turnsOf([...rows, ...padRows]), [rows, padRows]);
  const chosen = rows.find((r) => nameOf(r) === selected);
  // the view shows them as they are here, saved or not
  const places = useMemo(() => [...rows.filter(isOwnPlace), ...padRows.filter(isOwnPad)].map((r) => ({ name: nameOf(r), tags: isOwnPad(r) ? "dockarea" : (r.tags?.text ?? ""), group: r.group?.text ?? "", at: placeOf(r), turn: rotationOf(readAngles(r.turn?.text)) })), [rows, padRows]);
  const lying = JSON.stringify(padRows.filter(isOwnPad).map((r) => [nameOf(r), r.macro?.text ?? ""]));
  const onPads = useMemo(() => Object.fromEntries(JSON.parse(lying) as [string, string][]), [lying]);  // (moving one reads nothing again)
  // "Add a place": the next click on the hull puts it there
  const [unfolded, setUnfolded] = useFold("mounts");
  const shownPlaces = unfolded || !!selected;  // one chosen in the 3D view shows its fields
  const [adding, setAdding] = useState<{ kind: MountKind; size: string } | null>(null);
  const latest = useRef({ rows, value, both, gear, onChange, pads });
  latest.current = { rows, value, both, gear, onChange, pads };
  const padSpot = useMemo(() => pads.adding && ((at: Point) => addedAt(latest.current.pads, at)), [pads.adding]);
  const onSpot = useMemo(() => adding && ((at: Point, normal: Point) => {
    const now = latest.current, made = placesAt(adding.kind, adding.size, now.rows, { at, normal }, now.both, now.gear);
    now.onChange({ ...now.value, rows: [...now.rows, ...made] });
    setAdding(null);
    setSelected(nameOf(made[0]));
    setAlso(kNone);
  }), [adding]);
  // a new place stands at the end of its list, which scrolls
  const list = useRef<HTMLDivElement>(null);
  useEffect(() => {
    if (selected.startsWith(kOwnPlace)) list.current?.querySelector(`[data-mount="${CSS.escape(selected)}"]`)?.scrollIntoView({ block: "nearest" });
  }, [selected]);
  const add = (kind: MountKind, size?: string) => {
    pads.setAdding(null);
    const sizes = sizesFor(kind, rows, gear);
    setAdding({ kind, size: size ?? (sizes.find((s) => rows.some((r) => mountKind(r) === kind && mountSize(r) === s)) ?? sizes[0] ?? "medium") });
  };
  const tooLarge = (kind: MountKind | "", size: string) => !!kind && oversized(kind, size, rows, group);
  const possible = kinds.filter((k) => sizesFor(k, rows, gear).length);
  const drop = (r: Row) => {
    const left = without(rows, r, both);
    onChange({ ...value, rows: left });
    if (selected && !left.some((x) => nameOf(x) === selected)) select("");
    else setAlso(new Set([...also].filter((n) => left.some((x) => nameOf(x) === n))));
  };
  const held = pad ?? chosen;
  const padLook = useMemo(() => (pad ? padAt(pad, pads.pads) : undefined), [pad, pads.pads]);
  const wayed = canPoint(padLook) ? padLook : undefined;
  const bay = pads.hold.of(wayed);
  const spots = useMemo(() => (pad && wayed ? spotsOn(pad, wayed, bay).map((s) => ({ ...s, name: pointName(nameOf(pad), s.key) })) : []), [pad, wayed, bay]);
  const spotHeld = spots.find((s) => s.key === pads.hold.point);
  const waysFor = (list: Row[]) => list.flatMap((r) => {
    const look = padAt(r, pads.pads), on = nameOf(r) === pads.selected;
    return look && (on || isOwnPad(r)) ? flightsOf(r, look, on, on ? bay : -1) : [];
  });
  const flights = useMemo(() => waysFor(padRows), [padRows, pads.pads, pads.selected, bay]);  // eslint-disable-line react-hooks/exhaustive-deps
  const movedSpot = (key: PointKey, at: Point) => withWays(padRows, pad!, wayed!, movedPoint(pad!, wayed!, key, at, pads.hold.all), forAll(pad!), both);
  const mount = useMemo(() => (spotHeld ? { name: spotHeld.name, at: spotHeld.at as [number, number, number], turn: kStraight, still: true } : held ? { name: nameOf(held), at: placeOf(held), turn: rotationOf(readAngles(held.turn?.text)) } : null), [held, spotHeld]);
  // one's own places always, the game's of the same kind once one is chosen
  const marks = useMemo<Mark[]>(() => [...padRows.filter((r) => (r !== pad || spotHeld) && (pad || isOwnPad(r))), ...rows.filter((r) => nameOf(r) !== selected && (isOwnPlace(r) || (chosen && mountKind(r) === mountKind(chosen))))]
    .map((r): Mark => ({ name: nameOf(r), at: placeOf(r), on: also.has(nameOf(r)) })).concat(spots.filter((s) => s !== spotHeld).map(({ name, at, label }) => ({ name, at: at as [number, number, number], label }))), [rows, selected, chosen, also, padRows, pad, spots, spotHeld]);
  const isPad = (name: string) => padRows.some((r) => nameOf(r) === name);
  const choose = (name: string, more: boolean) => (pointAt(name) ? pads.hold.take(pointAt(name)![1]) : isPad(name) ? (select(""), pads.setSelected(name)) : select(name, more));
  const movedPad = (name: string, to: { at?: Point; turn?: Quat }) => placed(padRows, padRows.find((r) => nameOf(r) === name)!, { at: to.at, turn: to.turn && anglesOf(to.turn) }, both);
  const like = chosen ? likePlaces(rows, chosen) : [];
  const gameRow = (r: Row) => game?.rows?.find((g) => nameOf(g) === nameOf(r));
  const changed = (r: Row) => {
    const g = gameRow(r);
    return isOwnPlace(r) || (!!g && kStand.some((k) => !sameValue(r[k], g[k])));
  };
  // the twin of a place that was moved alone is the one it has in the game
  const twinOf = (r: Row) => {
    const g = gameRow(r), other = partnerOf(r, rows) ?? (g && partnerOf(g, game?.rows ?? []));
    return other && rows.find((x) => nameOf(x) === nameOf(other));
  };
  const turn = (a: Angles) => {
    if (chosen) onChange({ ...value, rows: placedTogether(rows, chosen, also, { turn: a }, both) });
  };
  const gripped = (name: string, to: { at?: Point; turn?: Quat }) => {
    const row = rows.find((r) => nameOf(r) === name);
    return row ? placedTogether(rows, row, also, { at: to.at, turn: to.turn && anglesOf(to.turn) }, both) : rows;
  };
  const reset = (r: Row) => {
    const to = new Map([r, both ? twinOf(r) : undefined].flatMap((x) => (x && !isOwnPlace(x) && gameRow(x) ? [[x, gameRow(x)!] as const] : [])));
    onChange({ ...value, rows: rows.map((x) => (to.has(x) ? { ...x, ...Object.fromEntries(kStand.map((k) => [k, to.get(x)![k] ?? textValue(k === "turn" ? "0 0 0" : "")])) } : x)) });
  };
  return (
    <>
      <div className="entity-model entity-model-ship"><Suspense fallback={<Skeleton />}><ModelView name={macro} panel={false} mount={mount} turns={turns} gone={gone} play={play} onScene={moving.onScene} onSpot={padSpot ?? onSpot} places={places} pads={onPads} marks={marks} flights={flights} onChoose={choose}
        onPlace={(name, to) => (pointAt(name) ? to.at && pads.put(movedSpot(pointAt(name)![1], to.at)) : isPad(name) ? pads.put(movedPad(name, to)) : onChange({ ...value, rows: gripped(name, to) }))} onDragged={(name, to) => {
          const key = pointAt(name)?.[1], next = key ? (to.at ? movedSpot(key, to.at) : padRows) : isPad(name) ? movedPad(name, to) : null;
          if (next) moving.scene?.setFlights(waysFor(next));  // (the lines go along)
          return turnsOf(next ? [...rows, ...next] : [...gripped(name, to), ...padRows]);
        }} /></Suspense></div>
      {motions && <Motions {...motions} scene={moving.scene} error={moving.error} />}
      <div className="mounts-side">
      {groups.length > 0 && (
        <div className="mounts">
          <FoldHead id="mounts" title={t("Places for equipment")} count={rows.length} changed={taken.length > 0 || rows.some(changed)} open={shownPlaces} onOpen={(to) => {
            if (!to) select(""), setAdding(null);  // (the gizmo of a place nobody sees would stay)
            setUnfolded(to);
          }}>
            <Checkbox checked={both} onChange={setBoth} label={t("Mirror")} title={t("What you move, turn or remove here happens on the other side of the ship too, mirrored.")} />
            {!adding && <Button icon={Glyph.Add} data-add-place onClick={() => add("turret")}>{t("Add a place")}</Button>}
          </FoldHead>
          {shownPlaces && <>
          {adding && (
            <div className="mounts-add" role="group" aria-label={t("Add a place")}>
              <Select className="model-select" value={adding.kind} aria-label={t("Kind")} onChange={(e) => add(e.target.value as MountKind)}>
                {possible.map((k) => <option key={k} value={k}>{kindLabel(k)}</option>)}
              </Select>
              <Select className="model-select" value={adding.size} aria-label={t("Size")} onChange={(e) => add(adding.kind, e.target.value)}>
                {[false, true].map((big) => {
                  const list = sizesFor(adding.kind, rows, gear).filter((s) => tooLarge(adding.kind, s) === big).map((s) => <option key={s} value={s}>{sizeShort(s)}</option>);
                  return list.length > 0 && <optgroup key={String(big)} label={big ? t("Larger than the ship") : t("Fits the size of the ship")}>{list}</optgroup>;
                })}
              </Select>
              {tooLarge(adding.kind, adding.size) && <TooLarge size={adding.size} />}
              <span>{t("Click the spot on the hull in the 3D view.")}</span>
              <Button variant="quiet" onClick={() => setAdding(null)}>{t("Cancel")}</Button>
            </div>
          )}
          <p className="form-note">{t("Choose a place to see which way it faces and where its gun can fire. All variants of the ship with the same hull share these places.")}</p>
          {chosen && like.length > 1 && (
            <div className="mounts-add" data-together>
              {also.size > 0 && <span>{t("Places chosen: %1", also.size + 1)}</span>}
              {like.some((r) => r !== chosen && !also.has(nameOf(r))) && <Button data-choose-like onClick={() => setAlso(new Set([...also, ...like.filter((r) => r !== chosen).map(nameOf)]))}>{t("Choose all of this kind (%1)", like.length)}</Button>}
              {also.size > 0 && <Button data-align onClick={() => onChange({ ...value, rows: alignedWith(rows, chosen, also, both) })}>{t("Point all the same way")}</Button>}
              {also.size > 0 && <Button variant="quiet" onClick={() => setAlso(kNone)}>{t("Only this one")}</Button>}
              <span className="form-note">{t("Ctrl+click chooses more places, here or in the 3D view. They turn together, each about its own middle.")}</span>
            </div>
          )}
          <div className="mounts-lists" ref={list}>
            {groups.map(([k, list]) => (
              <div key={k} className="ship-point-group">
                <div className="ship-point-kind"><span className="ship-dot" data-kind={k} />{kindLabel(k)}</div>
                {list.map(({ name, row: r }) => {
                  if (taken.includes(r)) return <GoneRow key={name} name={name} label={labels.get(name) ?? name} onBack={() => onChange({ ...value, rows: broughtBack(rows, game?.rows ?? [], r, both) })} />;
                  const on = selected === name;
                  const toggle = (e: { ctrlKey: boolean; metaKey: boolean; shiftKey: boolean }) => (e.ctrlKey || e.metaKey || e.shiftKey ? select(name, true) : select(on ? "" : name));
                  return (
                    <div key={name} data-mount={name}>
                      <div className={cx("ship-point", (on || also.has(name)) && "ship-point-on", changed(r) && "mount-changed")} role="button" tabIndex={0} title={[name, r.group?.text].filter(Boolean).join("\n")}
                        aria-expanded={on} onClick={toggle} onKeyDown={(e) => {
                          if ((e.key !== "Enter" && e.key !== " ") || e.target !== e.currentTarget) return;
                          e.preventDefault();  // Space would scroll
                          toggle(e);
                        }}>
                        <span>{labels.get(name)}</span>
                        {isOwnPlace(r) && tooLarge(mountKind(r), mountSize(r)) && <TooLarge size={mountSize(r)} />}
                        <span className="form-note">{shown(r)}</span>
                        {changed(r) && !isOwnPlace(r) && (
                          <IconButton icon={Glyph.Reset} label={t("As in the game")} onClick={(e) => {
                            e.stopPropagation();
                            reset(r);
                          }} />
                        )}
                        <IconButton icon={Glyph.Delete} label={canGo(r, rows, both) ? t("Remove this place") : t("A ship needs a place for an engine: without one it cannot fly.")} disabled={!canGo(r, rows, both)} onClick={(e) => {
                          e.stopPropagation();
                          drop(r);
                        }} />
                      </div>
                      {on && <AngleFields value={readAngles(r.turn?.text)} onChange={turn} />}
                      {on && <SpotFields at={placeOf(r)} onMove={(at) => onChange({ ...value, rows: placedTogether(rows, r, also, { at }, both) })} />}
                      {on && isOwnPlace(r) && <PlaceFields row={r} rows={rows} labels={labels} gear={gear} onTake={(tags) => onChange({ ...value, rows: taking(rows, r, tags, both) })} onGroup={(g) => onChange({ ...value, rows: grouped(rows, r, g, both) })} />}
                    </div>
                  );
                })}
              </div>
            ))}
          </div>
          </>}
        </div>
      )}
      <Pads state={pads} scene={moving.scene} onAdd={() => (select(""), setAdding(null))} />
      </div>
    </>
  );
}
