// A report's table: sorted by a click on a column, only the rows in sight exist, every name leads to its form
import { useVirtualizer } from "@tanstack/react-virtual";
import { useEffect, useMemo, useRef, useState } from "react";
import { entityDoc } from "../entities/drafts";
import { EntityIcon } from "../entities/EntityIcon";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { openDocument } from "../shell/workbench";
import { cx, EntityLink, useRowHeight } from "../ui";
import { GameText } from "../ui/GameText";
import { cellText, difference, groupName, shortNumber, signedPercent, sortRows, type Cell, type Column, type Row, type Sort } from "./model";

const isNumber = (c: Column) => c.type === "number" || c.type === "percent";
const widthOf = (c: Column) => `var(--report-${isNumber(c) ? "number" : c.type === "link" ? "link" : "text"})`;

function CellView({ column, cell }: { column: Column; cell: Cell }) {
  if (isNumber(column)) {
    if (cell.number === undefined) return <span className="compare-dim">{"\u2013"}</span>;
    const off = column.compared ? difference(cell) : null;
    return (
      <>
        {off !== null && Math.abs(off) >= 1 && <span className="report-off">{signedPercent(off)}</span>}
        <span title={cell.usual !== undefined ? t("Usual: %1", shortNumber(cell.usual)) : undefined}>{shortNumber(cell.number)}{column.type === "percent" && " %"}</span>
      </>
    );
  }
  const text = cellText(cell);
  if (cell.kind && cell.id) return (
    <>
      <EntityIcon kind={cell.kind} id={cell.id} />
      <EntityLink title={cell.id} onClick={() => openDocument(entityDoc(cell.kind!, cell.id!))}><GameText text={cell.text ?? ""} /></EntityLink>
    </>
  );
  return <span className="compare-text" title={text}>{text}</span>;
}

export function ReportTable({ columns, rows, start, grouped, marked, onMark }: {
  columns: Column[];
  rows: Row[];
  start?: Sort;
  grouped?: boolean;  // a column for the group
  marked?: string;    // the row the chart points at
  onMark?: (id: string) => void;
}) {
  const [sort, setSort] = useState<Sort | null>(start ?? null);
  const box = useRef<HTMLDivElement>(null);
  const height = useRowHeight() + 4;
  const sorted = useMemo(() => (sort && columns[sort.column] ? sortRows(rows, sort) : rows), [rows, sort, columns]);
  const virtual = useVirtualizer({ count: sorted.length, getScrollElement: () => box.current, estimateSize: () => height, overscan: 12 });
  useEffect(() => virtual.measure(), [height]);  // eslint-disable-line react-hooks/exhaustive-deps
  const template = columns.flatMap((c, i) => [widthOf(c), ...(grouped && i === 0 ? ["var(--report-link)"] : [])]).join(" ");
  return (
    <div ref={box} className="compare-box" role="grid" aria-rowcount={sorted.length} tabIndex={0}>
      <div className="compare-row compare-heads" role="row" style={{ gridTemplateColumns: template }}>
        {columns.flatMap((c, i) => [
          <button key={c.key} type="button" role="columnheader" aria-sort={sort?.column !== i ? "none" : sort.down ? "descending" : "ascending"} title={c.help && t(c.help)}
            className={cx("compare-head", i === 0 && "compare-name", isNumber(c) && "compare-number")}
            onClick={() => setSort({ column: i, down: sort?.column === i ? !sort.down : isNumber(c) })}>
            <span>{t(c.label)}{c.unit && <span className="form-unit"> {t(c.unit)}</span>}</span>
            {sort?.column === i && <span className="ui-glyph" aria-hidden="true">{glyph(sort.down ? Glyph.SortDescending : Glyph.SortAscending)}</span>}
          </button>,
          ...(grouped && i === 0 ? [<div key="group" role="columnheader" className="compare-head report-plain">{t("Group")}</div>] : []),
        ])}
      </div>
      <div className="compare-rows" style={{ height: virtual.getTotalSize() }}>
        {virtual.getVirtualItems().map((v) => {
          const r = sorted[v.index];
          return (
            <div key={r.id} role="row" aria-rowindex={v.index + 1} data-row={r.id} className={cx("compare-row", v.index % 2 === 1 && "compare-odd", marked === r.id && "compare-here")}
              style={{ height: v.size, transform: `translateY(${v.start}px)`, gridTemplateColumns: template }} onMouseEnter={onMark && (() => onMark(r.id))}>
              {columns.flatMap((c, i) => [
                <div key={c.key} role="gridcell" className={cx("compare-cell", i === 0 && "compare-name", isNumber(c) && "compare-number", i === 0 && r.mine && "compare-changed")}>
                  <CellView column={c} cell={r.cells[i]} />
                </div>,
                ...(grouped && i === 0 ? [<div key="group" role="gridcell" className="compare-cell"><span className="compare-text compare-dim">{groupName(r)}</span></div>] : []),
              ])}
            </div>
          );
        })}
      </div>
      {!sorted.length && <p className="compare-none">{t("Nothing found")}</p>}
    </div>
  );
}
