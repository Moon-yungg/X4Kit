// The shell: a title row with the search, the activity bar, the area's navigator, the document tabs (dockview) and the
// status bar. What an area shows comes from the entity kinds the host describes (docs/ENTITIES.md).
import { DockviewReact, themeAbyss, type DockviewReadyEvent } from "dockview-react";
import { useEffect } from "react";
import { command, inHost } from "./bridge";
import { dirtyDocs, redo, undo, useDraftVersion } from "./entities/drafts";
import { EntityNavigator } from "./entities/EntityNavigator";
import { loadKinds } from "./entities/model";
import { PeopleNavigator } from "./animation/AnimationNavigator";
import { FileTree } from "./FileTree";
import { gameState, loadGame, useGame, useGeneration } from "./game";
import { t, useLanguage } from "./i18n";
import { MissionNavigator } from "./missions/MissionNavigator";
import { Glyph, glyph } from "./icons";
import { CommandPalette, openPalette } from "./shell/CommandPalette";
import { installKeys, registerCommands } from "./shell/commands";
import { activeDocument, CloseDialog, documentComponents, fail, requestClose, saveDocument, saveDocuments, tabComponents } from "./shell/documents";
import { ModDialogs, newMod, openMod } from "./shell/ModDialogs";
import { ModNavigator } from "./shell/ModView";
import { areas, openDocument, selectArea, setDock, setWorkbench, useWorkbench, workbench } from "./shell/workbench";
import { Banner, cx, SidePane, Spinner, toast, ToastHost } from "./ui";

const saveAll = () => saveDocuments(dirtyDocs());
registerCommands([
  { id: "save", label: "Save", glyph: Glyph.Save, shortcut: "Ctrl+S", run: () => void saveDocument(activeDocument()) },
  { id: "saveAll", label: "Save all", glyph: Glyph.SaveAll, shortcut: "Ctrl+Shift+S", run: () => void saveAll() },
  { id: "undo", label: "Undo", glyph: Glyph.Undo, shortcut: "Ctrl+Z", run: () => undo(activeDocument()) },
  { id: "redo", label: "Redo", glyph: Glyph.Redo, shortcut: "Ctrl+Y", run: () => redo(activeDocument()) },
  { id: "close", label: "Close tab", glyph: Glyph.Cancel, shortcut: "Ctrl+W", enabled: () => !!activeDocument(), run: () => requestClose(activeDocument()) },
  { id: "find", label: "Search everything", glyph: Glyph.Search, shortcut: "Ctrl+P", run: () => openPalette() },
  { id: "palette", label: "All commands", glyph: Glyph.List, shortcut: "Ctrl+Shift+P", run: () => openPalette(">") },
  { id: "navigator", label: "Show or hide the side bar", glyph: Glyph.PanelLeft, shortcut: "Ctrl+B", run: () => setWorkbench({ navigator: !workbench().navigator }) },
  { id: "start", label: "Start", glyph: Glyph.Home, run: () => openDocument("start") },
  { id: "texts", label: "Game texts", glyph: Glyph.Translate, run: () => openDocument("texts") },
  { id: "map", label: "Galaxy map", glyph: Glyph.Planet, run: () => openDocument("map") },
  { id: "importCharacter", label: "Import an NPC", glyph: Glyph.Import, run: () => openDocument("newcharacter:new") },
  { id: "importShip", label: "Import a ship", glyph: Glyph.Ship, run: () => openDocument("newship:new") },
  { id: "newMod", label: "New mod", glyph: Glyph.Add, run: () => void newMod() },
  { id: "openMod", label: "Open mod", glyph: Glyph.Folder, run: () => void openMod().catch(fail) },
  { id: "settings", label: "Settings", glyph: Glyph.Settings, shortcut: "Ctrl+,", run: () => openDocument("settings") },
  { id: "check", label: "Check the mod", glyph: Glyph.CheckMark, enabled: () => !!gameState().project, run: () => openDocument("check") },
  { id: "about", label: "About X4Kit", glyph: Glyph.Info, run: () => openDocument("about") },
  { id: "devtools", label: "Developer tools", glyph: Glyph.Code, shortcut: "F12", run: () => command("devtools") },
  ...areas.map((a, i) => ({ id: "area." + a.id, label: a.label, glyph: a.glyph, shortcut: i < 9 ? `Ctrl+${i + 1}` : undefined, run: () => setWorkbench({ area: a.id, navigator: true }) })),
]);

function ActivityBar() {
  const { area, navigator } = useWorkbench();
  // the badge: what is not saved yet. What the mod changes in all is in "My mod" itself; a large mod would always say 999+
  useDraftVersion();
  const unsaved = dirtyDocs().length;
  return (
    <nav className="activity" aria-label={t("Areas")}>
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
  return (
    <div className="navigator">
      <Banner severity="info">{t("For experts: the raw files of the game. Everything else is easier in the other areas.")}</Banner>
      <FileTree
        selected={active.startsWith("file:") ? active.slice(5) : ""}
        generation={generation}
        onSelect={(f) => openDocument("file:" + f.path, { preview: true, params: { file: f } })}
      />
    </div>
  );
}

function StatusBar() {
  const game = useGame();
  useDraftVersion();
  const unsaved = dirtyDocs().length;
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
      <span className="status-space" />
      {unsaved > 0 && (
        <button type="button" className="status-item status-unsaved" onClick={() => void saveAll()}>
          {unsaved === 1 ? t("1 thing not saved") : t("%1 things not saved", unsaved)}
        </button>
      )}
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
}

function Navigator() {
  const { area } = useWorkbench();
  const game = useGame();
  if (area === "mod") return <ModNavigator />;
  if (game.state === "loading") return <div className="nav-loading"><Spinner />{t("Reading the game")}</div>;
  if (area === "missions") return <MissionNavigator />;
  if (area === "characters") return <PeopleNavigator />;
  return area === "files" ? <FilesNavigator /> : <EntityNavigator key={area} area={area} />;
}

export function App() {
  useLanguage();
  const { navigator } = useWorkbench();
  const game = useGame();
  useEffect(() => {
    void loadGame();
    return installKeys();
  }, []);
  // the mod open last time could not be opened again: said once
  const missing = game.notice?.missingProject;
  useEffect(() => {
    if (missing) toast(t("The mod you had open last time is not there any more: %1", missing), { severity: "warning", duration: 0 });
  }, [missing]);
  useEffect(() => {
    if (game.state === "ready") void loadKinds().catch(fail);
  }, [game.state]);
  return (
    <div className="shell">
      <header className="shell-title">
        <span className="shell-name">X4Kit</span>
        <button type="button" className="shell-search" onClick={() => openPalette()}>
          <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Search)}</span>
          {t("Search wares, ships, factions \u2026")}
          <kbd>{t("Ctrl+P")}</kbd>
        </button>
      </header>
      {!inHost && <Banner severity="warning">{t("Open this page in X4Kit.exe: it has no game data here.")}</Banner>}
      {game.state === "error" && <Banner severity="danger" action={{ label: t("Settings"), onClick: () => openDocument("settings") }}>{game.noGame ? t("X4 was not found. Choose its folder in the settings.") : game.error}</Banner>}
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
      <ToastHost />
    </div>
  );
}
