// "How it flies": what the numbers of a ship's flight come to, beside all ships of its size. A figure is dragged or typed, and
// the value behind it follows (flightGoals.ts); the values themselves stand on the cards below.
import { useEffect, useMemo, useState } from "react";
import { request } from "../bridge";
import { kindById, textValue, useEntities, type Value } from "../entities/model";
import { FigureRow, plain, useSliding, ValueNote } from "../figures/FigureRow";
import { lineOf } from "../figures/scale";
import { plainSlots, type Slots } from "../equipment";
import { gameLanguage, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { withoutForm, type Numbers, type PlayData, type PlayItem } from "../play";
import { Banner, Button, Section, SelectField, Skeleton } from "../ui";
import { flies, goals, held, reach, type Goal, type GoalKey, type Hull } from "./flightGoals";

interface Other { macro: string; type: string; ship: Numbers; jerk: Numbers; steering: Hull["steering"]; engines: number }

const words = (): Record<GoalKey, { label: string; unit: string; ends: [string, string]; help: string }> => ({
  speed: { label: t("Top speed"), unit: t("m/s"), ends: [t("slow"), t("fast")], help: t("Without boost and travel drive.") },
  up: { label: t("Up to top speed"), unit: t("s"), ends: [t("sluggish"), t("lively")], help: t("From a stand to its top speed.") },
  stop: { label: t("Stopping distance"), unit: t("m"), ends: [t("long"), t("short")], help: t("From its top speed to a stand.") },
  turn: { label: t("Turning around (180\u00B0)"), unit: t("s"), ends: [t("clumsy"), t("nimble")], help: t("Half a turn to the side, on the spot.") },
  pitch: { label: t("Nose up (180\u00B0)"), unit: t("s"), ends: [t("clumsy"), t("nimble")], help: t("Half a loop, on the spot.") },
  roll: { label: t("Rolling"), unit: t("\u00B0/s"), ends: [t("slow"), t("fast")], help: t("Around its own long axis.") },
});

// as the form shows them: a factor in percent
const raw = (field: string, v: number) => (field.startsWith("acc_") ? `${plain(v * 100)}\u00A0%` : plain(v));

const start = (items: { value: string }[]) => (items.find((i) => /_arg_.*allround_01_mk1/.test(i.value)) ?? items.find((i) => /allround_01_mk1/.test(i.value)) ?? items[0])?.value ?? "";

export function FlightCard({ macro, group, numbers, onChanges }: {
  macro: string;
  group?: string;  // ships of its size
  numbers: { now: Numbers; game: Numbers | null };  // the form's, as typed and as the game has them
  onChanges: (fields: Record<string, Value>) => void;
}) {
  const generation = useGeneration();
  const [slots, setSlots] = useState<Slots | null>(null), [data, setData] = useState<PlayData | null>(null), [error, setError] = useState("");
  const [others, setOthers] = useState<Other[] | null>(null);
  const [engine, setEngine] = useState(""), [thruster, setThruster] = useState(""), [role, setRole] = useState(false);
  const { sliding, slide, done } = useSliding<Numbers>((v) => commit(v));
  const ships = useEntities("ship").rows;

  const engines = useMemo(() => {
    const seen = new Map<string, string>();
    for (const s of slots?.slots ?? []) if (s.kind === "engine") for (const i of slots!.fits[s.fits] ?? []) seen.set(slots!.items[i].macro, slots!.items[i].name || slots!.items[i].macro);
    return [...seen].map(([value, label]) => ({ value, label })).sort((a, b) => a.label.localeCompare(b.label));
  }, [slots]);
  useEffect(() => {
    let live = true;
    setError("");
    request<Slots>("model.slots", { name: macro, lang: gameLanguage() }).then(async (s) => {
      const fits = new Set(s.slots.filter((x) => x.kind === "engine").flatMap((x) => (s.fits[x.fits] ?? []).map((i) => s.items[i].macro)));
      const d = fits.size ? await request<PlayData>("model.play", { name: macro, macros: [...fits], lang: gameLanguage() }) : null;
      if (live) (setSlots(plainSlots(s)), setData(d));
    }).catch((e: Error) => live && setError(e.message));
    return () => void (live = false);
  }, [macro, generation]);
  const beside = useMemo(() => (ships ?? []).filter((r) => r.group === group && r.macro && r.macro.toLowerCase() !== macro.toLowerCase()), [ships, group, macro]);
  const asked = beside.map((r) => r.macro).join("\n");
  useEffect(() => {
    if (!asked) return;
    let live = true;
    request<Other[]>("model.flights", { macros: asked.split("\n") }).then((o) => live && setOthers(o), (e: Error) => live && setError(e.message));
    return () => void (live = false);
  }, [asked, generation]);

  const chosen = engine || start(engines), jet = thruster || start((data?.thrusters ?? []).map((x) => ({ value: x.macro })));
  const drive = useMemo(() => ({ engine: (data?.items[chosen] ?? null) as PlayItem | null, thruster: data?.thrusters.find((x) => x.macro === jet) ?? null }), [data, chosen, jet]);
  const hull = (values: Numbers): Hull => ({ ship: { ...data!.jerk, ...withoutForm(data!.ship!), ...values }, steering: data!.steering, engines: data!.engines ?? 1 });
  const mine = useMemo(() => (data?.ship ? hull(numbers.now) : null), [data, numbers]);
  const shown = useMemo(() => (mine && sliding ? { ...mine, ship: { ...mine.ship, ...sliding } } : mine), [mine, sliding]);
  const now = useMemo(() => shown && flies(shown, drive), [shown, drive]);
  const saved = useMemo(() => mine && flies(mine, drive), [mine, drive]);
  const game = useMemo(() => (data?.ship && numbers.game ? flies(hull(numbers.game), drive) : null), [data, numbers, drive]);

  // the others fly with the same drive: it is the hulls that are compared
  const type = data?.type;
  const alike = useMemo(() => (others ?? []).filter((o) => type && o.type === type), [others, type]);
  const names = useMemo(() => new Map(beside.map((r) => [r.macro!, r.name])), [beside]);
  const all = useMemo(() => (role ? alike : (others ?? [])).flatMap((o) => {
    const f = flies({ ship: { ...o.jerk, ...o.ship }, steering: o.steering, engines: o.engines }, drive);
    return f && o.engines ? [{ name: names.get(o.macro) ?? o.macro, figures: goals.map((g) => g.of(f)) }] : [];
  }), [others, alike, role, drive, names]);
  const rows = useMemo(() => goals.map((g, i) => {
    const figures = all.map((o) => ({ name: o.name, figure: o.figures[i] })).filter((o) => o.figure > 0);
    // (not from what is being dragged: the line would run away under the pointer)
    return { others: figures, line: lineOf(g, figures.map((o) => o.figure), [saved, game].flatMap((f) => (f && g.of(f) > 0 ? [g.of(f)] : []))) };
  }), [all, saved, game]);

  const commit = (values: Numbers | null) => {
    if (mine && values && Object.entries(values).some(([k, v]) => held(mine.ship, k) !== v)) onChanges(Object.fromEntries(Object.entries(values).map(([k, v]) => [k, textValue(String(v))])));
  };
  if (slots && !data) return null;  // nothing to fly with
  const title = t("How it flies");
  if (error) return <Section title={title} className="entity-section entity-section-wide"><Banner severity="danger">{error}</Banner></Section>;
  if (!data?.ship || !now || !mine) return data ? null : <Section title={title} className="entity-section entity-section-wide"><Skeleton /></Section>;

  const labels = new Map((kindById("ship")?.sections ?? []).flatMap((s) => s.fields).map((f) => [f.key, t(f.label)]));
  const text = words();
  const row = (g: Goal, i: number) => {
    const w = text[g.key], figure = g.of(now);
    if (!(figure > 0)) return null;
    return <FigureRow key={g.key} id={g.key} {...w} digits={g.digits} more={g.more} figure={figure} was={game && g.of(game)} line={rows[i].line} others={rows[i].others}
      onType={(v) => commit(reach(g, mine, drive, v))} onSlide={(v) => slide(reach(g, mine, drive, v))} onDone={done}
      values={g.fields.map((f) => <ValueNote key={f} label={labels.get(f) ?? f} now={held(shown!.ship, f)} was={numbers.game ? held(numbers.game, f) : undefined} text={(v) => raw(f, v)} />)} />;
  };
  return (
    <Section title={title} className="entity-section entity-section-wide">
      <div className="flight" data-flight>
        <p className="form-note">{t("Drag or type what you want: X4Kit works out the value behind it. The values themselves stand on the cards below.")}</p>
        <div className="flight-with">
          <label><span>{t("Engine")}</span><SelectField value={chosen} ariaLabel={t("Engine")} onChange={setEngine} options={engines} /></label>
          {data.thrusters.length > 0 && <label><span>{t("Thrusters")}</span><SelectField value={jet} ariaLabel={t("Thrusters")} onChange={setThruster} options={data.thrusters.map((x) => ({ value: x.macro, label: x.name || x.macro }))} /></label>}
          {alike.length > 1 && <label title={t("All of them fly with the engine and thrusters chosen here.")}><span>{t("Compared with")}</span>
            <SelectField value={role ? "role" : "all"} ariaLabel={t("Compared with")} onChange={(v) => setRole(v === "role")}
              options={[{ value: "all", label: t("all ships of its size (%1)", others!.length) }, { value: "role", label: t("ships for the same job (%1)", alike.length) }]} /></label>}
          <Button icon={Glyph.Play} variant="quiet" onClick={(e) => {
            const page = e.currentTarget.closest(".entity-page");
            page?.querySelector(".entity-model, .model-canvas")?.scrollIntoView({ block: "nearest", behavior: "smooth" });
            page?.querySelector<HTMLButtonElement>(".view-play button[aria-pressed=false]")?.click();
          }}>{t("Fly it")}</Button>
        </div>
        {goals.map(row)}
      </div>
    </Section>
  );
}
