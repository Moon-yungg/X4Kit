// A ship's 3D view with the places its equipment hangs at: chosen in the list, a place shows which way it faces and
// where its gun can fire, and is turned in degrees.
import { lazy, Suspense, useMemo, useState } from "react";
import { anglesText, mirrored, readAngles, rotationOf, type Angles } from "../angles";
import { byLabel, slotLabels } from "../equipment";
import type { Turns } from "../modelScene";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { Checkbox, cx, formatDecimal, IconButton, NumberField, Skeleton } from "../ui";
import { mountKind, mountSize, partnerOf, type MountKind } from "./mountRows";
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

export function ShipView({ macro, value, game, onChange }: {
  macro: string;
  value: Value;
  game?: Value;  // undefined: the mod's own ship
  onChange: (v: Value) => void;
}) {
  const rows = useMemo(() => value.rows ?? [], [value]);
  const [selected, setSelected] = useState("");
  const [both, setBoth] = useState(true);
  const labels = slotLabels(rows.map((r) => ({ name: nameOf(r), kind: mountKind(r), size: mountSize(r) })));
  const groups = kinds.map((k) => [k, byLabel(rows.filter((r) => mountKind(r) === k).map((row) => ({ name: nameOf(row), row })), labels)] as const).filter(([, l]) => l.length);
  const turns = useMemo<Turns>(() => new Map(rows.map((r) => [nameOf(r).toLowerCase(), { at: placeOf(r), turn: rotationOf(readAngles(r.turn?.text)) }])), [rows]);
  const chosen = rows.find((r) => nameOf(r) === selected);
  const mount = useMemo(() => (chosen ? { name: nameOf(chosen), at: placeOf(chosen), turn: rotationOf(readAngles(chosen.turn?.text)) } : null), [chosen]);
  const partner = chosen && partnerOf(chosen, rows);
  const gameRow = (r: Row) => game?.rows?.find((g) => nameOf(g) === nameOf(r));
  const changed = (r: Row) => {
    const g = gameRow(r);
    return !!g && !sameValue(r.turn, g.turn);
  };
  const set = (to: Map<string, string>) => onChange({ ...value, rows: rows.map((r) => (to.has(nameOf(r)) ? { ...r, turn: textValue(to.get(nameOf(r))!) } : r)) });
  const turn = (a: Angles) => {
    if (!chosen) return;
    const to = new Map([[nameOf(chosen), anglesText(a)]]);
    if (both && partner) to.set(nameOf(partner), anglesText(mirrored(a)));
    set(to);
  };
  const reset = (r: Row) => {
    const to = new Map<string, string>();
    for (const x of [r, both ? partnerOf(r, rows) : undefined]) if (x) to.set(nameOf(x), gameRow(x)?.turn?.text ?? "0 0 0");
    set(to);
  };
  return (
    <>
      <div className="entity-model entity-model-ship"><Suspense fallback={<Skeleton />}><ModelView name={macro} panel={false} mount={mount} turns={turns} /></Suspense></div>
      {groups.length > 0 && (
        <div className="mounts">
          <div className="mounts-head">
            <span>{t("Which way equipment faces")}</span>
            <Checkbox checked={both} onChange={setBoth} label={t("Turn both sides together")} />
          </div>
          <p className="form-note">{t("Choose a place to see which way it faces and where its gun can fire. All variants of the ship with the same hull share these places.")}</p>
          <div className="mounts-lists">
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
                        {changed(r) && (
                          <IconButton icon={Glyph.Reset} label={t("Back to the game's value: %1", shown(gameRow(r)!))} onClick={(e) => {
                            e.stopPropagation();
                            reset(r);
                          }} />
                        )}
                      </div>
                      {on && <AngleFields value={readAngles(r.turn?.text)} onChange={turn} />}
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
