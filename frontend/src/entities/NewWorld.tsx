// "New world": a planet the player can terraform, with a mission of its own (core: x4::add_world). Its values, projects and texts stand
// on its page afterwards.
import { useEffect, useMemo, useState } from "react";
import { request } from "../bridge";
import { gameLanguage, gameState, useGame } from "../game";
import { t } from "../i18n";
import { fail } from "../shell/documents";
import { askForMod } from "../shell/ModDialogs";
import { untilReloaded } from "../shell/reload";
import { openDocument } from "../shell/workbench";
import { Button, Dialog, Picker, plainText, SelectField, Skeleton, Spinner, TextField, ValueButton } from "../ui";
import { entityDoc } from "./drafts";
import { EntityPicker } from "./EntityPicker";
import { useEntities, useRemoved } from "./model";
import { idFrom } from "./newId";

interface Place { cluster: string; name: string; planets: { part: string; name: string; changes: boolean }[] }

export function NewWorldDialog({ onClose }: { onClose: () => void }) {
  const { project } = useGame();
  const { rows } = useEntities("terraformingworld"), gone = useRemoved("terraformingworld");
  const projects = useEntities("terraforming").rows;
  const [places, setPlaces] = useState<Place[] | null>(null);
  const [at, setAt] = useState<{ cluster: string; part: string } | null>(null);
  const [name, setName] = useState(""), [text, setText] = useState(""), [typed, setTyped] = useState("");
  const [chosen, setLike] = useState(""), [goal, setGoal] = useState("");
  const [reward, setReward] = useState("0");
  const [picking, setPicking] = useState<"" | "planet" | "goal">("");
  const [busy, setBusy] = useState(false);
  useEffect(() => {
    let live = true;
    request<Place[]>("entity.worldPlaces", { lang: gameLanguage() }).then((all) => live && setPlaces(all), fail);
    return () => void (live = false);
  }, []);
  // those whose looks follow the player's work first
  const planets = useMemo(() => (places ?? []).flatMap((c) => c.planets.map((p) => ({ key: `${c.cluster}|${p.part}`, label: plainText(p.name || c.name), hint: p.changes ? `${plainText(c.name)}, ${t("changes its looks")}` : plainText(c.name), changes: p.changes })))
    .sort((a, b) => Number(b.changes) - Number(a.changes) || a.label.localeCompare(b.label)), [places]);
  const planet = at && planets.find((p) => p.key === `${at.cluster}|${at.part}`);
  const like = chosen || rows?.[0]?.id || "";
  const id = typed || (name.trim() ? idFrom(`${project?.id ?? ""} ${name}`, [...(rows ?? []), ...gone]) : "");
  const badId = !id ? "" : !/^[A-Za-z_][A-Za-z0-9_]*$/.test(id) || id.length > 60 ? t("A letter first, then only letters, digits and _ are possible.")
    : rows?.some((r) => r.id.toLowerCase() === id.toLowerCase()) ? t("The game or your mod already has something with this id.") : "";
  const badReward = !/^\d{1,12}$/.test(reward);
  const valid = !!name.trim() && !!id && !badId && !badReward && !!at && !!goal && !!like;
  const create = async () => {
    if (!gameState().project && !(await askForMod())) return;
    setBusy(true);
    const doc = entityDoc("terraformingworld", id);
    untilReloaded(doc, () => request("entity.addWorld", { newId: id, name: name.trim(), description: text.trim(), ...at, like, goal, reward: Number(reward), lang: gameLanguage() })).then(
      () => (onClose(), openDocument(doc)),
      (e: Error) => (setBusy(false), fail(e)),
    );
  };
  if (picking === "planet")
    return <Picker title={t("Planet")} placeholder={t("Search by name")} onCancel={() => setPicking("")} entries={places && planets}
      onPick={(key) => (setAt({ cluster: key.slice(0, key.indexOf("|")), part: key.slice(key.indexOf("|") + 1) }), setPicking(""))} />;
  if (picking === "goal")
    return <EntityPicker kind="terraforming" current={goal} title={t("Complete with project")} onCancel={() => setPicking("")} onPick={(p) => (setGoal(p), setPicking(""))} />;
  return (
    <Dialog title={t("New world to terraform")} onClose={busy ? null : onClose} size="narrow"
      footer={<><Button onClick={onClose} disabled={busy}>{t("Cancel")}</Button><Button variant="primary" data-create-world onClick={() => void create()} disabled={!valid || busy}>{busy ? <><Spinner /> {t("Creating")}</> : t("Create")}</Button></>}>
      {!rows || !places || !projects ? <Skeleton /> : <>
        <div className="form-row"><span className="form-label">{t("Planet")}</span><div className="form-control">
          <ValueButton data-world-planet onClick={() => setPicking("planet")}>{planet?.label ?? t("Choose")}</ValueButton></div></div>
        {planet && !planet.changes && <p className="form-note">{t("This planet keeps its looks, whatever is built there.")}</p>}
        <div className="form-row"><span className="form-label">{t("Name of the mission")}</span><div className="form-control"><TextField value={name} onChange={setName} autoFocus ariaLabel={t("Name of the mission")} /></div></div>
        <div className="form-row"><span className="form-label">{t("Description")}</span><div className="form-control"><TextField value={text} onChange={setText} multiline ariaLabel={t("Description")} /></div></div>
        <div className="form-row" title={t("Climate and projects are taken over from this world. Everything can be changed afterwards.")}><span className="form-label">{t("Begins like")}</span><div className="form-control">
          <SelectField value={like} ariaLabel={t("Begins like")} onChange={setLike} options={rows.map((r) => ({ value: r.id, label: plainText(r.name) }))} /></div></div>
        <div className="form-row"><span className="form-label">{t("Complete with project")}</span><div className="form-control">
          <ValueButton data-world-goal onClick={() => setPicking("goal")}>{goal ? plainText(projects.find((p) => p.id === goal)?.name ?? goal) : t("Choose")}</ValueButton></div></div>
        <div className="form-row"><span className="form-label">{t("Reward")} [{t("Cr")}]</span><div className="form-control"><TextField value={reward} onChange={setReward} invalid={badReward} ariaLabel={t("Reward")} /></div></div>
        <div className="form-row" title={t("The id is the internal name; players never see it.")}><span className="form-label">{t("Id")}</span><div className="form-control"><TextField value={id} onChange={setTyped} invalid={!!badId} ariaLabel={t("Id")} /></div></div>
        {badId && <p className="form-warning" role="alert">{badId}</p>}
        <p className="form-note">{t("The scientist at the headquarters offers the mission as soon as terraforming is unlocked.")}</p>
      </>}
    </Dialog>
  );
}
