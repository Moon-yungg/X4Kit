// What the encyclopedia says of a system: its planets, below each its moons
import { t } from "../i18n";
import { Glyph } from "../icons";
import { Button, cx, IconButton } from "../ui";
import { FieldControl, unitOf } from "./fields";
import { textValue, type Field, type Row, type Value } from "./model";
import type { WidgetProps } from "./widgets";

// a world renamed is still the same one: what the form does not show of it stays
const named = (now: Value | undefined, next: Value): Value => ({ ...next, from: now?.from ?? now?.text });

export function Planets({ section, value, onChange }: WidgetProps) {
  const field = section.fields[0], columns = field.columns ?? [];
  const moons = columns.find((c) => c.key === "moons")?.columns ?? [];
  const shown = columns.filter((c) => c.key !== "moons" && c.key !== "part").concat(columns.filter((c) => c.key === "part"));
  const rows = value(field.key).rows ?? [];
  const set = (next: Row[]) => onChange(field.key, { text: "", rows: next });
  const change = (i: number, cells: Row) => set(rows.map((r, k) => (k === i ? { ...r, ...cells } : r)));
  const cells = (row: Row, of: Field[], put: (cells: Row) => void) => shown.map((c, n) => {
    const f = of.find((x) => x.key === c.key), v = row[c.key] ?? { text: "" };
    return (
      <td key={c.key}>
        {f && (
          <div className={cx("rows-cell", n === 0 && of === moons && "planets-moon")}>
            <FieldControl field={f} value={v} onChange={(x) => put({ [c.key]: f.type === "name" ? named(row[c.key], x) : x })} />
            {v.text && unitOf(f) && <span className="form-unit">{unitOf(f)}</span>}
          </div>
        )}
      </td>
    );
  });
  return (
    <>
      {field.help && <p className="form-note rows-note">{t(field.help)}</p>}
      <div className="rows">
        {rows.length > 0 && (
          <table className="rows-grid planets">
            <thead><tr>{shown.map((c) => <th key={c.key} title={c.help && t(c.help)}>{t(c.label)}</th>)}<th className="rows-remove" /></tr></thead>
            {rows.map((r, i) => {
              const own = r.moons?.rows ?? [];
              const setMoons = (next: Row[]) => change(i, { moons: { text: "", rows: next } });
              return (
                <tbody key={i} data-planet={i}>
                  <tr>
                    {cells(r, columns, (c) => change(i, c))}
                    <td className="rows-remove"><div className="planets-tools">
                      <IconButton icon={Glyph.Add} label={t("Add moon")} data-add-moon onClick={() => setMoons([...own, { name: textValue(t("New moon")) }])} />
                      <IconButton icon={Glyph.Delete} label={t("Remove")} onClick={() => set(rows.filter((_, k) => k !== i))} />
                    </div></td>
                  </tr>
                  {own.map((m, j) => (
                    <tr key={j}>
                      {cells(m, moons, (c) => setMoons(own.map((x, k) => (k === j ? { ...x, ...c } : x))))}
                      <td className="rows-remove"><div className="planets-tools"><IconButton icon={Glyph.Delete} label={t("Remove")} onClick={() => setMoons(own.filter((_, k) => k !== j))} /></div></td>
                    </tr>
                  ))}
                </tbody>
              );
            })}
          </table>
        )}
        <Button variant="quiet" icon={Glyph.Add} data-add-planet onClick={() => set([...rows, { name: textValue(t("New planet")) }])}>{t("Add planet")}</Button>
      </div>
    </>
  );
}
