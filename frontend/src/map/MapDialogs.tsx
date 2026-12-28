// What the map asks before it makes something: a new cluster or sector. The rest needs no words but a click.
import { useEffect, useState } from "react";
import { request } from "../bridge";
import { gameLanguage } from "../game";
import { SkyChooser } from "../sky/Skies";
import { t } from "../i18n";
import { Button, Checkbox, Dialog, NumberField, Skeleton, Slider, TextField, ValueButton } from "../ui";

export interface NewPlace {
  name: string;
  like?: string;
  sunlight: number;
  economy: number;
  security: number;
  highway?: boolean;
}

export function NewPlaceDialog({ title, sky, joined, onCreate, onClose }: {
  title: string;
  sky?: { id: string; name: string };  // a cluster to take the sky from; a sector has its cluster's
  joined?: boolean;  // a sector beside others: with a superhighway to the nearest
  onCreate: (place: NewPlace) => Promise<unknown>;
  onClose: () => void;
}) {
  const [name, setName] = useState("");
  const [like, setLike] = useState(sky);
  const [area, setArea] = useState({ sunlight: 1, economy: 0.25, security: 0.5 });
  const [picking, setPicking] = useState(false);
  const [busy, setBusy] = useState(false);
  const [highway, setHighway] = useState(true);
  const create = () => {
    setBusy(true);
    void onCreate({ name: name.trim(), like: like?.id, ...area, ...(joined && { highway }) }).finally(() => setBusy(false));
  };
  // in percent, with the limits the sector's own form has (universe.cpp)
  const value = (key: "sunlight" | "economy" | "security", label: string) => {
    const shown = Math.round(area[key] * 1e4) / 100, set = (v: number) => setArea((a) => ({ ...a, [key]: v / 100 }));
    const box = <NumberField value={shown} min={0} max={key === "sunlight" ? 2000 : 100} step={1} ariaLabel={label} onCommit={set} />;
    return (
      <div className="form-row">
        <span className="form-label">{label}</span>
        <div className="form-control map-share">
          {key === "sunlight" ? box : <span className="number-bar"><Slider value={shown} min={0} max={100} label={label} onSlide={set} onCommit={set} />{box}</span>}
          <span className="form-unit">%</span>
        </div>
      </div>
    );
  };
  if (picking)
    return (
      <SkyChooser current={like?.id} onCancel={() => setPicking(false)}
        onPick={(id, picked) => {
          setPicking(false);
          setLike({ id, name: picked });
        }} />
    );
  return (
    <Dialog title={title} size="narrow" onClose={busy ? null : onClose}
      footer={<><Button onClick={onClose} disabled={busy}>{t("Cancel")}</Button><Button variant="primary" onClick={create} disabled={busy || !name.trim()}>{t("Create")}</Button></>}>
      <div className="form-row"><span className="form-label">{t("Name")}</span><div className="form-control"><TextField value={name} onChange={setName} autoFocus ariaLabel={t("Name")} /></div></div>
      {sky && (
        <div className="form-row">
          <span className="form-label" title={t("Planets, sun and nebula come from this cluster.")}>{t("Sky")}</span>
          <div className="form-control"><ValueButton aria-label={t("Sky")} onClick={() => setPicking(true)}>{like?.name ?? ""}</ValueButton></div>
        </div>
      )}
      {value("sunlight", t("Sunlight"))}
      {value("economy", t("Economy"))}
      {value("security", t("Security"))}
      {joined && <Checkbox checked={highway} onChange={setHighway} label={t("With a superhighway to the nearest sector")} />}
      <p className="form-note">{sky ? t("Planets, sun and nebula come from that cluster. Add a connection next, or nobody gets there.") : t("A sector nothing leads to cannot be reached. More connections are added on the map or on its page.")}</p>
    </Dialog>
  );
}

interface Named { id: string; name: string }
interface Template { cluster: string; name: string; sky: Named; sectors: number; regions: number; areas: number; stations: Named[]; once: Named[]; jobs: Named[] }
export interface CopiedPlace { name: string; like: string; conditions: boolean; resources: boolean; stations: boolean; jobs: boolean }

// a new cluster from one of the map or from a single sector: what comes along is ticked, with how much there is of it
export function CopyPlaceDialog({ macro, name: from, onCreate, onClose }: { macro: string; name: string; onCreate: (place: CopiedPlace) => Promise<unknown>; onClose: () => void }) {
  const [template, setTemplate] = useState<Template | null>(null);
  const [error, setError] = useState("");
  const [name, setName] = useState("");
  const [sky, setSky] = useState<Named | null>(null);
  const [take, setTake] = useState({ conditions: true, resources: true, stations: false, jobs: false });
  const [picking, setPicking] = useState(false);
  const [busy, setBusy] = useState(false);
  useEffect(() => {
    let live = true;
    request<Template>("map.template", { macro, lang: gameLanguage() }).then((x) => {
      if (!live) return;
      setTemplate(x);
      setSky(x.sky);
    }, (e: Error) => live && setError(e.message));
    return () => {
      live = false;
    };
  }, [macro]);
  if (picking)
    return <SkyChooser current={sky?.id} onCancel={() => setPicking(false)} onPick={(id, picked) => (setPicking(false), setSky({ id, name: picked }))} />;
  const create = () => {
    setBusy(true);
    void onCreate({ name: name.trim(), like: sky?.id ?? "", ...take }).finally(() => setBusy(false));
  };
  const list = (all: Named[]) => all.map((x) => x.name).join("\n");
  const tick = (key: keyof typeof take, label: string, some = true, title?: string) => (
    <div data-take={key}><Checkbox checked={take[key] && some} disabled={busy || !some} title={title} label={label} onChange={(on) => setTake((x) => ({ ...x, [key]: on }))} /></div>
  );
  return (
    <Dialog title={t("New cluster like %1", from)} size="narrow" onClose={busy ? null : onClose}
      footer={<><Button onClick={onClose} disabled={busy}>{t("Cancel")}</Button><Button variant="primary" onClick={create} disabled={busy || !template || !name.trim()}>{t("Create")}</Button></>}>
      {error ? <p className="form-note">{t(error)}</p> : !template ? <Skeleton /> : <>
        <div className="form-row"><span className="form-label">{t("Name")}</span><div className="form-control"><TextField value={name} onChange={setName} autoFocus ariaLabel={t("Name")} /></div></div>
        <div className="form-row">
          <span className="form-label">{t("Sky")}</span>
          <div className="form-control"><ValueButton aria-label={t("Sky")} onClick={() => setPicking(true)}>{sky?.name ?? ""}</ValueButton></div>
        </div>
        <div className="map-take">
          {tick("conditions", t("Sunlight, economy and security"))}
          {tick("resources", t("Resources"), template.areas + template.regions > 0)}
          {tick("stations", t("Stations (%1)", template.stations.length), template.stations.length > 0, list(template.stations))}
          {tick("jobs", t("Jobs (%1)", template.jobs.length), template.jobs.length > 0, list(template.jobs))}
        </div>
        {template.once.length > 0 && <p className="form-note" title={list(template.once)}>{t("Not copied, being one of a kind or part of a story: %1", template.once.length)}</p>}
        <p className="form-note">{t("Gates are not copied. Build one next, or nobody gets there.")}</p>
      </>}
    </Dialog>
  );
}
