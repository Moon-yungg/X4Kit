// "About X4Kit": what this is, that Egosoft has no part in it, and the notices of everything that ships with it.
// licenses.json is written by the build from what it really bundles (frontend/licenses.ts); nothing here is retyped.
import { useEffect, useState } from "react";
import { request } from "../bridge";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { ErrorState, Section, Skeleton } from "../ui";
import { Contact } from "./Contact";

interface Component {
  id: string;
  name: string;
  version?: string;
  license: string;
  url?: string;
  within?: string;
  text: string;
}

function remark(c: Component): string {
  if (c.id === "x4kit") return t("X4Kit is free software: its source code is public. Mods made with it are yours. Parts of the interface come from CDKit, by Daebak and Dofo7777.");
  if (c.id === "monaco-editor") return t("The code editor. Its icons (Codicons) are by Microsoft, licensed under CC BY 4.0; that text is among the notices below.");
  return c.within ? t("Part of %1", c.within) : "";
}

function ComponentRow({ component: c }: { component: Component }) {
  const [open, setOpen] = useState(false);
  const note = remark(c);
  return (
    <div className="about-part">
      <button type="button" className="about-row" aria-expanded={open} onClick={() => setOpen(!open)}>
        <span className="ui-glyph" aria-hidden="true">{glyph(open ? Glyph.ChevronDown : Glyph.ChevronRight)}</span>
        <span>{c.name}</span>
        <span className="about-dim">{c.version}</span>
        <span className="about-license">{c.license}</span>
      </button>
      {open && (
        <div className="about-detail">
          {note && <p>{note}</p>}
          {c.url && <p className="about-url">{c.url}</p>}
          <pre tabIndex={0} aria-label={t("Licence of %1", c.name)}>{c.text}</pre>
        </div>
      )}
    </div>
  );
}

export function AboutPage() {
  const [version, setVersion] = useState("");
  const [parts, setParts] = useState<Component[] | null>(null);
  const [error, setError] = useState("");
  const load = () => {
    setError("");
    fetch("licenses.json")
      .then((r) => (r.ok ? (r.json() as Promise<Component[]>) : Promise.reject(new Error(`licenses.json: ${r.status}`))))
      .then(setParts, (e: Error) => setError(e.message));
  };
  useEffect(() => {
    request<{ version: string }>("app.info").then((i) => setVersion(i.version), () => {});
    load();
  }, []);
  return (
    <div className="start about">
      <div className="start-inner">
        <img className="about-icon" src="/icon.png" alt="" draggable={false} />
        <h1>X4Kit</h1>
        {version && <p className="about-version">{t("Version %1", version)}</p>}
        <p className="start-lead">{t("X4Kit is an editor for mods of X4: Foundations: change wares, ships, stations and factions in forms, and it writes the mod files.")}</p>
        <p className="about-unofficial">
          <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Info)}</span>
          {t("X4Kit is an unofficial tool. It is not made by Egosoft, nor supported by or affiliated with Egosoft. X4: Foundations and its content belong to Egosoft.")}
        </p>
        <Contact />
        <Section title={t("Licences")} hint={t("X4Kit contains these components. Click one to read its licence.")}>
          {error ? <ErrorState title={t("The licences could not be read")} error={error} onRetry={load} />
            : !parts ? <Skeleton />
            : parts.map((c) => <ComponentRow key={c.id} component={c} />)}
        </Section>
      </div>
    </div>
  );
}
