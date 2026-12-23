// An NPC of the game as one of one's own, with the parts its page shows: only a name is asked
import { useState } from "react";
import { request } from "../bridge";
import { characterDoc, discard, myCharacterDoc } from "../entities/drafts";
import { gameLanguage, gameState } from "../game";
import { t } from "../i18n";
import { askForMod } from "../shell/ModDialogs";
import { fail } from "../shell/documents";
import { openDocument } from "../shell/workbench";
import { Button, Dialog, TextField } from "../ui";
import { idFrom, justMade, useCharacters } from "./model";
import type { Look } from "./parts";

export function DuplicateNpc({ like, name, look, onClose }: { like: string; name: string; look: Look; onClose: () => void }) {
  const { data } = useCharacters();
  const [title, setTitle] = useState(t("%1 (copy)", name));
  const [busy, setBusy] = useState(false);
  const wish = idFrom(title);
  let id = wish;
  for (let n = 2; data?.mine.some((m) => m.id === id); n++) id = `${wish}_${n}`;
  const create = async () => {
    if (!gameState().project && !(await askForMod())) return;
    setBusy(true);
    try {
      await request("character.duplicate", { id, like, title: title.trim(), look, lang: gameLanguage() });
      discard(characterDoc(like));  // (the changes went into the copy)
      justMade.add(id);
      onClose();
      openDocument(myCharacterDoc(id));
    } catch (e) {
      setBusy(false);
      fail(e as Error);
    }
  };
  return (
    <Dialog title={t("Duplicate %1", name)} onClose={busy ? null : onClose} size="narrow"
      footer={<><Button onClick={onClose} disabled={busy}>{t("Cancel")}</Button><Button variant="primary" onClick={() => void create()} disabled={!id || busy}>{t("Create")}</Button></>}>
      <div className="form-row"><span className="form-label">{t("Name")}</span><div className="form-control"><TextField value={title} onChange={setTitle} autoFocus ariaLabel={t("Name")} /></div></div>
      {!id && <p className="form-warning" role="alert">{t("The name needs at least one letter from a to z or a digit.")}</p>}
      <p className="form-note">{t("It moves like the original and wears what you see now. On its page you choose where it appears.")}</p>
    </Dialog>
  );
}
