// "New faction": one that lives. Its ships, stations, factories, jobs and logic come after a faction of the game (core: x4/faction.h);
// what the dialog does not ask stands on the faction's own page afterwards.
import { useEffect, useMemo, useState } from "react";
import { request } from "../bridge";
import { gameLanguage, gameState, useGame } from "../game";
import { t } from "../i18n";
import { stationKind } from "../map/mapStations";
import type { Galaxy } from "../map/SectorSide";
import { Glyph } from "../icons";
import { fail } from "../shell/documents";
import { askForMod } from "../shell/ModDialogs";
import { untilReloaded } from "../shell/reload";
import { openDocument } from "../shell/workbench";
import { Button, Dialog, IconButton, Picker, SelectField, Skeleton, Spinner, TextField, toast, ValueButton } from "../ui";
import { ColourInput } from "./ColourInput";
import { useEntities, useRemoved } from "./model";
import { entityDoc } from "./drafts";
import { madeNew } from "./making";
import { suggested, withSectors, type StartStation } from "./factionStations";
import { factionId, prefixFrom } from "./newId";

interface Template { id: string; name: string; stations: string[]; factories: number; jobs: number }
interface Home { macro: string; name: string; owner: string }

export function NewFactionDialog({ onClose }: { onClose: () => void }) {
  const { project } = useGame();
  const { rows } = useEntities("faction"), gone = useRemoved("faction");
  const [templates, setTemplates] = useState<Template[] | null>(null);
  const [galaxy, setGalaxy] = useState<Galaxy | null>(null);
  const [name, setName] = useState("");
  const [typedPrefix, setPrefix] = useState("");
  const [typedId, setId] = useState("");
  const [chosen, setLike] = useState("");
  const [colour, setColour] = useState("#d08a2e");
  const [strength, setStrength] = useState("0.25");
  const [homes, setHomes] = useState<Home[]>([]);
  const [ownStations, setStations] = useState<StartStation[] | null>(null);  // null: as suggested
  const [picking, setPicking] = useState(false);
  const [busy, setBusy] = useState(false);
  useEffect(() => {
    let live = true;
    request<Template[]>("entity.factionTemplates", { lang: gameLanguage() }).then((all) => live && setTemplates(all), fail);
    request<Galaxy>("map.get", { lang: gameLanguage() }).then((g) => live && setGalaxy(g), fail);
    return () => void (live = false);
  }, []);
  // those nobody owns first: there the new one has room, elsewhere it begins as a neighbour of the owner's stations
  const sectors = useMemo(() => {
    const owners = new Map(galaxy?.factions.map((f) => [f.id, f.name]));
    return (galaxy?.clusters ?? []).flatMap((c) => c.sectors.map((s): Home => ({ macro: s.macro, name: s.name, owner: s.owner ? (owners.get(s.owner) ?? s.owner) : "" })))
      .sort((a, b) => Number(!!a.owner) - Number(!!b.owner) || a.name.localeCompare(b.name));
  }, [galaxy]);
  const like = templates?.find((f) => f.id === chosen) ?? templates?.find((f) => f.id === "argon") ?? templates?.[0];
  const stations = ownStations ?? suggested(like?.stations ?? [], homes.map((h) => h.macro));
  const changeHomes = (now: Home[]) => {
    if (ownStations) setStations(now.length ? withSectors(ownStations, homes.map((h) => h.macro), now.map((h) => h.macro)) : null);
    setHomes(now);
  };
  const open = homes.filter((h) => !stations.some((s) => s.kind === "defence" && s.sector === h.macro));
  const prefix = typedPrefix || prefixFrom(name);
  const id = typedId || factionId(`${project?.id ?? ""} ${name}`, [...(rows ?? []), ...gone]);
  const badId = !name.trim() && !typedId ? "" : !/^[a-z][a-z0-9_]*$/.test(id) ? t("A letter first, then only small letters, digits and _ are possible.")
    : rows?.some((r) => r.id.toLowerCase() === id) ? t("The game or your mod already has something with this id.") : gone.some((r) => r.id.toLowerCase() === id) ? t("Your mod removed something with this id from the game. Choose another.") : "";
  const valid = !!name.trim() && !!prefix.trim() && !!like && homes.length > 0 && !badId;
  const create = async () => {
    if (!gameState().project && !(await askForMod())) return;
    setBusy(true);
    const doc = entityDoc("faction", id);
    untilReloaded(doc, () => request<{ stations: number; factories: number; jobs: number }>("entity.addFaction", {
      newId: id, name: name.trim(), prefix: prefix.trim(), like: like!.id, sectors: homes.map((h) => h.macro), stations, strength: Number(strength),
      colour: [1, 3, 5].map((i) => parseInt(colour.slice(i, i + 2), 16)), lang: gameLanguage(),
    }).then((made) => toast(t("%1 begins with %2 stations, %3 sorts of factories and %4 jobs", name.trim(), made.stations, made.factories, made.jobs), { severity: "success" }))).then(
      () => (madeNew("faction", id, doc), onClose(), openDocument(doc)),
      (e: Error) => (setBusy(false), fail(e)),
    );
  };
  if (picking)
    return (
      <Picker title={t("Home sectors")} placeholder={t("Search by name")} onCancel={() => setPicking(false)}
        multiple entries={sectors.filter((s) => !homes.some((h) => h.macro === s.macro)).map((s) => ({ key: s.macro, label: s.name, hint: s.owner || t("without an owner") }))}
        onPick={() => {}} onPickMany={(macros) => (setPicking(false), changeHomes([...homes, ...macros.map((m) => sectors.find((s) => s.macro === m)!)]))} />
    );
  return (
    <Dialog title={t("New faction")} onClose={busy ? null : onClose}
      footer={<><Button onClick={onClose} disabled={busy}>{t("Cancel")}</Button><Button variant="primary" data-create-faction onClick={() => void create()} disabled={!valid || busy}>{busy ? <><Spinner /> {t("Creating")}</> : t("Create")}</Button></>}>
      {!templates || !galaxy ? <Skeleton /> : <>
        <div className="form-row"><span className="form-label">{t("Name")}</span><div className="form-control"><TextField value={name} onChange={setName} autoFocus ariaLabel={t("Name")} /></div></div>
        <div className="form-row" title={t("Stands before the names of its ships, like ARG for the Argon.")}><span className="form-label">{t("Ship prefix")}</span><div className="form-control"><TextField value={prefix} onChange={setPrefix} ariaLabel={t("Ship prefix")} /></div></div>
        <div className="form-row"><span className="form-label">{t("Colour")}</span><div className="form-control faction-colour"><ColourInput value={colour} label={t("Colour")} onCommit={setColour} /></div></div>
        <div className="form-row" title={t("Its ships, stations, crew and jobs are like this faction's. Everything can be changed afterwards.")}><span className="form-label">{t("Template")}</span><div className="form-control">
          <SelectField value={like?.id ?? ""} ariaLabel={t("Template")} onChange={(v) => (setLike(v), setStations(null))} options={templates.map((f) => ({ value: f.id, label: f.name }))} /></div></div>
        <div className="form-row" title={t("How many ships and factories it has, measured by the template. A new faction with few sectors needs few.")}><span className="form-label">{t("Size")}</span><div className="form-control">
          <SelectField value={strength} ariaLabel={t("Size")} onChange={setStrength} options={[
            { value: "0.25", label: t("Small: a quarter as many ships and factories") }, { value: "0.5", label: t("Medium: half as many ships and factories") }, { value: "1", label: t("Large: as many as the template") },
          ]} /></div></div>
        <div className="form-row" title={t("Here it lives from the start; the first is its capital.")}><span className="form-label">{t("Home sectors")}</span><div className="form-control faction-homes">
          {homes.map((h, i) => (
            <span key={h.macro} className="faction-home">{h.name}<span className="form-unit">{[i === 0 && t("Capital"), h.owner].filter(Boolean).join(" · ")}</span>
              <IconButton icon={Glyph.Cancel} label={t("Remove %1", h.name)} onClick={() => changeHomes(homes.filter((o) => o !== h))} /></span>
          ))}
          <ValueButton data-add-home onClick={() => setPicking(true)}>{t("Add sectors")}</ValueButton>
        </div></div>
        {homes.length > 0 && <div className="form-row" title={t("A suggestion: put each one where you want it, leave some out or add more. Its exact place is moved in the sector afterwards.")}><span className="form-label">{t("Stations")}</span><div className="form-control faction-homes">
          {stations.map((s, i) => (
            <span key={i} className="faction-home" data-start-station={s.kind}><span className="faction-station">{t(stationKind(s.kind).label)}</span>
              {homes.length > 1 ? <SelectField value={s.sector} ariaLabel={t(stationKind(s.kind).label)} onChange={(sector) => setStations(stations.map((o, j) => (j === i ? { ...o, sector } : o)))} options={homes.map((h) => ({ value: h.macro, label: h.name }))} /> : <span className="faction-station" />}
              <IconButton icon={Glyph.Cancel} label={t("Remove %1", t(stationKind(s.kind).label))} onClick={() => setStations(stations.filter((_, j) => j !== i))} /></span>
          ))}
          <span className="faction-home">
            <SelectField className="faction-add-station" value="" ariaLabel={t("Add station")} onChange={(kind) => kind && setStations([...stations, { kind, sector: (kind === "defence" ? open[0] ?? homes[0] : homes[0]).macro }])}
              options={[{ value: "", label: t("Add station") }, ...["defence", ...(like?.stations ?? [])].map((kind) => ({ value: kind, label: t(stationKind(kind).label) }))]} />
            {ownStations && <Button variant="quiet" data-as-suggested onClick={() => setStations(null)}>{t("As suggested")}</Button>}
          </span>
        </div></div>}
        {open.length > 0 && <p className="form-note">{t("Without a defence station this sector does not become its own: %1", open.map((h) => h.name).join(", "))}</p>}
        {homes.some((h) => h.owner) && <p className="form-note">{t("A sector that belongs to somebody: both have stations there, and the game decides whose it is.")}</p>}
        <div className="form-row" title={t("The id is the internal name; players never see it.")}><span className="form-label">{t("Id")}</span><div className="form-control"><TextField value={name.trim() || typedId ? id : ""} onChange={setId} invalid={!!badId} ariaLabel={t("Id")} /></div></div>
        {badId && <p className="form-warning" role="alert">{badId}</p>}
        <p className="form-note">{t("It is there in a new game.")}</p>
      </>}
    </Dialog>
  );
}
