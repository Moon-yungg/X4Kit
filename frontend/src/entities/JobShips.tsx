// The ships a job can spawn: its "Which ship" selection (faction, kind, size) through libraries/ships.xml and
// shipgroups.xml, each with its share and a link to its page. Follows the form as it is edited, not only as saved.
import { useEffect, useState } from "react";
import { request } from "../bridge";
import { gameLanguage, useGeneration } from "../game";
import { t } from "../i18n";
import { openDocument } from "../shell/workbench";
import { EntityLink, Section, Skeleton } from "../ui";
import { entityDoc } from "./drafts";
import { EntityIcon } from "./EntityIcon";
import type { Summary, Value } from "./model";

interface Found { macro: string; weight: number; groups: string[]; ship?: Summary }

export function JobShips({ values }: { values: Record<string, Value | undefined> }) {
  const generation = useGeneration();
  // the ship's own faction, else the job's: the game takes the job's when the selection names none
  const faction = values.ship_faction?.text || values.faction?.text || "";
  const tags = values.ship_tags?.text ?? "";
  const size = values.ship_size?.text ?? "";
  const [found, setFound] = useState<Found[] | null>(null);
  useEffect(() => {
    let live = true;
    setFound(null);
    request<Found[]>("entity.jobShips", { faction, tags, size, lang: gameLanguage() }).then((f) => live && setFound(f), () => live && setFound([]));
    return () => {
      live = false;
    };
  }, [faction, tags, size, generation]);
  const total = (found ?? []).reduce((n, f) => n + f.weight, 0) || 1;
  const sorted = [...(found ?? [])].sort((a, b) => b.weight - a.weight);
  return (
    <Section title={t("Which ships come")} className="entity-section" hint={t("From the game's ship lists, by faction, kind and size; the share is how often each is picked.")}>
      {!found ? <Skeleton /> : !sorted.length ? <p className="form-note">{t("No ship of the game fits this selection.")}</p> : (
        <div className="job-ships">
          {sorted.map((f) => (
            <div key={f.macro} className="job-ship">
              <EntityIcon kind="ship" id={f.ship?.id} />
              {f.ship ? <EntityLink onClick={() => openDocument(entityDoc("ship", f.ship!.id))}>{f.ship.name}</EntityLink> : <span className="job-ship-macro">{f.macro}</span>}
              <span className="job-ship-share">{Math.round((f.weight / total) * 100)} %</span>
            </div>
          ))}
        </div>
      )}
    </Section>
  );
}
