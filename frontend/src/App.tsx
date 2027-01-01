// The shell: a title row with the search, the activity bar, the area's navigator, the document tabs (dockview) and the
// status bar. What an area shows comes from the entity kinds the host describes (docs/ENTITIES.md).
import { DockviewReact, themeAbyss, type DockviewReadyEvent } from "dockview-react";
import { useCallback, useEffect, useRef, useState } from "react";
import { command, inHost } from "./bridge";
import { dirtyDocs, redo, undo, useDraftVersion, useSaving } from "./entities/drafts";
import { EntityNavigator } from "./entities/EntityNavigator";
import { loadKinds } from "./entities/model";
import { PeopleNavigator } from "./animation/AnimationNavigator";
import { FileTree } from "./FileTree";
import { gameState, loadGame, useGame, useGeneration } from "./game";
import { t, useLanguage } from "./i18n";
import { ReportNavigator } from "./reports/ReportNavigator";
import { useStartChecks } from "./reports/startChecks";
import { InterfaceNavigator } from "./interface/InterfaceNavigator";
import { MissionNavigator } from "./missions/MissionNavigator";
import { ScriptNavigator } from "./scripts/ScriptNavigator";
import { Glyph, glyph } from "./icons";
import { CommandPalette, openPalette } from "./shell/CommandPalette";
import { installSideButtons, installKeys, registerCommands } from "./shell/commands";
import { activeDocument, CloseDialog, documentComponents, fail, requestClose, saveAll, saveDocument, tabComponents } from "./shell/documents";
import { ContactDialog, showContact } from "./shell/Contact";
import { answerAi, useAiWorking } from "./shell/mcp";
import { ModDialogs, newMod, openMod } from "./shell/ModDialogs";
import { Questions } from "./shell/questions";
import { QuitDialog } from "./shell/QuitDialog";
import { ModNavigator } from "./shell/ModView";
import { keepTabs } from "./shell/session";
import { UpdateNotice, useUpdateLook } from "./shell/updates";
import { useSettings } from "./settings";
import { areas, openDocument, selectArea, setDock, setWorkbench, useWorkbench, workbench, stepTab, canReopen, nextTab, reopenDocument } from "./shell/workbench";
import { useViewState } from "./services/viewState";
import { Banner, Button, cx, focusPanelSearch, SidePane, Spinner, Tabs, toast, ToastHost } from "./ui";

// the search line of the page in front, else the side bar's
function searchHere() {
  if (focusPanelSearch()) return;
  const line = document.querySelector<HTMLInputElement>(".navigator input[data-search-field]");
  if (line?.getClientRects().length) (line.focus(), line.select());
  else openPalette();
}

registerCommands([
  { id: "save", label: "Save", glyph: Glyph.Save, shortcut: "Ctrl+S", run: () => void saveDocument(activeDocument()) },
  { id: "saveAll", label: "Save all", glyph: Glyph.SaveAll, shortcut: "Ctrl+Shift+S", run: () => void saveAll() },
  { id: "undo", label: "Undo", glyph: Glyph.Undo, shortcut: "Ctrl+Z", run: () => undo(activeDocument()) },
  { id: "redo", label: "Redo", glyph: Glyph.Redo, shortcut: "Ctrl+Y", also: ["Ctrl+Shift+Z"], run: () => redo(activeDocument()) },
  { id: "close", label: "Close tab", glyph: Glyph.Cancel, shortcut: "Ctrl+W", also: ["Ctrl+F4"], enabled: () => !!activeDocument(), run: () => void requestClose(activeDocument()) },
  { id: "reopen", label: "Reopen closed tab", glyph: Glyph.Undo, shortcut: "Ctrl+Shift+T", enabled: canReopen, run: reopenDocument },
  { id: "nextTab", label: "Next tab", glyph: Glyph.ChevronRight, shortcut: "Ctrl+Tab", also: ["Ctrl+PageDown"], run: () => nextTab(1) },
  { id: "previousTab", label: "Previous tab", shortcut: "Ctrl+Shift+Tab", also: ["Ctrl+PageUp"], run: () => nextTab(-1) },
  { id: "back", label: "Back to the tab before", shortcut: "Alt+ArrowLeft", run: () => void stepTab(-1) },
  { id: "forward", label: "Forward again", glyph: Glyph.ChevronRight, shortcut: "Alt+ArrowRight", run: () => void stepTab(1) },
  { id: "findHere", label: "Search in this view", glyph: Glyph.Search, shortcut: "Ctrl+F", run: () => void searchHere() },
  { id: "find", label: "Search everything", glyph: Glyph.Search, shortcut: "Ctrl+P", run: () => openPalette() },
  { id: "palette", label: "All commands", glyph: Glyph.List, shortcut: "Ctrl+Shift+P", run: () => openPalette(">") },
  { id: "navigator", label: "Show or hide the side bar", glyph: Glyph.PanelLeft, shortcut: "Ctrl+B", run: () => setWorkbench({ navigator: !workbench().navigator }) },
  { id: "start", label: "Start", glyph: Glyph.Home, shortcut: "Ctrl+T", run: () => openDocument("start") },
  { id: "texts", label: "Game texts", glyph: Glyph.Translate, run: () => openDocument("texts") },
  { id: "map", label: "Galaxy map", glyph: Glyph.Planet, run: () => openDocument("map") },
  { id: "researchTree", label: "Research tree", glyph: Glyph.Routes, run: () => openDocument("researchtree") },
  { id: "importCharacter", label: "Import an NPC", glyph: Glyph.Import, run: () => openDocument("newcharacter:new") },
  { id: "importShip", label: "Import a ship", glyph: Glyph.Ship, run: () => openDocument("newship:new") },
  { id: "importModule", label: "Import a station module", glyph: Glyph.Factory, run: () => openDocument("newmodule:new") },
  { id: "importWeapon", label: "Import a weapon", glyph: Glyph.Import, run: () => openDocument("newweapon:new") },
  { id: "importCockpit", label: "Import a cockpit, bridge or room", glyph: Glyph.Import, run: () => openDocument("newcockpit:new") },
  { id: "newPad", label: "New landing pad", glyph: Glyph.Import, run: () => openDocument("newpad:new") },
  { id: "newGateModel", label: "Import a gate or highway model", glyph: Glyph.Import, run: () => openDocument("newgatemodel:new") },
  { id: "interiors", label: "Look at cockpits and rooms", glyph: Glyph.Eye, run: () => openDocument("interiors") },
  { id: "newMod", label: "New mod", glyph: Glyph.Add, run: () => void newMod() },
  { id: "openMod", label: "Open mod", glyph: Glyph.Folder, run: () => void openMod().catch(fail) },
  { id: "settings", label: "Settings", glyph: Glyph.Settings, shortcut: "Ctrl+,", run: () => openDocument("settings") },
  { id: "gametest", label: "Test in the game", glyph: Glyph.Play, enabled: () => !!gameState().project, run: () => openDocument("gametest") },
  { id: "check", label: "Check the mod", glyph: Glyph.CheckMark, enabled: () => !!gameState().project, run: () => openDocument("check") },
  { id: "about", label: "About X4Kit", glyph: Glyph.Info, run: () => openDocument("about") },
  { id: "contact", label: "Bugs and wishes", glyph: Glyph.Chat, run: () => showContact() },
  { id: "devtools", label: "Developer tools", glyph: Glyph.Code, shortcut: "F12", run: () => command("devtools") },
  ...areas.map((a, i) => ({ id: "area." + a.id, label: a.label, glyph: a.glyph, shortcut: i < 9 ? `Ctrl+${i + 1}` : undefined, run: () => setWorkbench({ area: a.id, navigator: true }) })),
]);

function ActivityBar() {
  const { area, navigator } = useWorkbench();
  // the badge: what is not saved yet. What the mod changes in all is in "My mod" itself; a large mod would always say 999+
  useDraftVersion();
  const unsaved = dirtyDocs().length;
  const list = useRef<HTMLDivElement>(null);
  const [more, setMore] = useState({ up: false, down: false });
  const look = useCallback(() => {
    const e = list.current;
    if (!e) return;
    const up = e.scrollTop > 1, down = e.scrollTop + e.clientHeight < e.scrollHeight - 1;
    setMore((m) => (m.up === up && m.down === down ? m : { up, down }));
  }, []);
  useEffect(() => {
    const seen = new ResizeObserver(look);  // (the window, or another language's longer names)
    seen.observe(list.current!);
    for (const item of list.current!.children) seen.observe(item);
    return () => seen.disconnect();
  }, [look]);
  useEffect(() => {  // (braces: WebView2's scrollIntoView returns a promise, which React would call as the clean-up)
    list.current?.querySelector(".activity-active")?.scrollIntoView?.({ block: "nearest" });
  }, [area]);
  const page = (way: number) => list.current?.scrollBy({ top: way * list.current.clientHeight * 0.7, behavior: "smooth" });
  return (
    <nav className="activity" aria-label={t("Areas")}>
      {/* a low window: an arrow where more areas are out of sight */}
      <div className="activity-areas">
      {more.up && <button type="button" className="activity-more activity-more-up" aria-hidden="true" tabIndex={-1} title={t("More areas")} onClick={() => page(-1)}><span className="ui-glyph">{glyph(Glyph.ChevronUp)}</span></button>}
      <div className="activity-list" ref={list} onScroll={look}>
      {areas.map((a) => {
        const on = navigator && area === a.id;
        return (
          <button key={a.id} type="button" data-area={a.id} className={cx("activity-item", on && "activity-active")} aria-pressed={on} onClick={() => selectArea(a.id)}>
            <span className="ui-glyph" aria-hidden="true">{glyph(a.glyph)}</span>
            <span>{t(a.label)}</span>
            {a.id === "mod" && unsaved > 0 && <span className="activity-badge" title={t("Not saved: %1", unsaved)}>{unsaved > 99 ? "99+" : unsaved}</span>}
          </button>
        );
      })}
      </div>
      {more.down && <button type="button" className="activity-more activity-more-down" aria-hidden="true" tabIndex={-1} title={t("More areas")} onClick={() => page(1)}><span className="ui-glyph">{glyph(Glyph.ChevronDown)}</span></button>}
      </div>
      <button type="button" className="activity-item activity-settings" data-command="settings" onClick={() => openDocument("settings")}>
        <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Settings)}</span>
        <span>{t("Settings")}</span>
      </button>
    </nav>
  );
}

function FilesNavigator() {
  const { active } = useWorkbench();
  const generation = useGeneration();
  const { project } = useGame();
  const [scope, setScope] = useViewState("filesScope", "game");
  const mine = scope === "mod" && !!project;
  return (
    <div className="navigator">
      <Banner severity="info">{t("For experts: the raw files of the game. Everything else is easier in the other areas.")}</Banner>
      <Tabs label={t("Files to show")} active={mine ? "mod" : "game"} onChange={(v) => setScope(v)}
        tabs={[{ id: "game", label: t("X4 game data") }, { id: "mod", label: t("My mod"), disabled: !project, title: project ? project.name || project.id : t("No mod open") }]} />
      <FileTree
        key={mine ? "mod:" + project?.id : "game"}
        mine={mine}
        selected={active.startsWith("file:") ? active.slice(5) : ""}
        generation={generation}
        onSelect={(f) => openDocument("file:" + f.path, { preview: true, params: { file: f } })}
      />
    </div>
  );
}

function StatusBar() {
  const ai = useAiWorking();
  const game = useGame();
  useDraftVersion();
  const unsaved = dirtyDocs().length;
  const saving = useSaving();
  const state = game.state === "ready" ? t("X4 %1", (Number(game.version) / 100).toFixed(2)) : game.state === "error" ? t("Game not found") : t("Reading the game");
  return (
    <footer className="status-bar">
      <span className={cx("status-item", game.state === "error" && "status-error")} title={game.extensions?.map((e) => e.name || e.id).join("\n") || game.error}>
        {game.state === "loading" && <Spinner />}
        {state}
        {game.state === "ready" && <span className="status-dim">{t("%1 extensions", game.extensions?.length ?? 0)}</span>}
      </span>
      <button type="button" className="status-item" onClick={() => setWorkbench({ area: "mod", navigator: true })}>
        <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Project)}</span>
        {game.project ? game.project.name || game.project.id : t("No mod open")}
      </button>
      {ai && <span className="status-item" title={t("An AI program works in this window. The settings switch that off.")}><span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Sparkle)}</span>{t("AI at work")}</span>}
      <span className="status-space" />
      <UpdateNotice />
      {unsaved > 0 && (
        <button type="button" className="status-item status-unsaved" disabled={saving} onClick={() => void saveAll()}>
          {unsaved === 1 ? t("1 thing not saved") : t("%1 things not saved", unsaved)}
        </button>
      )}
      <button type="button" className="status-item" data-command="contact" onClick={() => showContact()}>
        <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Chat)}</span>
        {t("Bugs and wishes")}
      </button>
      <button type="button" className="status-item" data-command="about" onClick={() => openDocument("about")}>
        <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Info)}</span>
        {t("About X4Kit")}
      </button>
    </footer>
  );
}

function ready(event: DockviewReadyEvent) {
  setDock(event.api);
  openDocument("start");
  void keepTabs(Object.keys(documentComponents));
}

function Navigator() {
  const { area } = useWorkbench();
  const game = useGame();
  if (area === "mod") return <ModNavigator />;
  if (game.state === "loading") return <div className="nav-loading"><Spinner />{t("Reading the game")}</div>;
  if (area === "missions") return <MissionNavigator />;
  if (area === "interface") return <InterfaceNavigator />;
  if (area === "reports") return <ReportNavigator />;
  if (area === "scripts") return <ScriptNavigator />;
  if (area === "characters") return <PeopleNavigator />;
  return area === "files" ? <FilesNavigator /> : <EntityNavigator key={area} area={area} />;
}

export function App() {
  useLanguage();
  const { navigator } = useWorkbench();
  const game = useGame();
  useEffect(() => answerAi(Object.keys(documentComponents)), []);
  useEffect(() => {
    void loadGame();
    const keys = installKeys(), side = installSideButtons(stepTab);
    return () => (keys(), side());
  }, []);
  // the mod open last time could not be opened again: said once
  const missing = game.notice?.missingProject, failed = game.notice?.failedProject;
  useUpdateLook(useSettings());
  useStartChecks();
  const loaded = useGeneration();
  useEffect(() => {
    if (missing) toast(t("The mod you had open last time is not there any more: %1", missing), { severity: "warning", duration: 0 });
  }, [missing]);
  useEffect(() => {
    if (failed) toast(t("X4Kit ended unexpectedly twice with the mod %1 open, so it started without it.", failed), { severity: "warning", duration: 0 });
  }, [failed]);
  useEffect(() => {
    if (game.state === "ready") void loadKinds().catch(fail);
  }, [game.state, game.version, loaded]);  // (a mod that is opened brings its own licences and recipes)
  return (
    <div className="shell">
      <header className="shell-title">
        <span className="shell-name"><img src="/icon.png" alt="" draggable={false} />X4Kit</span>
        <button type="button" className="shell-search" onClick={() => openPalette()}>
          <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Search)}</span>
          {t("Search wares, ships, factions \u2026")}
          <kbd>{t("Ctrl+P")}</kbd>
        </button>
        {game.project && <Button className="shell-test" icon={Glyph.Play} data-test-mod title={t("Start X4 with your mod and see what the game says about it")} onClick={() => openDocument("gametest")}>{t("Test in the game")}</Button>}
      </header>
      {!inHost && <Banner severity="warning">{t("Open this page in X4Kit: it has no game data here.")}</Banner>}
      {game.state === "error" && <Banner severity="danger" action={game.noGame ? { label: t("Start"), onClick: () => openDocument("start") } : { label: t("Settings"), onClick: () => openDocument("settings") }}>{game.noGame ? t("X4 was not found. The start page asks for its folder.") : game.error}</Banner>}
      <div className="shell-body">
        <ActivityBar />
        {navigator && (
          <SidePane stateKey="navigator" fallback={300} min={220} max={560} side="left" className="shell-navigator" as="aside">
            <Navigator />
          </SidePane>
        )}
        <main className="shell-editor">
          <DockviewReact className="shell-dock" theme={themeAbyss} components={documentComponents} tabComponents={tabComponents} onReady={ready} />
        </main>
      </div>
      <StatusBar />
      <CommandPalette />
      <ModDialogs />
      <CloseDialog />
      <QuitDialog />
      <ContactDialog />
      <Questions />
      <ToastHost />
    </div>
  );
}
