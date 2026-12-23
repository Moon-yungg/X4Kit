// Whom to tell of a bug or a wish: the author's name on Discord. X4Kit opens no address, one copies it into Discord's
// search. Stands on the start page and in "About X4Kit", and opens from the status bar on every page
import { useSyncExternalStore } from "react";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { Button, Dialog, toast } from "../ui";

const kDiscord = "daebak91s";

export function Contact() {
  return (
    <div className="contact" data-contact="discord">
      <span className="ui-glyph contact-glyph" aria-hidden="true">{glyph(Glyph.Chat)}</span>
      <span className="contact-text">{t("Something does not work, or you miss something? Write to me on Discord.")}</span>
      <span className="contact-name" aria-label={t("Discord name")}>{kDiscord}</span>
      <Button icon={Glyph.Copy} onClick={() => void navigator.clipboard.writeText(kDiscord).then(() => toast(t("Copied"), { severity: "success" }))}>{t("Copy")}</Button>
    </div>
  );
}

let open = false;
const listeners = new Set<() => void>();
export function showContact(on = true) {
  open = on;
  listeners.forEach((f) => f());
}
const subscribe = (f: () => void) => (listeners.add(f), () => void listeners.delete(f));

export function ContactDialog() {
  const shown = useSyncExternalStore(subscribe, () => open);
  return shown ? <Dialog title={t("Bugs and wishes")} onClose={() => showContact(false)}><Contact /></Dialog> : null;
}
