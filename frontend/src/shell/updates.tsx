// X4Kit's own updates (host/updater.h): a line in the status bar, a card on the start page, a section in the settings.
// Looking on its own needs a yes first; downloading and installing are always a click.
import { useEffect, useState, useSyncExternalStore } from "react";
import { command, on, request } from "../bridge";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { changeSettings, type Settings } from "../settings";
import { Banner, Button, Field, Section, Switch } from "../ui";
import { fail } from "./documents";
import { openDocument } from "./workbench";
import { dirtyDocs, unfinishedDocs } from "../entities/drafts";

export interface UpdateState {
  state: "none" | "idle" | "checking" | "upToDate" | "ownBuild" | "available" | "downloading" | "ready" | "failed";
  version: string;
  build: number;  // 0: built by oneself, never updates
  error: string;
  detail: string;
  received: number;
  offer: { version: string; build: number; published: string; size: number; notes: string; page: string };
}

let update: UpdateState | null = null;
const listeners = new Set<() => void>();
function keep(next: UpdateState) {
  update = next;
  listeners.forEach((l) => l());
}
on<UpdateState>("update", keep);
const ask = (method: string, params = {}) => request<UpdateState & { refused?: string }>(method, params).then((r) => (r.refused || keep(r), r));

export function useUpdate(): UpdateState | null {
  useEffect(() => {
    if (!update) ask("update.state").catch(() => {});
  }, []);
  return useSyncExternalStore((l) => {
    listeners.add(l);
    return () => {
      listeners.delete(l);
    };
  }, () => update);
}

// at the start, unless switched off; the host asks GitHub only every few hours
export function useUpdateLook(settings: Settings | null) {
  const allowed = settings?.updates === true;
  useEffect(() => {
    if (allowed) ask("update.check", { quiet: true }).catch(() => {});
  }, [allowed]);
}

const quitForUpdate = new Set<() => void>();
export const onQuitForUpdate = (fn: () => void) => {
  quitForUpdate.add(fn);
  return () => {
    quitForUpdate.delete(fn);
  };
};
// closes the window; the host then installs and starts X4Kit again. Resolves only when it was refused
export async function installUpdate() {
  if ((await ask("update.prepare")).refused) throw new Error(t("Another X4Kit window is open. Close it first."));
  command("close");
}
const restart = () => (dirtyDocs().length || unfinishedDocs().length ? quitForUpdate.forEach((fn) => fn()) : void installUpdate().catch(fail));

const mb = (bytes: number) => (bytes / 1048576).toLocaleString(document.documentElement.lang, { maximumFractionDigits: 1 });

function Actions({ u }: { u: UpdateState }) {
  return (
    <span className="settings-row">
      {u.state === "available" && <Button variant="primary" icon={Glyph.Download} onClick={() => void ask("update.download").catch(fail)}>{t("Download (%1 MB)", mb(u.offer.size))}</Button>}
      {u.state === "downloading" && <Button onClick={() => void ask("update.cancel").catch(fail)}>{t("Cancel")}</Button>}
      {u.state === "ready" && <Button variant="primary" onClick={restart}>{t("Restart and install")}</Button>}
    </span>
  );
}

function Progress({ u }: { u: UpdateState }) {
  const text = t("%1 of %2 MB", mb(u.received), mb(u.offer.size));
  return u.state === "downloading" ? <span className="update-progress"><progress max={u.offer.size || 1} value={u.received} aria-label={text} /> {text}</span> : null;
}

const headline = (u: UpdateState) => u.state === "ready" ? t("X4Kit %1 is ready to be installed", u.offer.version) : t("X4Kit %1 is available", u.offer.version);

function Notes({ u }: { u: UpdateState }) {
  const [open, setOpen] = useState(false);
  if (!u.offer.notes) return null;
  return (
    <>
      <Button icon={open ? Glyph.ChevronDown : Glyph.ChevronRight} onClick={() => setOpen(!open)}>{t("What is new")}</Button>
      {open && <pre className="update-notes" tabIndex={0}>{u.offer.notes}</pre>}
    </>
  );
}

export function UpdateNotice() {
  const u = useUpdate();
  if (u?.state !== "available" && u?.state !== "ready" && u?.state !== "downloading") return null;
  return (
    <button type="button" className="status-item" data-command="update" onClick={() => openDocument("start")}>
      <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Download)}</span>
      {u.state === "ready" ? t("Update ready") : t("Update available")}
    </button>
  );
}

// on the start page: the question whether X4Kit may look, then what it found
export function UpdateCard({ settings }: { settings: Settings | null }) {
  const u = useUpdate();
  if (!u || !settings) return null;
  if (u.state === "available" || u.state === "downloading" || u.state === "ready")
    return (
      <div className="start-update" role="status">
        <span className="start-update-title">{headline(u)}</span>
        <Progress u={u} />
        <Actions u={u} />
        <Notes u={u} />
      </div>
    );
  return null;
}

export function UpdateSection({ settings, busy }: { settings: Settings; busy: boolean }) {
  const u = useUpdate();
  if (!u || u.state === "none") return null;  // (a build for a place that allows no updater: host/updater_none.cpp)
  const said: Record<UpdateState["state"], string> = {
    none: "", idle: "", available: headline(u), ready: headline(u), downloading: t("Downloading X4Kit %1", u.offer.version), checking: t("Asking GitHub \u2026"),
    upToDate: t("This is the newest version."), failed: t(u.error),
    ownBuild: t("The newest release is %1. A version you built yourself does not update itself.", u.offer.version),
  };
  const idle = u.state !== "checking" && u.state !== "downloading" && u.state !== "ready";
  return (
    <Section title={t("Updates")}>
      <Field label={t("Installed")}>
        <span className="settings-row">
          <span className="settings-folder">{u.build ? u.version : t("%1, built by yourself", u.version)}</span>
          <Button icon={Glyph.Search} disabled={!idle} onClick={() => void ask("update.check").catch(fail)}>{t("Look now")}</Button>
        </span>
      </Field>
      {u.state === "failed" ? <Banner severity="danger">{u.detail ? `${said.failed} (${u.detail})` : said.failed}</Banner> : said[u.state] && <p className="settings-hint" role="status">{said[u.state]}</p>}
      <Progress u={u} />
      <Actions u={u} />
      <Notes u={u} />
      <Field label={t("On its own")}>
        <Switch label={t("Look for new versions every few hours")} checked={settings.updates} disabled={busy} onChange={(updates) => void changeSettings({ updates }).catch(fail)} />
      </Field>
      <p className="settings-hint">{t("X4Kit asks GitHub and sends nothing about you or your mods. Nothing is installed without your click.")}</p>
    </Section>
  );
}
