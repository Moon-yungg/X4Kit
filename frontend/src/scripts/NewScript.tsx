// A new script of one's own: the mod's name and file, and what sets it going
import { useState } from "react";
import { request } from "../bridge";
import { scriptDoc } from "../entities/drafts";
import { gameLanguage, gameState } from "../game";
import { t } from "../i18n";
import { askForMod } from "../shell/ModDialogs";
import { openDocument } from "../shell/workbench";
import { Button, Dialog, NumberField, Radio, TextField, toast } from "../ui";
import { ElementChooser } from "./AddElement";
import { AttributeForm } from "./Attributes";
import { lacking, useDescribed } from "./model";

const L = (text: string) => text;  // marks a text for the catalogs (i18n.test.ts)
const starts = [
  { id: "start", label: "When the game starts", help: L("Once in every game: in a new one, or when a saved game is loaded that does not know the script yet.") },
  { id: "event", label: "When something happens", help: L("Every time the event you choose happens, e.g. a ship is destroyed.") },
  { id: "repeat", label: "Again and again", help: L("Every so many seconds, as long as the game runs.") },
  { id: "count", label: "A value that changes regularly", help: L("Sets a value at the start and adds to it every so many seconds.") },
  { id: "empty", label: "Empty", help: L("One step without anything in it.") },
  { id: "order", label: "A new order for ships", help: L("An AI script the player can give as an order: at first it flies to a place and waits there.") },
  { id: "aiscript", label: "An AI script for others to run", help: L("What a ship or a person does, called by other scripts with \"Run another script\".") },
];
const place = ["mdscript", "cues", "cue", "conditions"];
const isEvent = (name: string) => name.startsWith("event_");
const clean = (name: string) => name.normalize("NFKD").replace(/ß/g, "ss").replace(/[^\w]+/g, "_").replace(/[^\x20-\x7e]/g, "").replace(/^_+|_+$/g, "").toLowerCase().slice(0, 60);

export function NewScriptDialog({ onClose }: { onClose: () => void }) {
  const [name, setName] = useState("");
  const [start, setStart] = useState("start");
  const [event, setEvent] = useState("");
  const [values, setValues] = useState<Record<string, string>>({});
  const [numbers, setNumbers] = useState({ interval: 10, begin: 0, step: 1 });
  const [error, setError] = useState("");
  const [busy, setBusy] = useState(false);
  const help = useDescribed(start === "event" && event ? [...place, event] : null);
  const file = clean(name);
  const ready = file !== "" && (start !== "event" || !!help);
  const create = async () => {
    setError("");
    // (said here: a button switched off would swallow the click that ends the typing in a field)
    const missing = start === "event" && help && lacking(help, values);
    if (missing) return setError(`${event}: ${missing}`);
    if (!gameState().project && !(await askForMod())) return;
    setBusy(true);
    try {
      const { id } = await request<{ id: string }>("script.create", {
        file, start, event, title: name.trim(), lang: gameLanguage(), values: start === "event" ? values : Object.fromEntries(Object.entries(numbers).map(([k, v]) => [k, String(v)])),
      });
      toast(t("Saved to your mod"), { severity: "success" });
      onClose();
      openDocument(scriptDoc(id));
    } catch (e) {
      setBusy(false);
      setError((e as Error).message);
    }
  };
  const number = (key: keyof typeof numbers, label: string, min?: number) => (
    <div className="form-row"><span className="form-label">{label}</span><div className="form-control"><NumberField value={numbers[key]} min={min} ariaLabel={label} onCommit={(v) => setNumbers({ ...numbers, [key]: v })} /></div></div>
  );
  return (
    <Dialog title={t("New script")} size={start === "event" ? "wide" : "normal"} className="script-new" onClose={busy ? null : onClose} closeOnBackdrop={false}
      footer={<><Button disabled={busy} onClick={onClose}>{t("Cancel")}</Button><Button variant="primary" disabled={busy || !ready} onClick={() => void create()}>{t("Create script")}</Button></>}>
      <div className="script-new-body">
      <div className="form-row"><span className="form-label">{t("Name")}</span><div className="form-control"><TextField value={name} onChange={setName} autoFocus ariaLabel={t("Name")} /></div></div>
      <p className="form-note">{file ? t("The file in your mod: %1", start === "order" ? `aiscripts/order.….${file}.xml` : start === "aiscript" ? `aiscripts/x4k.….${file}.xml` : `md/${file}.xml`) : t("Only you see it: it names the file in your mod.")}</p>
      <div className="section-title script-new-title">{t("What sets it going?")}</div>
      {starts.map((s) => (
        <div key={s.id} className="script-start" data-start={s.id}>
          <Radio name="script-start" checked={start === s.id} onChange={() => setStart(s.id)} label={t(s.label)} />
          {(start !== "event" || s.id === "event") && <div className="script-help">{t(s.help)}</div>}
        </div>
      ))}
      {(start === "repeat" || start === "count") && number("interval", t("Every ... seconds"), 0.1)}
      {start === "count" && number("begin", t("Begins at"))}
      {start === "count" && number("step", t("Adds each time"))}
      {start === "event" && (
        <div className="script-add-body">
          <ElementChooser names={place} only={isEvent} chosen={event} onChoose={(e) => {
            if (e !== event) setValues({});
            setEvent(e);
          }} />
          <div className="script-add-form">
            {!help ? <p className="form-note">{t("Choose the event on the left.")}</p> : (
              <>
                <p className="script-add-help">{help.help}</p>
                <AttributeForm key={event} help={help} values={values} script="" onChange={(k, v) => setValues((all) => {
                  const { [k]: _, ...rest } = all;
                  return v === null ? rest : { ...rest, [k]: v };
                })} />
              </>
            )}
          </div>
        </div>
      )}
      <p className="form-note">{start === "empty" ? t("What it does follows on its page.") : t("What it does follows on its page. To begin with it writes a line into the game's log, so that you can see it at work.")}</p>
      </div>
      {error && <p className="form-warning" role="alert">{error}</p>}
    </Dialog>
  );
}
