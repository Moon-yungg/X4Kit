// "How much it takes": the seconds shields and hull hold out against usual guns, beside the ships of its size. On a ship's page the
// hull is dragged; the shield belongs to the generator, which other ships carry as well: it has the same bars on its own page.
import { useEffect, useMemo, useRef, useState, type ReactNode } from "react";
import { request } from "../bridge";
import { kindById, textValue, useEntities, type Value } from "../entities/model";
import { Border } from "../figures/Border";
import { FigureRow, plain, useSliding, ValueNote } from "../figures/FigureRow";
import { four, lineOf } from "../figures/scale";
import { plainSlots, type Slots } from "../equipment";
import { gameLanguage, useGeneration } from "../game";
import { t } from "../i18n";
import { fireOf, type Numbers } from "../play";
import { Banner, formatDecimal, NumberField, Section, SelectField, Skeleton } from "../ui";
import { usePieces, type Piece } from "./data";
import { holdsEvenly, shieldEvenly, together, usualGuns, whole, type Hold, type Shield } from "./endurance";

const sizeOf = (group?: string) => /\((XS|S|M|L|XL)\)/.exec(group ?? "")?.[1] ?? "S";
const kGuns: Record<string, string> = { S: "Small (S)", M: "Medium (M)", L: "Large (L)" };
const says = (v: number) => (v === Infinity ? t("never") : v < 120 ? t("%1 s", formatDecimal(v, 1, undefined, true)) : t("%1 min", formatDecimal(v / 60, 1, undefined, true)));

function useFire(size: string, count: number) {
  const { pieces, error } = usePieces("weapon", kGuns[size]);
  const guns = useMemo(() => pieces && usualGuns(pieces.filter((p) => {
    const f = p.item.shot && !p.item.shot.missile ? fireOf(p.item) : null;
    return f && f.hull > 0 && f.shield > 0 && !/mining|repair|scrap/.test(p.id);
  })).map((p) => ({ id: p.id, name: p.name, fire: fireOf(p.item, { guns: count })!, disruption: p.item.shot!.disruption ?? 0 })), [pieces, count]);
  return { guns, error };
}

type Gun = NonNullable<ReturnType<typeof useFire>["guns"]>[number];
const against = (g: Gun, count: number, shield: Shield, hull: number): Hold => holdsEvenly(g.fire, count, shield, hull, g.disruption);

function Attack({ size, count, onSize, onCount }: { size: string; count: number; onSize: (s: string) => void; onCount: (n: number) => void }) {
  return (
    <>
      <label><span>{t("Fired at by")}</span><SelectField value={size} ariaLabel={t("Fired at by")} onChange={onSize} options={["S", "M", "L"].map((s) => ({ value: s, label: t("guns of size %1", s) }))} /></label>
      <label><span>{t("How many guns")}</span><SelectField value={String(count)} ariaLabel={t("How many guns")} onChange={(v) => onCount(Number(v))} options={[1, 2, 4, 8, 16, 32].map((n) => ({ value: String(n), label: String(n) }))} /></label>
    </>
  );
}

// What a full bar stands for. It stays as it is while values change, so that a bar is seen to grow or shrink; only one that reaches the end
// or hardly shows any more gets a new one, and not before it is let go. `about`: another question, another scale
function useScale(longest: number, sliding: boolean, about: string): number {
  const held = useRef({ about: "", most: 0 });
  if (held.current.about !== about || (!sliding && (longest > held.current.most * 0.97 || longest < held.current.most * 0.15))) held.current = { about, most: longest * 1.5 };
  return held.current.most;
}

// the value the bars change, to read and to type
function Changes({ label, unit, now, was, onType }: { label: string; unit: string; now: number; was?: number | null; onType: (v: number) => void }): ReactNode {
  return (
    <label data-changes><span>{label}</span>
      <span className="rows-cell"><NumberField value={now} digits={0} min={1} ariaLabel={label} onCommit={onType} /><span className="form-unit">{unit}</span>
        {was != null && was !== now && <small className="form-note">{t("In the game: %1", plain(was))}</small>}</span>
    </label>
  );
}

interface Bar { name: string; shield: number; hull: number; was: number | null }
// one bar for each gun, all to the same scale; the border at the end is dragged
function Bars({ bars, sliding, about, label, onDrag, onDone }: { bars: Bar[]; sliding: boolean; about: string; label: string; onDrag: (bar: number, seconds: number) => void; onDone: () => void }) {
  const most = useScale(Math.max(1, ...bars.flatMap((b) => [b.shield + b.hull, b.was ?? 0]).filter((s) => s < Infinity)), sliding, about);
  return bars.map((b, i) => {
    const all = b.shield + b.hull, share = (v: number) => Math.min(1, v / most);  // (never: the whole width)
    const part = (tone: string, name: string, v: number) => v > 0 && (
      <span className={`outcome-part ${tone}${share(v) < 0.07 ? " outcome-thin" : ""}`} style={{ flex: `0 1 ${share(v) * 100}%` }} title={`${name}: ${says(v)}`}>
        {share(v) >= 0.07 && <>{share(v) >= 0.16 && <span>{name}</span>}<span>{says(v)}</span></>}
      </span>
    );
    return (
      <div key={b.name} className="flight-row figure-wide" data-hold={i}>
        <span className="flight-label">{b.name}</span>
        <div className={sliding ? "outcome-bar" : "outcome-bar outcome-settles"}>
          {part("outcome-1", t("Shield"), b.shield)}
          {b.shield < Infinity && part("outcome-2", t("Hull"), b.hull)}
          {all < Infinity && <Border place={share(all)} label={`${label}: ${b.name}`} title={t("Drag to change it: %1", label)} onMove={(to) => onDrag(i, Math.max(0, to) * most)} onKey={(by) => onDrag(i, all * (1 + by * 0.02))} onDone={onDone} />}
        </div>
        <div className="flight-figure"><span>{says(all)}</span>{b.was !== null && says(b.was) !== says(all) && <small>{t("In the game: %1", says(b.was))}</small>}</div>
      </div>
    );
  });
}

const Card = ({ children }: { children: React.ReactNode }) => <Section title={t("How much it takes")} className="entity-section entity-section-wide">{children}</Section>;

interface Other { macro: string; ship: Numbers; shields: number }
export function ShipEndurance({ macro, group, numbers, onChanges }: {
  macro: string; group?: string; numbers: { now: Numbers; game: Numbers | null }; onChanges: (fields: Record<string, Value>) => void;
}) {
  const generation = useGeneration();
  const own = sizeOf(group), big = own === "L" || own === "XL";
  const [size, setSize] = useState(big ? "L" : own === "M" ? "M" : "S"), [count, setCount] = useState(big ? 8 : own === "M" ? 4 : 2), [chosen, setChosen] = useState<string | null>(null);
  const { guns, error } = useFire(size, count);
  const [slots, setSlots] = useState<Slots | null>(null), [others, setOthers] = useState<Other[] | null>(null), [failed, setFailed] = useState("");
  const ships = useEntities("ship").rows;
  const beside = useMemo(() => (ships ?? []).filter((r) => r.group === group && r.macro && r.macro.toLowerCase() !== macro.toLowerCase()), [ships, group, macro]);
  const asked = beside.map((r) => r.macro).join("\n");
  useEffect(() => {
    let live = true;
    request<Slots>("model.slots", { name: macro, lang: gameLanguage() }).then((s) => live && setSlots(plainSlots(s)), (e: Error) => live && setFailed(e.message));
    return () => void (live = false);
  }, [macro, generation]);
  useEffect(() => {
    if (!asked) return;
    let live = true;
    request<Other[]>("model.flights", { macros: asked.split("\n") }).then((o) => live && setOthers(o), (e: Error) => live && setFailed(e.message));
    return () => void (live = false);
  }, [asked, generation]);
  // (the shields in a group cover the turrets or engines of that group)
  const places = useMemo(() => slots?.slots.filter((s) => s.kind === "shield" && !s.group) ?? [], [slots]);
  // what fits, whatever size its own page says: a mod's hulls and generators may go by a word of their own
  const fits = useMemo(() => slots && new Set(places.flatMap((p) => (slots.fits[p.fits] ?? []).map((i) => slots.items[i].macro.toLowerCase()))), [places, slots]);
  const generators = usePieces("shield", undefined, fits);
  const fitting = useMemo(() => (generators.pieces ?? []).filter((p) => (p.item.values.capacity ?? 0) > 0), [generators.pieces]);
  const { sliding, slide, done } = useSliding<number>((v) => commit(v));

  const hull = numbers.now.hull ?? 0;
  if (error || generators.error || failed) return <Card><Banner severity="danger">{error || generators.error || failed}</Banner></Card>;
  if (!(hull > 0)) return null;
  if (!guns || !slots || !generators.pieces) return <Card><Skeleton /></Card>;
  const shield = chosen === "" ? undefined : (fitting.find((f) => f.macro === chosen) ?? fitting.find((f) => /_arg_.*standard_01_mk1/.test(f.id)) ?? fitting[0]);
  const now = sliding ?? hull, own_ = together(shield?.item.values, places.length, numbers.now as Record<string, number>);
  const commit = (v: number) => v !== hull && onChanges({ hull: textValue(String(v)) });
  const before = numbers.game && together(shield?.item.values, places.length, numbers.game as Record<string, number>);
  const bars = guns.map((g) => ({ name: g.name, ...against(g, count, own_, now), was: before && whole(against(g, count, before, numbers.game!.hull ?? 0)) }));
  // the hull that holds out for so long
  const hullFor = (gun: number, seconds: number) => {
    let low = 1, high = hull * 50;
    for (let i = 0; i < 40; ++i) {
      const mid = (low + high) / 2;
      if (whole(against(guns[gun], count, own_, mid)) < seconds) low = mid;
      else high = mid;
    }
    return Math.max(1, Math.round(four(high)));
  };
  const names = new Map(beside.map((r) => [r.macro!, r.name]));
  const first = guns.findIndex((g) => whole(against(g, count, own_, hull)) < Infinity), gun = guns[first];
  const with_ = (ship: Numbers, n: number) => (gun ? whole(against(gun, count, together(shield?.item.values, n, ship as Record<string, number>), ship.hull ?? 0)) : 0);
  const mine = with_({ ...numbers.now, hull: now }, places.length);
  const held = (others ?? []).flatMap((o) => ((o.ship.hull ?? 0) > 0 ? [{ name: names.get(o.macro) ?? o.macro, figure: with_(o.ship, o.shields) }] : [])).filter((o) => o.figure > 0);
  // one that never falls to this gun stands at the end of the line
  const longest = Math.max(mine, ...held.map((o) => o.figure).filter((f) => f < Infinity)), figures = held.map((o) => ({ ...o, figure: Math.min(longest, o.figure) }));
  const was = numbers.game ? with_(numbers.game, places.length) : null;
  const delay = shield?.item.values.delay ?? 0;
  return (
    <Card>
      <div className="flight" data-endurance>
        <p className="form-note" title={t("Every shot hits, and the guns, all on one ship, pause to cool. Crew, equipment mods and the difficulty are left out.")}>{t("Seconds until it is destroyed when every shot hits. Drag the end of a bar to change the hull.")}</p>
        <div className="flight-with">
          {fitting.length > 0 && <label><span>{places.length > 1 ? t("Shield generators (%1)", places.length) : t("Shield generator")}</span>
            <SelectField value={shield?.macro ?? ""} ariaLabel={t("Shield generator")} onChange={setChosen} options={[...fitting.map((f) => ({ value: f.macro!, label: f.name })), { value: "", label: t("none") }]} /></label>}
          <Attack size={size} count={count} onSize={setSize} onCount={setCount} />
          <Changes label={t("Hull")} unit={t("MJ")} now={now} was={numbers.game?.hull} onType={commit} />
        </div>
        <Bars bars={bars} sliding={sliding !== null} about={[macro, shield?.macro, size, count].join()} label={t("Hull")} onDrag={(i, s) => slide(hullFor(guns.findIndex((g) => g.name === bars[i].name), s))} onDone={done} />
        {gun && mine > 0 && mine < Infinity && <FigureRow id="hold" label={t("Among the ships of its size")} help={t("All with the same shield generator, against: %1", gun.name)} unit={t("s")} digits={1} more ends={[t("fragile"), t("tough")]}
          figure={mine} was={was !== null && was < Infinity ? was : null} others={figures} line={lineOf({ more: true }, figures.map((f) => f.figure), [with_(numbers.now, places.length), ...(was && was < Infinity ? [was] : [])])}
          onType={(v) => commit(hullFor(first, v))} onSlide={(v) => slide(hullFor(first, v))} onDone={done}
          values={<ValueNote label={t("Hull")} now={now} was={numbers.game?.hull} />} />}
        {shield && delay > 0 && <p className="form-note">{own_.stability > 0 ? t("The shield also recharges under fire, except from guns that disrupt shields.") : t("The shield recharges only after %1 s without a hit.", formatDecimal(delay))}</p>}
      </div>
    </Card>
  );
}

export function ShieldEndurance({ macro, group, numbers, onChanges }: {
  macro: string; group?: string; numbers: { now: Numbers; game: Numbers | null }; onChanges: (fields: Record<string, Value>) => void;
}) {
  const own = sizeOf(group), big = own === "L" || own === "XL";
  const [size, setSize] = useState(big ? "L" : own === "M" ? "M" : "S"), [count, setCount] = useState(big ? 8 : own === "M" ? 4 : 2);
  const { guns, error } = useFire(size, count), all = usePieces("shield", group);
  const { sliding, slide, done } = useSliding<Record<string, number>>((v) => commit(v));
  const now = { ...numbers.now, ...sliding } as Record<string, number>, capacity = numbers.now.capacity ?? 0;
  if (error || all.error) return <Card><Banner severity="danger">{error || all.error}</Banner></Card>;
  if (!(capacity > 0)) return null;
  if (!guns || !all.pieces) return <Card><Skeleton /></Card>;
  const commit = (v: Record<string, number>) => Object.entries(v).some(([k, x]) => numbers.now[k] !== x) && onChanges(Object.fromEntries(Object.entries(v).map(([k, x]) => [k, textValue(String(x))])));
  // (with a hull that never gives in, so that the shield alone is looked at)
  const lasts = (g: Gun, v: Numbers) => shieldEvenly(g.fire, count, together(v as Record<string, number>, 1), g.disruption);
  const bars = guns.map((g) => ({ name: g.name, shield: lasts(g, now), hull: 0, was: numbers.game ? lasts(g, numbers.game) : null }));
  const capacityFor = (gun: number, seconds: number) => {
    let low = 1, high = capacity * 50;
    for (let i = 0; i < 40; ++i) {
      const mid = (low + high) / 2;
      if (lasts(guns[gun], { ...now, capacity: mid }) < seconds) low = mid;
      else high = mid;
    }
    return Math.max(1, Math.round(four(high)));
  };
  const full = (v: Numbers) => ((v.rate ?? 0) > 0 && (v.capacity ?? 0) > 0 ? (v.delay ?? 0) + v.capacity / v.rate : 0);
  const rest = all.pieces.filter((p: Piece) => p.macro!.toLowerCase() !== macro.toLowerCase());
  const row = (id: string, of: (v: Numbers) => number, more: boolean, about: { label: string; unit: string; ends: [string, string]; help: string }, set: (v: number) => Record<string, number>, digits: number, field: string) => {
    const figures = rest.map((p) => ({ name: p.name, figure: of(p.item.values) })).filter((o) => o.figure > 0), was = numbers.game && of(numbers.game) > 0 ? of(numbers.game) : null;
    const label = t(kindById("shield")?.sections.flatMap((s) => s.fields).find((f) => f.key === field)?.label ?? field);
    return of(now) > 0 && <FigureRow id={id} {...about} digits={digits} more={more} figure={of(now)} was={was} others={figures} line={lineOf({ more }, figures.map((f) => f.figure), [of(numbers.now), ...(was ? [was] : [])])}
      onType={(v) => commit(set(v))} onSlide={(v) => slide(set(v))} onDone={done} values={<ValueNote label={label} now={now[field]} was={numbers.game?.[field]} />} />;
  };
  return (
    <Card>
      <div className="flight" data-endurance>
        <p className="form-note" title={t("Every shot hits, and the guns, all on one ship, pause to cool. Crew, equipment mods and the difficulty are left out.")}>{t("Seconds until the shield is down when every shot hits. Drag the end of a bar to change its capacity.")}</p>
        <div className="flight-with"><Attack size={size} count={count} onSize={setSize} onCount={setCount} />
          <Changes label={t("Capacity")} unit={t("MJ")} now={now.capacity} was={numbers.game?.capacity} onType={(v) => commit({ capacity: v })} /></div>
        <Bars bars={bars} sliding={sliding !== null} about={[macro, size, count].join()} label={t("Capacity")} onDrag={(i, s) => slide({ capacity: capacityFor(i, s) })} onDone={done} />
        {row("capacity", (v) => v.capacity ?? 0, true, { label: t("Among those of its size"), unit: t("MJ"), ends: [t("weak"), t("strong")], help: t("The capacity beside all shield generators of its size.") }, (v) => ({ capacity: Math.max(1, Math.round(four(v))) }), 0, "capacity")}
        {row("full", full, false, { label: t("Full again after"), unit: t("s"), ends: [t("slow"), t("fast")], help: t("From empty, without another hit: the delay and then the recharging.") },
          (v) => ({ rate: four(now.capacity / Math.max(0.1, v - (now.delay ?? 0))) }), 1, "rate")}
      </div>
    </Card>
  );
}
