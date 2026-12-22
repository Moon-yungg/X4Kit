// The document tabs: which page a tab id shows, its title and "*", saving and closing
import type { IDockviewPanelHeaderProps, IDockviewPanelProps } from "dockview-react";
import { useState, type FunctionComponent } from "react";
import { discard, draftsOf, isDirty, parseEntityDoc, parseMissionDoc, parseTableDoc, saveDrafts, useDraft, useDraftVersion } from "../entities/drafts";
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
import { ShipImport } from "../ships/ShipImport";
import { lazy as lazyPage, Suspense as PageSuspense } from "react";
import { saveRecorder } from "../capture/recorderState";
// (the face recorder brings the tracker and its measured table: loaded with its first tab)
const FaceRecorder = lazyPage(() => import("../capture/FaceRecorder").then((m) => ({ default: m.FaceRecorder })));
import { FileIcon } from "../FileIcon";
import type { FileEntry } from "../FileTree";
import { FileView } from "../FileView";
import { gameState, useGame, useGeneration } from "../game";
import { t, useLanguage } from "../i18n";
import { Glyph, glyph } from "../icons";
import { MapView, movedClusters } from "../map/MapView";
import { MissionDocument } from "../missions/MissionDocument";
import { kRewards, useMissions } from "../missions/model";
import { TextView } from "../TextView";
import { Button, cx, Dialog, IconButton, toast, Boundary } from "../ui";
import { AboutPage } from "./AboutPage";
import { CheckPage } from "./CheckPage";
import { SettingsPage } from "./SettingsPage";
import { StartPage } from "./StartPage";
import { askForMod } from "./ModDialogs";
import { closeDocument, dockApi, pinDocument, useWorkbench } from "./workbench";

export const fail = (e: Error) => void toast(e.message, { severity: "danger", duration: 0 });

// saving needs a mod to save into: the first Save asks for one and then goes on
export const saveDocument = (doc: string) => (doc.startsWith("facerecorder:") ? saveRecorder(doc) : saveDocuments(doc === "map" ? movedClusters() : draftsOf(doc)));
export async function saveDocuments(docs: string[]): Promise<boolean> {
  if (!docs.length) return true;
  if (!gameState().project && !(await askForMod())) return false;
  try {
    await saveDrafts(docs);
    toast(t("Saved to your mod"), { severity: "success" });
    return true;
  } catch (e) {
    fail(e as Error);
    return false;
  }
}

let ask: ((doc: string) => void) | null = null;
// what closing a tab would lose: a table's edits that no form of their own holds open
const lost = (doc: string) => (parseTableDoc(doc) === null ? draftsOf(doc) : draftsOf(doc).filter((d) => !dockApi()?.getPanel(d)));
export function requestClose(doc: string) {
  if (lost(doc).length && ask) ask(doc);
  else closeDocument(doc);
}
export function CloseDialog() {
  const [doc, setDoc] = useState("");
  ask = setDoc;
  if (!doc) return null;
  const close = () => {
    lost(doc).forEach(discard);
    closeDocument(doc);
    setDoc("");
  };
  return (
    <Dialog title={t("Save your changes?")} size="narrow" onClose={() => setDoc("")}
      footer={
        <>
          <Button onClick={() => setDoc("")}>{t("Cancel")}</Button>
          <Button variant="danger" onClick={close}>{t("Discard")}</Button>
          <Button variant="primary" onClick={() => void saveDocument(doc).then((ok) => ok && (closeDocument(doc), setDoc("")))}>{t("Save")}</Button>
        </>
      }>
      <p>{t("Without saving, your edits are lost.")}</p>
    </Dialog>
  );
}

function EntityTitle({ doc }: { doc: string }) {
  const at = parseEntityDoc(doc)!;
  const draft = useDraft(doc);
  const { rows } = useEntities(at.kind);
  const name = draft.changes.name?.text ?? rows?.find((r) => r.id === at.id)?.name ?? at.id;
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
  about: { glyph: Glyph.Info, label: "About X4Kit" },
  settings: { glyph: Glyph.Settings, label: "Settings" },
  check: { glyph: Glyph.CheckMark, label: "Check" },
  facerecorder: { glyph: Glyph.Camera, label: "Face recorder" },
  newship: { glyph: Glyph.Ship, label: "Import a ship" },
};

export function DocumentTab(props: IDockviewPanelHeaderProps) {
  useLanguage();
  const id = props.api.id;
  const { preview } = useWorkbench();
  const kind = id.split(":")[0];
  const file = kind === "file" ? id.slice(5) : "";
  return (
    <div className={cx("doc-tab", preview === id && "doc-tab-preview")} title={file || undefined} onDoubleClick={() => pinDocument(id)}
      onAuxClick={(e) => e.button === 1 && requestClose(id)}>
      {kind === "table" ? <TableTitle doc={id} /> : kind === "map" ? <MapTitle /> : kind === "entity" ? <EntityTitle doc={id} />
        : kind === "mission" ? <MissionTitle doc={id} />
        : kind.endsWith("character") ? <CharacterTitle doc={id} />
        : kind.endsWith("animation") ? <AnimationTitle doc={id} />
        : file ? <><FileIcon name={file} directory={false} /><span className="tab-name">{file.split("/").pop()}</span></>
        : <><span className="ui-glyph">{glyph((pages[kind] ?? pages.start).glyph)}</span><span className="tab-name">{t((pages[kind] ?? pages.start).label)}</span></>}
      <IconButton className="doc-tab-close" icon={Glyph.Cancel} label={t("Close")} onMouseDown={(e) => e.stopPropagation()}
        onClick={(e) => {
          e.stopPropagation();
          requestClose(id);
        }} />
    </div>
  );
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
  return <FileView file={file} project={project} generation={generation} onNotice={(n) => toast(n.text, { severity: n.error ? "danger" : "success" })} />;
};
function MapTitle() {
  useDraftVersion();
  return <><span className="ui-glyph">{glyph(Glyph.Planet)}</span><span className="tab-name">{t("Galaxy map")}{movedClusters().length > 0 && " *"}</span></>;
}
const TextsPanel = () => <TextView generation={useGeneration()} />;

const panels: Record<string, FunctionComponent<IDockviewPanelProps<any>>> = {
  start: () => <StartPage />,
  about: () => <AboutPage />,
  settings: () => <SettingsPage />,
  check: () => <CheckPage />,
  entity: EntityPanel,
  table: ({ params }) => <CompareView kind={parseTableDoc(params.id) ?? ""} />,
  mission: ({ params }) => <MissionDocument id={parseMissionDoc(params.id) ?? ""} />,
  character: ({ params }) => <CharacterDocument id={params.id.slice(10)} />,
  mycharacter: ({ params }) => <MyCharacterDocument id={params.id.slice(12)} />,
  newcharacter: ({ params }) => <ImportDocument id={params.id.slice(13)} />,
  newship: ({ params }) => <ShipImport id={params.id.slice(8)} />,
  animation: ({ params }) => <AnimationDocument path={params.id.slice(10)} />,
  myanimation: ({ params }) => <MyAnimationDocument id={params.id.slice(12)} />,
  newanimation: ({ params }) => <NewAnimationDocument page={params.id.slice(13)} />,
  facerecorder: ({ params }) => <PageSuspense fallback={null}><FaceRecorder doc={params.id} /></PageSuspense>,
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
