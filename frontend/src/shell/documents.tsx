// The document tabs: which page a tab id shows, its title and "*", saving and closing
import type { IDockviewPanelHeaderProps, IDockviewPanelProps } from "dockview-react";
import { useRef, useState, type FunctionComponent } from "react";
import { dirtyDocs, discard, draftsOf, isDirty, kResearchTree, parseEntityDoc, parseMissionDoc, parseTableDoc, saveDrafts, unfinishedDocs, useDraft, useDraftVersion, useSaving, whenOperated } from "../entities/drafts";
import { EntityDocument } from "../entities/EntityDocument";
import { EntityIcon } from "../entities/EntityIcon";
import { kindById, useEntities, useKinds } from "../entities/model";
import { CompareView } from "../entities/CompareView";
import { AnimationDocument, MyAnimationDocument, NewAnimationDocument } from "../animation/AnimationPages";
import { gameAnimationName, useAnimations } from "../animation/model";
import { useAnimationChoices } from "../animation/importState";
import { CharacterDocument } from "../characters/CharacterDocument";
import { ImportDocument } from "../characters/ImportDocument";
import { useImport } from "../characters/importState";
import { characterName, useCharacter, useCharacters } from "../characters/model";
import { MyCharacterDocument } from "../characters/MyCharacterDocument";
import { Interiors } from "../ships/Interiors";
import { GateModelPage } from "../ships/GateModels";
import { LandingPadPage } from "../ships/LandingPads";
import { SkyPage } from "../sky/SkyPage";
import { skyName, useSkies } from "../sky/Skies";
import { ShipImport } from "../ships/ShipImport";
import { lazy as lazyPage, Suspense as PageSuspense } from "react";
import "../capture/recorderState";  // (how a recording saves)
// (the face recorder brings the tracker and its measured table: loaded with its first tab)
const FaceRecorder = lazyPage(() => import("../capture/FaceRecorder").then((m) => ({ default: m.FaceRecorder })));
import { FileIcon } from "../FileIcon";
import type { FileEntry } from "../FileTree";
import { FileView } from "../FileView";
import { fileDoc } from "../fileDraft";
import { gameState, useGame, useGeneration } from "../game";
import { t, useLanguage } from "../i18n";
import { Glyph, glyph } from "../icons";
import { ColoursPage } from "../interface/ColoursPage";
import { HudPage } from "../interface/HudPage";
import { MenuPage } from "../interface/MenuPage";
import { PanelPage } from "../interface/PanelPage";
import { kHud, panelTitle, usePanels } from "../interface/panels";
import { menuTitle } from "../interface/menuState";
import { useMenus } from "../interface/model";
import { PicturesPage } from "../interface/PicturesPage";
import { MapView, movedClusters } from "../map/MapView";
import { MissionDocument } from "../missions/MissionDocument";
import { kRewards, useMissions } from "../missions/model";
import { useScripts } from "../scripts/model";
import { reportPages } from "../reports/model";
import { ReportPage } from "../reports/ReportPage";
import { ResearchTree } from "../research/ResearchTree";
import { ScriptDocument } from "../scripts/ScriptDocument";
import { ScriptTexts } from "../scripts/ScriptTexts";
import { TextView } from "../TextView";
import { Button, ContextMenu, cx, Dialog, IconButton, toast, Boundary } from "../ui";
import { AboutPage } from "./AboutPage";
import { CheckPage } from "./CheckPage";
import { GameTestPage } from "./GameTestPage";
import { MediaPage } from "./MediaPage";
import { SettingsPage } from "./SettingsPage";
import { StartPage } from "./StartPage";
import { commitTyping, shortcutText } from "./commands";
import { askForMod } from "./ModDialogs";
import { canReopen, closeByUser, dockApi, openDocument, pinDocument, reopenDocument, tabsBeside, useWorkbench } from "./workbench";

export const fail = (e: Error) => void toast(e.message, { severity: "danger", duration: 0 });

// Saving needs a mod to save into: the first Save asks for one and then goes on. True: all of it stands in the mod now;
// what could not be saved stays as it is, each with its reason in a message
export async function saveDocument(doc: string): Promise<boolean> {
  await whenOperated();
  return saveDocuments(draftsOf(doc));
}
export async function saveDocuments(docs: string[]): Promise<boolean> {
  if (!docs.length) return true;
  // (a free recording becomes an animation page and needs no mod yet)
  if (!gameState().project && docs.some((d) => d !== "facerecorder:new") && !(await askForMod())) return false;
  const { saved, failed } = await saveDrafts(docs);
  if (saved.some((d) => !d.startsWith("facerecorder:"))) toast(t("Saved to your mod"), { severity: "success" });
  [...new Set(failed.map((f) => f.error.message))].filter(Boolean).forEach((m) => fail(new Error(m)));
  return !failed.length;
}
export async function saveAll(): Promise<boolean> {
  await whenOperated();
  return saveDocuments(dirtyDocs());
}

let ask: ((docs: string[]) => void) | null = null;
// what closing a tab would lose: of a page over many entities (a table) the edits that no form of their own holds open
const lost = (doc: string) => draftsOf(doc).filter((d) => d === doc || !dockApi()?.getPanel(d));
const isUnfinished = (doc: string) => unfinishedDocs().includes(doc);
export async function requestClose(doc: string) {
  commitTyping();
  await whenOperated();
  if ((lost(doc).length || isUnfinished(doc)) && ask) {
    openDocument(doc);  // what the question is about, in sight; without one the page one is on stays
    ask([doc]);
  } else closeByUser(doc);
}
// several at once: those with nothing to lose go, one question is for the rest
export async function requestCloseAll(docs: string[]) {
  commitTyping();
  await whenOperated();
  const kept = docs.filter((d) => lost(d).length || isUnfinished(d));
  docs.filter((d) => !kept.includes(d)).forEach(closeByUser);
  if (!kept.length || !ask) return;
  if (kept.length === 1) openDocument(kept[0]);
  ask(kept);
}
export function CloseDialog() {
  const [docs, setDocs] = useState<string[]>([]);
  const saving = useSaving();
  ask = setDocs;
  if (!docs.length) return null;
  const forms = docs.filter(isUnfinished);  // imports: there is nothing yet that could be saved
  const edits = () => [...new Set(docs.flatMap(lost))].filter((d) => !forms.includes(d));
  const form = !edits().length, count = docs.length;
  const close = () => {
    edits().concat(forms).forEach(discard);
    docs.forEach(closeByUser);
    setDocs([]);
  };
  const save = async () => {
    if (await saveDocuments(edits())) docs.filter((d) => !lost(d).length && !isUnfinished(d)).forEach(closeByUser);
    setDocs([]);
  };
  return (
    <Dialog title={form ? t("Close without finishing?") : t("Save your changes?")} size="narrow" onClose={saving ? null : () => setDocs([])}
      footer={
        <>
          <Button disabled={saving} onClick={() => setDocs([])}>{t("Cancel")}</Button>
          <Button variant="danger" disabled={saving} onClick={close}>{t("Discard")}</Button>
          {/* (what fails says why; the page stays open with its edits) */}
          {!form && <Button variant="primary" disabled={saving} onClick={() => void save()}>{t("Save")}</Button>}
        </>
      }>
      {count > 1 && <p>{t("Tabs with unsaved work: %1", count)}</p>}
      <p>{form ? t("What you filled in here is not in your mod yet. Closed, it is lost.") : t("Without saving, your edits are lost.")}</p>
    </Dialog>
  );
}

function EntityTitle({ doc }: { doc: string }) {
  const at = parseEntityDoc(doc)!;
  const draft = useDraft(doc);
  const { rows } = useEntities(at.kind);
  // (an item one removed is in no list any more: its tab keeps the name it had)
  const last = useRef("");
  const known = rows?.find((r) => r.id === at.id)?.name;
  if (known) last.current = known;
  const name = draft.changes.name?.text || known || last.current || at.id;
  return (
    <>
      <EntityIcon kind={at.kind} id={at.id} />
      <span className="tab-name">{name}{isDirty(doc) && " *"}</span>
    </>
  );
}

function TableTitle({ doc }: { doc: string }) {
  useDraftVersion();
  useKinds();
  const kind = kindById(parseTableDoc(doc)!);
  return (
    <>
      <span className="ui-glyph">{glyph(Glyph.Table)}</span>
      <span className="tab-name">{kind && t("Compare: %1", t(kind.plural))}{isDirty(doc) && " *"}</span>
    </>
  );
}

function MissionTitle({ doc }: { doc: string }) {
  useDraft(doc);
  const id = parseMissionDoc(doc)!;
  const rows = useMissions().rows;
  const name = id === kRewards ? t("What missions pay") : (rows?.find((r) => r.id === id)?.name ?? id.split("/").pop());
  return (
    <>
      <span className="ui-glyph">{glyph(Glyph.Quest)}</span>
      <span className="tab-name">{name}{isDirty(doc) && " *"}</span>
    </>
  );
}

function ScriptTitle({ doc }: { doc: string }) {
  useDraft(doc);
  const id = doc.slice(7);
  return (
    <>
      <span className="ui-glyph">{glyph(Glyph.Code)}</span>
      <span className="tab-name">{useScripts().rows?.find((r) => r.id === id)?.name ?? id.split("/").pop()}{isDirty(doc) && " *"}</span>
    </>
  );
}

function CharacterTitle({ doc }: { doc: string }) {
  const draft = useDraft(doc);
  const id = doc.slice(doc.indexOf(":") + 1);
  const own = doc.startsWith("mycharacter:"), making = doc.startsWith("newcharacter:");
  const mine = useCharacters().data?.mine.find((m) => m.id === id);
  const game = useCharacter(own || making ? undefined : id);
  const choices = useImport(id);
  const name = making ? choices.title || t("New NPC") : own ? draft.changes.title?.text ?? mine?.title : game && characterName(game);
  return (
    <>
      <span className="ui-glyph">{glyph(making ? Glyph.Import : Glyph.People)}</span>
      <span className="tab-name">{name ?? id}{isDirty(doc) && " *"}</span>
    </>
  );
}

function AnimationTitle({ doc }: { doc: string }) {
  const kind = doc.slice(0, doc.indexOf(":")), id = doc.slice(doc.indexOf(":") + 1);
  const { data } = useAnimations();
  const choices = useAnimationChoices(id);
  const name = kind === "newanimation" ? choices.title || t("New animation")
    : kind === "myanimation" ? data?.mine.find((m) => m.id === id)?.title
    : (() => { const a = data?.animations.find((x) => x.path === id); return a && gameAnimationName(a); })();
  return (
    <>
      <span className="ui-glyph">{glyph(kind === "newanimation" ? Glyph.Import : Glyph.PersonWalking)}</span>
      <span className="tab-name">{name ?? id.split("/").pop()}</span>
    </>
  );
}

// the tabs of single pages (an entity's and a file's title come from what they show)
const pages: Record<string, { glyph: number; label: string }> = {
  start: { glyph: Glyph.Home, label: "Start" },
  texts: { glyph: Glyph.Translate, label: "Game texts" },
  scripttexts: { glyph: Glyph.Translate, label: "Texts of your mod for scripts" },
  about: { glyph: Glyph.Info, label: "About X4Kit" },
  settings: { glyph: Glyph.Settings, label: "Settings" },
  check: { glyph: Glyph.CheckMark, label: "Mod check" },
  media: { glyph: Glyph.Image, label: "Media" },
  gametest: { glyph: Glyph.Play, label: "Test in the game" },
  facerecorder: { glyph: Glyph.Camera, label: "Face recorder" },
  uipictures: { glyph: Glyph.Image, label: "Pictures" },
  newship: { glyph: Glyph.Ship, label: "Import a ship" },
  newmodule: { glyph: Glyph.Factory, label: "Import a station module" },
  newweapon: { glyph: Glyph.Import, label: "Import a weapon" },
  newcockpit: { glyph: Glyph.Import, label: "Import a cockpit, bridge or room" },
  newpad: { glyph: Glyph.Import, label: "Landing pad" },
  landingpad: { glyph: Glyph.Download, label: "Landing pad" },
  newgatemodel: { glyph: Glyph.Import, label: "Import a gate or highway model" },
  gatemodel: { glyph: Glyph.Routes, label: "Gate model" },
  sky: { glyph: Glyph.Planet, label: "Sky" },
  interiors: { glyph: Glyph.Eye, label: "Cockpits and rooms" },
};

export function DocumentTab(props: IDockviewPanelHeaderProps) {
  useLanguage();
  const id = props.api.id;
  const { preview } = useWorkbench();
  const kind = id.split(":")[0];
  const file = kind === "file" ? id.slice(5) : "";
  const [menu, setMenu] = useState<{ x: number; y: number } | null>(null);
  const row = menu ? tabsBeside(id) : [], right = row.slice(row.indexOf(id) + 1), others = row.filter((d) => d !== id);
  return (
    <div className={cx("doc-tab", preview === id && "doc-tab-preview")} title={file || undefined} onDoubleClick={() => pinDocument(id)}
      onContextMenu={(e) => (e.preventDefault(), setMenu({ x: e.clientX, y: e.clientY }))}
      onAuxClick={(e) => e.button === 1 && void requestClose(id)}>
      {/* (a portal's events reach the tab as well: a press in the menu must not switch to it) */}
      {menu && <span onPointerDown={(e) => e.stopPropagation()} onMouseDown={(e) => e.stopPropagation()} onClick={(e) => e.stopPropagation()} onDoubleClick={(e) => e.stopPropagation()}>
        <ContextMenu at={menu} label={t("Tab")} onClose={() => setMenu(null)} items={[
          { id: "close", label: t("Close tab"), keys: shortcutText("Ctrl+W"), run: () => void requestClose(id) },
          { id: "others", label: t("Close other tabs"), disabled: !others.length, run: () => void requestCloseAll(others) },
          { id: "right", label: t("Close tabs to the right"), disabled: !right.length, run: () => void requestCloseAll(right) },
          { id: "all", label: t("Close all tabs"), run: () => void requestCloseAll(row) },
          { id: "reopen", label: t("Reopen closed tab"), keys: shortcutText("Ctrl+Shift+T"), disabled: !canReopen(), line: true, run: reopenDocument },
        ]} />
      </span>}
      {kind === "table" ? <TableTitle doc={id} /> : kind === "map" ? <MapTitle /> : kind === "entity" ? <EntityTitle doc={id} />
        : kind === "mission" ? <MissionTitle doc={id} />
        : kind === "uicolours" ? <ColoursTab /> : kind === kResearchTree ? <ResearchTab /> : kind === "uimenu" ? <MenuTab doc={id} /> : kind === "uipanel" ? <PanelTab doc={id} /> : kind === kHud ? <HudTab />
        : kind === "script" ? <ScriptTitle doc={id} />
        : kind === "report" ? <ReportTitle id={id.slice(7)} />
        : kind.endsWith("character") ? <CharacterTitle doc={id} />
        : kind.endsWith("animation") ? <AnimationTitle doc={id} />
        : kind === "sky" ? <SkyTitle doc={id} />
        : file ? <FileTitle path={file} />
        : <PageTitle doc={id} />}
      <IconButton className="doc-tab-close" icon={Glyph.Cancel} label={t("Close")} onPointerDown={(e) => e.stopPropagation()} onMouseDown={(e) => e.stopPropagation()}  // (pressed on a tab, dockview switches to it)
        onClick={(e) => {
          e.stopPropagation();
          void requestClose(id);
        }} />
    </div>
  );
}

function PageTitle({ doc }: { doc: string }) {
  useDraftVersion();
  const page = pages[doc.split(":")[0]] ?? pages.start;
  return <><span className="ui-glyph">{glyph(page.glyph)}</span><span className="tab-name">{t(page.label)}{isDirty(doc) && " *"}</span></>;
}
function SkyTitle({ doc }: { doc: string }) {
  useDraftVersion();
  const sky = useSkies().skies?.find((s) => s.id === doc.slice(4));
  return <><span className="ui-glyph">{glyph(Glyph.Planet)}</span><span className="tab-name">{sky ? skyName(sky) : t("Sky")}{isDirty(doc) && " *"}</span></>;
}
function FileTitle({ path }: { path: string }) {
  useDraftVersion();
  return <><FileIcon name={path} directory={false} /><span className="tab-name">{path.split("/").pop()}{isDirty(fileDoc(path)) && " *"}</span></>;
}
const EntityPanel = ({ params }: IDockviewPanelProps<{ id: string }>) => {
  const at = parseEntityDoc(params.id);
  return at && <EntityDocument kind={at.kind} id={at.id} />;
};
const FilePanel = ({ params }: IDockviewPanelProps<{ id: string; file?: FileEntry }>) => {
  const generation = useGeneration();
  const project = useGame().project ?? null;
  const path = params.id.slice(5);
  const file = params.file ?? { name: path.split("/").pop()!, path, size: 0, source: "", owner: "", patches: [] };
  return <FileView key={path} file={file} project={project} generation={generation} />;
};
function MapTitle() {
  useDraftVersion();
  return <><span className="ui-glyph">{glyph(Glyph.Planet)}</span><span className="tab-name">{t("Galaxy map")}{movedClusters().length > 0 && " *"}</span></>;
}
function MenuTab({ doc }: { doc: string }) {
  useDraftVersion();
  return <><span className="ui-glyph">{glyph(Glyph.Window)}</span><span className="tab-name">{menuTitle(doc.slice(7), useMenus().data?.menus)}{isDirty(doc) && " *"}</span></>;
}
function PanelTab({ doc }: { doc: string }) {
  useDraftVersion();
  return <><span className="ui-glyph">{glyph(Glyph.Desktop)}</span><span className="tab-name">{panelTitle(doc.slice(8), usePanels().data?.panels)}{isDirty(doc) && " *"}</span></>;
}
function HudTab() {
  useDraftVersion();
  return <><span className="ui-glyph">{glyph(Glyph.Gauge)}</span><span className="tab-name">{t("HUD in flight")}{isDirty(kHud) && " *"}</span></>;
}
function ColoursTab() {
  useDraftVersion();
  return <><span className="ui-glyph">{glyph(Glyph.Color)}</span><span className="tab-name">{t("Colours")}{isDirty("uicolours") && " *"}</span></>;
}
function ResearchTab() {
  useDraftVersion();
  return <><span className="ui-glyph">{glyph(Glyph.Routes)}</span><span className="tab-name">{t("Research tree")}{isDirty(kResearchTree) && " *"}</span></>;
}
function ReportTitle({ id }: { id: string }) {
  const page = reportPages.find((p) => p.id === id) ?? reportPages[0];
  return <><span className="ui-glyph">{glyph(page.glyph)}</span><span className="tab-name">{t(page.label)}</span></>;
}
const TextsPanel = () => <TextView generation={useGeneration()} />;

const panels: Record<string, FunctionComponent<IDockviewPanelProps<any>>> = {
  start: () => <StartPage />,
  about: () => <AboutPage />,
  settings: () => <SettingsPage />,
  check: () => <CheckPage />,
  report: ({ params }) => <ReportPage id={params.id.slice(7)} />,
  media: () => <MediaPage />,
  gametest: () => <GameTestPage />,
  entity: EntityPanel,
  table: ({ params }) => <CompareView kind={parseTableDoc(params.id) ?? ""} />,
  mission: ({ params }) => <MissionDocument id={parseMissionDoc(params.id) ?? ""} />,
  script: ({ params }) => <ScriptDocument id={params.id.slice(7)} />,
  scripttexts: () => <ScriptTexts />,
  character: ({ params }) => <CharacterDocument id={params.id.slice(10)} />,
  mycharacter: ({ params }) => <MyCharacterDocument id={params.id.slice(12)} />,
  newcharacter: ({ params }) => <ImportDocument id={params.id.slice(13)} />,
  newship: ({ params }) => <ShipImport id={params.id.slice(8)} />,
  newmodule: ({ params }) => <ShipImport kind="module" id={params.id.slice(10)} />,
  newweapon: ({ params }) => <ShipImport kind="weapon" id={params.id.slice(10)} />,
  newcockpit: ({ params }) => <ShipImport kind="cockpit" id={params.id.slice(11)} />,
  newpad: ({ params }) => <ShipImport kind="pad" id={params.id.slice(7)} />,
  newgatemodel: ({ params }) => <ShipImport kind="gatemodel" id={params.id.slice(13)} />,
  gatemodel: ({ params }) => <GateModelPage key={params.id} macro={params.id.slice(10)} />,
  landingpad: ({ params }) => <LandingPadPage key={params.id} macro={params.id.slice(11)} />,
  sky: ({ params }) => <SkyPage key={params.id} id={params.id.slice(4)} />,
  interiors: () => <Interiors />,
  animation: ({ params }) => <AnimationDocument path={params.id.slice(10)} />,
  myanimation: ({ params }) => <MyAnimationDocument id={params.id.slice(12)} />,
  newanimation: ({ params }) => <NewAnimationDocument page={params.id.slice(13)} />,
  facerecorder: ({ params }) => <PageSuspense fallback={null}><FaceRecorder doc={params.id} /></PageSuspense>,
  uicolours: () => <ColoursPage />,
  researchtree: () => <ResearchTree />,
  uipictures: () => <PicturesPage />,
  uimenu: ({ params }) => <MenuPage key={params.id} id={params.id.slice(7)} />,
  uipanel: ({ params }) => <PanelPage key={params.id} id={params.id.slice(8)} />,
  uihud: () => <HudPage />,
  file: FilePanel,
  texts: TextsPanel,
  map: () => <MapView onSave={() => void saveDocument("map")} />,
};
// (a tab is no child of the app: each hears of a new language itself)
export const documentComponents = Object.fromEntries(Object.entries(panels).map(([id, Panel]) => [id, (props: IDockviewPanelProps<any>) => {
  useLanguage();
  return <Boundary><Panel {...props} /></Boundary>;
}]));
export const tabComponents = { document: DocumentTab };
export const activeDocument = () => dockApi()?.activePanel?.id ?? "";
