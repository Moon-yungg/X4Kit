// One report as a page: what it is about, its filters, the table and, for the balance, a chart over it
import { useMemo, useRef, useState } from "react";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { useViewState } from "../services/viewState";
import { galaxyOptions, setGalaxyChoice, useGalaxyChoice } from "../map/galaxyChoice";
import { cx, ErrorState, SearchField, SelectField, Skeleton, Tabs, Toolbar, ToolbarSpacer, ToolbarText } from "../ui";
import { BalanceChart } from "./BalanceChart";
import { filterRows, groupName, reportPages, useReport, type Report } from "./model";
import { ReportTable } from "./ReportTable";
import { VersionsPage } from "./VersionsPage";
import "../entities/entities.css";
import "./reports.css";

export function ReportPage({ id }: { id: string }) {
  if (id === "versions") return <VersionsPage />;
  return id === "balance" ? <BalancePage /> : <TablePage key={id} id={id} />;
}

const kBalance = [["ship", "Ships"], ["weapon", "Weapons and turrets"], ["shield", "Shield generators"], ["engine", "Engines and thrusters"]];
function BalancePage() {
  const [kind, setKind] = useViewState("reportBalance", "ship");
  const now = kBalance.some(([k]) => k === kind) ? kind : "ship";
  return (
    <div className="entity-page compare report">
      <Tabs label={t("Balance")} active={now} onChange={setKind} tabs={kBalance.map(([k, label]) => ({ id: k, label: t(label) }))} />
      <TablePage key={now} id={`balance:${now}`} />
    </div>
  );
}

function TablePage({ id }: { id: string }) {
  const { report, error } = useReport(id, useGalaxyChoice());
  if (error && !report) return <ErrorState title={t("The report could not be made")} error={error} />;
  return report ? <Loaded report={report} /> : <Skeleton />;
}

function Loaded({ report }: { report: Report }) {
  const chart = report.id.startsWith("balance:");
  const groups = useMemo(() => {
    const count = new Map<string, number>();
    for (const r of report.rows) count.set(groupName(r), (count.get(groupName(r)) ?? 0) + 1);
    return count;
  }, [report]);
  // where the mod has something, else the class with the most: points of all classes together say little
  const usual = useMemo(() => {
    if (!chart) return "";
    const own = report.rows.find((r) => r.mine);
    return own ? groupName(own) : [...groups].sort((a, b) => b[1] - a[1])[0]?.[0] ?? "";
  }, [chart, groups, report]);
  const [chosen, setGroup] = useState<string | null>(null);
  const group = chosen !== null && (chosen === "" || groups.has(chosen)) ? chosen : usual;
  const [query, setQuery] = useState("");
  const [mine, setMine] = useState(false);
  const [measure, setMeasure] = useState("");
  const [marked, setMarked] = useState("");
  const box = useRef<HTMLDivElement>(null);
  const rows = useMemo(() => filterRows(report.rows, query, mine, group), [report, query, mine, group]);
  const values = report.columns.map((c, i) => ({ c, i })).filter(({ c, i }) => i > 1 && c.compared);
  const y = (values.find((v) => v.c.key === measure) ?? values[0])?.i ?? 0;
  const page = reportPages.find((p) => p.id === report.id);
  const body = (
    <>
      <Toolbar label={page ? t(page.label) : t("Balance")} className="entity-toolbar">
        {(report.galaxies?.length ?? 0) > 1 && <SelectField ariaLabel={t("Galaxy")} value={report.galaxy ?? ""} onChange={setGalaxyChoice} className="report-group" options={galaxyOptions(report.galaxies!)} />}
        {groups.size > 1 && (
          <SelectField ariaLabel={t("Group")} value={group} onChange={setGroup} className="report-group"
            options={[{ value: "", label: t("All") }, ...[...groups.keys()].sort((a, b) => a.localeCompare(b)).filter(Boolean).map((g) => ({ value: g, label: `${g} (${groups.get(g)})` }))]} />
        )}
        {chart && <SelectField ariaLabel={t("Value in the chart")} value={report.columns[y].key} onChange={setMeasure} className="report-group" options={values.map(({ c }) => ({ value: c.key, label: t(c.label) }))} />}
        <SearchField className="compare-search" value={query} onChange={setQuery} placeholder={t("Search the table")} list={box} />
        <button type="button" className={cx("nav-mine", mine && "nav-mine-on")} aria-pressed={mine} title={t("Only what your mod changes")} aria-label={t("Only what your mod changes")} onClick={() => setMine(!mine)}>
          <span className="ui-glyph">{glyph(Glyph.Edit)}</span>
        </button>
        <ToolbarSpacer />
        <ToolbarText>{rows.length === report.rows.length ? rows.length.toLocaleString(document.documentElement.lang || undefined) : t("%1 of %2", rows.length, report.rows.length)}</ToolbarText>
      </Toolbar>
      {report.notes.map((n) => <p key={n} className="form-note report-note">{t(n)}</p>)}
      {chart && <BalanceChart x={1} y={y} columns={report.columns} rows={rows} marked={marked} onMark={setMarked} />}
      <ReportTable columns={report.columns} rows={rows} start={report.id === "factions" ? { column: 1, down: true } : { column: 0, down: false }} grouped={groups.size > 1 && !group} marked={marked} onMark={chart ? setMarked : undefined} />
    </>
  );
  return chart ? body : <div className="entity-page compare report">{body}</div>;
}
