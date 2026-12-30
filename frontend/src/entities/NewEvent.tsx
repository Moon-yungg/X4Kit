// "New event" and "New answer" of diplomacy (core: x4/diplomacy_event.h). Costs, relation, weights and all texts stand on their
// pages afterwards
import { useEffect, useState } from "react";
import { request } from "../bridge";
import { gameLanguage, gameState, useGame } from "../game";
import { t } from "../i18n";
import { fail } from "../shell/documents";
import { askForMod } from "../shell/ModDialogs";
import { untilReloaded } from "../shell/reload";
import { openDocument } from "../shell/workbench";
import { Button, Dialog, plainText, SelectField, Skeleton, Spinner, TextField } from "../ui";
import { entityDoc } from "./drafts";
import { useEntities, useRemoved } from "./model";
import { idFrom } from "./newId";

const kMoods = ["ally", "friend", "neutral", "enemy", "hostile"];
const moodName = (mood: string) => (mood === "ally" ? t("Allies") : mood === "friend" ? t("Friends") : mood === "neutral" ? t("Neutral to each other") : mood === "enemy" ? t("Enemies") : t("At war"));

function Texts({ name, onName, text, onText }: { name: string; onName: (v: string) => void; text: string; onText: (v: string) => void }) {
  return (
    <>
      <div className="form-row"><span className="form-label">{t("Name")}</span><div className="form-control"><TextField value={name} onChange={onName} autoFocus ariaLabel={t("Name")} /></div></div>
      <div className="form-row"><span className="form-label">{t("Description")}</span><div className="form-control"><TextField value={text} onChange={onText} multiline ariaLabel={t("Description")} /></div></div>
    </>
  );
}

export function NewEventDialog({ onClose }: { onClose: () => void }) {
  const { project } = useGame();
  const { rows } = useEntities("diplomacyevent"), gone = useRemoved("diplomacyevent");
  const [moods, setMoods] = useState<Record<string, string> | null>(null);
  const [name, setName] = useState(""), [text, setText] = useState(""), [typed, setTyped] = useState("");
  const [mood, setMood] = useState("neutral"), [chosen, setLike] = useState("");
  const [busy, setBusy] = useState(false);
  useEffect(() => {
    let live = true;
    request<Record<string, string>>("entity.eventMoods").then((m) => live && setMoods(m), fail);
    return () => void (live = false);
  }, []);
  const likes = (rows ?? []).filter((r) => moods?.[r.id] === mood), like = likes.some((r) => r.id === chosen) ? chosen : (likes[0]?.id ?? "");
  const id = typed || (name.trim() ? idFrom(`${project?.id ?? "x"} ${name}`, [...(rows ?? []), ...gone]).replace(/^(?=\d)/, "e_") : "");
  const badId = !id ? "" : !/^[A-Za-z_][A-Za-z0-9_]*$/.test(id) || id.length > 60 ? t("A letter first, then only letters, digits and _ are possible.")
    : rows?.some((r) => r.id.toLowerCase() === id.toLowerCase()) ? t("The game or your mod already has something with this id.") : "";
  const create = async () => {
    if (!gameState().project && !(await askForMod())) return;
    setBusy(true);
    const doc = entityDoc("diplomacyevent", id);
    untilReloaded(doc, () => request("entity.addEvent", { newId: id, name: name.trim(), description: text.trim(), like, lang: gameLanguage() })).then(
      () => (onClose(), openDocument(doc)),
      (e: Error) => (setBusy(false), fail(e)),
    );
  };
  return (
    <Dialog title={t("New diplomatic event")} onClose={busy ? null : onClose} size="narrow"
      footer={<><Button onClick={onClose} disabled={busy}>{t("Cancel")}</Button><Button variant="primary" data-create-event onClick={() => void create()} disabled={busy || !name.trim() || !id || !!badId || !like}>{busy ? <><Spinner /> {t("Creating")}</> : t("Create")}</Button></>}>
      {!rows || !moods ? <Skeleton /> : <>
        <Texts name={name} onName={setName} text={text} onText={setText} />
        <div className="form-row"><span className="form-label">{t("Comes up between")}</span><div className="form-control">
          <SelectField value={mood} ariaLabel={t("Comes up between")} onChange={setMood} options={kMoods.filter((m) => Object.values(moods).includes(m)).map((m) => ({ value: m, label: moodName(m) }))} /></div></div>
        <div className="form-row" title={t("Answers, costs and duration are taken over from this event. Everything can be changed afterwards.")}><span className="form-label">{t("Begins like")}</span><div className="form-control">
          <SelectField value={like} ariaLabel={t("Begins like")} onChange={setLike} options={likes.map((r) => ({ value: r.id, label: plainText(r.name) }))} /></div></div>
        <div className="form-row" title={t("The id is the internal name; players never see it.")}><span className="form-label">{t("Id")}</span><div className="form-control"><TextField value={id} onChange={setTyped} invalid={!!badId} ariaLabel={t("Id")} /></div></div>
        {badId && <p className="form-warning" role="alert">{badId}</p>}
        <p className="form-note">{t("The game draws one of all events for this relation: yours is one more among them.")}</p>
      </>}
    </Dialog>
  );
}

export function NewAnswerDialog({ event, onClose }: { event: string; onClose: () => void }) {
  const [name, setName] = useState(""), [text, setText] = useState(""), [busy, setBusy] = useState(false);
  const create = async () => {
    if (!gameState().project && !(await askForMod())) return;
    setBusy(true);
    untilReloaded(entityDoc("diplomacyevent", event), () => request<{ id: string }>("entity.addAnswer", { event, name: name.trim(), description: text.trim(), lang: gameLanguage() })).then(
      ({ id }) => (onClose(), openDocument(entityDoc("diplomacyoption", id))),
      (e: Error) => (setBusy(false), fail(e)),
    );
  };
  return (
    <Dialog title={t("New answer")} onClose={busy ? null : onClose} size="narrow"
      footer={<><Button onClick={onClose} disabled={busy}>{t("Cancel")}</Button><Button variant="primary" data-create-answer onClick={() => void create()} disabled={busy || !name.trim()}>{busy ? <><Spinner /> {t("Creating")}</> : t("Create")}</Button></>}>
      <Texts name={name} onName={setName} text={text} onText={setText} />
      <p className="form-note">{t("Costs and relation begin like those of the other answers. You set them on the page that opens.")}</p>
    </Dialog>
  );
}
