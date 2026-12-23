// Closing the window: the host asks the page first (event "window.close"), which knows what is not saved yet
import { useEffect, useState } from "react";
import { command, on } from "../bridge";
import { dirtyDocs, unfinishedDocs, useDraftVersion, useSaving, whenOperated } from "../entities/drafts";
import { t } from "../i18n";
import { Button, Dialog } from "../ui";
import { commitTyping } from "./commands";
import { fail, saveAll } from "./documents";
import { installUpdate, onQuitForUpdate } from "./updates";

export function QuitDialog() {
  const [open, setOpen] = useState(false);
  const busy = useSaving();
  const [updating, setUpdating] = useState(false);  // closing to install an update of X4Kit
  useDraftVersion();
  useEffect(() => on("window.close", () => {
    command("closeAsked");  // (without this answer a second click on the window's X closes it: the page may hang)
    commitTyping();
    void whenOperated().then(() => {
      setUpdating(false);
      setOpen(true);
    });
  }), []);
  useEffect(() => onQuitForUpdate(() => {
    setUpdating(true);
    setOpen(true);
  }), []);
  if (!open) return null;
  const count = dirtyDocs().length, forms = unfinishedDocs().length;
  const close = () => {
    if (!updating) return command("close");
    setOpen(false);
    void installUpdate().catch(fail);
  };
  const save = async () => {
    if (!(await saveAll())) return setOpen(false);  // the reason stands in a message; nothing is lost
    // (a recorded face becomes an import page: that one asks on)
    if (!dirtyDocs().length && !unfinishedDocs().length) close();
  };
  return (
    <Dialog title={count ? t("Save your changes?") : forms ? t("Close without finishing?") : t("Close X4Kit?")} onClose={busy ? null : () => setOpen(false)}
      footer={
        <>
          {count > 0 && <Button variant="primary" autoFocus disabled={busy} onClick={() => void save()}>{t("Save and close")}</Button>}
          <Button variant={count || forms ? "default" : "primary"} autoFocus={!count && !forms} disabled={busy} onClick={close}>{count ? t("Close without saving") : forms ? t("Close anyway") : t("Close")}</Button>
          <Button disabled={busy} onClick={() => setOpen(false)}>{t("Cancel")}</Button>
        </>
      }>
      {(count > 0 || !forms) && <p className="form-note">{count === 1 ? t("One change is not saved yet. Without saving it is lost.") : count ? t("%1 changes are not saved yet. Without saving they are lost.", count) : t("Everything is saved.")}</p>}
      {forms > 0 && <p className="form-note">{forms === 1 ? t("One import is filled in but not in your mod yet. Closing drops it.") : t("%1 imports are filled in but not in your mod yet. Closing drops them.", forms)}</p>}
    </Dialog>
  );
}
