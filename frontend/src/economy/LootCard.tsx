// "What comes out" of a loot list: the chance of each row as a bar to drag, ten tries as an example, and what its contents hold.
// The contents are a list of their own that other loot lists use as well: their shares are dragged on its own page (ContentsCard).
import { useEffect, useMemo, useState } from "react";
import { request } from "../bridge";
import { entityDoc } from "../entities/drafts";
import { WeightBorders } from "../entities/EventOutcomes";
import { textValue, useEntities, type Entity, type Row, type Value } from "../entities/model";
import { Border } from "../figures/Border";
import { useSliding } from "../figures/FigureRow";
import { gameLanguage, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { fail } from "../shell/documents";
import { openDocument } from "../shell/workbench";
import { Button, cx, EntityLink, formatDecimal, plainText, Section } from "../ui";
import { shareText } from "../ui/numbers";
import { dice, dropOf, expected, rolled } from "./loot";

interface Part { ware: string; weight: number; min: string; max: string }
// (to the game a weight of 0 is none, and that counts as 1)
const partsOf = (rows: Row[]): Part[] => rows.map((r) => ({ ware: r.ware?.text ?? "", weight: Math.max(0, Number(r.weight?.text) || 1), min: r.min?.text ?? "", max: r.max?.text ?? "" }));
const span = (min: string, max: string) => (max && max !== (min || "1") ? t("%1 to %2", min || "1", max) : min || "1");
const useNames = () => {
  const items = useEntities("item").rows, wares = useEntities("ware").rows;
  return useMemo(() => new Map([...(wares ?? []), ...(items ?? [])].map((w) => [w.id, plainText(w.name)])), [items, wares]);
};

function Contents({ parts, names, onDrag, onDone }: { parts: Part[]; names: Map<string, string>; onDrag?: (weights: number[]) => void; onDone?: () => void }) {
  const all = parts.reduce((s, p) => s + p.weight, 0);
  return (
    <div className="outcome-bar">
      {parts.map((p, i) => p.weight > 0 && (
        <span key={i} className={cx("outcome-part", ["outcome-1", "outcome-0"][i % 2], p.weight / all < 0.05 && "outcome-thin")} style={{ flex: `${p.weight} 1 0` }}
          title={`${names.get(p.ware) ?? p.ware}: ${shareText(p.weight, all)}, ${t("%1 pieces", span(p.min, p.max))}`}>
          {p.weight / all >= 0.05 && <>{p.weight / all >= 0.09 && <span>{names.get(p.ware) ?? p.ware}</span>}<span>{shareText(p.weight, all)}</span></>}
        </span>
      ))}
      {onDrag && onDone && <WeightBorders names={parts.map((p) => names.get(p.ware) ?? p.ware)} weights={parts.map((p) => p.weight)} onDrag={onDrag} onDone={onDone} />}
    </div>
  );
}

const kTurns = 10;
export function LootCard({ value, game, onChange }: { value: Value; game: Value | undefined; onChange: (v: Value) => void }) {
  const generation = useGeneration(), names = useNames();
  const ammo = useEntities("supply").rows, containers = useEntities("container").rows;
  const [baskets, setBaskets] = useState<Map<string, Part[]>>(new Map()), [seed, setSeed] = useState(1), [open, setOpen] = useState<number | null>(null);
  const { sliding, slide, done } = useSliding<{ row: number; chance: number }>(({ row, chance }) => onChange({ text: "", rows: rows.map((r, i) => (i === row ? { ...r, chance: textValue(String(chance)) } : r)) }));
  const rows = value.rows ?? [], asked = [...new Set(rows.map((r) => r.basket?.text ?? "").filter(Boolean))].sort().join("\n");
  useEffect(() => {
    if (!asked) return;
    let live = true;
    Promise.all(asked.split("\n").slice(0, 60).map(async (id) => [id, partsOf((await request<Entity | null>("entity.get", { kind: "lootbasket", id, lang: gameLanguage() }))?.values.wares?.rows ?? [])] as const))
      .then((all) => live && setBaskets(new Map(all)), (e: Error) => live && fail(e));
    return () => void (live = false);
  }, [asked, generation]);
  if (!rows.length) return null;
  const drops = rows.map((r, i) => dropOf(sliding?.row === i ? String(sliding.chance) : r.chance?.text ?? "", r.min?.text ?? "", r.max?.text ?? ""));
  const nameOf = (list: typeof ammo, key: string) => plainText(list?.find((x) => x.id === key || x.macro?.toLowerCase() === key.toLowerCase())?.name ?? key);
  // (a list of contents has no name in the game: what it holds most of says more than its id)
  const about = (r: Row) => {
    const basket = r.basket?.text, parts = basket ? baskets.get(basket) : undefined;
    if (r.ware?.text) return { name: names.get(r.ware.text) ?? r.ware.text, tip: "" };
    if (r.ammo?.text) return { name: nameOf(ammo, r.ammo.text), tip: "" };
    if (!basket) return { name: nameOf(containers, r.macro?.text ?? ""), tip: "" };
    if (!parts?.length) return { name: basket, tip: basket };
    const sorted = [...parts].sort((a, b) => b.weight - a.weight).map((p) => names.get(p.ware) ?? p.ware);
    return { name: sorted.slice(0, 2).join(", ") + (sorted.length > 2 ? ` +${sorted.length - 2}` : ""), tip: `${basket}\n${sorted.join(", ")}` };
  };
  const shown = open ?? rows.findIndex((r) => r.basket?.text), basket = rows[shown]?.basket?.text ?? "", parts = baskets.get(basket);
  return (
    <Section title={t("What comes out")} className="entity-section entity-section-wide">
      <div className="flight" data-loot>
        <div className="flight-with loot-head">
          <p className="form-note">{t("%1 containers on average. Each row is rolled by itself: drag its bar to change the chance.", formatDecimal(expected(drops), 1))}</p>
          <Button icon={Glyph.Refresh} variant="quiet" onClick={() => setSeed(seed + 1)}>{t("Roll again")}</Button>
        </div>
        <div className="loot-row loot-titles"><span>{t("What")}</span><span>{t("How often")}</span><span /><span>{t("Containers")}</span><span>{t("%1 tries, as an example", kTurns)}</span></div>
        {rows.map((r, i) => {
          const { name, tip } = about(r), d = drops[i], was = game?.rows?.length === rows.length ? dropOf(game.rows[i].chance?.text ?? "", "", "").chance : null;
          return (
            <div key={i} className={cx("loot-row", was !== null && was !== d.chance && "flight-changed")} data-drop={i}>
              <span className="flight-label" title={tip}>{r.basket?.text ? <EntityLink onClick={() => setOpen(i)}>{name}</EntityLink> : name}</span>
              <div className="outcome-bar figure-rail">
                <span className="outcome-part outcome-1 outcome-thin" style={{ flex: `0 1 ${d.chance}%` }} />
                <Border place={d.chance / 100} label={`${t("Chance")}: ${name}`} title={t("Drag to change it: %1", t("Chance"))} onMove={(to) => slide({ row: i, chance: Math.round(Math.max(0, Math.min(1, to)) * 100) })}
                  onKey={(by) => slide({ row: i, chance: Math.max(0, Math.min(100, Math.round(d.chance) + by)) })} onDone={done} />
              </div>
              <div className="flight-figure"><span>{shareText(d.chance, 100)}</span>{was !== null && was !== d.chance && <small>{t("In the game: %1", shareText(was, 100))}</small>}</div>
              <span className="flight-rank">{span(String(d.min), String(d.max))}</span>
              <span className="loot-dice">{Array.from({ length: kTurns }, (_, n) => rolled(d, dice(seed, i, n))).map((n, k) => <span key={k} className={cx(n > 0 && "loot-hit")}>{n || ""}</span>)}</span>
            </div>
          );
        })}
        {parts && parts.length > 0 && <>
          <p className="form-note loot-contents">{t("What one container of %1 holds: one of these.", about(rows[shown]).name)} <EntityLink onClick={() => openDocument(entityDoc("lootbasket", basket))}>{t("Change the contents")}</EntityLink></p>
          <Contents parts={parts} names={names} />
        </>}
      </div>
    </Section>
  );
}

export function ContentsCard({ value, onChange }: { value: Value; onChange: (v: Value) => void }) {
  const names = useNames(), rows = value.rows ?? [];
  const { sliding, slide, done } = useSliding<number[]>((w) => onChange({ text: "", rows: rows.map((r, i) => ({ ...r, weight: textValue(String(Math.max(1, w[i]))) })) }));
  const parts = partsOf(rows).map((p, i) => ({ ...p, weight: sliding?.[i] ?? p.weight }));
  if (rows.length < 2 || !parts.some((p) => p.weight)) return null;
  return (
    <Section title={t("What comes out")} className="entity-section entity-section-wide">
      <div className="flight" data-contents>
        <p className="form-note">{t("Each container holds one of these. Drag a border to give one ware more and its neighbour less.")}</p>
        <Contents parts={parts} names={names} onDrag={slide} onDone={done} />
      </div>
    </Section>
  );
}
