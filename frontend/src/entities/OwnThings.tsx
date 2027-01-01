// Small things made right where they are chosen: a picture or a piece of music of one's own goes into the mod and is taken
import { useRef, useState } from "react";
import { request } from "../bridge";
import { gameState, useGame } from "../game";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { uiRequest } from "../interface/model";
import { fail } from "../shell/documents";
import { askForMod } from "../shell/ModDialogs";
import { untilReloaded } from "../shell/reload";
import { Button, cx, Field, Spinner, TextField } from "../ui";
import { ColourInput } from "./ColourInput";
import { idFrom } from "./newId";

// kinds that are pictures of the interface, by how their names begin; "": any
export const pictureKinds: Record<string, string> = { factionicon: "faction_", raceicon: "race_", factionbanner: "diplomacy_banner_", startpicture: "gamestart_" };
const kLargest = 20_000_000;
const stem = (file: string) => file.replace(/^.*[\\/]/, "").replace(/\.[^.]*$/, "");

const bytesOf = (file: File) => new Promise<string>((done, no) => {
  const reader = new FileReader();
  reader.onload = () => done(String(reader.result));
  reader.onerror = () => no(new Error(t("This file cannot be read.")));
  reader.readAsDataURL(file);
});

interface Making { taken: { id: string }[]; onMade: (id: string, name: string) => void }

// the last step both share: asks for a mod, writes, waits until the game is read with it
function useAdding(onMade: Making["onMade"]) {
  const [busy, setBusy] = useState(false);
  const add = async (id: string, name: string, work: () => Promise<unknown>) => {
    if (!gameState().project && !(await askForMod())) return;
    setBusy(true);
    try {
      await untilReloaded("own", work);
      onMade(id, name);
    } catch (e) {
      setBusy(false);
      fail(e as Error);
    }
  };
  return { busy, add };
}
const AddButton = ({ busy, ready, onClick }: { busy: boolean; ready: boolean; onClick: () => void }) => (
  <Button variant="primary" disabled={!ready || busy} data-add-own onClick={onClick}>{busy ? <><Spinner /> {t("Working")}</> : t("Add and choose")}</Button>
);

export function OwnPicture({ prefix, like, taken, onMade }: Making & { prefix: string; like?: string }) {
  const { project } = useGame();
  const [picture, setPicture] = useState<{ file: string; url: string; shown: boolean } | null>(null);
  const [name, setName] = useState("");
  const [over, setOver] = useState(false);
  const input = useRef<HTMLInputElement>(null);
  const { busy, add } = useAdding(onMade);
  const take = async (file: File | undefined) => {
    if (!file) return;
    if (!/\.(png|jpe?g|bmp|tga)$/i.test(file.name)) return fail(new Error(t("Choose a .png, .jpg, .bmp or .tga file.")));
    if (file.size > kLargest) return fail(new Error(t("This picture is too large: at most 20 MB.")));
    try {
      setPicture({ file: file.name, url: await bytesOf(file), shown: !/\.tga$/i.test(file.name) });
      setName((n) => n || stem(file.name));
    } catch (e) {
      fail(e as Error);
    }
  };
  // (another mod's picture of the same name would take this one's place)
  const id = idFrom(`${prefix}${project?.id ?? ""} ${name}`, taken);
  return (
    <div className="own-thing">
      <h3>{t("Own picture")}</h3>
      <button type="button" className={cx("own-drop", over && "own-drop-over")} disabled={busy} data-own-drop onClick={() => input.current?.click()}
        onDragOver={(e) => (e.preventDefault(), setOver(true))} onDragLeave={() => setOver(false)}
        onDrop={(e) => (e.preventDefault(), setOver(false), void take(e.dataTransfer.files[0]))}>
        {picture?.shown ? <img src={picture.url} alt="" onError={() => setPicture({ ...picture, shown: false })} /> : <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Image)}</span>}
        <span className="own-file">{picture?.file ?? t("Drag a picture here or click")}</span>
      </button>
      <input ref={input} type="file" hidden accept=".png,.jpg,.jpeg,.bmp,.tga" onChange={(e) => (void take(e.target.files?.[0]), (e.target.value = ""))} />
      <Field label={t("Name")}><TextField value={name} onChange={setName} ariaLabel={t("Name")} /></Field>
      <AddButton busy={busy} ready={!!picture && !!name.trim()} onClick={() => void add(id, id.slice(prefix.length), () => uiRequest("ui.setPicture", { name: id, data: picture!.url.replace(/^[^,]*,/, ""), like }))} />
    </div>
  );
}

export function OwnMusic({ taken, onMade }: Making) {
  const { project } = useGame();
  const [path, setPath] = useState("");
  const [name, setName] = useState("");
  const { busy, add } = useAdding(onMade);
  const pick = async () => {
    const file = await request<string | null>("dialog.pickFile", { title: t("Choose your music"), kind: t("Music"), patterns: "*.ogg;*.wav" }).catch(fail);
    if (typeof file !== "string") return;
    setPath(file);
    setName((n) => n || stem(file));
  };
  const id = idFrom(`music_${project?.id ?? ""} ${name}`, taken);
  return (
    <div className="own-thing">
      <h3>{t("Own music")}</h3>
      <Button icon={Glyph.Music} disabled={busy} onClick={() => void pick()}>{path ? path.replace(/^.*[\\/]/, "") : t("Choose a file\u2026")}</Button>
      <p className="form-note">{t("An .ogg (Vorbis) or .wav file. The game plays it over and over.")}</p>
      <Field label={t("Name")}><TextField value={name} onChange={setName} ariaLabel={t("Name")} /></Field>
      <AddButton busy={busy} ready={!!path && !!name.trim()} onClick={() => void add(id, name.trim(), () => uiRequest("ui.addMusic", { id, name: name.trim(), path }))} />
    </div>
  );
}

export function OwnFilm({ taken, onMade }: Making) {
  const { project } = useGame();
  const [path, setPath] = useState("");
  const [name, setName] = useState("");
  const { busy, add } = useAdding(onMade);
  const pick = async () => {
    const file = await request<string | null>("dialog.pickFile", { title: t("Choose your film"), kind: t("Film"), patterns: "*.mp4;*.mkv" }).catch(fail);
    if (typeof file !== "string") return;
    setPath(file);
    setName((n) => n || stem(file));
  };
  const id = idFrom(`film_${project?.id ?? ""} ${name}`, taken).toLowerCase();
  return (
    <div className="own-thing">
      <h3>{t("Own film")}</h3>
      <Button icon={Glyph.Video} disabled={busy} onClick={() => void pick()}>{path ? path.replace(/^.*[\\/]/, "") : t("Choose a file\u2026")}</Button>
      <p className="form-note">{t("An .mp4 or .mkv file with H.264, its sound AAC or none.")}</p>
      <Field label={t("Name")}><TextField value={name} onChange={setName} ariaLabel={t("Name")} /></Field>
      <AddButton busy={busy} ready={!!path && !!name.trim()} onClick={() => void add(id, id, () => uiRequest("ui.addFilm", { id, path }))} />
    </div>
  );
}

export function OwnColour({ now, onTake }: { now: string; onTake: (hex: string) => void }) {
  const [colour, setColour] = useState(now);
  return (
    <div className="own-thing">
      <h3>{t("Own colour")}</h3>
      <div className="own-colour"><ColourInput value={colour} label={t("Choose any colour")} onCommit={setColour} /><span>{colour}</span></div>
      <Button variant="primary" onClick={() => onTake(colour)}>{t("Take this colour")}</Button>
    </div>
  );
}
