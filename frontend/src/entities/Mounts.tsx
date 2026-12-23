// A ship's 3D view with the places its equipment hangs at: chosen in the list, a place shows which way it faces and
// where its gun can fire, and is turned in degrees.
import { lazy, Suspense, useEffect, useMemo, useRef, useState } from "react";
import { anglesOf, readAngles, rotationOf, type Angles, type Quat } from "../angles";
import { byLabel, sizeShort, slotLabels } from "../equipment";
import type { Turns } from "../modelScene";
import type { PlayValues } from "../PlayPanel";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { Button, Checkbox, cx, formatDecimal, IconButton, NumberField, Select, Skeleton } from "../ui";
import { freshGroup, groupsFor, isOwnPlace, kOwnPlace, mountKind, mountSize, needsGroup, partnerOf, placed, placesAt, sizesFor, type MountKind, type Point } from "./mountRows";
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
function PlaceFields({ row, rows, labels, onMove, onChange }: { row: Row; rows: Row[]; labels: Map<string, string>; onMove: (at: Point) => void; onChange: (next: Row) => void }) {
  const group = row.group?.text.trim() ?? "", joins = groupsFor(row, rows);
  const members = (g: string) => rows.filter((r) => r !== row && (r.group?.text ?? "").split(/\s+/).includes(g) && mountKind(r) === mountKind(row)).map((r) => labels.get(nameOf(r)) ?? nameOf(r));
  const alone = !members(group).length;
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
  const labels = slotLabels(rows.map((r) => ({ name: nameOf(r), kind: mountKind(r), size: mountSize(r) })));
  const groups = kinds.map((k) => [k, byLabel(rows.filter((r) => mountKind(r) === k).map((row) => ({ name: nameOf(row), row })), labels)] as const).filter(([, l]) => l.length);
  const turns = useMemo<Turns>(() => new Map(rows.map((r) => [nameOf(r).toLowerCase(), { at: placeOf(r), turn: rotationOf(readAngles(r.turn?.text)) }])), [rows]);
  const chosen = rows.find((r) => nameOf(r) === selected);
  // the view shows them as they are here, saved or not
  const places = useMemo(() => rows.filter(isOwnPlace).map((r) => ({ name: nameOf(r), tags: r.tags?.text ?? "", group: r.group?.text ?? "", at: placeOf(r), turn: rotationOf(readAngles(r.turn?.text)) })), [rows]);
  // "Add a place": the next click on the hull puts it there
  const [adding, setAdding] = useState<{ kind: MountKind; size: string } | null>(null);
  const latest = useRef({ rows, value, both, onChange });
  latest.current = { rows, value, both, onChange };
  const onSpot = useMemo(() => adding && ((at: Point, normal: Point) => {
    const now = latest.current, made = placesAt(adding.kind, adding.size, now.rows, { at, normal }, now.both);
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
    const sizes = sizesFor(kind, rows);
    setAdding({ kind, size: size ?? (sizes.find((s) => rows.some((r) => mountKind(r) === kind && mountSize(r) === s)) ?? sizes[0] ?? "medium") });
  };
  const possible = kinds.filter((k) => sizesFor(k, rows).length);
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
                {sizesFor(adding.kind, rows).map((s) => <option key={s} value={s}>{sizeShort(s)}</option>)}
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
                      {on && isOwnPlace(r) && <PlaceFields row={r} rows={rows} labels={labels} onMove={(at) => onChange({ ...value, rows: placed(rows, r, { at }, both) })} onChange={(next) => replace(r, next)} />}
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
