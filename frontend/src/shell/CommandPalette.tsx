// Ctrl+P finds anything by its name, across every kind; ">" (or Ctrl+Shift+P) runs a command
import { useEffect, useMemo, useRef, useState } from "react";
import { characterDoc, entityDoc, missionDoc, myCharacterDoc, scriptDoc } from "../entities/drafts";
import { EntityIcon } from "../entities/EntityIcon";
import { listEntities, modName, modOf, useKinds, type Summary } from "../entities/model";
import { useGame, useGeneration, type Installed } from "../game";
import { characterHint, characterName, listCharacters } from "../characters/model";
import { listMissions } from "../missions/model";
import { listScripts } from "../scripts/model";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { cx } from "../ui";
import { useEscape } from "../useEscape";
import { allCommands, shortcutText, type Command } from "./commands";
import { notLoaded, showExtension, whyNotLoaded } from "./notLoaded";
import { openDocument } from "./workbench";
import { folded } from "../folded";

let show: ((text: string | null) => void) | null = null;
export const openPalette = (text = "") => show?.(text);

type Hit = { key: string; score: number } & ({ command: Command } | { mod: Installed } | { kind: string; label: string; row: Summary });

export function CommandPalette() {
  const [text, setText] = useState<string | null>(null);
  const [at, setAt] = useState(0);
  const [all, setAll] = useState<{ kind: string; label: string; rows: Summary[] }[]>([]);
  const every = useKinds();
  const kinds = useMemo(() => every.filter((k) => k.area), [every]);  // (without an area: edited elsewhere, e.g. in the map)
  const generation = useGeneration();
  const { installed } = useGame();
  const box = useRef<HTMLDivElement>(null);
  show = (next) => {
    setText(next);
    setAt(0);
  };
  const open = text !== null;
  useEscape(box, open ? () => setText(null) : null);
  useEffect(() => {
    if (!open || !generation) return;
    let live = true;
    void Promise.all(
      kinds.map(async (k) => ({ kind: k.id, label: k.label, rows: await listEntities(k.id, generation).catch((): Summary[] => []) })),
    ).then(async (x) => {
      if (!live) return;
      setAll(x);
      // a script by its name and by each mission in it
      const missions = await listMissions(generation).catch(() => []);
      const rows = missions.flatMap((m) => [...new Set([m.name, ...m.missions])].map((name): Summary => ({ id: m.id, name })));
      const people = await listCharacters(generation).catch(() => ({ characters: [], mine: [], groups: [] }));
      const mine = people.mine.map((c): Summary => ({ id: c.id, name: c.title }));
      const game = people.characters.map((c): Summary => ({ id: c.id, name: `${characterName(c)} (${characterHint(c)})` }));
      // (a mission's script is found as the mission)
      const scripts = (await listScripts(generation).catch(() => [])).filter((s) => !s.mission).map((s): Summary => ({ id: s.id, name: s.name }));
      if (live) setAll([...x, { kind: "mission", label: "Mission", rows }, { kind: "script", label: "Script", rows: scripts }, { kind: "mycharacter", label: "Your NPC", rows: mine }, { kind: "character", label: "NPC", rows: game }]);
    });
    return () => {
      live = false;
    };
  }, [open, kinds, generation]);

  const hits = useMemo<Hit[]>(() => {
    if (text === null) return [];
    const words = folded(text.replace(/^>/, "")).split(/\s+/).filter(Boolean);
    // a whole name first, then a name's start, then anywhere in it, then the id and the kind
    const score = (label: string, extra: string) => {
      const l = folded(label), typed = words.join(" ");
      if (!words.every((w) => l.includes(w) || extra.includes(w))) return 0;
      return l === typed ? 5 : l.startsWith(typed) ? 4 : words.every((w) => l.includes(w)) ? 3 : 1;
    };
    if (text.startsWith(">"))
      return allCommands()
        .filter((c) => c.enabled?.() ?? true)
        .map((command): Hit => ({ key: command.id, command, score: words.length ? score(t(command.label), folded(command.id)) : 1 }))
        .filter((h) => h.score)
        .sort((a, b) => b.score - a.score);
    if (!words.length) return [];
    const found = all
      .flatMap((k) => k.rows.map((row): Hit => ({ key: `${k.kind}:${row.id}:${row.name}`, kind: k.kind, label: k.label, row, score: score(row.name, folded(`${row.id} ${t(k.label)} ${modOf(row)}`)) })))
      .filter((h) => h.score)
      .sort((a, b) => b.score - a.score || ("row" in a && "row" in b ? a.row.name.length - b.row.name.length : 0))
      .slice(0, 60);
    return [...found, ...notLoaded(installed, text, !found.length).slice(0, 8).map((mod): Hit => ({ key: `mod:${mod.folder}`, score: 0, mod }))];
  }, [text, all, installed]);

  // "Energy trader" stands there a dozen times: what tells them apart comes along, as in the side bar
  const twice = useMemo(() => {
    const seen = new Set<string>(), again = new Set<string>();
    for (const h of hits) if ("row" in h) (seen.has(h.kind + h.row.name) ? again : seen).add(h.kind + h.row.name);
    return again;
  }, [hits]);

  if (!open) return null;
  const take = (h: Hit | undefined) => {
    if (!h) return;
    setText(null);
    if ("command" in h) h.command.run();
    else if ("mod" in h) showExtension(h.mod.id);
    else openDocument((h.kind === "mission" ? missionDoc : h.kind === "script" ? scriptDoc : h.kind === "character" ? characterDoc : h.kind === "mycharacter" ? myCharacterDoc : (id: string) => entityDoc(h.kind, id))(h.row.id));
  };
  return (
    <div className="ui-dialog-backdrop palette-backdrop" onMouseDown={(e) => e.target === e.currentTarget && setText(null)}>
      <div ref={box} className="palette" role="dialog" aria-label={t("Search")}>
        <input
          autoFocus
          className="palette-input"
          value={text}
          placeholder={t("Search wares, ships, factions \u2026 or > for commands")}
          aria-label={t("Search")}
          onChange={(e) => {
            setText(e.target.value);
            setAt(0);
          }}
          onKeyDown={(e) => {
            const step = e.key === "ArrowDown" ? 1 : e.key === "ArrowUp" ? -1 : 0;
            if (step && hits.length) {
              e.preventDefault();
              const next = (at + step + hits.length) % hits.length;
              setAt(next);
              box.current?.querySelectorAll(".palette-row")[next]?.scrollIntoView({ block: "nearest" });
            } else if (e.key === "Enter") take(hits[at]);
          }}
        />
        <div className="palette-list" role="listbox">
          {hits.map((h, i) => (
            <div key={h.key} role="option" aria-selected={i === at} className={cx("palette-row", i === at && "palette-row-active")} onMouseMove={() => i !== at && setAt(i)} onClick={() => take(h)}>
              {"command" in h ? (
                <>
                  <span className="ui-glyph">{h.command.glyph ? glyph(h.command.glyph) : ""}</span>
                  <span>{t(h.command.label)}</span>
                  <span className="palette-hint">{h.command.shortcut && shortcutText(h.command.shortcut)}</span>
                </>
              ) : "mod" in h ? (
                <>
                  <span className="ui-glyph">{glyph(Glyph.Warning)}</span>
                  <span className="palette-name">{t("%1 is not loaded: %2", h.mod.name || h.mod.id, whyNotLoaded(h.mod))}</span>
                  <span className="palette-hint">{t("Extensions")}</span>
                </>
              ) : (
                <>
                  {h.kind === "mission" || h.kind === "script" ? <span className="ui-glyph">{glyph(h.kind === "script" ? Glyph.Code : Glyph.Quest)}</span> : h.kind.endsWith("character") && h.kind !== "playercharacter" ? <span className="ui-glyph">{glyph(Glyph.People)}</span> : <EntityIcon kind={h.kind} icon={h.row.icon} />}
                  <span className="palette-name">{h.row.name}</span>
                  {twice.has(h.kind + h.row.name) && h.row.id !== h.row.name && <span className="palette-id">{[h.row.groupName && t(h.row.groupName), h.row.id].filter(Boolean).join(" \u00B7 ")}</span>}
                  <span className="palette-hint">{[modName(h.row), t(h.label)].filter(Boolean).join(" \u00B7 ")}</span>
                </>
              )}
            </div>
          ))}
          {text.replace(/^>/, "").trim() && !hits.length && <div className="palette-empty">{t("Nothing found")}</div>}
        </div>
      </div>
    </div>
  );
}
