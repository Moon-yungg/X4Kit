// The NPCs area's side bar: the people, or their animations by what they are for (own ones on top)
import { useVirtualizer } from "@tanstack/react-virtual";
import { useMemo, useRef, useState } from "react";
import { CharacterNavigator } from "../characters/CharacterNavigator";
import { EntityNavigator } from "../entities/EntityNavigator";
import { readView, writeView } from "../services/viewState";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { openDocument, pinDocument, useWorkbench } from "../shell/workbench";
import { Button, cx, EmptyState, ErrorState, SearchField, Skeleton, Tabs, useRowHeight } from "../ui";
import { groupHeading } from "../ui/groupHeading";
import { startAnimation } from "./importState";
import { animationDoc, fileStem, gameAnimationName, groupLabel, groupOrder, myAnimationDoc, useAnimations, whoHasIt } from "./model";
import { folded } from "../folded";
import "./animation.css";

interface Row { doc: string; name: string; hint: string; group: string; mine?: boolean; attention?: boolean }
type Line = { group: string; count: number; open: boolean } | { row: Row };

export function AnimationNavigator() {
  const { data, error } = useAnimations();
  const [query, setQuery] = useState("");
  const [toggled, setToggled] = useState<ReadonlySet<string>>(new Set());
  const { active } = useWorkbench();
  const height = useRowHeight();
  const box = useRef<HTMLDivElement>(null);
  const own = t("Your animations");
  const lines = useMemo(() => {
    if (!data) return [];
    const rows: Row[] = [
      ...data.mine.map((m): Row => ({ doc: myAnimationDoc(m.id), name: m.title || m.id, hint: "", group: own, mine: true, attention: m.state === "changed" || m.state === "missing" })),
      ...data.animations.map((a): Row => ({ doc: animationDoc(a.path), name: gameAnimationName(a), hint: whoHasIt(a), group: a.group })),
    ];
    const words = folded(query).split(/\s+/).filter(Boolean);
    const hits = rows.filter((r) => words.every((w) => folded(`${r.name} ${r.hint} ${groupLabel(r.group)} ${fileStem(r.doc)}`).includes(w)));
    const order = [own, ...groupOrder];
    const by = new Map<string, Row[]>();
    for (const r of hits) by.set(r.group, [...(by.get(r.group) ?? []), r]);
    return order.filter((g) => by.has(g)).flatMap((g): Line[] => {
      const list = by.get(g)!.sort((a, b) => a.name.localeCompare(b.name, undefined, { numeric: true }) || a.hint.localeCompare(b.hint));
      const open = words.length > 0 || toggled.has(g) !== (g === own);
      return [{ group: g, count: list.length, open }, ...(open ? list.map((row): Line => ({ row })) : [])];
    });
  }, [data, query, toggled, own]);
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
        <Button icon={Glyph.Import} variant="primary" onClick={() => startAnimation({})}>{t("Import an animation")}</Button>
      </div>
      <div className="nav-search">
        <SearchField value={query} onChange={setQuery} placeholder={t("Search %1", t("Animations"))} list={box} />
      </div>
      {error && !data ? <ErrorState title={t("The list could not be read")} error={error} />
        : !data ? <Skeleton />
        : lines.length === 0 ? <EmptyState title={t("Nothing found")} />
        : (
          <div ref={box} className="nav-list" role="listbox" aria-label={t("Animations")} tabIndex={0}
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
                      {l.group === own ? own : groupLabel(l.group)}
                      <span className="nav-count">{l.count}</span>
                    </div>
                  );
                const { row } = l;
                return (
                  <div key={row.doc} role="option" aria-selected={v.index === at} data-animation={row.doc} title={row.hint || undefined} style={style}
                    className={cx("nav-row", v.index === at && "nav-row-active", row.mine && "nav-row-added")}
                    onClick={() => show(v.index, true)} onDoubleClick={() => show(v.index, false)}>
                    <span className="ui-glyph character-glyph" aria-hidden="true">{glyph(Glyph.PersonWalking)}</span>
                    <span className="nav-name">{row.name}{row.hint && <span className="nav-id">{row.hint}</span>}</span>
                    {row.mine && <span className={cx("nav-mark", row.attention && "character-attention")} title={row.attention ? t("The file has changed since the import.") : t("New in your mod")} />}
                  </div>
                );
              })}
            </div>
          </div>
        )}
    </div>
  );
}

// the area: people and their animations
export function PeopleNavigator() {
  const [tab, setTab] = useState<string>(() => readView("npcTab", "people"));
  return (
    <div className="people-navigator">
      <Tabs label={t("NPCs")} active={tab} onChange={(id) => (setTab(id), writeView("npcTab", id))}
        tabs={[{ id: "people", label: t("NPCs"), icon: Glyph.People }, { id: "animations", label: t("Animations"), icon: Glyph.PersonWalking }, { id: "basics", label: t("More"), icon: Glyph.List }]} />
      {tab === "animations" ? <AnimationNavigator /> : tab === "basics" ? <EntityNavigator area="characters" /> : <CharacterNavigator />}
    </div>
  );
}
