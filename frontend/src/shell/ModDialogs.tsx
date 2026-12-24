// Making and opening a mod. `askForMod` is the way in from Save: it resolves once a mod is open.
import { useState, useSyncExternalStore } from "react";
import { gameWhen, useGame } from "../game";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { newProject, openProject, pickFolder, type ProjectInfo } from "../project";
import { readSettings } from "../settings";
import { guardDrafts } from "./guard";
import { setWorkbench } from "./workbench";
import { Button, Dialog, Spinner, TextField, toast } from "../ui";

let show: ((v: { saving: boolean; done: (ok: boolean) => void } | null) => void) | null = null;
export const newMod = async () => (await guardDrafts()) && new Promise<boolean>((done) => show?.({ saving: false, done }));
export const askForMod = () => new Promise<boolean>((done) => show?.({ saving: true, done }));

// The mod being opened, shown where it was asked for (the start page, My mod) until the game is read with it
let opening: string | null = null;
const openingListeners = new Set<() => void>();
const setOpening = (folder: string | null) => {
  opening = folder;
  openingListeners.forEach((l) => l());
};
export const useOpening = () =>
  useSyncExternalStore((l) => (openingListeners.add(l), () => void openingListeners.delete(l)), () => opening);
export const folderName = (folder: string) => folder.replace(/[\\/]+$/, "").split(/[\\/]/).pop() ?? folder;

// `folder`: one already known (a recent mod); else the user picks it
export async function openMod(folder?: string): Promise<boolean> {
  if (!(await guardDrafts())) return false;
  folder ??= (await pickFolder(t("Choose the folder of your mod"))) ?? undefined;
  if (!folder || opening) return false;
  setOpening(folder);
  let mod: ProjectInfo;
  try {
    mod = await openProject(folder);
    await opened(mod);
  } finally {
    setOpening(null);
  }
  if (mod.packed)
    toast(t("This mod is packed, so X4Kit only reads it. Unpack it once to change it."), {
      duration: 0,
      action: { label: t("Unpack to edit"), run: () => setWorkbench({ area: "mod", navigator: true }) },
    });
  return true;
}

// in place of the buttons that open a mod while one is being opened
export function OpeningNote({ folder }: { folder: string }) {
  return (
    <div className="mod-opening" role="status">
      <Spinner />
      <div>
        <div>{t("Opening %1 \u2026", folderName(folder))}</div>
        <div className="mod-opening-text">{t("X4Kit reads the game with the mod in it. A large mod takes a minute.")}</div>
      </div>
    </div>
  );
}
// the host answers at once and loads in the background: done when the game is read with the mod in it, or cannot be
const opened = (mod: ProjectInfo) => gameWhen((g) => g.state === "error" || (g.state === "ready" && !!g.extensions?.some((e) => e.id === mod.id)));
// The mod's id, which is its folder's name, too. A leading ego_ is Egosoft's: such folders load before every other mod
// (docs/formats/extensions.md); Windows makes no folder with the name of a device
export function modId(name: string): string {
  const id = name.normalize("NFD").replace(/[\u0300-\u036f]/g, "").replace(/\u00df/g, "ss").toLowerCase().replace(/[^a-z0-9]+/g, "_").slice(0, 60).replace(/^_+|_+$/g, "");
  return /^(ego_|(con|prn|aux|nul|com\d|lpt\d)$)/.test(id) ? "mod_" + id : id;
}
const wholePath = (folder: string) => /^([a-z]:)?[\\/]/i.test(folder);  // (another would lie beside the program)

// without a folder in the settings: where the last mod lies, unless that is where the game looks for its extensions
const besideLast = (last = "") => (/[\\/]extensions[\\/][^\\/]+[\\/]*$/i.test(last) ? "" : last.replace(/[\\/]+[^\\/]+[\\/]*$/, ""));

export function ModDialogs() {
  const installed = useGame().installed;
  const [open, setOpen] = useState<{ saving: boolean; done: (ok: boolean) => void } | null>(null);
  const [name, setName] = useState("");
  const [author, setAuthor] = useState("");
  const [folder, setFolder] = useState("");
  const [error, setError] = useState("");
  const [busy, setBusy] = useState(false);
  show = (v) => {
    setError("");
    setOpen(v);
    // the defaults of the settings, unless something was typed before
    if (v) readSettings().then((s) => {
      setAuthor((a) => a || s.author || "");
      setFolder((f) => f || s.modFolder || besideLast(s.recentProjects?.[0]));
    }, () => {});
  };
  if (!open) return null;
  const finish = (ok: boolean) => {
    open.done(ok);
    setOpen(null);
    setBusy(false);
  };
  const id = modId(name);
  const lacks = !name.trim() ? t("Give the mod a name.") : !id ? t("The name needs at least one letter from a to z or a digit: the folder of the mod is named after it.") : !folder.trim() ? t("Choose the folder your mods are kept in.") : !wholePath(folder.trim()) ? t("Give the folder with its whole path.")
    : installed?.some((e) => e.id.toLowerCase() === id) ? t("An extension with the id %1 is installed already: choose another name.", id) : "";
  const create = () => run(newProject({ path: `${folder.trim()}/${id}`, id, name: name.trim(), author: author.trim() }));
  const run = (action: Promise<ProjectInfo>) => {
    setBusy(true);
    action.then(opened).then(() => finish(true), (e: Error) => {
      setError(e.message);
      setBusy(false);
    });
  };
  return (
    <Dialog title={open.saving ? t("Your changes need a mod") : t("New mod")} onClose={busy ? null : () => finish(false)}
      footer={
        <>
          <Button onClick={() => finish(false)} disabled={busy}>{t("Cancel")}</Button>
          <Button variant="primary" disabled={busy || !!lacks} title={lacks || undefined} onClick={create}>{t("Create mod")}</Button>
        </>
      }>
      {open.saving && (
        <p className="form-note">
          {t("X4Kit never changes the game itself: everything you edit is kept in a mod you can switch on and off.")}{" "}
          <Button variant="quiet" icon={Glyph.Folder} disabled={busy} onClick={() => void openMod().then((ok) => ok && finish(true), (e: Error) => setError(e.message))}>{t("Open an existing mod")}</Button>
        </p>
      )}
      <div className="form-row"><span className="form-label">{t("Name")}</span><div className="form-control"><TextField value={name} onChange={setName} autoFocus placeholder={t("e.g. Better freighters")} ariaLabel={t("Name")} /></div></div>
      <div className="form-row"><span className="form-label">{t("Author")}</span><div className="form-control"><TextField value={author} onChange={setAuthor} ariaLabel={t("Author")} /></div></div>
      <div className="form-row"><span className="form-label">{t("Save in")}</span><div className="form-control">
        <TextField value={folder} onChange={setFolder} ariaLabel={t("Save in")} />
        <Button onClick={() => void pickFolder(t("Where should the mod be kept?")).then((f) => f && setFolder(f))}>{t("Choose\u2026")}</Button>
      </div></div>
      <p className="form-note" role="status">{lacks || t("A new folder \u201C%1\u201D is made there.", id)}</p>
      {error && <p className="form-warning" role="alert">{error}</p>}
    </Dialog>
  );
}
