// A sky's page: what it is made of, the 3D view, and what is chosen in it. An own one is changed as it is; one of the
// game by patches, for all clusters that show it. Moves and looks wait for Save; what is added is written at once, as it brings files (docs/SKIES.md)
import { lazy, Suspense, useCallback, useEffect, useMemo, useRef, useState } from "react";
import { anglesOf, inverse, rotationOf, times, type Angles, type Quat } from "../angles";
import { request } from "../bridge";
import { discard, forgetSaved, isDirty, justSaved, redo, registerSaver, setFields, undo, useDraft, useSaving } from "../entities/drafts";
import { PatchDialog } from "../entities/EntityDocument";
import { gameLanguage, gameState, useGeneration } from "../game";
import { t } from "../i18n";
import { glyph, Glyph } from "../icons";
import { fail, saveDocument } from "../shell/documents";
import { askForMod } from "../shell/ModDialogs";
import { askRemoval } from "../shell/questions";
import { reading, untilReloaded, useWorking } from "../shell/reload";
import { closeDocument } from "../shell/workbench";
import { Button, Checkbox, ColorField, cx, EmptyState, ErrorState, IconButton, NumberField, SidePane, Skeleton, Slider, TextField, toast, Toolbar, ToolbarSpacer, ValueButton, plainText } from "../ui";
import { around, changeOf, editKeys, editsOf, membersOf, placeNow, together, toSave, withThose, type Place, type Sky, type SkyLight, type V3 } from "./model";
import { groupKind, groupName, groupsOf, kindGlyph, kindName } from "./names";
import { AddToSky, NewSkyDialog, pickPicture, UseSky } from "./SkyDialogs";
import type { Choice, Moved, SkyScene } from "./skyScene";
import type { Look } from "./skyMaterials";
import { namesake, skyDoc, skyName } from "./Skies";
import type { SkyShape } from "./SkyView";
import "./sky.css";

const SkyView = lazy(() => import("./SkyView"));
const tidy = (v: number, digits = 3) => Number(v.toFixed(digits));

registerSaver("sky", (doc, changes) => request("sky.save", { id: doc.slice(skyDoc("").length), changes: toSave(editsOf(changes)) }));

function Row({ label, title, dirty, children }: { label: string; title?: string; dirty?: boolean; children: React.ReactNode }) {
  return <div className={cx("form-row", dirty && "form-row-dirty")}><span className={cx("form-label", title && "form-label-help")} title={title}>{label}</span><div className="form-control">{children}</div></div>;
}

export function SkyPage({ id }: { id: string }) {
  const doc = skyDoc(id), generation = useGeneration(), draft = useDraft(doc), saving = useSaving(), working = useWorking(doc);
  const [sky, setSky] = useState<Sky | null>(null);
  const [shape, setShape] = useState<SkyShape | null>(null);
  const [error, setError] = useState("");
  const [choice, setChoice] = useState<Choice>(null);
  const [inside, setInside] = useState(true);
  const [dialog, setDialog] = useState<"" | "add" | "copy" | "use" | "patch">("");
  const scene = useRef<SkyScene | null>(null);
  useEffect(() => {
    let on = true;
    const read = async () => {
      const s = await request<Sky>("sky.read", { id, lang: gameLanguage() });
      s.title = plainText(s.title);
      s.of = s.of.map((c) => ({ ...c, name: plainText(c.name) }));
      s.clusters = s.clusters.map((c) => ({ ...c, name: plainText(c.name) }));
      const { readShape } = await import("./SkyView");
      const next = await readShape(s);
      if (on) forgetSaved(doc), setSky(s), setShape(next), setError("");
    };
    reading(doc, read()).catch((e: Error) => on && setError(e.message));
    return () => {
      on = false;
    };
  }, [id, doc, generation]);

  const after = justSaved(doc);
  const edits = useMemo(() => editsOf({ ...after, ...draft.changes }), [after, draft.changes]);
  const put = useCallback((changes: [string, unknown][], join = false) => setFields(doc, changes.map(([key, value]) => {
    const c = changeOf(key, value, key === editKeys.title ? sky?.title : undefined);
    return { ...c, saved: after?.[key] ?? c.saved };
  }), join), [doc, after, sky?.title]);

  const unsaved = useMemo(() => (Object.keys(draft.changes).length ? toSave(editsOf(draft.changes)) : {}), [draft.changes]);
  const closeDialog = useCallback(() => setDialog(""), []);
  const parts = useMemo(() => sky?.parts ?? [], [sky]);
  const groups = useMemo(() => groupsOf(parts).filter((g) => membersOf(parts, g).some((p) => !edits.removed.has(p.id))), [parts, edits]);
  const suns = sky?.lights.filter((l) => l.sun) ?? [], dark = sky?.lights.find((l) => !l.sun);
  const lightNow = (l: SkyLight) => edits.lights[l.name] ?? l;
  const own = !!sky?.own;
  const group = choice && "group" in choice && groups.includes(choice.group) ? choice.group : "";
  const members = useMemo(() => (group ? membersOf(parts, group).filter((p) => !edits.removed.has(p.id)) : []), [parts, group, edits]);
  const first = members.find((p) => p.id === group) ?? members[0];
  const light = choice && "light" in choice ? sky?.lights.find((l) => l.name === choice.light) : undefined;
  const shown = useMemo<Choice>(() => (group ? { group } : light ? { light: light.name } : null), [group, light]);

  // all of the choice, and what hangs on it, moved about the place the grips stand at
  const movedBy = (m: Moved): { places: Record<string, Place>; light?: SkyLight } => {
    if (light) {
      const l = lightNow(light);
      return { places: {}, light: { ...l, at: [l.at[0] + m.by[0], l.at[1] + m.by[1], l.at[2] + m.by[2]] } };
    }
    const about = scene.current?.grabbed() ?? placeNow(parts, edits.places, first!).at;
    return { places: together(parts, edits.places, withThose(parts, members.map((p) => p.id)), about, m.by, m.turn, 1) };
  };
  const onMoved = (m: Moved) => {
    const to = movedBy(m);
    put(to.light ? [[editKeys.light(to.light.name), to.light]] : Object.entries(to.places).map(([p, place]) => [editKeys.place(p), place]));
  };

  if (error && !sky) return <ErrorState title={t("The sky could not be read")} error={error} />;
  if (!sky || !shape) return <Skeleton />;
  const title = own ? edits.title ?? sky.title : skyName(sky);
  const rest = saving || working;

  const now = first && placeNow(parts, edits.places, first), far = !!first && around(first);
  const moveTo = (at: V3, turn: Quat, scale: number) => {
    const by: V3 = [at[0] - now!.at[0], at[1] - now!.at[1], at[2] - now!.at[2]];
    const to = together(parts, edits.places, withThose(parts, members.map((p) => p.id)), now!.at, by, times(turn, inverse(now!.turn)), scale / now!.scale);
    put(Object.entries(to).map(([p, place]) => [editKeys.place(p), place]));
  };
  const angles = now ? anglesOf(now.turn) : ([0, 0, 0] as Angles);
  // looks: of the globe itself, or of its air
  const lookRows = members.map((p) => ({ part: p, look: { ...p.look, ...edits.looks[p.id] } as Look }));
  const setLook = (partId: string, change: Look) => put([[editKeys.look(partId), { ...edits.looks[partId], ...change }]]);

  const remove = () => {
    const gone = [...withThose(parts, members.map((p) => p.id))];
    put(gone.map((p) => [editKeys.removed(p), "1"]));
    setChoice(null);
  };
  const removeSky = async () => {
    if (own && !(await askRemoval(title))) return;
    try {
      await untilReloaded(doc, () => request("sky.remove", { id }));
      discard(doc);
      if (own) closeDocument(doc);
      toast(own ? t("%1 was removed from your mod", title) : t("%1 is back to the game's own", title), { severity: "success" });
    } catch (e) {
      fail(e as Error);
    }
  };
  const newPicture = async (part: string) => {
    const file = await pickPicture();
    if (file) put([[editKeys.picture(part), file]]);
  };
  const setLight = (l: SkyLight, change: Partial<SkyLight>) => put([[editKeys.light(l.name), { ...lightNow(l), ...change }]]);

  return (
    <div className="sky-page" data-sky-page={sky.id}>
      <Toolbar label={title} className="entity-toolbar">
        <Button icon={Glyph.Save} variant="primary" disabled={rest || !isDirty(doc)} onClick={() => void saveDocument(doc)}>{t("Save")}</Button>
        <IconButton icon={Glyph.Undo} label={t("Undo")} disabled={rest || !draft.past.length} onClick={() => undo(doc)} />
        <IconButton icon={Glyph.Redo} label={t("Redo")} disabled={rest || !draft.future.length} onClick={() => redo(doc)} />
        <Button icon={Glyph.Add} data-add-part disabled={rest} onClick={() => setDialog("add")}>{t("Add\u2026")}</Button>
        {own && <Button icon={Glyph.Planet} data-use-sky disabled={rest || isDirty(doc)} onClick={() => setDialog("use")}>{t("Give it to a cluster\u2026")}</Button>}
        <Button icon={Glyph.Copy} data-copy-sky disabled={rest} onClick={() => setDialog("copy")}>{t("Build one like it")}</Button>
        <ToolbarSpacer />
        {own && <Button variant="quiet" icon={Glyph.Delete} disabled={rest} onClick={() => void removeSky()}>{t("Remove")}</Button>}
        {sky.changed && <Button variant="quiet" icon={Glyph.Reset} data-reset-sky disabled={rest || isDirty(doc)} onClick={() => void removeSky()}>{t("Reset to game")}</Button>}
        <IconButton icon={Glyph.Code} data-sky-patch label={t("What gets written")} disabled={rest} onClick={async () => (gameState().project || (await askForMod())) && setDialog("patch")} />
      </Toolbar>
      <header className="entity-head"><div className="entity-title">
        <h1>{title}</h1>
        <div className="entity-sub">{sky.changed && <span className="badge badge-changed">{t("Changed by your mod")}</span>}{sky.clusters.length ? t("Clusters with it: %1", sky.clusters.map((c) => c.name).join(", ")) : t("No cluster has it yet")}</div>
      </div></header>
      <div className="sky-body">
        <Suspense fallback={<Skeleton />}>
          <SkyView shape={shape} edits={edits} choice={shown} inside={inside} scene={scene} onInside={setInside} onPick={setChoice} onDrag={movedBy} onMoved={onMoved} />
        </Suspense>
        <SidePane stateKey="sky.parts" fallback={360} min={280} max={560} className="sky-side">
          {own && <Row label={t("Name")} dirty={!!draft.changes[editKeys.title]}><TextField value={title} ariaLabel={t("Name")} disabled={rest} onCommit={(v) => v.trim() ? put([[editKeys.title, v.trim()]]) : false} /></Row>}
          <div className="sky-parts" role="listbox" aria-label={t("What it is made of")}>
            {suns.map((l, i) => (
              <button key={l.name} type="button" role="option" aria-selected={light?.name === l.name} data-light={l.name} className={cx("sky-part", light?.name === l.name && "sky-part-on")} onClick={() => setChoice({ light: l.name })}>
                <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.WeatherSunny)}</span><span className="pad-name">{suns.length > 1 ? `${t("Sunlight")} ${i + 1}` : t("Sunlight")}</span><span className="sky-swatch" style={{ background: lightNow(l).color }} />
              </button>
            ))}
            {dark && (
              <button type="button" role="option" aria-selected={light?.name === dark.name} data-light={dark.name} className={cx("sky-part", light?.name === dark.name && "sky-part-on")} onClick={() => setChoice({ light: dark.name })}>
                <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Color)}</span><span className="pad-name">{t("Light in the shade")}</span><span className="sky-swatch" style={{ background: lightNow(dark).color }} />
              </button>
            )}
            {groups.map((g) => (
              <button key={g} type="button" role="option" aria-selected={group === g} data-group={g} className={cx("sky-part", group === g && "sky-part-on")} onClick={() => setChoice({ group: g })} onDoubleClick={() => scene.current?.find({ group: g })}>
                <span className="ui-glyph" aria-hidden="true">{glyph(kindGlyph(groupKind(parts, g)))}</span><span className="pad-name">{groupName(parts, g)}</span>
              </button>
            ))}
          </div>
          {sky.stars > 0 && <Row label={t("Single stars")} title={t("%1 points of light in front of the painted background. Off, only the painted stars stay.", sky.stars)}><Checkbox checked={!edits.noStars} disabled={rest} ariaLabel={t("Single stars")} onChange={(on) => put([[editKeys.noStars, on ? undefined : "1"]])} /></Row>}

          {light && <div className="sky-form" data-form="light">
            <Row label={t("Colour")}><ColorField value={lightNow(light).color} ariaLabel={t("Colour")} disabled={rest} showThemeColor={false} onChange={(color) => setLight(light, { color })} /></Row>
            <Row label={t("Brightness")}><NumberField value={tidy(lightNow(light).intensity)} min={0} max={100} digits={3} disabled={rest} ariaLabel={t("Brightness")} onCommit={(intensity) => setLight(light, { intensity })} /></Row>
            {light.sun && <PlaceRow at={lightNow(light).at} disabled={rest} onCommit={(at) => setLight(light, { at })} />}
          </div>}

          {first && now && <div className="sky-form" data-form="part">
            {far ? <p className="form-note">{t("It lies all around the sectors and has no single place.")}</p> : <PlaceRow at={now.at} disabled={rest} onCommit={(at) => moveTo(at, now.turn, now.scale)} />}
            <Row label={t("Turn")} title={t("Turn, pitch and roll in degrees")}>
              {angles.map((a, i) => <NumberField key={i} value={tidy(a, 1)} digits={1} disabled={rest} ariaLabel={[t("Turn"), t("Pitch"), t("Roll")][i]} onCommit={(v) => moveTo(now.at, rotationOf(angles.map((x, k) => (k === i ? v : x)) as Angles), now.scale)} />)}
            </Row>
            {!far && <Row label={t("Radius")}><NumberField value={tidy((first.radius * now.scale) / 1000, 0)} min={1} digits={0} disabled={rest} ariaLabel={t("Radius")} onCommit={(km) => moveTo(now.at, now.turn, (km * 1000) / first.radius)} /><span className="form-unit">km</span></Row>}
            {lookRows.map(({ part, look }) => (
              <div key={part.id} className="sky-look" data-look={part.id}>
                {members.length > 1 && <div className="section-title">{kindName(part.kind)}</div>}
                {([["hue", t("Hue"), 0, 360, 0], ["saturation", t("Saturation"), 0, 3, 1], ["brightness", t("Brightness"), 0, 3, 1]] as const).filter(([key]) => part.look[key] !== undefined).map(([key, label, min, max, usual]) => (
                  <Row key={key} label={label}>
                    <Slider value={look[key] ?? usual} min={min} max={max} label={label} onSlide={(v) => scene.current?.preview([part.id], { [key]: v })} onCommit={(v) => setLook(part.id, { [key]: tidy(v) })} />
                    <NumberField value={tidy(look[key] ?? usual, 2)} digits={2} disabled={rest} ariaLabel={label} onCommit={(v) => setLook(part.id, { [key]: v })} />
                  </Row>
                ))}
                {part.look.color !== undefined && <Row label={t("Colour")}><ColorField value={look.color ?? "#ffffff"} ariaLabel={t("Colour")} disabled={rest} showThemeColor={false} onChange={(color) => setLook(part.id, { color })} /></Row>}
                {part.picture && <Row label={t("Picture")} title={t("Another picture shows after saving")} dirty={!!edits.pictures[part.id]}>
                  <ValueButton aria-label={t("Picture")} data-picture={part.id} disabled={rest} onClick={() => void newPicture(part.id).catch(fail)}>{edits.pictures[part.id]?.split(/[\\/]/).pop() ?? t("Another picture\u2026")}</ValueButton>
                </Row>}
              </div>
            ))}
            <Button icon={Glyph.Delete} variant="quiet" data-remove-part disabled={rest} onClick={remove}>{t("Remove from the sky")}</Button>
          </div>}
          {!first && !light && <EmptyState title={t("Choose something in the list or in the picture")} />}
        </SidePane>
      </div>
      {dialog === "patch" && <PatchDialog method="sky.preview" id={id} changes={unsaved} onClose={closeDialog} />}
      {dialog === "add" && <AddToSky sky={sky} ahead={scene.current?.ahead() ?? [0, 0, 1]} onClose={() => setDialog("")} />}
      {dialog === "copy" && <NewSkyDialog like={{ id: own ? sky.id : namesake(sky)[0]?.id ?? sky.id, name: title }} onClose={() => setDialog("")} />}
      {dialog === "use" && <UseSky sky={sky.id} name={title} onClose={() => setDialog("")} />}
    </div>
  );
}

// in thousands of kilometres: a planet stands some hundred of them away
function PlaceRow({ at, disabled, onCommit }: { at: V3; disabled: boolean; onCommit: (at: V3) => void }) {
  return (
    <Row label={t("Place")} title={t("From the middle of the cluster: right, up, forward; in thousands of kilometres")}>
      {at.map((v, i) => <NumberField key={i} value={tidy(v / 1e6)} digits={3} disabled={disabled} ariaLabel={["X", "Y", "Z"][i]} onCommit={(n) => onCommit(at.map((x, k) => (k === i ? n * 1e6 : x)) as V3)} />)}
    </Row>
  );
}
