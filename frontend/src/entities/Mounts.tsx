// A ship's 3D view with the places its equipment hangs at: chosen in the list, a place shows which way it faces and
// where its gun can fire, and is turned in degrees.
import { lazy, Suspense, useEffect, useMemo, useRef, useState } from "react";
import { anglesOf, readAngles, rotationOf, type Angles, type Quat } from "../angles";
import { byLabel, sizeShort, slotLabels } from "../equipment";
import type { Turns } from "../modelScene";
import type { PlayValues } from "../PlayPanel";
import { request } from "../bridge";
import { plainText } from "../ui/GameText";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { Button, Checkbox, cx, formatDecimal, IconButton, NumberField, Select, Skeleton } from "../ui";
import { freshGroup, groupsFor, isOwnPlace, kOwnPlace, mountKind, mountSize, needsGroup, offersFor, partnerOf, placed, placesAt, sizesFor, takes, taking, type Gear, type MountKind, type Offer, type Point } from "./mountRows";
import { sameValue, textValue, type Row, type Value } from "./model";
import "../ships/ships.css";

const ModelView = lazy(() => import("../ModelView"));

const kinds: MountKind[] = ["turret", "weapon", "engine", "shield"];
const kindLabel = (k: MountKind) => ({ turret: t("Turrets"), weapon: t("Weapons"), engine: t("Engines"), shield: t("Shields") })[k];
const nameOf = (r: Row) => r.name?.text ?? "";
const number = (v: Value | undefined) => Number(v?.text) || 0;
const shown = (r: Row) => readAngles(r.turn?.text).map((v) => `${formatDecimal(v)}\u00B0`).join(" / ");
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

// a place of one's own: where it is, and what it is fitted together with
function PlaceFields({ row, rows, labels, gear, onMove, onTake, onChange }: { row: Row; rows: Row[]; labels: Map<string, string>; gear: Gear[]; onMove: (at: Point) => void; onTake: (tags: string) => void; onChange: (next: Row) => void }) {
  const group = row.group?.text.trim() ?? "", joins = groupsFor(row, rows);
  const members = (g: string) => rows.filter((r) => r !== row && (r.group?.text ?? "").split(/\s+/).includes(g) && mountKind(r) === mountKind(row)).map((r) => labels.get(nameOf(r)) ?? nameOf(r));
  const alone = !members(group).length;
  // what it takes, told by what fits: the words themselves say nothing to anybody
  const key = (o: Offer) => o.gear.map((g) => g.macro).join(), kind = mountKind(row);
  const offers = useMemo(() => (kind ? offersFor(kind, mountSize(row), gear) : { all: null, each: [] }), [kind, row.tags?.text, gear]);
  const now: Offer = { tags: row.tags?.text ?? "", gear: takes(row.tags?.text ?? "", gear) };
  const choices = [...offers.each, ...(offers.all && !offers.each.some((o) => key(o) === key(offers.all!)) ? [offers.all] : [])];
  if (!choices.some((o) => key(o) === key(now))) choices.unshift(now);
  const told = (o: Offer) => {
    const names = [...new Set(o.gear.map((g) => g.name || g.macro))];
    if (!names.length) return t("nothing on sale");
    if (offers.all && key(o) === key(offers.all)) return t("everything of this size (%1)", names.length);
    return names.length > 2 ? t("%1 and %2 more", names.slice(0, 2).join(", "), names.length - 2) : names.join(", ");
  };
  return (
    <>
      <div className="mount-angles">
        {([["x", t("To the right")], ["y", t("Height")], ["z", t("To the front")]] as const).map(([axis, label]) => (
          <label key={axis}>
            <span className="form-note">{label}</span>
            <NumberField value={number(row[axis])} min={-100000} max={100000} digits={2} step={0.5} ariaLabel={label} onCommit={(v) => onMove(placeOf({ ...row, [axis]: textValue(String(v)) }))} />
            <span className="form-unit">{t("m")}</span>
          </label>
        ))}
      </div>
      {gear.length > 0 && (
        <label className="mount-group" title={t("Which equipment the ship menu offers for this place.")}>
          <span className="form-note">{t("What fits here")}</span>
          <Select className="model-select" data-takes value={key(now)} aria-label={t("What fits here")} onChange={(e) => onTake(choices.find((o) => key(o) === e.target.value)!.tags)}>
            {choices.map((o) => ({ o, name: told(o) })).sort((a, b) => Number(b.o === offers.all) - Number(a.o === offers.all) || a.name.localeCompare(b.name)).map(({ o, name }) => <option key={key(o)} value={key(o)}>{name}</option>)}
          </Select>
        </label>
      )}
      {needsGroup(row, rows) && (
        <label className="mount-group" title={t("On large ships the game fits the places of a group together: all get the same equipment.")}>
          <span className="form-note">{t("Fitted together with")}</span>
          <Select className="model-select" value={alone ? "" : group} aria-label={t("Fitted together with")} onChange={(e) => onChange({ ...row, group: textValue(e.target.value || freshGroup(rows)) })}>
            <option value="">{t("nothing, on its own")}</option>
            {joins.map((g) => <option key={g} value={g}>{members(g).slice(0, 3).join(", ") + (members(g).length > 3 ? " \u2026" : "")}</option>)}
          </Select>
        </label>
      )}
    </>
  );
}

export function ShipView({ macro, value, game, onChange, play }: {
  macro: string;
  value: Value;
  game?: Value;  // undefined: the mod's own ship
  onChange: (v: Value) => void;
  play?: PlayValues | null;
}) {
  const rows = useMemo(() => value.rows ?? [], [value]);
  const [selected, setSelected] = useState("");
  const [both, setBoth] = useState(true);
  const [gear, setGear] = useState<Gear[]>([]);
  useEffect(() => {
    let live = true;
    request<Gear[]>("model.equipment", { lang: document.documentElement.lang === "de" ? 49 : 44 }).then((g) => live && setGear(g.map((x) => ({ ...x, name: plainText(x.name) }))), () => {});  // (without it a place is made as the game's are)
    return () => {
      live = false;
    };
  }, [macro]);
  const labels = slotLabels(rows.map((r) => ({ name: nameOf(r), kind: mountKind(r), size: mountSize(r) })));
  const groups = kinds.map((k) => [k, byLabel(rows.filter((r) => mountKind(r) === k).map((row) => ({ name: nameOf(row), row })), labels)] as const).filter(([, l]) => l.length);
  const turns = useMemo<Turns>(() => new Map(rows.map((r) => [nameOf(r).toLowerCase(), { at: placeOf(r), turn: rotationOf(readAngles(r.turn?.text)) }])), [rows]);
  const chosen = rows.find((r) => nameOf(r) === selected);
  // the view shows them as they are here, saved or not
  const places = useMemo(() => rows.filter(isOwnPlace).map((r) => ({ name: nameOf(r), tags: r.tags?.text ?? "", group: r.group?.text ?? "", at: placeOf(r), turn: rotationOf(readAngles(r.turn?.text)) })), [rows]);
  // "Add a place": the next click on the hull puts it there
  const [adding, setAdding] = useState<{ kind: MountKind; size: string } | null>(null);
  const latest = useRef({ rows, value, both, gear, onChange });
  latest.current = { rows, value, both, gear, onChange };
  const onSpot = useMemo(() => adding && ((at: Point, normal: Point) => {
    const now = latest.current, made = placesAt(adding.kind, adding.size, now.rows, { at, normal }, now.both, now.gear);
    now.onChange({ ...now.value, rows: [...now.rows, ...made] });
    setAdding(null);
    setSelected(nameOf(made[0]));
  }), [adding]);
  // a new place stands at the end of its list, which scrolls
  const list = useRef<HTMLDivElement>(null);
  useEffect(() => {
    if (selected.startsWith(kOwnPlace)) list.current?.querySelector(`[data-mount="${CSS.escape(selected)}"]`)?.scrollIntoView({ block: "nearest" });
  }, [selected]);
  const add = (kind: MountKind, size?: string) => {
    const sizes = sizesFor(kind, rows, gear);
    setAdding({ kind, size: size ?? (sizes.find((s) => rows.some((r) => mountKind(r) === kind && mountSize(r) === s)) ?? sizes[0] ?? "medium") });
  };
  const possible = kinds.filter((k) => sizesFor(k, rows, gear).length);
  const replace = (r: Row, next: Row) => onChange({ ...value, rows: rows.map((x) => (x === r ? next : x)) });
  const drop = (r: Row) => {
    onChange({ ...value, rows: rows.filter((x) => x !== r) });
    if (selected === nameOf(r)) setSelected("");
  };
  const mount = useMemo(() => (chosen ? { name: nameOf(chosen), at: placeOf(chosen), turn: rotationOf(readAngles(chosen.turn?.text)) } : null), [chosen]);
  const gameRow = (r: Row) => game?.rows?.find((g) => nameOf(g) === nameOf(r));
  const changed = (r: Row) => {
    const g = gameRow(r);
    return isOwnPlace(r) || (!!g && !sameValue(r.turn, g.turn));
  };
  const set = (to: Map<string, string>) => onChange({ ...value, rows: rows.map((r) => (to.has(nameOf(r)) ? { ...r, turn: textValue(to.get(nameOf(r))!) } : r)) });
  const turn = (a: Angles) => {
    if (chosen) onChange({ ...value, rows: placed(rows, chosen, { turn: a }, both) });
  };
  const grip = (name: string, to: { at?: Point; turn?: Quat }) => {
    const row = rows.find((r) => nameOf(r) === name);
    if (row) onChange({ ...value, rows: placed(rows, row, { at: to.at, turn: to.turn && anglesOf(to.turn) }, both) });
  };
  const reset = (r: Row) => {
    const to = new Map<string, string>();
    for (const x of [r, both ? partnerOf(r, rows) : undefined]) if (x) to.set(nameOf(x), gameRow(x)?.turn?.text ?? "0 0 0");
    set(to);
  };
  return (
    <>
      <div className="entity-model entity-model-ship"><Suspense fallback={<Skeleton />}><ModelView name={macro} panel={false} mount={mount} turns={turns} play={play} onSpot={onSpot} places={places} onPlace={grip} onChoose={setSelected} /></Suspense></div>
      {groups.length > 0 && (
        <div className="mounts">
          <div className="mounts-head">
            <span>{t("Places for equipment")}</span>
            <Checkbox checked={both} onChange={setBoth} label={t("Both sides together")} />
            {!adding && <Button icon={Glyph.Add} data-add-place onClick={() => add("turret")}>{t("Add a place")}</Button>}
          </div>
          {adding && (
            <div className="mounts-add" role="group" aria-label={t("Add a place")}>
              <Select className="model-select" value={adding.kind} aria-label={t("Kind")} onChange={(e) => add(e.target.value as MountKind)}>
                {possible.map((k) => <option key={k} value={k}>{kindLabel(k)}</option>)}
              </Select>
              <Select className="model-select" value={adding.size} aria-label={t("Size")} onChange={(e) => add(adding.kind, e.target.value)}>
                {sizesFor(adding.kind, rows, gear).map((s) => <option key={s} value={s}>{sizeShort(s)}</option>)}
              </Select>
              <span>{t("Click the spot on the hull in the 3D view.")}</span>
              <Button variant="quiet" onClick={() => setAdding(null)}>{t("Cancel")}</Button>
            </div>
          )}
          <p className="form-note">{t("Choose a place to see which way it faces and where its gun can fire. All variants of the ship with the same hull share these places.")}</p>
          <div className="mounts-lists" ref={list}>
            {groups.map(([k, list]) => (
              <div key={k} className="ship-point-group">
                <div className="ship-point-kind"><span className="ship-dot" data-kind={k} />{kindLabel(k)}</div>
                {list.map(({ name, row: r }) => {
                  const on = selected === name;
                  const toggle = () => setSelected(on ? "" : name);
                  return (
                    <div key={name} data-mount={name}>
                      <div className={cx("ship-point", on && "ship-point-on", changed(r) && "mount-changed")} role="button" tabIndex={0} title={[name, r.group?.text].filter(Boolean).join("\n")}
                        aria-expanded={on} onClick={toggle} onKeyDown={(e) => {
                          if ((e.key !== "Enter" && e.key !== " ") || e.target !== e.currentTarget) return;
                          e.preventDefault();  // Space would scroll
                          toggle();
                        }}>
                        <span>{labels.get(name)}</span>
                        <span className="form-note">{shown(r)}</span>
                        {isOwnPlace(r) && (
                          <IconButton icon={Glyph.Delete} label={t("Remove this place")} onClick={(e) => {
                            e.stopPropagation();
                            drop(r);
                          }} />
                        )}
                        {changed(r) && !isOwnPlace(r) && (
                          <IconButton icon={Glyph.Reset} label={t("Back to the game's value: %1", shown(gameRow(r)!))} onClick={(e) => {
                            e.stopPropagation();
                            reset(r);
                          }} />
                        )}
                      </div>
                      {on && <AngleFields value={readAngles(r.turn?.text)} onChange={turn} />}
                      {on && isOwnPlace(r) && <PlaceFields row={r} rows={rows} labels={labels} gear={gear} onTake={(tags) => onChange({ ...value, rows: taking(rows, r, tags, both) })} onMove={(at) => onChange({ ...value, rows: placed(rows, r, { at }, both) })} onChange={(next) => replace(r, next)} />}
                    </div>
                  );
                })}
              </div>
            ))}
          </div>
        </div>
      )}
    </>
  );
}
