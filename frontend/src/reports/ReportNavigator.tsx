// The reports' side bar
import { t } from "../i18n";
import { glyph } from "../icons";
import { openDocument, useWorkbench } from "../shell/workbench";
import { cx } from "../ui";
import { reportDoc, reportPages } from "./model";
import "./reports.css";

export function ReportNavigator() {
  const { active } = useWorkbench();
  return (
    <div className="navigator report-list">
      {reportPages.map((p) => {
        const doc = reportDoc(p.id);
        return (
          <button key={p.id} type="button" data-page={doc} aria-current={active === doc || undefined} className={cx("report-entry", active === doc && "report-entry-on")} onClick={() => openDocument(doc)}>
            <span className="ui-glyph" aria-hidden="true">{glyph(p.glyph)}</span>
            <span><span>{t(p.label)}</span><span className="report-entry-text">{t(p.text)}</span></span>
          </button>
        );
      })}
    </div>
  );
}
