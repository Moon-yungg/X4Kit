// "Compare": all entities of a kind as a table, to sort, filter and edit in the cells. An edit is the same draft the
// entity's form has (drafts.ts), so Save, undo and "My mod" know no difference. Only the rows in sight exist.
import { shortcutText } from "../shell/commands";
import { useVirtualizer } from "@tanstack/react-virtual";
import { useEffect, useLayoutEffect, useMemo, useRef, useState, type CSSProperties } from "react";
import { request } from "../bridge";
import { gameLanguage, useGame, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { useViewState } from "../services/viewState";
import { saveDocument } from "../shell/documents";
import { openDocument } from "../shell/workbench";
import { Button, Checkbox, cx, editMarked, EntityLink, ErrorState, GameText, IconButton, formatDecimal, parseDecimal, plainText, Popover, SearchField, SelectField, Skeleton, Toolbar, ToolbarSpacer, ToolbarText, useRowHeight } from "../ui";
import { cellEditable, columnsOf, filterRows, isNumber, sortRows, startColumns, type Sort, type TableRow } from "./columns";
import { discard, draftOf, entityDoc, forgetSaved, isDirty, justSaved, redo, setTableField, tableDoc, tableSteps, undo, useDraftVersion } from "./drafts";
import { EntityIcon } from "./EntityIcon";
import { EntityPicker } from "./EntityPicker";
import { fromFile, numberText, showValue, toFile } from "./fields";
import { kindById, plainSummary, plainValue, refText, textValue, twinsLeft, useKinds, type Field, type Kind, type Value } from "./model";

type Cell = null | string | Value;
interface Answer {
  fields: string[];
  rows: { summary: TableRow["summary"]; values: Cell[]; game?: Record<string, Cell> }[];
}
const valueOf = (c: Cell): Value => (c === null ? { text: "" } : typeof c === "string" ? { text: c } : plainValue(c));

function useTable(kind: string, fields: string[]) {
  const generation = useGeneration();
  const ready = useGame().state === "ready";
  const key = fields.join(",");
  const [state, setState] = useState<{ rows: TableRow[] | null; error: string }>({ rows: null, error: "" });
  useEffect(() => {
    if (!ready) return;
    let live = true;
    request<Answer>("entity.table", { kind, fields: key.split(",").filter(Boolean), lang: gameLanguage() }).then((a) => {
      if (!live) return;
      for (const r of a.rows) forgetSaved(entityDoc(kind, r.summary.id));  // (the game answers with it now)
      setState({
        error: "",
        rows: a.rows.map((r) => ({
          summary: plainSummary(r.summary),
          values: Object.fromEntries(a.fields.map((f, i) => [f, valueOf(r.values[i])])),
          game: r.game && Object.fromEntries(Object.entries(r.game).map(([i, c]) => [a.fields[Number(i)], valueOf(c)])),
        })),
      });
    }, (e: Error) => live && setState((s) => ({ ...s, error: e.message })));
    return () => {
      live = false;
    };
  }, [kind, key, generation, ready]);
  return state;
}

function shownValue(f: Field | undefined, v: Value | undefined): string {
  if (!f || !v) return "";
  if (f.type === "bool") {
    const text = v.text || (f.fallback ?? "");
    return text === "" ? "" : text === "1" || text === "true" ? t("Yes") : t("No");
  }
  if (v.text === "") return "";
  if (isNumber(f) && Number.isFinite(Number(v.text))) return showValue(v, f);
  if (f.type === "choice") {
    const label = f.choices?.find((c) => c.value === v.text)?.label;
    return label ? t(label) : v.text;
  }
  return plainText(v.display || v.text);
}

// the editor of one cell. Enter and leaving keep the value, Escape drops it
function CellEditor({ field, value, onDone }: { field: Field; value: Value; onDone: (v: Value | null, move?: number) => void }) {
  const box = useRef<HTMLDivElement>(null);
  const [invalid, setInvalid] = useState("");  // why the value cannot be taken
  const over = useRef(false);  // (Enter takes the input away, which blurs it: only the first answer counts)
  const done = (v: Value | null, move?: number) => {
    if (over.current) return;
    over.current = true;
    onDone(v, move);
  };
  useLayoutEffect(() => {
    if (field.type === "choice") box.current?.querySelector<HTMLElement>("[role=combobox]")?.click();
    else box.current?.querySelector("input")?.select();
  }, [field.type]);
  if (field.type === "ref")
    return <EntityPicker kind={field.ref!} current={value.text} onCancel={() => done(null)} onPick={(id, name, row) => done(textValue(refText(field, id, row), name))} />;
  if (field.type === "choice") {
    const options = (field.choices ?? []).map((c) => ({ value: c.value, label: t(c.label) }));
    if (!options.some((o) => o.value === value.text)) options.unshift({ value: value.text, label: value.text || t("not set") });
    return (
      <div ref={box} className="compare-editor" onKeyDown={(e) => e.key === "Escape" && done(null)}>
        <SelectField ariaLabel={t(field.label)} value={value.text} options={options} onChange={(v) => done(textValue(v))} />
      </div>
    );
  }
  // (as in the form: what cannot be taken is told, never bent to the nearest that can)
  const whyNot = (text: string): string => {
    if (!isNumber(field) || !text.trim()) return "";
    const typed = parseDecimal(text);
    if (typed === null) return t("This is not a number.");
    const n = toFile(field, typed);
    if (field.min !== undefined && n < field.min) return t("At least %1.", formatDecimal(fromFile(field, field.min)));
    if (field.max !== undefined && n > field.max) return t("At most %1.", formatDecimal(fromFile(field, field.max)));
    return field.type === "integer" && !Number.isInteger(n) ? t("Only a whole number.") : "";
  };
  const read = (text: string): Value | null => {
    if (!isNumber(field)) {
      const before = value.source ?? value.display ?? value.text;
      return text === plainText(before) || (field.type === "name" && !text.trim()) ? null : textValue(editMarked(before, text));
    }
    if (!text.trim()) return value.text ? textValue("") : null;  // back to "not set"
    const typed = parseDecimal(text);
    if (typed === null || whyNot(text) || typed === fromFile(field, Number(value.text || NaN))) return null;
    return textValue(numberText(toFile(field, typed)));
  };
  return (
    <div ref={box} className="compare-editor">
      <input className={cx("ui-input", isNumber(field) && "compare-number", invalid && "ui-invalid")} aria-invalid={invalid ? true : undefined} style={{ anchorName: "--compare-cell" } as CSSProperties} autoFocus aria-label={t(field.label)} inputMode={isNumber(field) ? "decimal" : undefined}
        defaultValue={isNumber(field) && value.text ? formatDecimal(fromFile(field, Number(value.text))) : plainText(value.source ?? value.display ?? value.text)}
        onBlur={(e) => done(read(e.currentTarget.value))}
        onKeyDown={(e) => {
          e.stopPropagation();
          if (e.key === "Escape") done(null);
          else if (e.key === "Enter" && whyNot(e.currentTarget.value)) setInvalid(whyNot(e.currentTarget.value));
          else if (e.key === "Enter") done(read(e.currentTarget.value), 1);
        }} />
      {invalid && <span className="ui-number-why" role="alert" style={{ positionAnchor: "--compare-cell" } as CSSProperties}>{invalid}</span>}
    </div>
  );
}

function ColumnChooser({ kind, chosen, anchor, onChange, onClose }: { kind: Kind; chosen: string[]; anchor: DOMRect; onChange: (keys: string[] | null) => void; onClose: () => void }) {
  const all = columnsOf(kind);
  const sections = [...new Set(all.map((c) => c.section))];
  // (in the form's order, however they were ticked)
  const toggle = (key: string, on: boolean) => onChange(all.map((c) => c.field.key).filter((k) => (k === key ? on : chosen.includes(k))));
  return (
    <Popover anchor={anchor} title={t("Columns")} onClose={onClose}>
      <div className="compare-columns">
        {sections.map((s) => (
          <div key={s.id}>
            <div className="compare-section">{t(s.label)}</div>
            {all.filter((c) => c.section === s).map((c) => (
              <Checkbox key={c.field.key} title={c.field.help ? t(c.field.help) : undefined} checked={chosen.includes(c.field.key)} onChange={(on) => toggle(c.field.key, on)} label={t(c.field.label)} />
            ))}
          </div>
        ))}
      </div>
      <Button icon={Glyph.Reset} variant="quiet" onClick={() => onChange(null)}>{t("Usual columns")}</Button>
    </Popover>
  );
}

const widthOf = (f: Field) => `var(--compare-${isNumber(f) ? "number" : f.type === "bool" ? "bool" : f.key === "macro" ? "wide" : "text"})`;

export function CompareView({ kind: kindId }: { kind: string }) {
  const kinds = useKinds();
  const kind = kindById(kindId);
  if (!kinds.length || !kind) return <Skeleton />;
  return <CompareTable kind={kind} />;
}

function CompareTable({ kind }: { kind: Kind }) {
  const doc = tableDoc(kind.id);
  const [allChosen, setAllChosen] = useViewState<Record<string, string[]>>("compareColumns", {});
  const all = useMemo(() => columnsOf(kind), [kind]);
  const chosen = allChosen[kind.id] ?? startColumns(kind);
  const columns = useMemo(() => all.filter((c) => chosen.includes(c.field.key)), [all, chosen.join(",")]);  // eslint-disable-line react-hooks/exhaustive-deps
  // the twins of a chosen field come along, to know whether they still hold the same
  const fields = useMemo(() => [...new Set(columns.flatMap((c) => [c.field.key, ...(c.field.twins ?? [])]))], [columns]);
  const { rows: loaded, error } = useTable(kind.id, fields);
  const version = useDraftVersion();
  const [query, setQuery] = useState("");
  const [onlyMine, setOnlyMine] = useState(false);
  const [sort, setSort] = useState<Sort>({ key: "name", down: false });
  const [choosing, setChoosing] = useState<DOMRect | null>(null);
  const [at, setAt] = useState({ id: "", col: 0 });  // the cursor: column 0 is the name
  const [editing, setEditing] = useState(false);
  const [followed, setFollowed] = useState<{ id: string; field: Field; before: Value } | null>(null);
  const box = useRef<HTMLDivElement>(null);
  const height = useRowHeight() + 4;

  const fieldOf = useMemo(() => new Map(all.map((c) => [c.field.key, c.field])), [all]);
  const text = (r: TableRow, key: string) => (key === "name" ? r.summary.name : key === "group" ? (r.summary.groupName ? t(r.summary.groupName) : "") : shownValue(fieldOf.get(key), r.values[key]));
  // the group, unless a column says the same (a job's faction)
  const grouped = useMemo(() => !!loaded?.some((r) => r.summary.groupName) && !columns.some((c) => loaded.every((r) => text(r, "group") === text(r, c.field.key))), [loaded, columns]);  // eslint-disable-line react-hooks/exhaustive-deps
  // by the values the mod has, not by the edits: a row does not run away from under the cursor
  const sorted = useMemo(() => loaded && sortRows(loaded, sort, columns, text), [loaded, sort, columns]);  // eslint-disable-line react-hooks/exhaustive-deps
  const rows = useMemo(() => {
    const mine = (sorted ?? []).filter((r) => !onlyMine || r.summary.modified || r.summary.added || isDirty(entityDoc(kind.id, r.summary.id)));
    return filterRows(mine, query, [...(grouped ? ["group"] : []), ...columns.map((c) => c.field.key)], text);
  }, [sorted, onlyMine, query, columns, grouped, onlyMine && version]);  // eslint-disable-line react-hooks/exhaustive-deps

  const virtual = useVirtualizer({ count: rows.length, getScrollElement: () => box.current, estimateSize: () => height, overscan: 12 });
  useEffect(() => virtual.measure(), [height]);  // eslint-disable-line react-hooks/exhaustive-deps
  const cursor = rows.findIndex((r) => r.summary.id === at.id);

  const savedValue = (r: TableRow, key: string): Value => justSaved(entityDoc(kind.id, r.summary.id))?.[key] ?? r.values[key] ?? { text: "" };
  const value = (r: TableRow, key: string): Value => draftOf(entityDoc(kind.id, r.summary.id)).changes[key] ?? savedValue(r, key);
  const set = (r: TableRow, f: Field, v: Value) => {
    const id = r.summary.id, before = value(r, f.key);
    setTableField(doc, entityDoc(kind.id, id), [{ key: f.key, value: v, saved: savedValue(r, f.key) }]);
    setFollowed(f.twins && before.text && v.text ? { id, field: f, before } : null);
  };
  const move = (row: number, col: number) => {
    const to = Math.max(0, Math.min(rows.length - 1, row));
    if (!rows[to]) return;
    setAt({ id: rows[to].summary.id, col: Math.max(0, Math.min(columns.length, col)) });
    virtual.scrollToIndex(to);
  };
  const edit = (r: TableRow, col: number) => {
    const c = columns[col - 1];
    if (!c) return openDocument(entityDoc(kind.id, r.summary.id));
    if (!cellEditable(c, r)) return;
    if (c.field.type === "bool") {
      const v = value(r, c.field.key), on = ["1", "true"].includes(v.text || (c.field.fallback ?? ""));
      set(r, c.field, textValue(v.text === "0" || v.text === "1" ? (on ? "0" : "1") : String(!on)));
    } else setEditing(true);
  };
  const keys = (e: React.KeyboardEvent) => {
    if (e.target !== e.currentTarget || e.ctrlKey || e.altKey) return;
    const page = Math.max(1, Math.floor((box.current?.clientHeight ?? 400) / height) - 2);
    const step: Record<string, [number, number]> = { ArrowDown: [1, 0], ArrowUp: [-1, 0], ArrowLeft: [0, -1], ArrowRight: [0, 1], PageDown: [page, 0], PageUp: [-page, 0], Home: [-rows.length, 0], End: [rows.length, 0] };
    const by = step[e.key];
    if (by) {
      e.preventDefault();
      move((cursor < 0 ? 0 : cursor) + by[0], at.col + by[1]);
    } else if ((e.key === "Enter" || e.key === "F2" || e.key === " ") && rows[cursor]) {
      e.preventDefault();
      edit(rows[cursor], at.col);
    }
  };
  // the column of the cursor in sight, beside the name that stays
  useEffect(() => {
    const b = box.current, cell = b?.querySelector<HTMLElement>(".compare-cursor"), name = b?.querySelector<HTMLElement>(".compare-name");
    if (!b || !cell || !name || cell === name) return;
    if (cell.offsetLeft < b.scrollLeft + name.offsetWidth) b.scrollLeft = cell.offsetLeft - name.offsetWidth;
    else if (cell.offsetLeft + cell.offsetWidth > b.scrollLeft + b.clientWidth) b.scrollLeft = cell.offsetLeft + cell.offsetWidth - b.clientWidth;
  }, [at]);

  const dirty = isDirty(doc);
  const steps = tableSteps(doc);
  const template = ["var(--compare-name)", ...(grouped ? ["var(--compare-text)"] : []), ...columns.map((c) => widthOf(c.field))].join(" ");
  const head = (key: string, label: string, unit?: string, help?: string, number?: boolean) => (
    <button key={key} type="button" role="columnheader" aria-sort={sort.key !== key ? "none" : sort.down ? "descending" : "ascending"}
      className={cx("compare-head", key === "name" && "compare-name", number && "compare-number")} title={help ? t(help) : undefined}
      onClick={() => setSort({ key, down: sort.key === key ? !sort.down : !!number })}>
      <span>{label}{unit && <span className="form-unit"> {t(unit)}</span>}</span>
      {sort.key === key && <span className="ui-glyph" aria-hidden="true">{glyph(sort.down ? Glyph.SortDescending : Glyph.SortAscending)}</span>}
    </button>
  );

  const follow = followed && loaded?.find((r) => r.summary.id === followed.id);
  const now = follow ? value(follow, followed.field.key) : undefined;
  const left = follow && now ? twinsLeft(followed.field.twins ?? [], followed.before.text, now.text, (k) => value(follow, k).text) : [];
  const labelOf = (key: string) => kind.sections.flatMap((s) => s.fields).find((f) => f.key === key)?.label ?? key;

  return (
    <div className="entity-page compare">
      <Toolbar label={t(kind.plural)} className="entity-toolbar">
        <Button icon={Glyph.SaveAll} variant={dirty ? "primary" : "default"} disabled={!dirty} title={shortcutText("Ctrl+S")} onClick={() => void saveDocument(doc)}>{t("Save all")}</Button>
        <Button icon={Glyph.Discard} variant="quiet" disabled={!dirty} onClick={() => discard(doc)}>{t("Discard")}</Button>
        <IconButton icon={Glyph.Undo} label={t("Undo")} disabled={!steps.undo} onClick={() => undo(doc)} />
        <IconButton icon={Glyph.Redo} label={t("Redo")} disabled={!steps.redo} onClick={() => redo(doc)} />
        <SearchField className="compare-search" value={query} onChange={setQuery} placeholder={t("Search the table")} list={box} />
        <button type="button" className={cx("nav-mine", onlyMine && "nav-mine-on")} aria-pressed={onlyMine} title={t("Only what your mod changes")} onClick={() => setOnlyMine(!onlyMine)}>
          <span className="ui-glyph">{glyph(Glyph.Edit)}</span>
        </button>
        <ToolbarSpacer />
        {loaded && <ToolbarText>{rows.length === loaded.length ? rows.length.toLocaleString(document.documentElement.lang || undefined) : t("%1 of %2", rows.length, loaded.length)}</ToolbarText>}
        <Button icon={Glyph.Options} variant="quiet" aria-haspopup="dialog" onClick={(e) => setChoosing(e.currentTarget.getBoundingClientRect())}>{t("Columns")}</Button>
      </Toolbar>
      {left.length > 0 && follow && now && (
        <p className="form-note compare-follow">
          {follow.summary.name}: {t("Still %1: %2.", followed.before.display || followed.before.text, left.map((k) => t(labelOf(k))).join(", "))}{" "}
          <Button variant="quiet" onClick={() => setTableField(doc, entityDoc(kind.id, follow.summary.id), left.map((key) => ({ key, value: now, saved: savedValue(follow, key) })), true)}>{t("Change along")}</Button>
        </p>
      )}
      {error && !loaded ? <ErrorState title={t("The list could not be read")} error={error} /> : !loaded ? <Skeleton /> : (
        <div ref={box} className="compare-box" role="grid" aria-label={t(kind.plural)} aria-rowcount={rows.length} tabIndex={0} onKeyDown={keys}>
          <div className="compare-row compare-heads" role="row" style={{ gridTemplateColumns: template }}>
            {head("name", t("Name"))}
            {grouped && head("group", t("Group"))}
            {columns.map((c) => head(c.field.key, t(c.field.label), c.field.unit, c.field.help, isNumber(c.field)))}
          </div>
          <div className="compare-rows" style={{ height: virtual.getTotalSize() }}>
            {virtual.getVirtualItems().map((v) => {
              const r = rows[v.index], id = r.summary.id, entity = entityDoc(kind.id, id), changes = draftOf(entity).changes;
              const here = id === at.id;
              return (
                <div key={id} role="row" data-entity={id} aria-rowindex={v.index + 1} className={cx("compare-row", v.index % 2 === 1 && "compare-odd", here && "compare-here")}
                  style={{ gridTemplateColumns: template, height, transform: `translateY(${v.start}px)`, zIndex: here && editing ? 2 : undefined /* what is wrong with a value stands over the rows below */ }}>
                  <div role="gridcell" className={cx("compare-cell compare-name", here && at.col === 0 && "compare-cursor", r.summary.modified && "compare-changed", r.summary.added && "compare-added")} title={id}
                    onClick={() => setAt({ id, col: 0 })}>
                    <EntityIcon kind={kind.id} icon={r.summary.icon} />
                    <EntityLink tabIndex={-1} onClick={() => openDocument(entity)}><GameText text={changes.name?.text ?? r.summary.marked ?? r.summary.name} /></EntityLink>
                    {isDirty(entity) && " *"}
                  </div>
                  {grouped && <div role="gridcell" className="compare-cell compare-dim"><span className="compare-text">{text(r, "group")}</span></div>}
                  {columns.map((c, i) => {
                    const key = c.field.key, cell = value(r, key), shown = shownValue(c.field, cell), game = r.game?.[key];
                    const on = here && at.col === i + 1, can = cellEditable(c, r), edited = on && editing;
                    return (
                      <div key={key} role="gridcell" data-field={key} aria-readonly={!can}
                        className={cx("compare-cell", isNumber(c.field) && "compare-number", can && "compare-can", on && "compare-cursor", game && "compare-changed", key in changes && "compare-dirty")}
                        title={game ? t("Original: %1", shownValue(c.field, game) || "\u2013") : isNumber(c.field) ? undefined : shown || undefined}
                        onClick={() => {
                          if (edited) return;
                          setAt({ id, col: i + 1 });
                          setEditing(false);
                          edit(r, i + 1);
                        }}>
                        {edited
                          ? <CellEditor field={c.field} value={cell} onDone={(next, by) => {
                              setEditing(false);
                              if (next) set(r, c.field, next);
                              if (by) move(v.index + by, at.col);
                              box.current?.focus({ preventScroll: true });
                            }} />
                          : <span className="compare-text">{shown || "\u2013"}</span>}
                      </div>
                    );
                  })}
                </div>
              );
            })}
          </div>
          {rows.length === 0 && <div className="compare-none">{onlyMine ? t("Your mod changes nothing here yet") : t("Nothing found")}</div>}
        </div>
      )}
      {choosing && (
        <ColumnChooser kind={kind} chosen={chosen} anchor={choosing} onClose={() => setChoosing(null)}
          onChange={(next) => {
            const rest = { ...allChosen };
            if (next) rest[kind.id] = next;
            else delete rest[kind.id];
            setAllChosen(rest);
          }} />
      )}
    </div>
  );
}
