// What the map asks before it makes something: a new cluster or sector. The rest needs no words but a click.
import { useState } from "react";
import { EntityPicker } from "../entities/EntityPicker";
import { t } from "../i18n";
import { Button, Dialog, NumberField, Slider, TextField, ValueButton } from "../ui";

export interface NewPlace {
  name: string;
  like?: string;
  sunlight: number;
  economy: number;
  security: number;
}

export function NewPlaceDialog({ title, sky, onCreate, onClose }: {
  title: string;
  sky?: { id: string; name: string };  // a cluster to take the sky from; a sector has its cluster's
  onCreate: (place: NewPlace) => Promise<unknown>;
  onClose: () => void;
}) {
  const [name, setName] = useState("");
  const [like, setLike] = useState(sky);
  const [area, setArea] = useState({ sunlight: 1, economy: 0.25, security: 0.5 });
  const [picking, setPicking] = useState(false);
  const [busy, setBusy] = useState(false);
  const create = () => {
    setBusy(true);
    void onCreate({ name: name.trim(), like: like?.id, ...area }).finally(() => setBusy(false));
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
      <EntityPicker kind="cluster" current={like?.id} onCancel={() => setPicking(false)}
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
          <span className="form-label" title={t("Planets, sun and nebula come from this cluster.")}>{t("Sky of")}</span>
          <div className="form-control"><ValueButton aria-label={t("Sky of")} onClick={() => setPicking(true)}>{like?.name ?? ""}</ValueButton></div>
        </div>
      )}
      {value("sunlight", t("Sunlight"))}
      {value("economy", t("Economy"))}
      {value("security", t("Security"))}
      <p className="form-note">{sky ? t("Planets, sun and nebula come from that cluster. Build a gate next, or nobody gets there.") : t("Sectors of one cluster are not joined by gates. Build a gate from here to another cluster.")}</p>
    </Dialog>
  );
}
