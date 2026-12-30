// "My mod": every change in plain words, by entity, each one click away from its page or from going back; then build
// and install
import { useVirtualizer } from "@tanstack/react-virtual";
import { useEffect, useMemo, useRef, useState } from "react";
import { on, request } from "../bridge";
import { characterHint, characterName, groupName, useCharacters, type Characters } from "../characters/model";
import { partName } from "../characters/parts";
import { fileStem, gameAnimationName, myAnimationDoc, useAnimations, whoHasIt } from "../animation/model";
import { characterDoc, discard, entityDoc, missionDoc, myCharacterDoc, scriptDoc } from "../entities/drafts";
import { EntityIcon } from "../entities/EntityIcon";
import { showNumber } from "../entities/fields";
import { gameLanguage, useGame, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { closeProject, copyProject, installProject, packProject, pickFolder, unpackProject, zipProject } from "../project";
import { NotLoadedNote } from "./NotLoadedNote";
import { askVersion, ShapesNote, useShapes } from "./ShapesNote";
import { Banner, Button, cx, EmptyState, EntityLink, IconButton, Skeleton, Spinner, toast } from "../ui";
import { usePadList } from "../entities/usePadList";
import { useViewState } from "../services/viewState";
import { GameText, hasGameMarkup, plainText } from "../ui/GameText";
import { fail } from "./documents";
import { guardDrafts } from "./guard";
import { newMod, openMod, OpeningNote, useOpening } from "./ModDialogs";
import { SaveSign, strictest } from "../entities/InSave";
import { kindById, type InSave } from "../entities/model";
import { playSound, stopMusic, usePlaying } from "../entities/MusicPlayer";
import { askRemoval } from "./questions";
import { untilReloaded, useWorking } from "./reload";
import { closeDocument, openDocument } from "./workbench";

export interface Change {
  kind: string;
  id: string;
  name: string;  // plain: the game's colour codes left out
  marked?: string;  // the name with them, when it has any
  path: string;
  field: string;
  label: string;
  action: "added" | "changed" | "removed" | "missing" | "broken";
  before: string;
  after: string;
  where?: string;  // missions: the step the value stands in
  target?: string;  // of a highway: its sector
  inSave?: InSave;
}

const plainChange = (c: Change): Change =>
  [c.name, c.before, c.after].some(hasGameMarkup) ? { ...c, name: plainText(c.name), marked: hasGameMarkup(c.name) ? c.name : undefined, before: plainText(c.before), after: plainText(c.after) } : c;

export function useChanges(): Change[] | null {
  const generation = useGeneration();
  const folder = useGame().project?.folder;
  const [changes, setChanges] = useState<Change[] | null>(null);
  useEffect(() => {
    if (!folder || !generation) {
      setChanges(folder ? null : []);
      return;
    }
    let live = true;
    request<Change[]>("project.changes", { lang: gameLanguage() }).then((all) => live && setChanges(all.map(plainChange)), (e: Error) => {
      if (!live) return;
      setChanges([]);
      fail(e);
    });
    return () => {
      live = false;
    };
  }, [generation, folder]);
  return changes;
}

const shown = (text: string) => {
  const measured = /^(-?\d+(?:\.\d+)?) ([A-Za-z]+|%)$/.exec(text);  // a mission's "50000 Cr"
  if (measured) return `${showNumber(Number(measured[1]))} ${measured[2]}`;
  const n = Number(text);
  return text === "" ? "\u2013" : Number.isFinite(n) ? showNumber(n) : text.length > 60 ? text.slice(0, 57) + "\u2026" : text;
};

// characters and their groups come as ids: names are made here (characters/model.ts)
const isCharacter = (c: Change) => c.kind === "character" || c.kind === "mycharacter";
function characterWords(people: Characters | null, field: string, ids: string): string {
  if (field === "look") return [...new Set(ids.split(",").filter(Boolean).map((ref) => partName(ref)))].join(", ");
  return ids.split(",").filter(Boolean).map((id) => {
    if (field === "groups") return groupName(people?.groups.find((g) => g.id === id), id);
    const c = people?.characters.find((x) => x.id === id);
    return c ? `${characterName(c)} (${characterHint(c)})` : id;
  }).join("; ");
}
export const documentOf = (c: Change) =>
  c.kind === "animation" ? myAnimationDoc(c.id) : c.kind === "gate" || c.kind === "regionplace" ? "map" : c.kind === "mission" ? missionDoc(c.id) : c.kind === "script" ? scriptDoc(c.id) : c.kind === "character" ? characterDoc(c.id) : c.kind === "mycharacter" ? myCharacterDoc(c.id) : c.kind === "uimenu" ? "uimenu:" + c.id : c.kind === "uipanel" ? "uipanel:" + c.id : c.kind === "uihud" ? "uihud" : c.kind === "uipicture" ? "uipictures" : c.kind === "ownmusic" ? "media" : c.kind === "voiceline" ? "facerecorder:" + c.id : c.kind === "cockpit" ? "newcockpit:" + c.id.replace(/^(bridge|cockpit|room)_own_[a-z]+_/, "") : c.kind === "pad" ? `landingpad:${c.id}_macro` : c.kind === "padpoints" ? `landingpad:${c.id}` : c.kind === "gatemodel" ? `gatemodel:${c.id}_macro` : c.kind === "sky" ? `sky:${c.id}` : c.kind === "highway" ? entityDoc("sector", c.target ?? "") : c.kind ? entityDoc(c.kind, c.id) : "file:" + c.path;
function revertCharacter(c: Change, field?: string): Promise<unknown> {
  if (c.kind === "character" && c.field === "look") return request("character.setLook", { id: c.id });
  if (c.kind === "character") return request("character.setGroups", { id: c.id, groups: c.before.split(",").filter((g) => g.includes(".")), lang: gameLanguage() });
  return field ? request("character.update", { id: c.id, changes: { [field]: [] }, lang: gameLanguage() }) : request("character.remove", { id: c.id });
}

// deleted, not taken back: the game has nothing to put in its place (a recorded lip sync: the recording is gone)
const isOwn = (c: Change) => c.action === "added" || c.kind === "voiceline" || c.kind === "recording";
const kChanges = "changes";
// (pages that show more than the one thing)
const sharedPages = new Set(["gate", "regionplace", "uipicture", "ownmusic", "voiceline", "recording", "cockpit"]);
const actions: { id: Change["action"]; label: string }[] = [
  { id: "changed", label: "Changed" }, { id: "added", label: "New" }, { id: "removed", label: "Removed" }, { id: "missing", label: "Not in your game" }, { id: "broken", label: "Cannot be read" },
];

function ChangeList({ changes }: { changes: Change[] }) {
  const people = useCharacters().data;
  const moves = useAnimations().data;
  const { pads } = usePadList(changes.some((c) => c.kind === "padpoints"));
  const groups = useMemo(() => {
    const m = new Map<string, Change[]>();
    for (const c of changes) {
      const key = `${c.kind}:${c.id || c.path}`;
      m.set(key, [...(m.get(key) ?? []), c]);
    }
    return [...m.values()].sort((a, b) => a[0].name.localeCompare(b[0].name));
  }, [changes]);
  const working = useWorking(kChanges);
  const playing = usePlaying();
  useEffect(() => stopMusic, []);
  const send = (c: Change, field?: string): Promise<unknown> =>
    c.kind === "animation" ? request("animation.remove", { id: c.id }) : c.kind === "character" && !field ? (groups.find((g) => g[0] === c) ?? []).reduce<Promise<unknown>>((p, x) => p.then(() => revertCharacter(x)), Promise.resolve())
      : isCharacter(c) ? revertCharacter(c, field) : c.kind === "uimenu" ? request("ui.removeMenu", { id: c.id }) : c.kind === "uipanel" ? request("ui.removePanel", { id: c.id }) : c.kind === "uihud" ? request("ui.saveHud", { parts: [] }) : c.kind === "uipicture" ? request("ui.resetPicture", { name: c.id }) : c.kind === "ownmusic" ? request("ui.removeMusic", { id: c.id }) : c.kind === "voiceline" ? request("voice.remove", { key: c.id }) : c.kind === "recording" ? request("voice.dropRecording", { id: c.id }) : c.kind === "padpoints" ? request("pad.save", { macro: c.id, changes: { line: { text: "" }, leave: { text: "" }, path: { text: "" } } }) : c.kind === "sky" ? request("sky.remove", { id: c.id }) : c.kind === "highway" ? request("map.setLooks", { highways: { [c.id]: Object.fromEntries((field ? [field] : ["sign", "entry", "exit"]).map((p) => [p, ""])) } }) : c.kind === "regionplace" ? request("map.removeRegion", { cluster: c.id.split("/")[0], connection: c.id.split("/")[1] }) : request(c.kind === "script" ? (c.action === "added" ? "script.remove" : "script.revert") : c.kind === "mission" ? (c.action === "added" ? "mission.remove" : "mission.revert") : "entity.revert", { kind: c.kind, id: c.id, ...(field ? { field, key: field } : {}), lang: gameLanguage() });
  const nameOf = (c: Change) => (c.kind === "character" ? characterWords(people, "replace", c.id) : c.kind === "mission" ? t(c.name) : c.kind === "padpoints" ? t("Landing pad of %1", pads?.find((p) => p.macro === c.id)?.ship ?? c.name) : c.name);
  // what is new in the mod is deleted, not taken back: asked first, and its page goes with it
  const revert = async (c: Change, field?: string) => {
    const own = isOwn(c) && !field;
    if (own && !(await askRemoval(nameOf(c), c.kind === "mission" ? { kind: "script", id: c.id } : c.kind === "script" || kindById(c.kind) ? { kind: c.kind, id: c.id } : undefined))) return;
    try {
      await untilReloaded(kChanges, () => send(c, field));
    } catch (e) {
      return fail(e as Error);
    }
    if (own && !sharedPages.has(c.kind)) {
      discard(documentOf(c));
      closeDocument(documentOf(c));
    }
    toast(own ? t("%1 was removed from your mod", nameOf(c)) : t("Taken back"), { severity: "success" });
  };
  // one list of headings and changes; only those in sight exist, as a big mod adds thousands of files
  const [closed, setClosed] = useViewState<string[]>("changesClosed", []);
  const rows = useMemo(() => actions.flatMap((a): (Change[] | { id: string; label: string; count: number })[] => {
    const mine = groups.filter((g) => g[0].action === a.id);
    return mine.length ? [{ ...a, count: mine.length }, ...(closed.includes(a.id) ? [] : mine)] : [];
  }), [groups, closed]);
  const box = useRef<HTMLDivElement>(null);
  const virtual = useVirtualizer({ count: rows.length, getScrollElement: () => box.current, estimateSize: () => 48, overscan: 8,
    getItemKey: (i) => { const r = rows[i]; return Array.isArray(r) ? r[0].kind + r[0].id + r[0].path : "a:" + r.id; } });
  return (
    <div className="changes" ref={box}>
      <div style={{ height: virtual.getTotalSize(), position: "relative" }}>
      {virtual.getVirtualItems().map((item) => {
        const list = rows[item.index];
        const place = { ref: virtual.measureElement, "data-index": item.index, className: "change-item", style: { transform: `translateY(${item.start}px)` } };
        if (!Array.isArray(list)) {
          const open = !closed.includes(list.id);
          return (
            <div key={item.key} {...place}>
              <button type="button" className="change-section" aria-expanded={open} onClick={() => setClosed(open ? [...closed, list.id] : closed.filter((x) => x !== list.id))}>
                <span className="ui-glyph" aria-hidden="true">{glyph(open ? Glyph.ChevronDown : Glyph.ChevronRight)}</span>
                <span>{t(list.label)}</span>
                <span className="change-count">{showNumber(list.count)}</span>
              </button>
            </div>
          );
        }
        const c = list[0];
        const reach = strictest(list.flatMap((x) => x.inSave ?? []));
        const slash = c.kind ? -1 : c.name.lastIndexOf("/");  // a file: its name, the folder small below
        return (
          <div key={item.key} {...place}>
          <div className="change-group">
            <div className="change-head">
              {c.kind === "mission" || c.kind === "script" || isCharacter(c) || c.kind === "voiceline" || c.kind === "recording" || c.kind === "ownmusic" || c.kind === "animation" || c.kind === "padpoints" || c.kind === "sky" || c.kind === "highway" || c.kind.startsWith("ui") && c.kind !== "uiplace" ? <span className="ui-glyph" aria-hidden="true">{glyph(c.kind === "script" ? Glyph.Code : isCharacter(c) ? Glyph.People : c.kind === "uimenu" ? Glyph.Window : c.kind === "uipanel" ? Glyph.Desktop : c.kind === "uihud" ? Glyph.Gauge : c.kind === "uipicture" ? Glyph.Image : c.kind === "voiceline" ? Glyph.Chat : c.kind === "ownmusic" ? Glyph.Music : c.kind === "recording" ? Glyph.Speaker : c.kind === "padpoints" ? Glyph.Download : c.kind === "sky" ? Glyph.Planet : c.kind === "animation" ? Glyph.PersonWalking : Glyph.Quest)}</span> : c.kind && <EntityIcon kind={c.kind} id={c.id} />}
              <span className="change-name" title={c.kind ? undefined : c.name}>
              <EntityLink disabled={c.action === "removed" || c.kind === "recording"} onClick={() => openDocument(documentOf(c))}>{c.kind === "character" || c.kind === "mission" || c.kind === "padpoints" ? nameOf(c) : c.marked ? <GameText text={c.marked} /> : c.name.slice(slash + 1)}</EntityLink>
              {slash > 0 && <span className="change-folder">{c.name.slice(0, slash)}</span>}
              </span>
              {c.action === "added" && <span className="badge badge-added">{t("New")}</span>}
              {c.action === "removed" && <span className="badge badge-removed">{t("Removed")}</span>}
              {c.action === "broken" && <span className="badge badge-removed" title={c.after}>{t("Cannot be read")}</span>}
              {c.action === "missing" && <span className="badge badge-removed" title={t("It changes a file that is not in your game, e.g. of a DLC you do not have. The game skips it.")}>{t("Not in your game")}</span>}
              {c.kind === "recording" && <span className="change-folder">{t("Announcement")}</span>}
              {c.kind === "ownmusic" && <span className="change-folder">{t("Music")}</span>}
              {(c.kind === "recording" || c.kind === "ownmusic") && <IconButton className="change-play" icon={playing?.path === c.path ? Glyph.Stop : Glyph.Play} label={playing?.path === c.path ? t("Stop") : t("Listen")} onClick={() => (playing?.path === c.path ? stopMusic() : void playSound(c.path))} />}
              {reach && c.action !== "missing" && c.action !== "broken" && <SaveSign reach={reach} />}
              {c.kind && (
                <IconButton icon={isOwn(c) ? Glyph.Delete : Glyph.Reset} disabled={working} label={c.action === "removed" ? t("Put %1 back", c.name) : isOwn(c) ? t("Remove from mod") : t("Take back all changes of %1", c.name)} onClick={() => void revert(c)} />
              )}
            </div>
            {list.filter((x) => x.field && isCharacter(x)).map((x) => (
              <div key={x.field} className="change-row">
                <span className="change-label">{t(x.label)}</span>
                {x.before && <span className="change-before">{characterWords(people, x.field, x.before)}</span>}
                {x.kind === "character" && <span className="change-arrow" aria-hidden="true">{"\u2192"}</span>}
                <span className="change-after change-words">{characterWords(people, x.field, x.after) || "\u2013"}</span>
                <IconButton icon={Glyph.Reset} disabled={working} label={t("Take back: %1", t(x.label))} onClick={() => void revert(x, x.field)} />
              </div>
            ))}
            {list.filter((x) => x.field && x.kind === "animation").map((x) => (
              <div key={x.field} className="change-row">
                <span className="change-label">{t(x.label)}</span>
                <span className="change-after change-words">{x.field === "replace" ? x.after.split(",").map((p) => {
                  const a = moves?.animations.find((g) => g.path === p);
                  return a ? `${gameAnimationName(a)} (${whoHasIt(a)})` : fileStem(p);
                }).join("; ") : x.after}</span>
              </div>
            ))}
            {list.filter((x) => x.field && !isCharacter(x) && x.kind !== "animation").map((x) => (
              <div key={x.field} className="change-row">
                <span className="change-label" title={x.where && t(x.where)}>{t(x.label)}{x.where && <span className="change-where">{t(x.where)}</span>}</span>
                <span className="change-before" title={t(x.before)}>{shown(t(x.before))}</span>
                <span className="change-arrow" aria-hidden="true">{"\u2192"}</span>
                <span className="change-after" title={t(x.after)}>{shown(t(x.after))}</span>
                {x.inSave && reach && x.inSave.reach !== reach.reach && <SaveSign reach={x.inSave} />}
                <IconButton icon={Glyph.Reset} disabled={working} label={t("Take back: %1", t(x.label))} onClick={() => void revert(x, x.field)} />
              </div>
            ))}
          </div>
          </div>
        );
      })}
      </div>
    </div>
  );
}

// A packed mod (catalogs) is read, not written: its source form is a folder of loose files, where X4Kit adds to the
// author's patches and from which Build makes the catalogs again
function PackedNote() {
  const project = useGame().project!;
  const [percent, setPercent] = useState<number | null>(null);
  useEffect(() => on<{ percent: number }>("unpack", (d) => setPercent(d.percent)), []);
  const unpack = async () => {
    const parent = await pickFolder(t("Where should the editable copy of the mod go?"));
    if (!parent || !(await guardDrafts())) return;
    const to = `${parent}/${project.folder.replace(/[\\/]+$/, "").split(/[\\/]/).pop()}_source`;
    setPercent(0);
    try {
      await unpackProject(project.folder, to);
      toast(t("Unpacked: you now work in %1", to), { severity: "success", duration: 0 });
    } catch (e) {
      fail(e as Error);
    } finally {
      setPercent(null);
    }
  };
  return (
    <Banner severity="info" className="mod-packed">
      <div>{t("This mod is packed: its files are in catalogs, so X4Kit only reads it. To change it, unpack it once into a folder; Build makes the catalogs again. Your patches stay as you wrote them, X4Kit only adds to them.")}</div>
      {percent === null
        ? <Button variant="primary" icon={Glyph.Folder} onClick={() => void unpack()}>{t("Unpack to edit")}</Button>
        : <div className="mod-progress">{t("Unpacking: %1 %", percent)}</div>}
    </Banner>
  );
}

export function ModNavigator() {
  const project = useGame().project;
  const opening = useOpening();
  const changes = useChanges();
  const working = useWorking(kChanges);
  const shapes = useShapes();
  const pack = async () => {
    const version = await askVersion();
    if (version === null) return;
    const out = await pickFolder(t("Where should the finished mod go?"));
    if (out) toast(t("Built in %1", (await packProject(out, version)).folder), { severity: "success", duration: 0 });
  };
  const [zipping, setZipping] = useState(false);
  const [copying, setCopying] = useState(false);
  const zip = async () => {
    const version = await askVersion();
    if (version === null) return;
    const out = await pickFolder(t("Where should the ZIP file go?"));
    if (!out) return;
    setZipping(true);
    try {
      toast(t("Ready to hand on: %1", (await zipProject(out, version)).file), { severity: "success", duration: 0 });
    } finally {
      setZipping(false);
    }
  };
  const copy = async () => {
    if (!(await guardDrafts())) return;
    const to = await pickFolder(t("Where should the copy go?"));
    if (!to) return;
    setCopying(true);
    try {
      toast(t("You now work in the copy: %1", (await copyProject(to)).folder), { severity: "success", duration: 0 });
    } finally {
      setCopying(false);
    }
  };
  const install = async () => {
    const to = await pickFolder(t("Choose X4's extensions folder"));
    if (to) toast(t("Installed. It is on the next time you start X4: %1", (await installProject(to)).folder), { severity: "success", duration: 0 });
  };
  if (opening) return <div className="navigator"><OpeningNote folder={opening} /></div>;
  if (!project)
    return (
      <EmptyState icon={Glyph.Project} title={t("No mod is open")} text={t("Your changes are kept in a mod.")} action={{ label: t("New mod"), icon: Glyph.Add, onClick: () => void newMod() }}>
        <Button variant="quiet" onClick={() => void openMod().catch(fail)}>{t("Open mod")}</Button>
      </EmptyState>
    );
  return (
    <div className="navigator">
      <div className="mod-head">
        <div className="mod-name">{project.name || project.id}</div>
        <div className="mod-folder">{t("Everything you save goes into this folder:")} <span title={project.folder}>{project.folder}</span></div>
        <div className="mod-actions">
          <Button icon={Glyph.Install} onClick={() => void install().catch(fail)}>{t("Install")}</Button>
          <Button icon={Glyph.Archive} onClick={() => void pack().catch(fail)}>{t("Build")}</Button>
          <Button icon={Glyph.Archive} disabled={zipping} title={t("One file for Nexus, a forum or friends: unpacked into X4's extensions folder, the mod is installed.")} onClick={() => void zip().catch(fail)}>{zipping ? <Spinner /> : null}{t("As ZIP")}</Button>
          <Button icon={Glyph.CheckMark} onClick={() => openDocument("check")}>{t("Check")}</Button>
          <Button icon={Glyph.Image} data-media title={t("Every picture, sound and film of your mod in one place.")} onClick={() => openDocument("media")}>{t("Media")}</Button>
          <Button icon={Glyph.Copy} disabled={copying} title={t("Copies the whole mod into another folder and goes on there. The one you opened stays as it is.")} onClick={() => void copy().catch(fail)}>{copying ? <Spinner /> : t("Work on a copy")}</Button>
          <IconButton icon={Glyph.Power} label={t("Close mod")} onClick={() => void guardDrafts().then((on) => on && closeProject()).catch(fail)} />
        </div>
      </div>
      <NotLoadedNote className="mod-packed" />
      <ShapesNote shapes={shapes} className="mod-packed" />
      {project.packed && <PackedNote />}
      <div className={cx("section-title", "nav-section")}>{t("Changes")}{working && <> <Spinner /></>}</div>
      {!changes ? <Skeleton /> : changes.length ? <ChangeList changes={changes} /> : <EmptyState title={t("Nothing changed yet")} text={t("What you save shows up here.")} />}
    </div>
  );
}
