// The characters area's side bar: the imported ones on top, then the game's people by race
import { useVirtualizer } from "@tanstack/react-virtual";
import { useMemo, useRef, useState } from "react";
import { characterDoc, isDirty, myCharacterDoc, useDraftVersion } from "../entities/drafts";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { openDocument, pinDocument, useWorkbench } from "../shell/workbench";
import { Button, cx, EmptyState, ErrorState, SearchField, Skeleton, useRowHeight } from "../ui";
import { groupHeading } from "../ui/groupHeading";
import { PersonGlyph } from "./CharacterPickers";
import { characterName, genderName, raceName, useCharacters } from "./model";
import { openRecorder } from "../capture/recorderState";
import { folded } from "../folded";
import "./characters.css";

interface Row {
  doc: string;
  id: string;
  name: string;
  hint: string;
  group: string;
  mine?: boolean;
  person?: boolean;  // of a story, with a name; the others are looks of the crowd and come first
  changed?: boolean;
  attention?: boolean;  // its model file is newer than the import
}
type Line = { group: string; count: number; open: boolean } | { row: Row };

export function CharacterNavigator() {
  const { data, error } = useCharacters();
  const [query, setQuery] = useState("");
  const [onlyMine, setOnlyMine] = useState(false);
  const [toggled, setToggled] = useState<ReadonlySet<string>>(new Set());
  const { active } = useWorkbench();
  useDraftVersion();
  const height = useRowHeight();
  const box = useRef<HTMLDivElement>(null);

  const own = t("Your NPCs");
  const lines = useMemo(() => {
    if (!data) return [];
    const rows: Row[] = [
      ...data.mine.map((c): Row => ({ doc: myCharacterDoc(c.id), id: c.id, name: c.title, hint: "", group: own, mine: true, attention: c.state === "changed" })),
      ...data.characters.map((c): Row => ({ doc: characterDoc(c.id), id: c.id, name: characterName(c), hint: genderName(c.female), group: raceName(c), person: !!c.name, changed: !!c.wears })),
    ];
    const words = folded(query).split(/\s+/).filter(Boolean);
    const hits = rows.filter((r) => (!onlyMine || r.mine || r.changed) && words.every((w) => folded(`${r.name} ${r.hint} ${r.group} ${r.id}`).includes(w)));
    const groups = new Map<string, Row[]>();
    for (const r of hits) groups.set(r.group, [...(groups.get(r.group) ?? []), r]);
    const order = [...groups.keys()].sort((a, b) => (a === own ? -1 : b === own ? 1 : a.localeCompare(b)));
    return order.flatMap((g): Line[] => {
      const list = groups.get(g)!.sort((a, b) => Number(!!a.person) - Number(!!b.person) || a.name.localeCompare(b.name, undefined, { numeric: true }) || a.hint.localeCompare(b.hint));
      const open = words.length > 0 || onlyMine || toggled.has(g) !== (g === own);  // (a race has hundreds: closed at first)
      return [{ group: g, count: list.length, open }, ...(open ? list.map((row): Line => ({ row })) : [])];
    });
  }, [data, query, onlyMine, toggled, own]);

  const virtual = useVirtualizer({ count: lines.length, getScrollElement: () => box.current, estimateSize: () => height, overscan: 12 });
  const at = lines.findIndex((l) => "row" in l && l.row.doc === active);
  const show = (i: number, preview: boolean) => {
    const l = lines[i];
    if (!l) return;
    if ("row" in l) {
      openDocument(l.row.doc, { preview });
      if (!preview) pinDocument(l.row.doc);
    } else {
      const next = new Set(toggled);
      if (!next.delete(l.group)) next.add(l.group);
      setToggled(next);
    }
  };
  return (
    <div className="navigator">
      <div className="character-new">
        <Button icon={Glyph.Import} variant="primary" onClick={() => openDocument("newcharacter:new")}>{t("Import an NPC")}</Button>
        <Button icon={Glyph.Camera} onClick={() => openRecorder({})} title={t("Faces for spoken lines and animations, from the webcam or a video")}>{t("Record a face")}</Button>
      </div>
      <div className="nav-search">
        <SearchField value={query} onChange={setQuery} placeholder={t("Search %1", t("NPCs"))} list={box} />
        <button type="button" className={cx("nav-mine", onlyMine && "nav-mine-on")} aria-pressed={onlyMine} title={t("Only what your mod changes")} onClick={() => setOnlyMine(!onlyMine)}>
          <span className="ui-glyph">{glyph(Glyph.Edit)}</span>
        </button>
      </div>
      {error && !data ? <ErrorState title={t("The list could not be read")} error={error} />
        : !data ? <Skeleton />
        : lines.length === 0 ? <EmptyState title={onlyMine ? t("Your mod changes nothing here yet") : t("Nothing found")} />
        : (
          <div ref={box} className="nav-list" role="listbox" aria-label={t("NPCs")} tabIndex={0}
            onKeyDown={(e) => {
              const step = e.key === "ArrowDown" ? 1 : e.key === "ArrowUp" ? -1 : 0;
              if (e.key === "Enter" && at >= 0) show(at, false);
              if (!step) return;
              e.preventDefault();
              let i = at + step;
              while (lines[i] && !("row" in lines[i])) i += step;
              if (lines[i]) {
                show(i, true);
                virtual.scrollToIndex(i);
              }
            }}>
            <div style={{ height: virtual.getTotalSize(), position: "relative" }}>
              {virtual.getVirtualItems().map((v) => {
                const l = lines[v.index];
                const style = { transform: `translateY(${v.start}px)`, height: v.size };
                if (!("row" in l))
                  return (
                    <div key={"g:" + l.group} className="nav-group" style={style} {...groupHeading(l.open, () => show(v.index, true))}>
                      <span className="ui-glyph" aria-hidden="true">{glyph(l.open ? Glyph.ChevronDown : Glyph.ChevronRight)}</span>
                      {l.group}
                      <span className="nav-count">{l.count}</span>
                    </div>
                  );
                const { row } = l;
                return (
                  <div key={row.doc} role="option" aria-selected={v.index === at} data-character={row.id} title={row.id} style={style}
                    className={cx("nav-row", v.index === at && "nav-row-active", row.changed && "nav-row-changed", row.mine && "nav-row-added")}
                    onClick={() => show(v.index, true)} onDoubleClick={() => show(v.index, false)}>
                    <PersonGlyph />
                    <span className="nav-name">{row.name}{isDirty(row.doc) && " *"}{row.hint && <span className="nav-id">{row.hint}</span>}</span>
                    {(row.mine || row.changed) && (
                      <span className={cx("nav-mark", row.attention && "character-attention")}
                        title={row.attention ? t("The model file has changed since the import.") : row.mine ? t("New in your mod") : t("Changed by your mod")} />
                    )}
                  </div>
                );
              })}
            </div>
          </div>
        )}
    </div>
  );
}
