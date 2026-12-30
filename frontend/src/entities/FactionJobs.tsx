// The ships a faction sends out: its jobs on its own page, and "New job", which takes crew, wares and the rest from the
// game's job that comes nearest (core: x4::add_job). What the dialog does not ask stands on the job's page afterwards.
import { useVirtualizer } from "@tanstack/react-virtual";
import { useEffect, useMemo, useRef, useState } from "react";
import { request } from "../bridge";
import { gameLanguage, gameState, useGame, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph } from "../icons";
import type { Galaxy } from "../map/SectorSide";
import { fail } from "../shell/documents";
import { askForMod } from "../shell/ModDialogs";
import { untilReloaded } from "../shell/reload";
import { openDocument } from "../shell/workbench";
import { Button, Dialog, EntityLink, IconButton, Picker, plainText, Section, SelectField, Skeleton, Spinner, TextField, useRowHeight, ValueButton } from "../ui";
import { entityDoc } from "./drafts";
import { EntityIcon } from "./EntityIcon";
import { showNumber } from "./fields";
import { kindById, useEntities, useKinds, useRemoved } from "./model";
import { madeNew } from "./making";
import { idFrom } from "./newId";
import "./uses.css";

type Cell = null | string | { text: string };
interface Table { rows: { summary: { id: string; name: string }; values: Cell[] }[] }
export interface JobRow { id: string; name: string; order: string; size: string; count: string }
const text = (c: Cell) => (typeof c === "string" ? c : c?.text ?? "");

const kFields = ["faction", "order", "ship_size", "quota_galaxy"];
// (a field's value in the words of the form)
const wording = (field: string, value: string) => {
  const found = kindById("job")?.sections.flatMap((s) => s.fields).find((f) => f.key === field)?.choices?.find((c) => c.value === value);
  return !value ? "" : found ? t(found.label) : value;
};
export const jobsOf = (table: Table, faction: string): JobRow[] => table.rows.filter((r) => text(r.values[0]) === faction)
  .map((r) => ({ id: r.summary.id, name: plainText(r.summary.name), order: text(r.values[1]), size: text(r.values[2]), count: text(r.values[3]) }))
  .sort((a, b) => a.name.localeCompare(b.name) || a.id.localeCompare(b.id));

const kTasks = ["Patrol", "TradeRoutine", "MiningRoutine", "Recon", "Plunder"], kSizes = ["ship_s", "ship_m", "ship_l", "ship_xl"];

export function NewJobDialog({ faction: of = "", onClose }: { faction?: string; onClose: () => void }) {
  useKinds();
  const { project } = useGame();
  const factions = useEntities("faction").rows, ships = useEntities("ship").rows;
  const { rows } = useEntities("job"), gone = useRemoved("job");
  const [galaxy, setGalaxy] = useState<Galaxy | null>(null);
  const [name, setName] = useState(""), [typed, setTyped] = useState("");
  const [faction, setFaction] = useState(of || "argon");
  const [task, setTask] = useState("Patrol"), [size, setSize] = useState("ship_s"), [count, setCount] = useState("5");
  const [ship, setShip] = useState(""), [sector, setSector] = useState("");
  const [picking, setPicking] = useState<"" | "ship" | "sector">("");
  const [busy, setBusy] = useState(false);
  useEffect(() => {
    let live = true;
    request<Galaxy>("map.get", { lang: gameLanguage() }).then((g) => live && setGalaxy(g), fail);
    return () => void (live = false);
  }, []);
  const owner = plainText(factions?.find((f) => f.id === faction)?.name ?? faction);
  const sectors = useMemo(() => {
    const owners = new Map(galaxy?.factions.map((f) => [f.id, f.name]));
    return (galaxy?.clusters ?? []).flatMap((c) => c.sectors.map((s) => ({ key: s.macro, label: s.name, hint: s.owner ? owners.get(s.owner) ?? s.owner : "" })));
  }, [galaxy]);
  const chosen = ships?.find((s) => s.id === ship);
  const id = typed || (name.trim() ? idFrom(`${project?.id ?? ""} ${name}`, [...(rows ?? []), ...gone]) : "");
  const badId = !id ? "" : !/^[A-Za-z0-9_]+$/.test(id) ? t("Only the letters a to z, digits and _ are possible.")
    : rows?.some((r) => r.id.toLowerCase() === id.toLowerCase()) ? t("The game or your mod already has something with this id.") : "";
  const number = /^\d{1,4}$/.test(count) ? Number(count) : 0, badCount = number < 1 || number > 1000;
  const valid = !!name.trim() && !!id && !badId && !badCount;
  const create = async () => {
    if (!gameState().project && !(await askForMod())) return;
    setBusy(true);
    const doc = entityDoc("job", id);
    untilReloaded(doc, () => request("entity.addJob", { newId: id, name: name.trim(), faction, task, size: ship ? "" : size, ship, sector, count: number, lang: gameLanguage() })).then(
      () => (madeNew("job", id, doc), onClose(), openDocument(doc)),
      (e: Error) => (setBusy(false), fail(e)),
    );
  };
  if (picking === "ship")
    return <Picker title={t("Ship")} placeholder={t("Search by name")} onCancel={() => setPicking("")} onPick={(s) => (setShip(s), setPicking(""))}
      entries={ships?.filter((s) => /\((S|M|L|XL)\)/.test(s.group ?? "")).map((s) => ({ key: s.id, label: s.name, hint: t(s.group ?? "") })) ?? null} />;
  if (picking === "sector")
    return <Picker title={t("Sector")} placeholder={t("Search by name")} onCancel={() => setPicking("")} onPick={(s) => (setSector(s), setPicking(""))} entries={galaxy ? sectors : null} />;
  return (
    <Dialog title={t("New job")} onClose={busy ? null : onClose} size="narrow"
      footer={<><Button onClick={onClose} disabled={busy}>{t("Cancel")}</Button><Button variant="primary" data-create-job onClick={() => void create()} disabled={!valid || busy}>{busy ? <><Spinner /> {t("Creating")}</> : t("Create")}</Button></>}>
      {!factions || !ships ? <Skeleton /> : <>
        <div className="form-row"><span className="form-label">{t("Name")}</span><div className="form-control"><TextField value={name} onChange={setName} autoFocus ariaLabel={t("Name")} /></div></div>
        {!of && <div className="form-row"><span className="form-label">{t("Faction")}</span><div className="form-control">
          <SelectField value={faction} ariaLabel={t("Faction")} onChange={setFaction} options={factions.map((f) => ({ value: f.id, label: plainText(f.name) }))} /></div></div>}
        <div className="form-row"><span className="form-label">{t("Task")}</span><div className="form-control">
          <SelectField value={task} ariaLabel={t("Task")} onChange={setTask} options={kTasks.map((v) => ({ value: v, label: wording("order", v) }))} /></div></div>
        <div className="form-row" title={t("Any: the game picks among the faction's ships for this task.")}><span className="form-label">{t("Ship")}</span><div className="form-control faction-homes">
          <ValueButton data-job-ship onClick={() => setPicking("ship")}>{chosen ? plainText(chosen.name) : t("Any")}</ValueButton>
          {ship && <IconButton icon={Glyph.Cancel} label={t("Remove %1", plainText(chosen?.name ?? ship))} onClick={() => setShip("")} />}
        </div></div>
        {!ship && <div className="form-row"><span className="form-label">{t("Size")}</span><div className="form-control">
          <SelectField value={size} ariaLabel={t("Size")} onChange={setSize} options={kSizes.map((v) => ({ value: v, label: wording("ship_size", v) }))} /></div></div>}
        <div className="form-row"><span className="form-label">{t("Where")}</span><div className="form-control faction-homes">
          <ValueButton data-job-sector onClick={() => setPicking("sector")}>{sector ? sectors.find((s) => s.key === sector)?.label ?? sector : t("In the space of %1", owner)}</ValueButton>
          {sector && <IconButton icon={Glyph.Cancel} label={t("Remove %1", sectors.find((s) => s.key === sector)?.label ?? sector)} onClick={() => setSector("")} />}
        </div></div>
        <div className="form-row"><span className="form-label">{t("Number of ships")}</span><div className="form-control"><TextField value={count} onChange={setCount} invalid={badCount} ariaLabel={t("Number of ships")} /></div></div>
        <div className="form-row" title={t("The id is the internal name; players never see it.")}><span className="form-label">{t("Id")}</span><div className="form-control"><TextField value={id} onChange={setTyped} invalid={!!badId} ariaLabel={t("Id")} /></div></div>
        {badId && <p className="form-warning" role="alert">{badId}</p>}
      </>}
    </Dialog>
  );
}

export function FactionJobs({ faction }: { faction: string }) {
  useKinds();
  const generation = useGeneration();
  const [table, setTable] = useState<Table | null>(null);
  const [making, setMaking] = useState(false);
  const box = useRef<HTMLDivElement>(null), height = useRowHeight() + 4;
  useEffect(() => {
    let live = true;
    request<Table>("entity.table", { kind: "job", fields: kFields, lang: gameLanguage() }).then((x) => live && setTable(x), (e: Error) => live && fail(e));
    return () => void (live = false);
  }, [generation]);
  const jobs = useMemo(() => (table ? jobsOf(table, faction) : []), [table, faction]);
  const virtual = useVirtualizer({ count: jobs.length, getScrollElement: () => box.current, estimateSize: () => height, overscan: 12 });
  useEffect(() => virtual.measure(), [height]);  // eslint-disable-line react-hooks/exhaustive-deps
  return (
    <Section title={jobs.length ? `${t("Jobs")} (${showNumber(jobs.length)})` : t("Jobs")} className="entity-section entity-section-wide" hint={t("The ships it sends out by themselves: patrols, traders, miners.")}
      actions={<Button icon={Glyph.Add} data-new-job onClick={() => setMaking(true)}>{t("New job")}</Button>}>
      {!table ? <Skeleton /> : !jobs.length ? <p className="form-note">{t("No ships of its own yet.")}</p> : (
        <div ref={box} className="use-table faction-jobs" role="table" aria-rowcount={jobs.length} tabIndex={0}>
          <div className="use-rows" style={{ height: virtual.getTotalSize() }}>
            {virtual.getVirtualItems().map((v) => {
              const j = jobs[v.index];
              return (
                <div key={j.id} role="row" aria-rowindex={v.index + 1} data-job={j.id} className="use-row" style={{ height: v.size, transform: `translateY(${v.start}px)` }}>
                  <span role="cell" className="use-name"><EntityIcon kind="job" id={j.id} /><EntityLink title={j.id} onClick={() => openDocument(entityDoc("job", j.id))}>{j.name}</EntityLink></span>
                  <span role="cell" className="use-kind">{[wording("order", j.order), wording("ship_size", j.size), j.count && t("%1 ships", showNumber(Number(j.count)))].filter(Boolean).join(" · ")}</span>
                </div>
              );
            })}
          </div>
        </div>
      )}
      {making && <NewJobDialog faction={faction} onClose={() => setMaking(false)} />}
    </Section>
  );
}
