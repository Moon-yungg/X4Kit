// "Check" of "My mod": the mod on top of the game as X4 will load it: does every change find its place, and which other
// extensions change the same things. The host's project.check, in plain words; the selectors stand in the tooltips
import { useEffect, useState } from "react";
import { GameText } from "../ui/GameText";
import { EntityIcon } from "../entities/EntityIcon";
import { gameLanguage, useGame, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { checkProject, type CheckResult } from "../project";
import { Banner, Button, EmptyState, EntityLink, ErrorState, Section, Skeleton } from "../ui";
import { ClashCard, clashKey } from "../reports/ClashCard";
import { FileIcon } from "../FileIcon";
import { NotLoadedNote } from "./NotLoadedNote";
import { ShapesNote, useShapes } from "./ShapesNote";
import { openDocument } from "./workbench";

const File = ({ path }: { path: string }) => (
  <>
    <FileIcon name={path} directory={false} />
    <EntityLink title={path} onClick={() => openDocument("file:" + path)}>{path}</EntityLink>
  </>
);

// many files with the same finding: one sentence, the first few paths, the rest on request
function ProblemGroup({ paths, title, text }: { paths: string[]; title: (n: string) => string; text: string }) {
  const [all, setAll] = useState(false);
  if (!paths.length) return null;
  const shown = all ? paths : paths.slice(0, 5);
  return (
    <div className="check-group">
      <div className="check-group-title">{title(paths.length.toLocaleString(document.documentElement.lang || undefined))}</div>
      <div className="check-group-text">{text}</div>
      {shown.map((p) => <div key={p} className="check-row"><File path={p} /></div>)}
      {paths.length > shown.length && <Button variant="quiet" onClick={() => setAll(true)}>{t("Show all %1", paths.length)}</Button>}
    </div>
  );
}

// what the mod's own things lack: one sentence, and the things it is true of
type Finding = CheckResult["findings"][number];
function FindingGroup({ list }: { list: Finding[] }) {
  const [all, setAll] = useState(false);
  const shown = all ? list : list.slice(0, 5);
  return (
    <div className="check-group">
      <div className="check-group-title">{t(list[0].message.text, ...list[0].message.args)} <span className="map-count">{list.length > 1 && list.length.toLocaleString(document.documentElement.lang || undefined)}</span></div>
      {shown.map((f, i) => (
        <div key={i} className="check-row">
          <EntityIcon kind={f.kind} id={f.id} />
          <EntityLink title={f.id} onClick={() => openDocument(`entity:${f.kind}:${f.id}`)}><GameText text={f.name || f.id} /></EntityLink>
          {!!f.uses && <span className="check-group-text">{t("Named by: %1", f.uses.toLocaleString(document.documentElement.lang || undefined))}</span>}
          {f.label && <span className="check-group-text">{t(f.label)}</span>}
        </div>
      ))}
      {list.length > shown.length && <Button variant="quiet" onClick={() => setAll(true)}>{t("Show all %1", list.length)}</Button>}
    </div>
  );
}
function groupsOf(list: Finding[]): Finding[][] {
  const by = new Map<string, Finding[]>();
  for (const f of list) {
    const key = [f.message.text, ...f.message.args].join("\n");
    by.set(key, [...(by.get(key) ?? []), f]);
  }
  return [...by.values()].sort((a, b) => b.length - a.length);
}

export function CheckPage() {
  const project = useGame().project;
  const generation = useGeneration();
  const shapes = useShapes();
  const [result, setResult] = useState<CheckResult | null>(null);
  const [error, setError] = useState("");
  useEffect(() => {
    if (!project || !generation) return;
    let live = true;
    setError("");
    checkProject(gameLanguage()).then((r) => live && setResult(r), (e: Error) => live && setError(e.message));
    return () => {
      live = false;
    };
  }, [generation, project?.folder]);
  if (!project) return <EmptyState icon={Glyph.Project} title={t("No mod is open")} />;
  if (error) return <ErrorState title={t("The mod could not be checked")} error={error} />;
  if (!result) return <Skeleton />;
  const name = (id: string) => (id === project.id ? t("your mod") : id);
  const failed = result.files.filter((f) => f.errors);
  const pathsOf = (what: string) => result.problems.flatMap((p) => (p.problem !== "contradiction" && p.problem === what ? [p.path] : []));
  const contradictions = result.problems.flatMap((p) => (p.problem === "contradiction" ? [p] : []));
  const reason = (status: string) => (status === "not found" ? t("the place it changes is not there") : status === "ambiguous" ? t("the place it changes is there several times") : t("it is not written correctly"));
  const how = (o: CheckResult["overlaps"][number]) =>
    o.kind === "builds on" ? t("%1 changes something that %2 brought in", name(o.later), name(o.earlier)) : t("%1 replaces what %2 changed", name(o.later), name(o.earlier));
  const files = result.files.length + result.ownFiles;
  const broken = result.errors > 0 || result.problems.length > 0, open = result.findings.filter((f) => f.serious), hints = result.findings.filter((f) => !f.serious);
  const unsure = !broken && (result.clashes.length > 0 || open.length > 0);
  return (
    <div className="start check">
      <div className="start-inner">
        <h1>{t("Check: %1", project.name || project.id)}</h1>
        <NotLoadedNote />
        <ShapesNote shapes={shapes} />
        {(broken || unsure || !shapes?.other) && <Banner severity={broken ? "danger" : unsure ? "warning" : files ? "success" : "info"}>
          {unsure ? t("All changes reach the game, but something here needs a look.") : broken ? (result.errors || result.problems.length > contradictions.length ? t("Some changes do not reach the game.") : t("Values that contradict each other"))
            : files ? t("Everything fits: all changes find their place in the game.") : t("Nothing changed yet")}
        </Banner>}
        <p className="check-summary">
          {t("Changes made: %1", result.applied)}{" \u00b7 "}{t("New files: %1", result.ownFiles)}{" \u00b7 "}{t("Loaded as extension %1 of %2", result.loadPosition, result.loadCount)}
        </p>
        {result.clashes.length > 0 && (
          <Section title={t("Mods that use the same place on the map")} hint={t("Both lie on top of each other. Take one of them out.")}>
            {result.clashes.map((c) => <ClashCard key={clashKey(c)} clash={c} />)}
          </Section>
        )}
        {(failed.length > 0 || result.problems.length > 0) && (
          <Section title={t("Problems")}>
            <ProblemGroup paths={pathsOf("missingBase")}
              title={(n) => t("%1 changes of files your game does not have", n)}
              text={t("Mostly files of a DLC you do not have. The game skips these changes; with the DLC they take effect.")} />
            <ProblemGroup paths={pathsOf("notXml")}
              title={(n) => t("%1 pictures, models or sounds at the game's own paths", n)}
              text={t("Files that are no XML cannot be patched. In an ext catalog they most likely do not replace the game's file; that is what subst catalogs are for. Not tried in the game yet.")} />
            <ProblemGroup paths={pathsOf("oldResources")}
              title={() => t("Resources in regions no longer have an effect")}
              text={t("Since X4 9.00 a sector holds its resources itself. Set them in the form of the sector; in 8.00 the regions still count.")} />
            {contradictions.length > 0 && (
              <div className="check-group">
                <div className="check-group-title">{t("Values that contradict each other")}</div>
                {contradictions.map((c) => (
                  <div key={`${c.kind}:${c.id}:${c.field}`} className="check-row">
                    <EntityLink title={c.id} onClick={() => openDocument(`entity:${c.kind}:${c.id}`)}>{c.name || c.id}</EntityLink>
                    <div className="check-text">{t(c.label)}: {t(c.message.text, ...c.message.args)}</div>
                  </div>
                ))}
              </div>
            )}
            {failed.map((f) => (
              <div key={f.path} className="check-row">
                <File path={f.path} />
                {f.messages.map((m) => <div key={m.op} className="check-text" title={m.sel}>{t("Change %1: %2", m.op + 1, reason(m.status))}{m.message && ` (${m.message})`}</div>)}
              </div>
            ))}
          </Section>
        )}
        {open.length > 0 && <Section title={t("What is missing")}>{groupsOf(open).map((g) => <FindingGroup key={g[0].message.text + g[0].message.args.join()} list={g} />)}</Section>}
        {hints.length > 0 && (
          <Section title={t("Worth a look")} hint={t("May well be meant so.")}>
            {groupsOf(hints).map((g) => <FindingGroup key={g[0].message.text + g[0].message.args.join()} list={g} />)}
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
