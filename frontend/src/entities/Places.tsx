// What the game puts at a station module or in a sector and keeps in files of its own: lockboxes (findplace) and the points for scanning,
// hacking and docking (targetpoint). They are edited on that page, each as a draft of its own that is saved along with it; rings show them on the model
import { lazy, Suspense, useEffect, useMemo, useState } from "react";
import { request } from "../bridge";
import { gameLanguage } from "../game";
import { t } from "../i18n";
import { Glyph } from "../icons";
import type { Mark } from "../modelScene";
import { fail } from "../shell/documents";
import { openDocument, pinDocument } from "../shell/workbench";
import { Button, IconButton, Section, SelectField, Skeleton } from "../ui";
import { askForMod } from "../shell/ModDialogs";
import { gameState } from "../game";
import { currentValue, entityDoc, justSaved, pageHolds, setField, useDraft } from "./drafts";
import { useEntity } from "./EntityDocument";
import { kindById, useEntities, type Row, type Value } from "./model";
import { splitTags } from "./tags";
import { RowsWidget } from "./widgets";

const ModelView = lazy(() => import("../ModelView"));

const kRows: Record<string, string> = { findplace: "places", targetpoint: "points" };  // the field with the places
const metres = (r: Row, key: string) => Number(r[key]?.text) || 0;
// (finds by their number, points by a letter, as the lists tell them: entities.css)
export const marksOf = (kind: string, rows: readonly Row[] | undefined): Mark[] => (rows ?? []).map((r, i) =>
  ({ name: kind + i, at: [metres(r, "x"), metres(r, "y"), metres(r, "z")], label: kind === "targetpoint" ? String.fromCharCode(65 + (i % 26)) : r.id?.text || String(i + 1) }));
// of the page of one of them itself; null: another kind
export const placesIn = (kind: string, value: (key: string) => Value): Row[] | undefined => (kRows[kind] ? value(kRows[kind]).rows ?? [] : undefined);

function Places({ page, kind: kindId, id, note, onMarks }: { page: string; kind: string; id: string; note?: string; onMarks: (of: string, marks: Mark[]) => void }) {
  const { entity } = useEntity(kindId, id), kind = kindById(kindId), own = entityDoc(kindId, id), draft = useDraft(own);
  useEffect(() => pageHolds(page, own), [page, own]);
  const key = kRows[kindId], section = kind?.sections.find((s) => s.fields.some((f) => f.key === key));
  const value = useMemo(() => entity && currentValue({ ...entity, values: { ...entity.values, ...justSaved(own) } }, draft, key), [entity, draft, own, key]);
  useEffect(() => {
    onMarks(own, marksOf(kindId, value?.rows));
    return () => onMarks(own, []);
  }, [own, kindId, value, onMarks]);
  if (!entity || !section || !value) return <Skeleton />;
  const tags = entity.values.tags?.text;
  return (
    <Section title={<>{kindId === "findplace" ? t("Places of finds") : t("Points on a model")}{tags && <span className="entity-id"> {tags}</span>}</>}
      actions={<IconButton icon={Glyph.Open} label={t("Open %1", entity.summary.name)} onClick={() => openDocument(own)} />} className="entity-section entity-section-wide">
      {note && <p className="form-note">{note}</p>}
      <div data-places={own} className={kindId === "targetpoint" ? "places-lettered" : undefined}>
        <RowsWidget section={{ ...section, fields: section.fields.filter((f) => f.key === key).map((f) => (note ? { ...f, help: undefined } : f)) }} value={() => value} game={() => entity.game[key]} dirty={() => key in draft.changes}
          onChange={(_, v) => (pinDocument(page), setField(own, key, v, entity.values[key]))} onChanges={() => {}} />
      </div>
    </Section>
  );
}

export function ModulePlaces({ page, macro, sector, onMarks }: { page: string; macro: string; sector?: boolean; onMarks: (of: string, marks: Mark[]) => void }) {
  const finds = useEntities("findplace").rows, points = useEntities("targetpoint").rows, [busy, setBusy] = useState(false);
  const here = (rows: typeof finds) => (rows ?? []).filter((r) => r.macro?.toLowerCase() === macro.toLowerCase());
  const add = async () => {
    if (!gameState().project && !(await askForMod())) return;
    setBusy(true);
    await request("entity.create", { kind: "findplace", newId: macro, name: macro, lang: gameLanguage() }).catch((e: Error) => fail(e));
    setBusy(false);
  };
  if (!finds || !points) return null;
  // (docs/ENTITIES.md: of a station's places the game draws one, a sector's it fills all)
  const note = sector ? t("Everything in this list lies at its place.") : t("A station gets one lockbox at most, at one of its modules' places. How likely it is stands under Finds in space.");
  return (
    <>
      {here(finds).map((r) => <Places key={r.id} page={page} kind="findplace" id={r.id} note={note} onMarks={onMarks} />)}
      {!here(finds).length && (
        <Section title={t("Places of finds")} className="entity-section entity-section-wide">
          <p className="form-note">{sector ? t("Nothing lies at a fixed place in this sector.") : t("No lockboxes lie at this module.")}</p>
          <Button icon={Glyph.Add} variant="quiet" data-add-finds disabled={busy} onClick={() => void add()}>{t("Add a place")}</Button>
        </Section>
      )}
      {here(points).map((r) => <Places key={r.id} page={page} kind="targetpoint" id={r.id} onMarks={onMarks} />)}
    </>
  );
}

// The models a selection draws from, one at a time
function Models({ macros }: { macros: string[] }) {
  const all = useMemo(() => [...new Set(macros)], [macros]), [chosen, setChosen] = useState("");
  const shown = all.includes(chosen) ? chosen : all[0];
  if (!shown) return null;
  return (
    <Section title={t("3D model")} className="entity-section entity-section-wide">
      {all.length > 1 && <div className="models-choice"><SelectField value={shown} ariaLabel={t("Model")} onChange={setChosen} options={all.map((m) => ({ value: m, label: m.replace(/_macro$/, "") }))} /></div>}
      <div className="entity-model"><Suspense fallback={<Skeleton />}><ModelView name={shown} panel={false} inside={/^(room|corridor)_/.test(shown)} /></Suspense></div>
    </Section>
  );
}
const drawn = (kind: string, value: (key: string) => Value | undefined) => (value(kind === "roomgroup" ? "rooms" : "things")?.rows ?? []).flatMap((r) => splitTags(r.macro?.text ?? ""));
const groupOf: Record<string, string> = { room: "roomgroup", prop: "propgroup" };

// a selection of rooms or furnishings, and what is drawn from one
export const isDrawn = (kind: string) => kind in groupOf || Object.values(groupOf).includes(kind);
export function DrawnModels({ kind, value }: { kind: string; value: (key: string) => Value }) {
  const from = groupOf[kind], group = from ? value("group").text : "";
  const { entity } = useEntity(from ?? "", group), draft = useDraft(entityDoc(from ?? "", group));
  const key = (from ?? kind) === "roomgroup" ? "rooms" : "things";
  const rows = from ? entity && currentValue(entity, draft, key) : value(key);
  const macros = useMemo(() => drawn(from ?? kind, () => rows ?? undefined), [from, kind, rows]);
  return <Models macros={macros} />;
}
