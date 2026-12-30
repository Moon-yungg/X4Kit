// What the player owns besides the ship they begin in: further ships, each with its equipment, and stations by one of the
// game's plans (docs/ENTITIES.md "Game starts": schema-checked, no start of the game has any)
import { useState } from "react";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { fail } from "../shell/documents";
import { Button, cx, IconButton } from "../ui";
import { EntityIcon } from "./EntityIcon";
import { EntityPicker } from "./EntityPicker";
import { FieldLabel, FieldRow } from "./fields";
import { sameValue, textValue, type Field, type Row, type Value } from "./model";
import { equipmentFor, ShipWidget, WareChips } from "./starts";
import type { WidgetProps } from "./widgets";

const empty: Value = { text: "" };
const place = ["sector", "x", "y", "z", "yaw"];
const skills = ["skill_piloting", "skill_morale", "skill_management", "skill_engineering", "skill_boarding"];

// the sector the start itself is in: where a new ship is likely wanted
function homeSector(value: WidgetProps["value"]): Value {
  const at = value("zone").text ? value("zone") : value("sector");
  return textValue(at.text.slice(Math.max(0, at.text.toLowerCase().indexOf("cluster"))).toLowerCase(), at.display);
}

function freeId(stem: string, rows: Row[]): string {
  const taken = new Set(rows.map((r) => r.id?.text));
  let n = 1;
  while (taken.has(`${stem}_${n}`)) ++n;
  return `${stem}_${n}`;
}

// what else this start gives the player, to follow or to dock at
function among(f: Field, self: Row, value: WidgetProps["value"]): Field {
  const own = (key: string) => (value(key).rows ?? []).filter((r) => r.id?.text && r.id.text !== self.id?.text)
    .map((r) => ({ value: r.id.text, label: `${r.ship_name?.text || r.name?.text || r.ship?.display || r.plan?.display || r.id.text} (${r.id.text})` }));
  const choices = [{ value: "", label: "none" }, { value: "playership", label: "The player's ship" }, ...(f.key === "docked_at" ? own("property_stations") : []), ...own("property_ships")];
  return { ...f, type: "choice", choices };
}

// a sector is a macro name: lower case, as the game's files have it
const cell = (f: Field, v: Value): Value => (f.key === "sector" ? { ...v, text: v.text.toLowerCase() } : v);

function Card({ title, icon, changed, open, onToggle, onRemove, children }: { title: string; icon: React.ReactNode; changed: boolean; open: boolean; onToggle: () => void; onRemove: () => void; children: React.ReactNode }) {
  return (
    <div className={cx("property-card", changed && "property-card-changed")}>
      <div className="property-head">
        {icon}
        <button type="button" className="property-title" aria-expanded={open} onClick={onToggle}>{title}</button>
        <IconButton icon={open ? Glyph.ChevronUp : Glyph.ChevronDown} label={open ? t("Close") : t("Edit")} onClick={onToggle} />
        <IconButton icon={Glyph.Delete} label={t("Remove %1", title)} onClick={onRemove} />
      </div>
      {open && children}
    </div>
  );
}

// who flies the ship or runs the station
function Person({ title, keys, column, row, onChange }: { title: string; keys: string[]; column: (key: string) => Field; row: Row; onChange: (cells: Record<string, Value>) => void }) {
  return (
    <div className="property-fields">
      <div className="start-slot-title">{title}</div>
      {[...keys, ...skills].map((k) => <FieldRow key={k} field={column(k)} value={row[k] ?? empty} dirty={false} onChange={(v) => onChange({ [k]: v })} />)}
    </div>
  );
}

function useRows({ section, value, game, onChange }: WidgetProps) {
  const field = section.fields[0];
  const rows = value(field.key).rows ?? [];
  const before = new Map((game(field.key)?.rows ?? []).map((r) => [r.id?.text, r]));
  const set = (next: Row[]) => onChange(field.key, { text: "", rows: next });
  return {
    field, rows, set,
    change: (i: number, cells: Record<string, Value>) => set(rows.map((r, k) => (k === i ? { ...r, ...cells } : r))),
    changed: (r: Row) => game(field.key) !== undefined && !sameValue({ text: "", rows: [r] }, { text: "", rows: before.has(r.id?.text) ? [before.get(r.id?.text)!] : [] }),
    column: (key: string) => field.columns!.find((c) => c.key === key)!,
  };
}

const summary = (name: string, r: Row) => [r.count?.text && Number(r.count.text) > 1 ? `${r.count.text} \u00D7 ${name}` : name, r.sector?.display || r.sector?.text].filter(Boolean).join(" \u00B7 ");

export function PropertyShips(p: WidgetProps) {
  const { field, rows, set, change, changed, column } = useRows(p);
  const [open, setOpen] = useState("");
  const [adding, setAdding] = useState(false);
  const add = async (macro: string, name: string) => {
    setAdding(false);
    const id = freeId("ship", rows);
    try {
      const equipment = await equipmentFor(macro, () => empty);
      set([...rows, { id: textValue(id), ship: textValue(macro, name), sector: homeSector(p.value), ...equipment }]);
      setOpen(id);
    } catch (e) {
      fail(e as Error);
    }
  };
  return (
    <div className="property">
      <p className="form-note">{t(field.help ?? "")}</p>
      {rows.map((r, i) => {
        const id = r.id?.text ?? "", name = r.ship_name?.text || r.ship?.display || r.ship?.text || id;
        return (
          <Card key={id + i} title={summary(name, r)} icon={<EntityIcon kind="ship" id={r.ship?.text} />} changed={changed(r)} open={open === id} onToggle={() => setOpen(open === id ? "" : id)} onRemove={() => set(rows.filter((_, k) => k !== i))}>
            <div className="property-fields">
              {["count", ...place, "commander", "docked_at"].map((k) => (
                <FieldRow key={k} field={k === "commander" || k === "docked_at" ? among(column(k), r, p.value) : column(k)} value={r[k] ?? empty} dirty={false} onChange={(v) => change(i, { [k]: cell(column(k), v) })} />
              ))}
            </div>
            <ShipWidget {...p} section={{ ...p.section, fields: field.columns! }} value={(k) => r[k] ?? empty} game={() => undefined} dirty={() => false}
              onChange={(k, v) => change(i, { [k]: v })} onChanges={(cells) => change(i, cells)} />
            <Person title={t("Pilot of the ship")} keys={["pilot_race", "pilot_name"]} column={column} row={r} onChange={(cells) => change(i, cells)} />
          </Card>
        );
      })}
      <Button variant="quiet" icon={Glyph.Add} onClick={() => setAdding(true)}>{t("Add ship")}</Button>
      {adding && <EntityPicker kind="ship" forField={t(field.label)} onCancel={() => setAdding(false)} onPick={(id, name, row) => void add((row?.macro ?? id).toLowerCase(), name)} />}
    </div>
  );
}

// the body every station built by a plan has; the plan's modules hang on it
const kStation = "station_gen_factory_base_01_macro";

export function PropertyStations(p: WidgetProps) {
  const { field, rows, set, change, changed, column } = useRows(p);
  const [open, setOpen] = useState("");
  const [adding, setAdding] = useState(false);
  return (
    <div className="property">
      <p className="form-note">{t(field.help ?? "")}</p>
      {rows.map((r, i) => {
        const id = r.id?.text ?? "", name = r.name?.text || r.plan?.display || r.plan?.text || id;
        return (
          <Card key={id + i} title={summary(name, r)} icon={<EntityIcon kind="stationplan" />} changed={changed(r)} open={open === id} onToggle={() => setOpen(open === id ? "" : id)} onRemove={() => set(rows.filter((_, k) => k !== i))}>
            <div className="property-fields">
              {["name", "plan", ...place].map((k) => (
                <FieldRow key={k} field={column(k)} value={r[k] ?? empty} dirty={false} onChange={(v) => change(i, { [k]: cell(column(k), v) })} />
              ))}
            </div>
            <Person title={t("Manager of the station")} keys={["manager_race", "manager_name"]} column={column} row={r} onChange={(cells) => change(i, cells)} />
            <div className="form-row" data-field="cargo">
              <FieldLabel field={column("cargo")} />
              <div className="form-control"><WareChips {...p} section={{ ...p.section, fields: [column("cargo")] }} value={(k) => r[k] ?? empty} onChange={(k, v) => change(i, { [k]: v })} /></div>
            </div>
          </Card>
        );
      })}
      <Button variant="quiet" icon={Glyph.Add} onClick={() => setAdding(true)}>{t("Add station")}</Button>
      {adding && (
        <EntityPicker kind="stationplan" forField={t(field.label)} onCancel={() => setAdding(false)}
          onPick={(plan, name) => {
            setAdding(false);
            const id = freeId("station", rows);
            set([...rows, { id: textValue(id), macro: textValue(kStation), plan: textValue(plan, name), sector: homeSector(p.value) }]);
            setOpen(id);
          }} />
      )}
    </div>
  );
}
