// One NPC of the game: its look in 3D, the parts it is made of, and the groups the game picks it from
import { lazy, Suspense, useEffect, useMemo, useState } from "react";
import { request } from "../bridge";
import { characterDoc, discard, forgetSaved, isDirty, justSaved, myCharacterDoc, redo, setField, undo, useDraft, useSaving } from "../entities/drafts";
import { useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { pickFolder } from "../project";
import { shortcutText } from "../shell/commands";
import { fail, saveDocument } from "../shell/documents";
import { openDocument, pinDocument } from "../shell/workbench";
import { Banner, Button, cx, ErrorState, IconButton, Section, Skeleton, toast, Toolbar, ToolbarSpacer } from "../ui";
import { GroupChips } from "./CharacterPickers";
import { DuplicateNpc } from "./DuplicateNpc";
import { startImport } from "./importState";
import { characterHint, characterName, idsOf, listValue, useCharacters, type Group } from "./model";
import { LookView, PartsEditor } from "./PartsEditor";
import { isNothing, lookOf, lookValue, modelPath, shownRefs, type Look } from "./parts";
import { openRecorder } from "../capture/recorderState";
import { Cards } from "../entities/Cards";
import { UsedInScripts } from "../scripts/UsedInScripts";
import "./characters.css";

const ModelView = lazy(() => import("../ModelView"));

interface Details {
  id: string;
  base: string;
  look: Look;
}

// the groups that hold these groups, all the way up
function groupsAbove(groups: Group[], ids: string[]): Group[] {
  const out = new Map<string, Group>();
  const add = (id: string) => {
    for (const g of groups)
      if (g.groups.includes(id) && !out.has(g.id)) {
        out.set(g.id, g);
        add(g.id);
      }
  };
  ids.forEach(add);
  // (those for men or women only lead to one of the same name for everyone)
  return [...out.values()].filter((g) => !g.words.includes("male") && !g.words.includes("female"));
}

export function CharacterDocument({ id }: { id: string }) {
  const doc = characterDoc(id);
  const generation = useGeneration();
  const { data, error } = useCharacters();
  const [details, setDetails] = useState<Details | null>(null);
  const [shown, setShown] = useState<Record<string, string>>({});  // which of a slot's models is looked at
  const [part, setPart] = useState("");  // the one chosen last: what Export saves
  const [copying, setCopying] = useState(false);
  const [exporting, setExporting] = useState(false);
  const draft = useDraft(doc), saving = useSaving();
  useEffect(() => {
    let live = true;
    request<Details | null>("character.get", { id }).then((d) => live && setDetails(d), fail);
    return () => {
      live = false;
    };
  }, [id, generation]);
  useEffect(() => {
    forgetSaved(doc);
  }, [doc, data]);
  const groups = useMemo(() => (data?.groups ?? []).filter((g) => g.members.includes(id)).map((g) => g.id), [data, id]);

  if (error && !data) return <ErrorState title={t("This could not be opened")} error={error} />;
  if (!data) return <Skeleton />;
  const c = data.characters.find((x) => x.id === id);
  if (!c) return <ErrorState title={t("%1 is not in the game any more", id)} error={t("It may belong to an extension that is switched off.")} />;
  const name = characterName(c);
  const saved = justSaved(doc)?.groups ?? listValue(groups);
  const now = idsOf(draft.changes.groups ?? saved);
  const savedLook = justSaved(doc)?.look ?? lookValue(details?.look ?? []);
  const look = lookOf(draft.changes.look ?? savedLook);
  const dirty = isDirty(doc);
  const wears = data.mine.find((m) => m.id === c.wears);
  const save = async () => {
    const folder = await pickFolder(t("Where should the model go?"));
    if (!folder) return;
    setExporting(true);
    try {
      const r = await request<{ file: string }>("character.export", { id: part ? modelPath(part) : id, folder });
      toast(t("Saved as %1. Open it in Blender with File, Import, glTF.", r.file), { severity: "success", duration: 0 });
    } catch (e) {
      fail(e as Error);
    }
    setExporting(false);
  };
  return (
    <div className="entity-page">
      <Toolbar label={name} className="entity-toolbar">
        <Button icon={Glyph.Save} variant={dirty ? "primary" : "default"} disabled={!dirty || saving} title={shortcutText("Ctrl+S")} onClick={() => void saveDocument(doc)}>{t("Save")}</Button>
        <Button icon={Glyph.Discard} variant="quiet" disabled={!dirty || saving} onClick={() => discard(doc)}>{t("Discard")}</Button>
        <IconButton icon={Glyph.Undo} label={t("Undo")} disabled={!draft.past.length} onClick={() => undo(doc)} />
        <IconButton icon={Glyph.Redo} label={t("Redo")} disabled={!draft.future.length} onClick={() => redo(doc)} />
        <ToolbarSpacer />
        <Button icon={Glyph.Export} variant="quiet" disabled={exporting || !c.models} title={t("Saves a .glb with skeleton, weights and textures for Blender and other 3D programs")}
          onClick={() => void save()}>{part ? t("Export this part") : t("Export the body")}</Button>
        <Button icon={Glyph.Duplicate} variant="quiet" disabled={!look.length || !!wears} title={t("Makes an NPC of your own that you can change, and leaves this one as it is")}
          onClick={() => setCopying(true)}>{t("Duplicate")}</Button>
        <Button icon={Glyph.PersonAdd} variant="quiet" disabled={!c.models || !!wears} title={t("Import a model of your own on this NPC's skeleton, with its animations")}
          onClick={() => {
            startImport({ like: id });
            openDocument("newcharacter:new");
          }}>{t("Use as a base")}</Button>
        <Button icon={Glyph.Camera} variant="quiet" disabled={!c.models} title={t("Faces for spoken lines and animations, from the webcam or a video")} onClick={() => openRecorder({ npc: id })}>{t("Record a face")}</Button>
      </Toolbar>
      <div className="entity-scroll">
        <header className="entity-head">
          <span className="entity-icon entity-icon-large character-icon"><span className="ui-glyph" aria-hidden="true">{glyph(Glyph.People)}</span></span>
          <div className="entity-title">
            <h1>{name}</h1>
            <div className="entity-sub">
              <span>{characterHint(c)}</span>
              {wears && <span className="badge badge-changed">{t("Changed by your mod")}</span>}
              <span className="entity-id">{id}</span>
            </div>
          </div>
        </header>
        {!c.name && <p className="character-lead">{t("In the game, everyone with this look gets a random name.")}</p>}
        {wears && (
          <Banner className="character-banner" action={{ label: t("Open"), onClick: () => openDocument(myCharacterDoc(wears.id)) }}>{t("Looks like %1 in your mod.", wears.title)}</Banner>
        )}
        <Cards>
          <Section title={t("3D model")} className="entity-section entity-section-wide">
            {c.models
              ? <div className="character-model"><Suspense fallback={<Skeleton />}>{draft.changes.look || Object.keys(shown).length ? <LookView refs={shownRefs(look, shown)} /> : <ModelView name={id} generation={generation} panel={false} />}</Suspense></div>
              : <p className="empty-part">{t("The game shows nobody here: this one is only heard.")}</p>}
          </Section>
          <Section title={t("Made of")} className="entity-section" actions={Object.keys(shown).length > 0 && (
            <Button variant="quiet" onClick={() => {
              setShown({});
              setPart("");
            }}>{t("As the game shows it")}</Button>
          )}>
            {!details ? <Skeleton /> : !look.length ? <p className="empty-part">{t("No models of its own.")}</p> : (
              <div className={cx("character-place", "look" in draft.changes && "form-row-dirty")}>
                <PartsEditor id={id} look={look} shown={shown} onChange={wears ? undefined : (next) => {
                  pinDocument(doc);
                  setField(doc, "look", lookValue(next), savedLook);
                }} onShow={(slot, ref) => {
                  setShown((s) => ({ ...s, [slot]: ref }));
                  setPart(isNothing(ref) ? "" : ref);
                }} />
              </div>
            )}
          </Section>
          <Section title={t("Where it appears")} className="entity-section" hint={t("Whenever the game needs someone of a group, it picks one of its looks at random.")}>
            <div className={cx("character-place", "groups" in draft.changes && "form-row-dirty")}>
              <GroupChips ids={now} inherited={groupsAbove(data.groups, now)} onChange={(ids) => {
                pinDocument(doc);
                setField(doc, "groups", listValue(ids), saved);
              }} />
            </div>
          </Section>
          <UsedInScripts kind="character" id={id} />
        </Cards>
      </div>
      {copying && <DuplicateNpc like={id} name={name} look={look} onClose={() => setCopying(false)} />}
    </div>
  );
}
