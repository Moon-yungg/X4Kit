// "How it fires": what the numbers of a gun come to, beside the guns of its size. A figure is dragged or typed, and the value
// behind it follows (gunGoals.ts); the values themselves stand on the cards below.
import { useMemo, useState } from "react";
import { kindById, textValue, type Value } from "../entities/model";
import { FigureRow, useSliding, ValueNote } from "../figures/FigureRow";
import { lineOf } from "../figures/scale";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { fireOf, type Numbers } from "../play";
import { Banner, Button, formatDecimal, Section, SelectField, Skeleton } from "../ui";
import { usePieces } from "./data";
import { aim, fieldsOf, fires, gunGoals, type GunKey } from "./gunGoals";

const words = (): Record<GunKey, { label: string; unit: string; ends: [string, string]; help: string; never?: string }> => ({
  burst: { label: t("Damage per second"), unit: t("MJ/s"), ends: [t("weak"), t("strong")], help: t("Against shields and hull together, without pauses for cooling.") },
  sustained: { label: t("With pauses for cooling"), unit: t("MJ/s"), ends: [t("weak"), t("strong")], help: t("Over a long fight: firing until it overheats, then waiting until it is cold.") },
  hot: { label: t("Fires without a pause for"), unit: t("s"), ends: [t("overheats soon"), t("keeps on firing")], help: t("From cold until it overheats."), never: t("never overheats") },
  range: { label: t("Range"), unit: t("m"), ends: [t("near"), t("far")], help: t("How far a shot reaches.") },
  speed: { label: t("Speed of a shot"), unit: t("m/s"), ends: [t("slow"), t("fast")], help: t("Fast shots are easier to hit with. The range stays as it is.") },
});

const sortOf = (macroClass?: string) => (macroClass?.endsWith("turret") ? "turret" : "weapon");  // (a mod names its guns as it likes)

export function GunCard({ macro, group, numbers, onChanges }: {
  macro: string;
  group?: string;  // guns of its size
  numbers: { now: Numbers; game: Numbers | null };  // the form's, as typed and as the game has them
  onChanges: (fields: Record<string, Value>) => void;
}) {
  const { pieces, error } = usePieces("weapon", group);
  const [alike, setAlike] = useState(true);
  const { sliding, slide, done } = useSliding<Numbers>((v) => commit(v));
  const gun = useMemo(() => pieces?.find((p) => p.macro?.toLowerCase() === macro.toLowerCase())?.item ?? null, [pieces, macro]);
  const saved = useMemo(() => gun && fires(gun, numbers.now), [gun, numbers]);
  const now = useMemo(() => (gun && sliding ? fires(gun, { ...numbers.now, ...sliding }) : saved), [gun, sliding, saved, numbers]);
  const game = useMemo(() => (gun && numbers.game ? fires(gun, numbers.game) : null), [gun, numbers]);

  const others = useMemo(() => (pieces ?? []).filter((p) => p.item !== gun && p.item.shot).flatMap((p) => {
    const f = fireOf(p.item);
    return f && f.burst > 0 ? [{ id: p.id, sort: sortOf(p.item.class), name: p.name, figures: gunGoals.map((g) => g.of(f)) }] : [];
  }), [pieces, gun]);
  const same = useMemo(() => others.filter((o) => o.sort === sortOf(gun?.class)), [others, gun]);
  const mixed = same.length > 0 && same.length < others.length, shown = mixed && alike ? same : others;
  const rows = useMemo(() => gunGoals.map((g, i) => {
    const figures = shown.map((o) => ({ name: o.name, figure: o.figures[i] })).filter((o) => o.figure > 0);
    // (not from what is being dragged: the line would run away under the pointer)
    return { others: figures, line: lineOf(g, figures.map((o) => o.figure), [saved, game].flatMap((f) => (f && g.of(f) > 0 ? [g.of(f)] : []))) };
  }), [shown, saved, game]);

  const title = t("How it fires");
  if (error) return <Section title={title} className="entity-section entity-section-wide"><Banner severity="danger">{error}</Banner></Section>;
  if (!pieces) return <Section title={title} className="entity-section entity-section-wide"><Skeleton /></Section>;
  if (!gun || !now || !(now.burst > 0)) return null;  // (a launcher fires what is loaded)

  const commit = (values: Numbers | null) => {
    if (values && Object.entries(values).some(([k, v]) => numbers.now[k] !== v)) onChanges(Object.fromEntries(Object.entries(values).map(([k, v]) => [k, textValue(String(v))])));
  };
  const labels = new Map((kindById("weapon")?.sections ?? []).flatMap((s) => s.fields).map((f) => [f.key, t(f.label)]));
  const text = words(), round = now.hot + now.cool;
  const says = (v: number) => t("%1 s", formatDecimal(v, 1));
  return (
    <Section title={title} className="entity-section entity-section-wide">
      <div className="flight" data-gun>
        <p className="form-note">{t("Drag or type what you want: X4Kit works out the value behind it. The values themselves stand on the cards below.")}</p>
        <div className="flight-with">
          {mixed && <label><span>{t("Compared with")}</span>
            <SelectField value={alike ? "same" : "all"} ariaLabel={t("Compared with")} onChange={(v) => setAlike(v === "same")}
              options={[{ value: "same", label: sortOf(gun.class) === "turret" ? t("turrets of its size (%1)", same.length) : t("weapons of its size (%1)", same.length) }, { value: "all", label: t("weapons and turrets of its size (%1)", others.length) }]} /></label>}
          <Button icon={Glyph.Play} variant="quiet" onClick={(e) => {
            const page = e.currentTarget.closest(".entity-page");
            page?.querySelector(".entity-model, .model-canvas")?.scrollIntoView({ block: "nearest", behavior: "smooth" });
            page?.querySelector<HTMLButtonElement>(".view-play button[aria-pressed=false]")?.click();
          }}>{t("Try out")}</Button>
        </div>
        {gunGoals.map((g, i) => {
          const figure = g.of(now), { fields, against } = fieldsOf(g.key, gun, numbers.now);
          if (!(figure > 0) || !fields.length || (g.key === "sustained" && !(now.hot > 0))) return null;
          return <FigureRow key={g.key} id={g.key} {...text[g.key]} digits={g.digits} more={g.more} figure={figure} was={game && g.of(game) > 0 ? g.of(game) : null} line={rows[i].line} others={rows[i].others}
            onType={(v) => commit(aim(g, gun, numbers.now, v))} onSlide={(v) => slide(aim(g, gun, numbers.now, v))} onDone={done}
            values={[...fields, ...against].map((f) => <ValueNote key={f} label={labels.get(f) ?? f} now={sliding?.[f] ?? numbers.now[f]} was={numbers.game?.[f]} />)} />;
        })}
        {now.hot > 0 && (
          <div className="flight-row figure-wide">
            <span className="flight-label" title={t("From cold until it overheats, then silent until it is cold again. In a fight it may fire again a little earlier.")}>{t("A long fight")}</span>
            <div className="outcome-bar">
              {[0, 1].flatMap((n) => [
                <span key={`f${n}`} className="outcome-part outcome-2" style={{ flex: `${now.hot} 1 0` }}><span>{t("fires")}</span><span>{says(now.hot)}</span></span>,
                <span key={`c${n}`} className="outcome-part outcome-1" style={{ flex: `${now.cool} 1 0` }}><span>{t("cools")}</span><span>{says(now.cool)}</span></span>,
              ])}
            </div>
            <span className="flight-rank">{t("fires %1 % of the time", Math.round((now.hot / round) * 100))}</span>
          </div>
        )}
        {(["burst", "sustained"] as const).some((k) => Math.abs(now.listed[k] - now[k]) > now[k] * 0.01) && (
          <p className="form-note">{t("The game's encyclopedia lists %1 MJ/s, and %2 with pauses for cooling: it reckons with averages, here every shot is followed.", formatDecimal(now.listed.burst, 0), formatDecimal(now.listed.sustained, 0))}</p>
        )}
      </div>
    </Section>
  );
}
