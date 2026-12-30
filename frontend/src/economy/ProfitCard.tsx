// "What it brings": the price of a ware as its ingredients and the profit, beside the wares of the game
import { useEffect, useMemo, useState } from "react";
import { request } from "../bridge";
import { textValue, useEntities, type Field, type Row, type Value } from "../entities/model";
import { Border } from "../figures/Border";
import { FigureRow, useSliding, ValueNote } from "../figures/FigureRow";
import { lineOf } from "../figures/scale";
import { gameLanguage, useGeneration } from "../game";
import { t } from "../i18n";
import type { Numbers } from "../play";
import { fail } from "../shell/documents";
import { cx, formatDecimal, plainText, Section, SelectField, Skeleton } from "../ui";
import { shareText } from "../ui/numbers";
import { costs, hourly, perHour, priceFor, type Recipe } from "./profit";

type Cell = null | string | { text: string };
const text = (c: Cell) => (typeof c === "string" ? c : c?.text ?? "");
interface Table { rows: { summary: { id: string }; values: Cell[] }[] }
interface Report { columns: { key: string }[]; rows: { id: string; cells: { number?: number | null; text?: string }[] }[] }

const number = (v: Value | undefined, or = 0) => (v?.text ? Number(v.text) || 0 : or);
const recipeOf = (r: Row, columns: Field[]): Recipe => {
  const or = (key: string) => Number(columns.find((c) => c.key === key)?.fallback) || 0;
  return { time: number(r.time, or("time")), amount: number(r.amount, or("amount")), workforce: number(r.workforce), needs: (r.ingredients?.rows ?? []).map((n) => ({ ware: n.ware.text, amount: number(n.amount) })) };
};
const credits = (v: number) => t("%1 Cr", formatDecimal(v, v < 100 ? 1 : 0));

export function ProfitCard({ id, field, value, numbers, onChanges }: {
  id: string; field: Field;  // the recipes
  value: Value; numbers: { now: Numbers; game: Numbers | null }; onChanges: (fields: Record<string, Value>) => void;
}) {
  const generation = useGeneration();
  const [prices, setPrices] = useState<Map<string, number> | null>(null), [report, setReport] = useState<Report | null>(null), [method, setMethod] = useState("");
  const wares = useEntities("ware").rows;
  const { sliding, slide, done } = useSliding<Numbers>((v) => commit(v));
  useEffect(() => {
    let live = true;
    request<Table>("entity.table", { kind: "ware", fields: ["price_average"], lang: gameLanguage() }).then((x) => live && setPrices(new Map(x.rows.map((r) => [r.summary.id, Number(text(r.values[0])) || 0]))), (e: Error) => live && fail(e));
    request<Report>("report.get", { id: "economy", lang: gameLanguage() }).then((r) => live && setReport(r), (e: Error) => live && fail(e));
    return () => void (live = false);
  }, [generation]);
  const names = useMemo(() => new Map((wares ?? []).map((w) => [w.id, plainText(w.name)])), [wares]);
  const rows = value.rows ?? [], at = Math.max(0, rows.findIndex((r) => r.method.text === (method || "default")));
  if (!rows.length) return null;
  const title = t("What it brings");
  if (!prices) return <Section title={title} className="entity-section entity-section-wide"><Skeleton /></Section>;

  const recipe = recipeOf(rows[at], field.columns ?? []), parts = costs(recipe, (w) => (w === id ? 0 : prices.get(w) ?? 0)), cost = parts.reduce((s, c) => s + c.cost, 0);
  if (!perHour(recipe)) return null;
  const saved = { min: numbers.now.price_min ?? 1, average: numbers.now.price_average ?? 1, max: numbers.now.price_max ?? 1 };
  const min = sliding?.price_min ?? saved.min, average = sliding?.price_average ?? saved.average;
  const commit = (v: Numbers) => Object.entries(v).some(([k, x]) => numbers.now[k] !== x) && onChanges(Object.fromEntries(Object.entries(v).map(([k, x]) => [k, textValue(String(x))])));
  const most = Math.max(saved.max, cost, numbers.game?.price_average ?? 0, 1);
  const bar = (price: number, drag: boolean) => {
    const profit = price - cost;
    const part = (key: string, tone: string, name: string, v: number) => {
      const share = v / most;
      return <span key={key} className={cx("outcome-part", tone, share < 0.05 && "outcome-thin")} style={{ flex: `0 1 ${share * 100}%` }} title={`${name}: ${credits(v)}`}>
        {share >= 0.05 && <>{share >= 0.14 && <span>{name}</span>}<span>{credits(v)}</span></>}</span>;
    };
    return (
      <div className="outcome-bar">
        {parts.map((p, i) => part(p.ware, i % 2 ? "outcome-0" : "outcome-1", names.get(p.ware) ?? p.ware, p.cost))}
        {profit > 0 && part("+", "figure-profit", t("Profit"), profit)}
        {drag && <>
          <Border place={min / most} label={t("Minimum price")} title={t("Drag to change it: %1", `${t("Minimum price")} (${credits(min)})`)} onMove={(to) => slide({ price_min: Math.round(Math.max(0, Math.min(average, to * most))) })}
            onKey={(by) => slide({ price_min: Math.max(0, Math.min(average, min + by)) })} onDone={done} />
          <Border place={average / most} label={t("Average price")} title={t("Drag to change it: %1", `${t("Average price")} (${credits(average)})`)} onMove={(to) => slide({ price_average: Math.round(Math.max(min, Math.min(saved.max, to * most))) })}
            onKey={(by) => slide({ price_average: Math.max(min, Math.min(saved.max, average + by)) })} onDone={done} />
        </>}
      </div>
    );
  };
  const old = numbers.game?.price_average, column = report?.columns.findIndex((c) => c.key === "hourly") ?? -1;
  const others = (report?.rows ?? []).filter((r) => r.id !== id).flatMap((r) => (typeof r.cells[column]?.number === "number" ? [{ name: names.get(r.id) ?? r.id, figure: r.cells[column].number! }] : []));
  const earns = hourly(recipe, average, cost), was = old !== undefined ? hourly(recipe, old, cost) : null, made = perHour(recipe);
  const methods = new Map((field.columns?.find((c) => c.key === "method")?.choices ?? []).map((c) => [c.value, t(c.label)]));
  const percent = (price: number) => (price >= cost && price > 0 ? t("%1 profit", shareText(price - cost, price)) : t("a loss"));
  return (
    <Section title={title} className="entity-section entity-section-wide">
      <div className="flight" data-profit>
        <p className="form-note" title={t("At the average prices of the ingredients, all of them bought. A workforce and sunlight are not counted.")}>{t("What one unit costs to make and what is left. Drag the borders to change the minimum and the average price.")}</p>
        {rows.length > 1 && <div className="flight-with"><label><span>{t("Recipe")}</span>
          <SelectField value={rows[at].method.text} ariaLabel={t("Recipe")} onChange={setMethod} options={rows.map((r) => ({ value: r.method.text, label: methods.get(r.method.text) ?? r.method.text }))} /></label></div>}
        {old !== undefined && old !== average && <div className="flight-row figure-wide"><span className="flight-label">{t("In the game: %1", credits(old))}</span>{bar(old, false)}<span className="flight-rank">{percent(old)}</span></div>}
        <div className="flight-row figure-wide"><span className="flight-label">{t("Average price: %1", credits(average))}</span>
          <div>{bar(average, true)}<div className="flight-ends"><span>{credits(0)}</span><span>{credits(most)}</span></div></div>
          <span className="flight-rank">{percent(average)}</span></div>
        {min < cost && <p className="form-note">{t("At the minimum price (%1) a factory makes a loss: the ingredients cost %2.", credits(min), credits(cost))}</p>}
        {earns > 0 && <FigureRow id="hourly" label={t("Profit per hour")} help={t("Of one production line, without a workforce, all ingredients bought.")} unit={t("Cr")} digits={0} step={1000} more ends={[t("little"), t("much")]}
          figure={earns} was={was !== null && was > 0 ? was : null} others={others.filter((o) => o.figure > 0)} line={lineOf({ more: true }, others.map((o) => o.figure).filter((v) => v > 0), [hourly(recipe, saved.average, cost), ...(was ? [was] : [])].filter((v) => v > 0))}
          onType={(v) => commit({ price_average: priceFor(recipe, cost, v, saved.min, saved.max) })} onSlide={(v) => slide({ price_average: priceFor(recipe, cost, v, saved.min, saved.max) })} onDone={done}
          values={<ValueNote label={t("Average price")} now={average} was={old} />} />}
        <div className="flight-row figure-wide"><span className="flight-label">{t("Units per hour")}</span>
          <span>{formatDecimal(made, 0)}{recipe.workforce > 0 && <span className="figure-dim"> {t("with a full workforce %1", formatDecimal(perHour(recipe, 1), 0))}</span>}</span><span /></div>
      </div>
    </Section>
  );
}
