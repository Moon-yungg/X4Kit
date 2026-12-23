// Closing the window: the host asks the page first (event "window.close"), which knows what is not saved yet
import { useEffect, useState } from "react";
import { command, on } from "../bridge";
import { dirtyDocs, useDraftVersion } from "../entities/drafts";
import { t } from "../i18n";
import { Button, Dialog } from "../ui";
import { fail, saveDocuments } from "./documents";
import { installUpdate, onQuitForUpdate } from "./updates";

export function QuitDialog() {
  const [open, setOpen] = useState(false);
  const [busy, setBusy] = useState(false);
  const [updating, setUpdating] = useState(false);  // closing to install an update of X4Kit
  useDraftVersion();
  useEffect(() => on("window.close", () => {
    command("closeAsked");  // (without this answer a second click on the window's X closes it: the page may hang)
    setUpdating(false);
    setOpen(true);
  }), []);
  useEffect(() => onQuitForUpdate(() => {
    setUpdating(true);
    setOpen(true);
  }), []);
  if (!open) return null;
  const count = dirtyDocs().length;
  const close = () => {
    if (!updating) return command("close");
    setOpen(false);
    void installUpdate().catch(fail);
  };
  const save = async () => {
    setBusy(true);
    const ok = await saveDocuments(dirtyDocs());
    setBusy(false);
    if (ok) close();
    else setOpen(false);  // the reason stands in a message; nothing is lost
  };
  return (
    <Dialog title={count ? t("Save your changes?") : t("Close X4Kit?")} onClose={busy ? null : () => setOpen(false)}
      footer={
        <>
          {count > 0 && <Button variant="primary" autoFocus disabled={busy} onClick={() => void save()}>{t("Save and close")}</Button>}
          <Button variant={count ? "default" : "primary"} autoFocus={!count} disabled={busy} onClick={close}>{count ? t("Close without saving") : t("Close")}</Button>
          <Button disabled={busy} onClick={() => setOpen(false)}>{t("Cancel")}</Button>
        </>
      }>
      <p className="form-note">{count === 1 ? t("One change is not saved yet. Without saving it is lost.") : count ? t("%1 changes are not saved yet. Without saving they are lost.", count) : t("Everything is saved.")}</p>
    </Dialog>
  );
}
