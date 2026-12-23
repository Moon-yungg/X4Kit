// On an entity's page: the scripts that name it, each opening at the place
import { useEffect, useState } from "react";
import { request } from "../bridge";
import { gameLanguage, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { Button, EntityLink, Section } from "../ui";
import { showInScript, type Use } from "./model";
import "./scripts.css";

interface Uses {
  pending?: boolean;
  scripts: Use[];
  class: string;
  byClass: Use[];
}
export function useUses(kind: string, id: string): Uses | null {
  const generation = useGeneration();
  const [uses, setUses] = useState<Uses | null>(null);
  useEffect(() => {
    let live = true, timer = 0;
    const ask = () =>
      request<Uses>("script.uses", { kind, id, lang: gameLanguage() }).then((u) => {
        if (!live) return;
        if (u.pending) timer = window.setTimeout(ask, 400);  // another request is reading the scripts just now
        else setUses(u);
      }, () => {});
    void ask();
    return () => {
      live = false;
      clearTimeout(timer);
    };
  }, [kind, id, generation]);
  return uses;
}

const kShown = 8;
function UseList({ uses }: { uses: Use[] }) {
  const [all, setAll] = useState(false);
  return (
    <>
      {(all ? uses : uses.slice(0, kShown)).map((u) => (
        <div key={u.script.id} className="script-use" data-use={u.script.id}>
          <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Code)}</span>
          <EntityLink title={u.script.id} onClick={() => showInScript(u.script.id, { cue: u.cues[0]?.[0], keys: u.keys })}>{u.script.nameKey ? t(u.script.name) : u.script.name}</EntityLink>
          {u.script.own ? <span className="badge badge-added">{t("New in your mod")}</span> : u.script.modified && <span className="badge badge-changed">{t("Changed by your mod")}</span>}
          <span className="script-use-cues">
            {u.cues.filter(([cue]) => cue).slice(0, 4).map(([cue, n]) => (
              <EntityLink key={cue} title={t("Open the step %1", cue)} onClick={() => showInScript(u.script.id, { cue, keys: u.keys })}>{cue}{n > 1 && ` (${n})`}</EntityLink>
            ))}
            {u.cues.length > 4 && <span>{t("and %1 more", u.cues.length - 4)}</span>}
          </span>
          <span className="script-use-count">{u.count}</span>
        </div>
      ))}
      {uses.length > kShown && !all && <Button variant="quiet" onClick={() => setAll(true)}>{t("Show all %1", uses.length)}</Button>}
    </>
  );
}

export function UsedInScripts({ kind, id }: { kind: string; id: string }) {
  const uses = useUses(kind, id);
  if (!uses || (!uses.scripts.length && !uses.byClass.length)) return null;
  return (
    <Section title={t("Used in scripts")} className="entity-section entity-section-wide script-uses">
      {uses.scripts.length > 0 ? <UseList uses={uses.scripts} /> : <p className="form-note">{t("No script names it.")}</p>}
      {uses.byClass.length > 0 && (
        <details className="script-by-class">
          <summary>{t("%1 scripts are about its whole class (%2)", uses.byClass.length, uses.class)}</summary>
          <UseList uses={uses.byClass} />
        </details>
      )}
      <p className="form-note">{t("What a script only finds while the game runs, e.g. \"any ship nearby\", cannot be told here.")}</p>
    </Section>
  );
}
