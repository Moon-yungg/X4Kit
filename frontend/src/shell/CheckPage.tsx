// "Check" of "My mod": the mod on top of the game as X4 will load it: does every change find its place, and which other
// extensions change the same things. The host's project.check, in plain words; the selectors stand in the tooltips
import { useEffect, useState } from "react";
import { useGame, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { checkProject, type CheckResult } from "../project";
import { Banner, EmptyState, EntityLink, ErrorState, Section, Skeleton } from "../ui";
import { FileIcon } from "../FileIcon";
import { openDocument } from "./workbench";

const File = ({ path }: { path: string }) => (
  <>
    <FileIcon name={path} directory={false} />
    <EntityLink title={path} onClick={() => openDocument("file:" + path)}>{path}</EntityLink>
  </>
);

export function CheckPage() {
  const project = useGame().project;
  const generation = useGeneration();
  const [result, setResult] = useState<CheckResult | null>(null);
  const [error, setError] = useState("");
  useEffect(() => {
    if (!project || !generation) return;
    let live = true;
    setError("");
    checkProject().then((r) => live && setResult(r), (e: Error) => live && setError(e.message));
    return () => {
      live = false;
    };
  }, [generation, project?.folder]);
  if (!project) return <EmptyState icon={Glyph.Project} title={t("No mod is open")} />;
  if (error) return <ErrorState title={t("The mod could not be checked")} error={error} />;
  if (!result) return <Skeleton />;
  const name = (id: string) => (id === project.id ? t("your mod") : id);
  const failed = result.files.filter((f) => f.errors);
  const reason = (status: string) => (status === "not found" ? t("the place it changes is not there") : status === "ambiguous" ? t("the place it changes is there several times") : t("it is not written correctly"));
  const how = (o: CheckResult["overlaps"][number]) =>
    o.kind === "builds on" ? t("%1 changes something that %2 brought in", name(o.later), name(o.earlier)) : t("%1 replaces what %2 changed", name(o.later), name(o.earlier));
  const files = result.files.length + result.ownFiles;
  return (
    <div className="start check">
      <div className="start-inner">
        <h1>{t("Check: %1", project.name || project.id)}</h1>
        <Banner severity={result.errors || result.problems.length ? "danger" : files ? "success" : "info"}>
          {result.errors || result.problems.length ? t("Some changes do not reach the game.")
            : files ? t("Everything fits: all changes find their place in the game.") : t("Nothing changed yet")}
        </Banner>
        <p className="check-summary">
          {t("Changes made: %1", result.applied)}{" \u00b7 "}{t("New files: %1", result.ownFiles)}{" \u00b7 "}{t("Loaded as extension %1 of %2", result.loadPosition, result.loadCount)}
        </p>
        {(failed.length > 0 || result.problems.length > 0) && (
          <Section title={t("Problems")}>
            {result.problems.map((p) => (
              <div key={p.path} className="check-row">
                <File path={p.path} />
                <div className="check-text">{p.problem === "missingBase" ? t("The game has no such file to change.") : t("Only XML files can be changed in parts: the game ignores this one.")}</div>
              </div>
            ))}
            {failed.map((f) => (
              <div key={f.path} className="check-row">
                <File path={f.path} />
                {f.messages.map((m) => <div key={m.op} className="check-text" title={m.sel}>{t("Change %1: %2", m.op + 1, reason(m.status))}{m.message && ` (${m.message})`}</div>)}
              </div>
            ))}
          </Section>
        )}
        {result.overlaps.length > 0 && (
          <Section title={t("Other extensions change the same")} hint={t("No error: the one loaded later wins. Look here when a change does not show in the game.")}>
            {result.overlaps.map((o, i) => (
              <div key={i} className="check-row" title={`${o.earlierSel}\n${o.laterSel}`}>
                <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Info)}</span>
                <span>{how(o)}</span>
                <div className="check-text check-target">{o.target}</div>
              </div>
            ))}
          </Section>
        )}
        {result.files.length > 0 && (
          <Section title={t("Changed game files")}>
            {result.files.map((f) => (
              <div key={f.path} className="check-row">
                <File path={f.path} />
                {f.others.length > 0 && <div className="check-text">{t("Also changed by: %1", f.others.join(", "))}</div>}
              </div>
            ))}
          </Section>
        )}
      </div>
    </div>
  );
}
