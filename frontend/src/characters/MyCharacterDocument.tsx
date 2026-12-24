// An imported character: its look, its name, where it appears; read again from its file, or out of the mod
import { lazy, Suspense, useEffect, useState } from "react";
import { openInBlender } from "../blender";
import { request } from "../bridge";
import { discard, endStep, forgetSaved, isDirty, justSaved, myCharacterDoc, redo, setField, undo, useDraft, useSaving } from "../entities/drafts";
import { textValue, type Value } from "../entities/model";
import { gameLanguage, useGame, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { shortcutText } from "../shell/commands";
import { fail, saveDocument } from "../shell/documents";
import { untilReloaded } from "../shell/reload";
import { closeDocument, openDocument, pinDocument } from "../shell/workbench";
import { Banner, Button, cx, Dialog, ErrorState, IconButton, Section, Skeleton, Switch, TextField, toast, Toolbar, ToolbarSpacer } from "../ui";
import { CharacterChips, GroupChips } from "./CharacterPickers";
import { ImportProgress } from "./ImportProgress";
import { startImport } from "./importState";
import { characterHint, characterName, idsOf, justMade, listValue, notesOf, say, useCharacter, useCharacters, type Message, type MyCharacter } from "./model";
import { LookView, PartsEditor } from "./PartsEditor";
import { lookOf, lookValue, shownRefs } from "./parts";
import { Cards } from "../entities/Cards";
import "./characters.css";

const ModelView = lazy(() => import("../ModelView"));

const valuesOf = (c: MyCharacter): Record<string, Value> => ({
  title: textValue(c.title), randomName: textValue(c.randomName ? "1" : "0"), replace: listValue(c.replace), groups: listValue(c.groups), look: lookValue(c.look),
});

export function MyCharacterDocument({ id }: { id: string }) {
  const doc = myCharacterDoc(id);
  const { data, error } = useCharacters();
  const generation = useGeneration();
  const game = useGame();
  const draft = useDraft(doc), saving = useSaving();
  const c = data?.mine.find((m) => m.id === id);
  const like = useCharacter(c?.like);
  const [busy, setBusy] = useState(false);
  const [asking, setAsking] = useState(false);
  const [shown, setShown] = useState<Record<string, string>>({});
  const [notes, setNotes] = useState<Message[]>(notesOf.get(id) ?? []);
  useEffect(() => {
    forgetSaved(doc);
  }, [doc, data]);
  useEffect(() => {
    if (c) justMade.delete(id);
  }, [c, id]);
  useEffect(() => setNotes(notesOf.get(id) ?? []), [id, generation]);

  if (error && !data) return <ErrorState title={t("This could not be opened")} error={error} />;
  if (!data) return <Skeleton />;
  if (!c && justMade.has(id)) return <Skeleton />;
  if (!c) return <ErrorState title={t("%1 is not in your mod", id)} error={game.project ? t("It may have been removed.") : t("No mod is open")} />;

  const saved: Record<string, Value> = { ...valuesOf(c), ...justSaved(doc) };
  const value = (key: string) => draft.changes[key] ?? saved[key];
  const change = (key: string, v: Value) => {
    pinDocument(doc);
    setField(doc, key, v, saved[key]);
  };
  const dirty = isDirty(doc);
  const title = value("title").text || id;
  const random = value("randomName").text !== "0";
  const look = lookOf(value("look"));
  const nowhere = !idsOf(value("replace")).length && !idsOf(value("groups")).length;
  const read = async () => {
    setBusy(true);
    try {
      const r = await request<{ notes: Message[]; lost: number }>("character.reimport", { id, lang: gameLanguage() });
      notesOf.set(id, r.notes);
      setNotes(r.notes);
      if (r.lost) toast(t("Some bones of the changed model match nothing. Look at them under \u201CChange model or bones\u201D."), { severity: "warning", duration: 0 });
      else toast(t("%1 was read again", title), { severity: "success" });
    } catch (e) {
      fail(e as Error);
    }
    setBusy(false);
  };
  const remove = async () => {
    setAsking(false);
    setBusy(true);
    try {
      await untilReloaded(doc, () => request("character.remove", { id }));
      discard(doc);
      notesOf.delete(id);
      closeDocument(doc);
      toast(t("%1 was removed from your mod", title), { severity: "success" });
    } catch (e) {
      fail(e as Error);
      setBusy(false);
    }
  };
  const row = (key: string) => cx("form-row", key in draft.changes && "form-row-dirty");
  return (
    <div className="entity-page" onBlur={() => endStep(doc)}>
      <Toolbar label={title} className="entity-toolbar">
        <Button icon={Glyph.Save} variant={dirty ? "primary" : "default"} disabled={!dirty || busy || saving} title={shortcutText("Ctrl+S")} onClick={() => void saveDocument(doc)}>{t("Save")}</Button>
        <Button icon={Glyph.Discard} variant="quiet" disabled={!dirty || saving} onClick={() => discard(doc)}>{t("Discard")}</Button>
        <IconButton icon={Glyph.Undo} label={t("Undo")} disabled={!draft.past.length} onClick={() => undo(doc)} />
        <IconButton icon={Glyph.Redo} label={t("Redo")} disabled={!draft.future.length} onClick={() => redo(doc)} />
        <ToolbarSpacer />
        {!c.variant && <Button icon={Glyph.Refresh} variant="quiet" disabled={busy || dirty || c.state === "missing" || c.state === "unknown"} title={c.source} onClick={() => void read()}>{t("Read the model again")}</Button>}
        {!c.variant && <Button icon={Glyph.Cube} variant="quiet" disabled={busy || dirty || c.state === "missing" || c.state === "unknown"} title={t("Every save there shows here at once")} onClick={() => void openInBlender(c.source).catch(fail)}>{t("Open in Blender")}</Button>}
        {!c.variant && <Button icon={Glyph.PersonEdit} variant="quiet" disabled={busy || dirty}
          onClick={() => {
            startImport(c);
            openDocument("newcharacter:" + id);
          }}>{t("Change model or bones")}</Button>}
        <Button icon={Glyph.Delete} variant="quiet" disabled={busy} onClick={() => setAsking(true)}>{t("Remove from mod")}</Button>
      </Toolbar>
      {busy && <ImportProgress />}
      <div className="entity-scroll">
        <header className="entity-head">
          <span className="entity-icon entity-icon-large character-icon"><span className="ui-glyph" aria-hidden="true">{glyph(Glyph.People)}</span></span>
          <div className="entity-title">
            <h1>{title}</h1>
            <div className="entity-sub">
              <span>{like ? characterHint(like) : t("NPC")}</span>
              <span className="badge badge-added">{t("New in your mod")}</span>
              <span className="entity-id">{id}</span>
            </div>
          </div>
        </header>
        {c.state === "changed" && !busy && (
          <Banner className="character-banner" action={{ label: t("Read the model again"), onClick: () => void read() }}>{t("The model file has changed since the import.")}</Banner>
        )}
        {c.state === "missing" && <Banner className="character-banner" severity="warning">{t("The model file is not where it was: %1. The NPC in your mod is complete without it.", c.source)}</Banner>}
        {c.state === "unknown" && !c.variant && <Banner className="character-banner">{t("X4Kit does not know which file this came from. Choose it under \u201CChange model or bones\u201D.")}</Banner>}
        {notes.length > 0 && (
          <Banner className="character-banner" onDismiss={() => {
            notesOf.delete(id);
            setNotes([]);
          }}>
            {t("Good to know about this model:")}
            <ul className="character-notes">{notes.map((n, i) => <li key={i}>{say(n)}</li>)}</ul>
          </Banner>
        )}
        <Cards>
          <Section title={t("3D model")} className="entity-section entity-section-wide">
            <div className="character-model"><Suspense fallback={<Skeleton />}>{c.variant && (draft.changes.look || Object.keys(shown).length) ? <LookView refs={shownRefs(look, shown)} /> : <ModelView name={c.macro} generation={generation} panel={false} />}</Suspense></div>
          </Section>
          <Section title={t("General")} className="entity-section">
            <div className={row("title")}><span className="form-label">{t("Name")}</span><div className="form-control">
              <TextField value={value("title").text} onChange={(v) => change("title", textValue(v))} ariaLabel={t("Name")} />
            </div></div>
            {!value("title").text.trim() && <p className="form-note" role="status">{t("Without a name it is called %1.", id)}</p>}
            <div className={row("randomName")}><span className="form-label">{t("In the game")}</span><div className="form-control">
              <Switch checked={random} onChange={(on) => change("randomName", textValue(on ? "1" : "0"))} label={random ? t("Everyone gets a random name") : t("Everyone is called %1", title)} />
            </div></div>
            <div className="form-row"><span className="form-label">{t("Moves like")}</span><div className="form-control">{like ? `${characterName(like)} (${characterHint(like)})` : c.like || "\u2013"}</div></div>
            {c.triangles > 0 && <div className="form-row"><span className="form-label">{t("Triangles")}</span><div className="form-control">{c.triangles.toLocaleString(document.documentElement.lang || undefined)}{c.levels.length > 0 && <span className="form-note">{t("further away: %1", c.levels.map((n) => n.toLocaleString(document.documentElement.lang || undefined)).join(", "))}</span>}</div></div>}
            {c.source && <div className="form-row"><span className="form-label">{t("Made from")}</span><div className="form-control character-file" title={c.source}>{c.source.replace(/\\/g, "/").split("/").pop()}</div></div>}
          </Section>
          {c.variant && (
            <Section title={t("Made of")} className="entity-section">
              <div className={cx("character-place", "look" in draft.changes && "form-row-dirty")}>
                <PartsEditor id={c.macro} look={look} shown={shown} onChange={(next) => change("look", lookValue(next))} onShow={(slot, ref) => setShown((s) => ({ ...s, [slot]: ref }))} />
              </div>
            </Section>
          )}
          <Section title={t("Where it appears")} className="entity-section" hint={nowhere ? (c.variant ? t("Nobody in the game looks like this yet: let it join a group.") : t("Nobody in the game looks like this yet: let it join a group or replace somebody.")) : undefined}>
            <div className={cx("character-place", "groups" in draft.changes && "form-row-dirty")}>
              <div className="character-slot-name">{t("Joins these groups")}</div>
              <GroupChips ids={idsOf(value("groups"))} onChange={(ids) => change("groups", listValue(ids))} />
            </div>
            {!c.variant && <div className={cx("character-place", "replace" in draft.changes && "form-row-dirty")}>
              <div className="character-slot-name">{t("Replaces these NPCs")}</div>
              <CharacterChips ids={idsOf(value("replace"))} filter={(x) => (c.bodyOnly ? !!x.torso : !!x.models)} onChange={(ids) => change("replace", listValue(ids))} />
            </div>}
          </Section>
        </Cards>
      </div>
      {asking && (
        <Dialog title={t("Remove %1?", title)} role="alertdialog" size="narrow" onClose={() => setAsking(false)}
          footer={<><Button onClick={() => setAsking(false)}>{t("Cancel")}</Button><Button variant="danger" onClick={() => void remove()}>{t("Remove from mod")}</Button></>}>
          <p>{c.variant ? t("It and every place it appears in go out of your mod. The original stays as it is.") : t("Its model, its textures and every place it appears in go out of your mod, and replaced NPCs look as before. Your own model file stays.")}</p>
        </Dialog>
      )}
    </div>
  );
}
