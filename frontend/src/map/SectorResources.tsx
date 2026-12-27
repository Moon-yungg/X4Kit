// How much can be mined in a sector, beside its view from above. The game gives a deposit no place: it puts it into any field that holds the
// ware. So the fields say what lies where, this list how much there is in all, and a ware chosen here lights up its fields
import { useState } from "react";
import { textValue, type Field, type Row, type Value } from "../entities/model";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { Button, Checkbox, cx, IconButton, NumberField, SelectField } from "../ui";
import { depositsOf, limitKeys, limitOf, type Item, type Plan, type PlanField } from "./plan";

export type Values = (key: string) => Value;

// the deposits a ware begins with
export const startRow = (columns: Field[], ware: string, name: string): Row => ({ ...Object.fromEntries(columns.map((c) => [c.key, textValue(c.fallback ?? "")])), ware: textValue(ware, name) });

export function SectorResources({ plan, items, columns, value, original, onChange, selected, ware, onWare, wareName, tint, editable }: {
  plan: Plan;
  items: Item[];
  columns: Field[];  // of a deposit (core/src/entities/universe.cpp, resourceareas)
  value: Values;
  original?: Row[];  // the game's, where the mod has others
  onChange: (values: Record<string, Value>) => void;
  selected?: PlanField;
  ware: string;
  onWare: (ware: string) => void;
  wareName: (id: string) => string;
  tint: (wares: string[]) => string;
  editable: boolean;
}) {
  const [limiting, setLimiting] = useState(false);
  const rows = value("resourceareas").rows ?? [], deposits = depositsOf(rows);
  const fields = items.flatMap((i) => i.field ?? []);
  const holds = (w: string) => fields.filter((f) => f.wares.includes(w)).length;
  const everywhere = (w: string) => plan.everywhere.includes(w);
  const readyFor = (w: string) => plan.ready.find((r) => r.wares.includes(w));
  const setRows = (next: Row[]) => onChange({ resourceareas: { text: "", rows: next } });
  const column = (key: string) => columns.find((c) => c.key === key);
  const start = (w: string) => startRow(columns, w, wareName(w));
  // what a field holds that nothing is set for, or what needs no field
  const left = [...new Set([...(selected?.wares ?? []), ...plan.everywhere])].filter((w) => !deposits.some((d) => d.ware === w));
  const limit = limitOf(value), out = limit && items.some((i) => i.field && (Math.abs(i.x - limit.x) > limit.wide || Math.abs(i.z - limit.z) > limit.deep));
  const metres = (key: string) => (value(key).text === "" ? null : Number(value(key).text) / 1000);
  return (
    <div className="deposits" data-field="resourceareas">
      <div className="section-title">{t("In the whole sector")}</div>
      {!deposits.length && <p className="map-note">{t("Nothing can be mined here.")}</p>}
      {deposits.map((d) => {
        const n = holds(d.ware), open = d.ware === ware;
        return (
          <div key={d.ware} className={cx("deposit", open && "deposit-open")} data-ware={d.ware}>
            <button type="button" className="deposit-head" aria-expanded={open} onClick={() => onWare(open ? "" : d.ware)}>
              <span className="deposit-dot" style={{ background: tint([d.ware]) }} />
              <span className="deposit-name">{wareName(d.ware)}{n > 0 && <span className="deposit-fields">{t("Fields: %1", n)}</span>}</span>
              <span className="map-count">{t("Deposits: %1", d.count)}</span>
            </button>
            {!n && !everywhere(d.ware) && <p className="form-warning">{readyFor(d.ware) && plan.canPlace && editable ? t("No field holds it. X4Kit adds one when you save.") : t("No field holds it: miners find nothing.")}</p>}
            {open && <>
              {n > 1 && <p className="map-note">{t("The game spreads the deposits over all fields that hold it.")}</p>}
              {d.rows.map((at) => (
                <div key={at} className="deposit-row">
                  {(["amount", "size", "yield", "speed"] as const).map((key) => {
                    const c = column(key), text = rows[at][key]?.text || c?.fallback || "";
                    if (!c) return null;
                    const label = key === "amount" ? t("Count") : t(c.label);
                    const set = (v: string) => setRows(rows.map((r, i) => (i === at ? { ...r, [key]: textValue(v) } : r)));
                    return (
                      <label key={key} className="deposit-value"><span className="form-label">{label}</span>
                        {key === "amount"
                          ? <NumberField ariaLabel={label} value={Number(text)} min={1} max={100} step={1} disabled={!editable} onCommit={(v) => set(String(Math.round(v)))} />
                          : <SelectField ariaLabel={label} value={text} disabled={!editable} onChange={set} options={(c.choices ?? []).map((x) => ({ value: x.value, label: t(x.label) }))} />}
                      </label>
                    );
                  })}
                  {editable && <IconButton icon={Glyph.Delete} label={t("Remove these deposits")} onClick={() => setRows(rows.filter((_, i) => i !== at))} />}
                </div>
              ))}
              {editable && (
                <div className="deposit-more">
                  <Button variant="quiet" icon={Glyph.Add} data-deposit="more" onClick={() => setRows([...rows, start(d.ware)])}>{t("Deposits of another size")}</Button>
                </div>
              )}
            </>}
          </div>
        );
      })}
      {editable && left.length > 0 && (
        <SelectField ariaLabel={t("Add a resource")} value="" onChange={(w) => { if (w) { setRows([...rows, start(w)]); onWare(w); } }} options={[{ value: "", label: t("Add a resource") }, ...left.map((w) => ({ value: w, label: wareName(w) }))]} />
      )}
      {editable && original && <Button variant="quiet" icon={Glyph.Reset} className="map-add" onClick={() => setRows(original)}>{t("Original resources")}</Button>}
      {(limit || editable) && (
        <div className="deposit-limit" data-field="bounds_x">
          <Checkbox checked={!!limit || limiting} disabled={!editable} label={t("Keep the deposits near the middle")}
            title={t("Only needed where a field reaches far beyond the sector, such as the rings of a planet: the deposits then stay in a box.")}
            onChange={(on) => {
              setLimiting(on);
              // (as the game has it for its own sectors with such fields)
              onChange(Object.fromEntries(limitKeys.map((k) => [k, textValue(on ? { bounds_x: "300000", bounds_y: "50000", bounds_z: "300000" }[k as string] ?? "" : "")])));
            }} />
          {(limit || limiting) && limitLabels().map(([key, label]) => (
            <div key={key} className="form-row"><span className="form-label">{label}</span><div className="form-control">
              <NumberField ariaLabel={label} value={metres(key)} min={key.startsWith("bounds") ? 1 : undefined} step={10} disabled={!editable} placeholder={key.startsWith("centre") ? "0" : undefined}
                onClear={() => onChange({ [key]: textValue("") })} onCommit={(v) => onChange({ [key]: textValue(String(Math.round(v * 1000))) })} /><span className="form-unit">km</span>
            </div></div>
          ))}
          {out && <p className="form-warning">{t("A field of yours lies outside of the box: no deposits get there.")}</p>}
        </div>
      )}
    </div>
  );
}
const limitLabels = () => [
  ["bounds_x", t("East and west, up to")], ["bounds_z", t("North and south, up to")], ["bounds_y", t("Up and down, up to")],
  ["centre_x", t("Middle: east")], ["centre_z", t("Middle: north")], ["centre_y", t("Middle: height")],
];
