// What an update changed: the values X4Kit kept of one version of the game against those of another, and which of them the
// open mod changes, too
import { useCallback, useEffect, useMemo, useRef, useState } from "react";
import { request } from "../bridge";
import { kindById, useKinds } from "../entities/model";
import { gameLanguage, useGame, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { pickFolder } from "../project";
import { fail } from "../shell/documents";
import { Button, Checkbox, EmptyState, ErrorState, SearchField, SelectField, Skeleton, Spinner, Toolbar, ToolbarSpacer, ToolbarText } from "../ui";
import { filterRows, type Column, type Row } from "./model";
import { ReportTable } from "./ReportTable";
import "../entities/entities.css";
import "./reports.css";

interface Change {
  kind: string; id: string; name: string; action: "added" | "removed" | "changed";
  here?: boolean;  // the game that is open has it
  label?: string; before?: string; after?: string; mine?: boolean; sameField?: boolean;
}
const versionName = (v: string) => (v.length > 2 ? `${v.slice(0, -2)}.${v.slice(-2)}` : v);
const actions = { added: "New", removed: "Removed", changed: "Changed" };
const columns: Column[] = [
  { key: "name", label: "Name", type: "link" }, { key: "kind", label: "Kind", type: "text" }, { key: "what", label: "What changed", type: "text" },
  { key: "before", label: "Before", type: "text" }, { key: "after", label: "After", type: "text" },
];

export function VersionsPage() {
  const ready = useGame().state === "ready", project = useGame().project, generation = useGeneration();
  const kinds = useKinds();
  const [versions, setVersions] = useState<{ now: string; known: string[] } | null>(null);
  const [before, setBefore] = useState("");
  const [after, setAfter] = useState("");
  const [changes, setChanges] = useState<Change[] | null>(null);
  const [error, setError] = useState("");
  const [reading, setReading] = useState(false);
  const [mine, setMine] = useState(false);
  const [kind, setKind] = useState("");
  const [query, setQuery] = useState("");
  const box = useRef<HTMLDivElement>(null);
  const look = useCallback(async () => {
    const v = await request<{ now: string; known: string[] }>("report.versions", { remember: true });
    setVersions(v);
    return v;
  }, []);
  useEffect(() => {
    if (!ready) return;
    look().then((v) => {
      setAfter((a) => a || v.now);
      setBefore((b) => b || v.known.filter((k) => Number(k) < Number(v.now)).pop() || "");
    }, (e: Error) => setError(e.message));
  }, [ready, look]);
  useEffect(() => {
    if (!before || !after || before === after) return setChanges(null);
    let live = true;
    setChanges(null);
    request<Change[]>("report.compare", { before, after, lang: gameLanguage() }).then((c) => live && (setChanges(c), setError("")), (e: Error) => live && setError(e.message));
    return () => {
      live = false;
    };
  }, [before, after, generation]);
  const add = async () => {
    const folder = await pickFolder(t("Folder of another copy of X4"));
    if (!folder) return;
    setReading(true);
    try {
      const { version } = await request<{ version: string }>("report.addVersion", { folder });
      const v = await look();
      if (Number(version) < Number(v.now)) setBefore(version);
      else setAfter(version);
    } catch (e) {
      fail(e as Error);
    } finally {
      setReading(false);
    }
  };
  const nameOf = (id: string) => t(kindById(id)?.plural ?? id);
  const all = useMemo<Row[]>(() => (changes ?? []).map((c, i) => ({
    id: String(i), group: [c.kind], mine: c.mine,
    cells: [c.here ? { text: c.name, kind: c.kind, id: c.id } : { text: c.name || c.id }, { text: nameOf(c.kind) }, { labels: [c.label ?? actions[c.action]] }, { text: c.before ?? "" }, { text: c.after ?? "" }],
  })), [changes, kinds]);  // eslint-disable-line react-hooks/exhaustive-deps
  const rows = useMemo(() => filterRows(all.filter((r) => !kind || r.group![0] === kind), query, mine, ""), [all, kind, query, mine]);
  const ofKind = useMemo(() => [...new Set((changes ?? []).map((c) => c.kind))], [changes]);
  const touched = (changes ?? []).filter((c) => c.mine).length, same = (changes ?? []).filter((c) => c.sameField).length;
  if (!versions) return error ? <ErrorState title={t("The report could not be made")} error={error} /> : <Skeleton />;
  const options = versions.known.map((v) => ({ value: v, label: v === versions.now ? t("%1 (yours now)", versionName(v)) : versionName(v) }));
  const picker = (label: string, value: string, set: (v: string) => void) => (
    <SelectField ariaLabel={label} value={value} onChange={set} className="report-version" options={value ? options : [{ value: "", label: t("not set") }, ...options]} />
  );
  return (
    <div className="entity-page compare report report-versions">
      <Toolbar label={t("Game versions")} className="entity-toolbar">
        {picker(t("Before"), before, setBefore)}
        <span aria-hidden="true">{"\u2192"}</span>
        {picker(t("After"), after, setAfter)}
        <Button icon={Glyph.FolderAdd} disabled={reading} onClick={() => void add()}>{t("Another copy of the game")}</Button>
        {reading && <Spinner />}
        {changes && <>
          <SelectField ariaLabel={t("Kind")} value={kind} onChange={setKind} className="report-group" options={[{ value: "", label: t("All") }, ...ofKind.map((k) => ({ value: k, label: nameOf(k) })).sort((a, b) => a.label.localeCompare(b.label))]} />
          <SearchField className="compare-search" value={query} onChange={setQuery} placeholder={t("Search the table")} list={box} />
          {project && <Checkbox checked={mine} onChange={setMine} label={t("Only what my mod changes, too")} />}
          <ToolbarSpacer />
          <ToolbarText>{t("%1 of %2", rows.length, all.length)}</ToolbarText>
        </>}
      </Toolbar>
      {error && <ErrorState title={t("The report could not be made")} error={error} />}
      {changes && project && (
        <p className="form-note report-note">
          {touched ? t("%1 of these changes are of things your mod changes, too; %2 of them of the very same value.", touched, same) : t("None of these changes is of something your mod changes.")}
        </p>
      )}
      {!before || before === after ? (
        <EmptyState icon={Glyph.History} title={t("Two versions are needed")}>
          {t("X4Kit keeps the values of every version it sees from now on, so the next update shows here by itself. If you have a copy of an older version, choose its folder.")}
        </EmptyState>
      ) : !changes ? !error && <Skeleton /> : <ReportTable columns={columns} rows={rows} />}
    </div>
  );
}
