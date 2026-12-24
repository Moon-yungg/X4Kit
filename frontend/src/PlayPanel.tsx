// "Try out" in the 3D view: a ship accelerates, boosts, travels, turns and fires, or is flown with the keyboard; a gun
// fires. The numbers are worked out from the game's values (play.ts), with the page's unsaved changes, beside the
// game's own and another ship's.
import { useEffect, useMemo, useRef, useState } from "react";
import { createPortal } from "react-dom";
import { request } from "./bridge";
import { useEntities } from "./entities/model";
import { chosen, type Choices, type Slots } from "./equipment";
import type { FiringRange } from "./firingRange";
import { gameLanguage, t } from "./i18n";
import type { ModelScene } from "./modelScene";
import { braking, fireOf, flightOf, halfTurn, runUp, withShot, type Fire, type Flight, type Numbers, type PlayData, type PlayItem } from "./play";
import type { Controls, PlayGun, PlayStage, PlayState } from "./playStage";
import { Button, cx, formatDecimal, Picker, Select, Spinner } from "./ui";
import "./PlayPanel.css";

export interface PlayValues {
  now: Numbers;
  game: Numbers | null;  // null: the mod's own, there is nothing to compare with
}

type Programme = "accelerate" | "boost" | "travel" | "turn" | "fire" | "fly";
const kKeys = new Set(["ArrowLeft", "ArrowRight", "ArrowUp", "ArrowDown", "KeyW", "KeyS", "KeyA", "KeyD", "ShiftLeft", "ShiftRight", "KeyT", "Space"]);
// Whether a key pressed there flies the ship. A click into the picture or beside it leaves the focus on some box around the
// view, so everything counts that does not itself want keys
const kTyping = "textarea, select, [contenteditable=true], [role=dialog], [role=listbox], [role=menu], input:not([type=checkbox], [type=radio], [type=button])";
const kPressed = "button, a, input, summary, [role=button], [role=tab], [role=option], [role=treeitem]";
export const fliesFrom = (at: Element, root: Element) => !at.closest(kTyping) && (root.contains(at) || !at.closest(kPressed));

const kPatience = 24;  // seconds a programme may take on the screen

const n = (v: number, digits = 0) => formatDecimal(v, digits, undefined, true);
const metres = (v: number) => (v >= 1000 ? t("%1 km", n(v / 1000, 1)) : t("%1 m", n(v)));
const seconds = (v: number) => t("%1 s", n(v, v < 10 ? 1 : 0));
const same = (a: Numbers, b: Numbers) => Object.keys({ ...a, ...b }).every((k) => a[k] === b[k]);

const still: Controls = { throttle: 0, yaw: 0, pitch: 0, roll: 0, fire: false };

// what the controls do in a programme, from how far it has got
function script(p: Programme, f: Flight | null, guns: PlayGun[]): (s: PlayState) => Controls {
  const longest = Math.min(40, Math.max(6, ...guns.map((g) => (g.fire.hot ? g.fire.hot + g.fire.cool : 0))));
  if (p === "fire") return (s) => ({ ...still, fire: true, done: s.time > longest });
  if (!f) return () => ({ ...still, done: true });
  let brake = 0;  // since when
  const until = (fast: (s: PlayState) => boolean, steer: Partial<Controls>) => (s: PlayState): Controls => {
    if (!brake && fast(s)) brake = s.time;
    return brake ? { ...still, done: s.time - brake > 0.5 && (s.motion?.speed ?? 0) <= 0 } : { ...still, throttle: 1, ...steer };
  };
  if (p === "accelerate") return until((s) => s.time > runUp(f).time + 1, {});
  if (p === "boost") return until((s) => (s.motion?.boost ?? 0) <= 0 && s.time > 0, { boost: true });
  if (p === "travel") return until((s) => (s.motion?.speed ?? 0) >= f.travel * 0.999 && s.time > f.travelCharge, { travel: true });
  return (s) => {
    const m = s.motion!, rest = 180 - s.turned, stops = m.yaw ** 2 / Math.max(f.yawAcc, 1e-6) / 2;
    return { ...still, yaw: rest > stops ? 1 : 0, done: s.time > 0.2 && m.yaw <= 0 };
  };
}

function lasts(p: Programme, f: Flight | null): number {
  if (!f || p === "fire" || p === "fly") return 0;
  if (p === "accelerate") return runUp(f).time + 1 + braking(f, f.speed).time;
  if (p === "boost") return f.boostTime + braking(f, f.boost).time;
  if (p === "travel") return f.travelCharge + f.travelAttack + runUp(f).time + braking(f, f.travel).time;
  return halfTurn(f.yaw, f.yawAcc);
}

// a row of the running numbers' bars
function Bar({ name, share, look, says = "" }: { name: string; share: number; look?: string | false; says?: string }) {
  return <><span>{name}</span><span className={cx("play-bar", look)}><i style={{ width: `${Math.min(1, share) * 100}%` }} /></span><span>{says}</span></>;
}

interface Column { title: string; flight: Flight | null }

function FlightTable({ columns }: { columns: Column[] }) {
  const rows: [string, (f: Flight) => string][] = [
    [t("Top speed"), (f) => t("%1 m/s", n(f.speed))],
    [t("Reaches it in"), (f) => { const r = runUp(f); return `${seconds(r.time)}, ${metres(r.distance)}`; }],
    [t("Stops from it in"), (f) => { const b = braking(f, f.speed); return `${seconds(b.time)}, ${metres(b.distance)}`; }],
    [t("With boost"), (f) => (f.boost ? t("%1 m/s for %2 s", n(f.boost), n(f.boostTime)) : "\u2013")],
    [t("Travel drive"), (f) => (f.travel ? t("%1 m/s after %2 s", n(f.travel), n(f.travelCharge + f.travelAttack)) : "\u2013")],
    [t("Stops from travel in"), (f) => { const b = braking(f, f.travel); return f.travel ? `${seconds(b.time)}, ${metres(b.distance)}` : "\u2013"; }],
    [t("Turn rate"), (f) => t("%1\u00B0/s", n(f.yaw))],
    [t("Half a turn in"), (f) => (f.yaw ? seconds(halfTurn(f.yaw, f.yawAcc)) : "\u2013")],
    [t("Pitches"), (f) => t("%1\u00B0/s", n(f.pitch))],
  ];
  return (
    <table data-play="flight">
      <thead><tr><th>{t("Flight")}</th>{columns.map((c) => <th key={c.title}>{c.title}</th>)}</tr></thead>
      <tbody>
        {rows.map(([label, of]) => {
          const cells = columns.map((c) => (c.flight ? of(c.flight) : "\u2013"));
          return <tr key={label}><td>{label}</td>{cells.map((c, i) => <td key={i} className={cx(i > 0 && c !== cells[0] && "play-changed")}>{c}</td>)}</tr>;
        })}
      </tbody>
    </table>
  );
}

function GunTable({ guns, game }: { guns: { name: string; count: number; fire: Fire }[]; game: Fire | null }) {
  const row = (name: string, count: number, f: Fire) => (
    <tr key={name}>
      <td>{count > 1 ? `${count} \u00D7 ${name}` : name}</td>
      <td>{n(f.burst * count)}</td><td>{n(f.sustained * count)}</td>
      <td>{metres(f.range)}</td>
      <td>{f.beam ? t("at once") : seconds(f.flight)}</td>
      <td>{f.hot ? t("%1 s, cools %2 s", n(f.hot, 1), n(f.cool, 1)) : t("never")}</td>
    </tr>
  );
  const all = (of: (f: Fire) => number) => guns.reduce((s, g) => s + g.count * of(g.fire), 0);
  return (
    <table data-play="guns">
      <thead><tr>
        <th>{t("Weapons")}</th>
        <th title={t("Damage per second while it fires, shield and hull damage together.")}>{t("Damage/s")}</th>
        <th title={t("Damage per second over a long fight, with the pauses for cooling down.")}>{t("Sustained")}</th>
        <th>{t("Range")}</th>
        <th title={t("How long a shot flies to its full range.")}>{t("Flight time")}</th>
        <th title={t("How long it fires until it overheats, and how long it then takes to cool down.")}>{t("Overheats after")}</th>
      </tr></thead>
      <tbody>
        {guns.map((g) => row(game ? t("With your changes") : g.name, g.count, g.fire))}
        {game && row(t("In the game"), 1, game)}
        {guns.length > 1 && <tr><td>{t("All together")}</td><td>{n(all((f) => f.burst))}</td><td>{n(all((f) => f.sustained))}</td><td /><td /><td /></tr>}
      </tbody>
    </table>
  );
}

export function PlayPanel({ scene, name, title, equipment, equip, values, range, over, root }: {
  scene: ModelScene;
  name: string;
  title: string;
  equipment: Slots | null;
  equip: Choices;
  values: PlayValues | null;
  range: FiringRange | null;   // a gun's own page
  over: HTMLElement | null;    // where the running numbers go, on the picture
  root: HTMLElement | null;    // the view
}) {
  const [data, setData] = useState<PlayData | null>(null);
  const [error, setError] = useState("");
  const [thruster, setThruster] = useState("");
  const [other, setOther] = useState<{ id: string; name: string; data: PlayData } | null>(null);
  const [picking, setPicking] = useState(false);
  const [running, setRunning] = useState<Programme | "">("");
  const [state, setState] = useState<PlayState | null>(null);
  const stage = useRef<PlayStage | null>(null);
  const held = useRef(new Set<string>());
  const throttle = useRef(0);
  const travel = useRef(false);

  const hung = useMemo(() => (equipment?.slots ?? []).flatMap((s) => {
    const macro = chosen(s, equip);
    return macro && s.kind !== "shield" ? [{ slot: s.name, kind: s.kind, macro }] : [];
  }), [equipment, equip]);
  const wanted = useMemo(() => [...new Set(hung.map((h) => h.macro))].sort().join("\n"), [hung]);
  useEffect(() => {
    let live = true;
    setError("");
    request<PlayData>("model.play", { name, macros: wanted ? wanted.split("\n") : [], lang: gameLanguage() }).then((d) => live && setData(d), (e: Error) => live && setError(e.message));
    return () => {
      live = false;
    };
  }, [name, wanted, values]);  // (values: saved, the game was read again)

  const ship = data?.ship;
  const jets = data?.thrusters.find((x) => x.macro === thruster) ?? data?.thrusters.find((x) => /allround_01_mk1/.test(x.macro)) ?? data?.thrusters[0] ?? null;
  const engines = useMemo(() => hung.filter((h) => h.kind === "engine").flatMap((h) => data?.items[h.macro] ?? []), [hung, data]);
  const flight = useMemo(() => (ship ? flightOf({ ...data?.jerk, ...ship, ...values?.now }, engines, jets, data?.steering) : null), [ship, values, engines, jets, data]);
  const before = useMemo(() => (ship && values?.game && !same(flightKeys(values.game), flightKeys(values.now)) ? flightOf({ ...data?.jerk, ...withoutForm(ship), ...values.game }, engines, jets, data?.steering) : null), [ship, values, engines, jets, data]);
  // another ship of its size flies with the same engines, as many as it has places for
  const beside = useMemo(() => (other?.data.ship && engines[0] ? flightOf({ ...other.data.jerk, ...other.data.ship }, Array<PlayItem>(other.data.engines || 1).fill(engines[0]), jets, other.data.steering) : null), [other, engines, jets]);

  const guns = useMemo<PlayGun[]>(() => {
    if (!data) return [];
    const about = (macro: string) => equipment?.items.find((i) => i.macro.toLowerCase() === macro.toLowerCase());
    const of = (slot: string, item: PlayItem | null | undefined, turns: FiringRange | null): PlayGun[] => {
      const fire = item && fireOf(item);
      return item && fire ? [{ slot, item, fire, range: turns }] : [];
    };
    if (!data.ship) return Object.values(data.items).flatMap((i) => of("", i && withShot({ ...i, values: { ...i.values, ...values?.now }, name: title }, values?.now ?? {}), range));
    return hung.filter((h) => h.kind !== "engine").flatMap((h) => of(h.slot, data.items[h.macro] && { ...data.items[h.macro]!, name: about(h.macro)?.name || h.macro }, about(h.macro)?.range ?? null));
  }, [data, equipment, hung, values, range, title]);
  // a gun's own page with changes: how it fires in the game, below
  const gameGun = useMemo(() => {
    const item = !data?.ship && values?.game && Object.values(data?.items ?? {})[0];
    if (!item || same(values.game!, values.now)) return null;
    const fire = fireOf(withShot({ ...item, values: values.game! }, values.game!));
    return fire && guns[0] && JSON.stringify(fire) !== JSON.stringify(guns[0].fire) ? fire : null;
  }, [data, values, guns]);
  const kinds = useMemo(() => {
    const by = new Map<string, { name: string; count: number; fire: Fire }>();
    for (const g of guns) {
      const k = by.get(g.item.macro);
      if (k) ++k.count;
      else by.set(g.item.macro, { name: g.item.name || g.item.macro, count: 1, fire: g.fire });
    }
    return [...by.values()].sort((a, b) => b.count * b.fire.burst - a.count * a.fire.burst);
  }, [guns]);

  const haste = running && lasts(running, flight) > kPatience ? Math.ceil(lasts(running, flight) / kPatience) : 1;
  const start = (p: Programme) => {
    held.current.clear();
    throttle.current = 0;
    travel.current = false;
    const long = lasts(p, flight);
    setRunning(p);
    setState(null);
    const steps = script(p, flight, guns);
    stage.current = scene.play({
      flight, guns, chase: p === "fly", view: p === "fly" ? "behind" : p === "fire" ? "side" : undefined, haste: long > kPatience ? Math.ceil(long / kPatience) : 1,
      control: p !== "fly" ? steps : () => {
        const k = held.current, on = (a: string, b: string) => (k.has(a) ? 1 : 0) - (k.has(b) ? 1 : 0);
        throttle.current = Math.max(-1, Math.min(1, throttle.current + on("KeyW", "KeyS") / 60));
        const boost = k.has("ShiftLeft") || k.has("ShiftRight");
        if (boost || k.has("KeyS")) travel.current = false;
        return { throttle: throttle.current, yaw: on("ArrowRight", "ArrowLeft"), pitch: on("ArrowUp", "ArrowDown"), roll: on("KeyD", "KeyA"), boost, travel: travel.current, fire: k.has("Space") };
      },
      onState: setState,
    });
    if (p === "fly") root?.querySelector<HTMLElement>(".play")?.focus();
  };

  // the first thing to see: what it is about
  const begun = useRef(false);
  const ready = !!data && (!!flight || guns.length > 0);
  useEffect(() => {
    if (begun.current || !ready) return;
    begun.current = true;
    start(flight ? "fly" : "fire");
    root?.querySelector(".play")?.scrollIntoView({ block: "nearest", behavior: "smooth" });
  });
  useEffect(() => () => void scene.play(null), [scene]);
  // changed numbers: the flight goes on with them, guns begin anew
  useEffect(() => stage.current?.renew(flight), [flight]);
  const armed = guns.map((g) => `${g.slot}:${g.item.macro}:${JSON.stringify(g.fire)}`).join();
  const had = useRef(armed);
  useEffect(() => {
    if (had.current !== armed && begun.current && (running === "fire" || running === "fly")) start(running);
    had.current = armed;
  }, [armed]);

  useEffect(() => {
    if (running !== "fly" || !root) return;
    const down = (e: KeyboardEvent) => {
      if (!kKeys.has(e.code) || e.ctrlKey || e.altKey || e.metaKey || !root.clientWidth || !(e.target instanceof Element) || !fliesFrom(e.target, root)) return;  // (no width: another tab is in front)
      e.preventDefault();  // (Space would press the button, arrows scroll)
      e.stopPropagation();
      if (e.code === "KeyT" && !e.repeat && (travel.current = !travel.current)) throttle.current = 1;  // (switched off, it flies on)
      held.current.add(e.code);
    };
    const up = (e: KeyboardEvent) => {
      if (held.current.delete(e.code)) e.preventDefault();
    };
    const none = () => held.current.clear();
    window.addEventListener("keydown", down, true);
    window.addEventListener("keyup", up, true);
    window.addEventListener("blur", none);
    return () => {
      window.removeEventListener("keydown", down, true);
      window.removeEventListener("keyup", up, true);
      window.removeEventListener("blur", none);
    };
  }, [running, root]);

  const ships = useEntities(picking ? "ship" : undefined);
  const size = ships.rows?.find((r) => r.macro?.toLowerCase() === name.toLowerCase())?.group;
  const compare = (id: string) => {
    setPicking(false);
    const row = ships.rows?.find((r) => r.id === id);
    if (row?.macro) request<PlayData>("model.play", { name: row.macro, macros: [], lang: gameLanguage() }).then((d) => setOther({ id, name: row.name, data: d }), (e: Error) => setError(e.message));
  };

  if (error) return <div className="play"><p className="error">{error}</p></div>;
  if (!data) return <div className="play"><Spinner /></div>;
  const programmes: [Programme, string, boolean][] = [
    ["fly", t("Fly it yourself"), !!flight],
    ["accelerate", t("Speed up and stop"), !!flight],
    ["boost", t("Boost"), !!flight?.boost],
    ["travel", t("Travel drive"), !!flight?.travel],
    ["turn", t("Turn around"), !!flight?.yaw],
    ["fire", t("Fire"), guns.length > 0],
  ];
  const m = state?.motion;
  const nameOf = (macro: string) => guns.find((g) => g.item.macro === macro)?.item.name || macro;
  return (
    <>
      {over && state && createPortal(
        <div className="play-over">
          {m && <div className="play-speed">{t("%1 m/s", n(m.speed))}</div>}
          <div className="play-line">
            {[seconds(state.time), m && running !== "turn" && running !== "fire" && metres(state.distance), running === "turn" && t("%1\u00B0", n(state.turned)), haste > 1 && t("%1\u00D7 speed", haste)].filter(Boolean).join(" \u00B7 ")}
          </div>
          {state.damage > 0 && <div className="play-line">{t("Damage dealt: %1", n(state.damage))}</div>}
          <div className="play-bars">
            {m && flight!.boost > 0 && (running === "boost" || running === "fly") && <Bar name={t("Boost")} share={m.boost / flight!.boostTime} look="play-bar-boost" />}
            {m?.travelling && <Bar name={t("Travel drive")} share={m.speed / flight!.travel} look="play-bar-boost" says={t("%1 % of the travel speed", Math.floor(Math.min(1, m.speed / flight!.travel) * 100 + 1e-6))} />}
            {(running === "fire" || running === "fly") && [...state.heat].map(([macro, h]) => <Bar key={macro} name={nameOf(macro)} share={h.share} look={h.loads ? "play-bar-boost" : h.overheated && "play-bar-hot"} says={h.loads ? (h.share < 1 ? t("reloading") : t("ready")) : h.overheated ? t("overheated") : ""} />)}
          </div>
          {running === "fire" && state.silent > 0 && <div className="play-line">{t("Cannot fire ahead: %1 of %2", state.silent, guns.length)}</div>}
          {running === "fly" && <div className="play-line">{t("W/S speed, arrows steer, A/D roll, Shift boost, T travel drive, Space fires")}</div>}
        </div>, over)}
      <div className="play" tabIndex={-1}>
        <div className="play-programmes">
          {programmes.filter(([, , can]) => can).map(([p, label]) => <Button key={p} data-programme={p} variant={running === p ? "primary" : "default"} aria-pressed={running === p} onClick={() => start(p)}>{label}</Button>)}
        </div>
        {!flight && data.ship && <p className="form-note">{t("Without an engine it does not fly: choose one under Equipment.")}</p>}
        <div className="play-tables">
          {flight && (
            <FlightTable columns={[{ title: before ? t("With your changes") : t("This ship"), flight }, ...(before ? [{ title: t("In the game"), flight: before }] : []), ...(beside ? [{ title: other!.name, flight: beside }] : [])]} />
          )}
          {kinds.length > 0 && <GunTable guns={kinds} game={gameGun} />}
        </div>
        {flight && (
          <div className="play-choices">
            {data.thrusters.length > 1 && (
              <Select className="model-select" value={jets?.macro ?? ""} aria-label={t("Thrusters")} title={t("Thrusters decide how fast it turns.")} onChange={(e) => setThruster(e.target.value)}>
                {[...data.thrusters].sort((a, b) => (a.name ?? a.macro).localeCompare(b.name ?? b.macro)).map((x) => <option key={x.macro} value={x.macro}>{x.name}</option>)}
              </Select>
            )}
            <Button onClick={() => setPicking(true)}>{other ? t("Compare with another ship") : t("Compare with a ship")}</Button>
            {other && <Button variant="quiet" onClick={() => setOther(null)}>{t("Do not compare")}</Button>}
          </div>
        )}
        <p className="form-note">{flight
          ? t("A preview worked out from the game's values, without pilots, damage and mods of the equipment. The game also softens every change of speed.")
          : t("A preview worked out from the game's values, without crew and equipment mods.")}</p>
      </div>
      {picking && (
        <Picker title={t("Compare with a ship")} placeholder={t("Search")} hint={t("Ships of the same size, with the same engines and thrusters.")} current={other?.id}
          entries={ships.rows && ships.rows.filter((r) => r.macro && r.group === size && r.macro.toLowerCase() !== name.toLowerCase()).map((r) => ({ key: r.id, label: r.name }))}
          onPick={compare} onCancel={() => setPicking(false)} />
      )}
    </>
  );
}

const kFlight = /^(mass|drag_|inertia_|acc_|jerk_)/;
const flightKeys = (v: Numbers): Numbers => Object.fromEntries(Object.entries(v).filter(([k]) => kFlight.test(k)));
// the host's numbers hold the saved changes: a value the game does not have must not stay from there
const withoutForm = (v: Numbers): Numbers => Object.fromEntries(Object.entries(v).filter(([k]) => !kFlight.test(k)));
