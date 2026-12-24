// The pages of the animations: one of the game (who plays it, on whom, export, replace), one of the mod, and the page
// that brings one in from another program or the webcam recorder. docs/ANIMATIONS.md
import { lazy, Suspense, useEffect, useMemo, useRef, useState } from "react";
import { request } from "../bridge";
import { CharacterPicker } from "../characters/CharacterPickers";
import { boneName, characterHint, characterName, idFrom, say, useCharacters, type Character, type Message } from "../characters/model";
import { gameState } from "../game";
import { NumberBar } from "../NumberBar";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { pickFolder } from "../project";
import { askForMod } from "../shell/ModDialogs";
import { untilReloaded, useWorking } from "../shell/reload";
import { fail, requestClose } from "../shell/documents";
import { closeDocument, openDocument } from "../shell/workbench";
import { Banner, Button, Dialog, EmptyState, ErrorState, Field, formatDecimal, NumberField, Picker, Section, SelectField, Skeleton, Spinner, TextField, toast, Toolbar, ToolbarSpacer } from "../ui";
import { unpackClip, type MotionClip } from "./clip";
import { changeAnimation, editAnimation, endAnimation, startAnimation, useAnimationChoices } from "./importState";
import { animationName, askedName, fileStem, gameAnimationName, groupLabel, kindName, myAnimationDoc, useAnimations, whoHasIt, type GameAnimation, type Preview } from "./model";
import { Cards } from "../entities/Cards";
import "./animation.css";

const AnimationPlayer = lazy(() => import("./AnimationPlayer"));
const kFirstChoice = "character_argon_male_cau_base_01_macro";

// someone who has it: a character of the game whose kind names the animation, with a body to look at
function firstWith(people: Character[] | undefined, components: string[]): string {
  const c = people?.find((p) => p.models && !p.player && components.includes(p.component)) ?? people?.find((p) => p.models && components.includes(p.component));
  return c?.id ?? kFirstChoice;
}

function Who({ like, components, onChange }: { like: string; components?: string[]; onChange: (id: string) => void }) {
  const { data } = useCharacters();
  const [picking, setPicking] = useState(false);
  const c = data?.characters.find((x) => x.id === like);
  return (
    <>
      <Button variant="quiet" icon={Glyph.People} onClick={() => setPicking(true)} title={t("Whom it is played on")}>{c ? `${characterName(c)} (${characterHint(c)})` : like}</Button>
      {picking && <CharacterPicker title={t("Play it on")} current={like} filter={(x) => !!x.models && (!components || components.includes(x.component))}
        onPick={(id) => (onChange(id), setPicking(false))} onCancel={() => setPicking(false)} />}
    </>
  );
}

const saveGlb = async (character: string, paths: string[]) => {
  const folder = await pickFolder(t("Where should the file go?"));
  if (!folder) return;
  try {
    const r = await request<{ file: string }>("animation.export", { character, paths, folder });
    toast(t("Saved as %1. Open it in Blender with File, Import, glTF.", r.file), { severity: "success", duration: 0 });
  } catch (e) {
    fail(e as Error);
  }
};

// ---- of the game ----

export function AnimationDocument({ path }: { path: string }) {
  const { data, error } = useAnimations();
  const people = useCharacters().data?.characters;
  const a = data?.animations.find((x) => x.path === path);
  const [like, setLike] = useState("");
  const who = like || firstWith(people, a?.components ?? []);
  const motion = useMemo(() => [path], [path]);
  if (error && !data) return <ErrorState title={t("This could not be opened")} error={error} />;
  if (!data) return <Skeleton />;
  if (!a) return <ErrorState title={t("%1 is not in the game any more", fileStem(path))} error={t("It may belong to an extension that is switched off.")} />;
  const mine = data.mine.find((m) => m.replace.includes(path));
  return (
    <div className="entity-page">
      <Toolbar label={gameAnimationName(a)} className="entity-toolbar">
        <Who like={who} components={a.components} onChange={setLike} />
        <ToolbarSpacer />
        <Button icon={Glyph.Export} variant="quiet" title={t("Saves the NPC with this animation as .glb for Blender and other 3D programs")} onClick={() => void saveGlb(who, [path])}>{t("Export")}</Button>
        <Button icon={Glyph.Replace} variant="quiet" disabled={!!mine} onClick={() => startAnimation({ like: who, replace: path })}>{t("Replace with your own")}</Button>
      </Toolbar>
      <div className="entity-scroll">
        <header className="entity-head">
          <div className="entity-title">
            <h1>{gameAnimationName(a)}</h1>
            <div className="entity-sub"><span>{groupLabel(a.group)}</span>{a.mix && <span>{t("moves only part of the body, over what it does anyway")}</span>}<span className="entity-id">{fileStem(path)}</span></div>
          </div>
        </header>
        {mine && <Banner className="character-banner" action={{ label: t("Open"), onClick: () => openDocument(myAnimationDoc(mine.id)) }}>{t("Your mod plays %1 instead.", mine.title)}</Banner>}
        <Cards>
          <Section title={a.face ? t("Face") : t("Movement")} className="entity-section entity-section-wide">
            <div className="animation-stage"><Suspense fallback={<Skeleton />}><AnimationPlayer character={who} motion={motion} view={a.face ? "face" : "body"} /></Suspense></div>
          </Section>
          <AnimationUses a={a} />
        </Cards>
      </div>
    </div>
  );
}

function AnimationUses({ a }: { a: GameAnimation }) {
  return (
    <Section title={t("When the game plays it")} className="entity-section" hint={t("A replacement takes its place everywhere listed here.")}>
      <dl className="animation-facts">
        <dt>{t("Called")}</dt><dd>{a.names.map(animationName).join(", ")}</dd>
        {a.asked.length > 0 && <><dt>{t("Asked for by")}</dt><dd>{a.asked.map(askedName).join("; ")}</dd></>}
        {a.emotion && <><dt>{t("Started by")}</dt><dd>{t("scripts and spoken lines, as a mood or gesture")}</dd></>}
        <dt>{t("Who has it")}</dt><dd>{whoHasIt(a)}</dd>
      </dl>
    </Section>
  );
}

// ---- of the mod ----

export function MyAnimationDocument({ id }: { id: string }) {
  const { data, error } = useAnimations();
  const m = data?.mine.find((x) => x.id === id);
  const [removing, setRemoving] = useState(false);
  const working = useWorking(myAnimationDoc(id));
  const motion = useMemo(() => (m ? [m.path] : []), [m]);
  if (error && !data) return <ErrorState title={t("This could not be opened")} error={error} />;
  if (!data) return <Skeleton />;
  if (!m) return <EmptyState title={t("Your mod has no animation %1 any more", id)} />;
  const replaced = m.replace.map((p) => data.animations.find((a) => a.path === p));
  const like = m.like || kFirstChoice;
  const remove = () =>
    untilReloaded(myAnimationDoc(id), () => request("animation.remove", { id })).then(() => {
      closeDocument(myAnimationDoc(id));
      toast(t("%1 was removed from your mod", m.title), { severity: "success" });
    }, fail);
  return (
    <div className="entity-page">
      <Toolbar label={m.title} className="entity-toolbar">
        <Button icon={Glyph.Edit} variant="primary" onClick={() => editAnimation(m)}>{t("Edit")}</Button>
        <ToolbarSpacer />
        <Button icon={Glyph.Export} variant="quiet" onClick={() => void saveGlb(like, [m.path])}>{t("Export")}</Button>
        <Button icon={Glyph.Delete} variant="quiet" disabled={working} onClick={() => setRemoving(true)}>{t("Remove from mod")}</Button>
      </Toolbar>
      <div className="entity-scroll">
        <header className="entity-head">
          <div className="entity-title"><h1>{m.title}</h1><div className="entity-sub"><span>{m.face ? t("Face") : t("Movement")}</span><span className="entity-id">{m.id}</span></div></div>
        </header>
        {m.state === "changed" && <Banner className="character-banner" action={{ label: t("Read again"), onClick: () => editAnimation(m) }}>{t("The file has changed since the import.")}</Banner>}
        {m.state === "missing" && <Banner severity="warning" className="character-banner">{t("The file %1 is missing.", m.source)}</Banner>}
        <Cards>
          <Section title={t("In the game")} className="entity-section entity-section-wide">
            <div className="animation-stage"><Suspense fallback={<Skeleton />}><AnimationPlayer character={like} motion={motion} view={m.face ? "face" : "body"} /></Suspense></div>
          </Section>
          <Section title={t("What it does")} className="entity-section">
            <dl className="animation-facts">
              {replaced.map((a, i) => (
                <div key={m.replace[i]} className="animation-fact"><dt>{t("Replaces")}</dt><dd>{a ? `${gameAnimationName(a)} (${whoHasIt(a)})` : fileStem(m.replace[i])}</dd></div>
              ))}
              {m.name && <div className="animation-fact"><dt>{t("Name for scripts")}</dt><dd>{m.name}</dd></div>}
            </dl>
            {m.script && <ScriptLine text={m.script} />}
          </Section>
        </Cards>
      </div>
      {removing && (
        <Dialog title={t("Remove %1 from your mod?", m.title)} size="narrow" onClose={() => setRemoving(false)}
          footer={<><Button onClick={() => setRemoving(false)}>{t("Cancel")}</Button><Button variant="danger" onClick={() => (setRemoving(false), void remove())}>{t("Remove from mod")}</Button></>}>
          <p>{t("The game plays its own animations there again.")}</p>
        </Dialog>
      )}
    </div>
  );
}

function ScriptLine({ text }: { text: string }) {
  return (
    <div className="animation-script">
      <div className="form-note">{t("A script starts it so:")}</div>
      <code>{text}</code>
      <Button variant="quiet" icon={Glyph.Copy} onClick={() => void navigator.clipboard.writeText(text).then(() => toast(t("Copied"), { severity: "success" }))}>{t("Copy")}</Button>
    </div>
  );
}

// ---- bringing one in ----

function ReplacePicker({ like, face, onPick, onCancel }: { like: string; face: boolean | null; onPick: (path: string) => void; onCancel: () => void }) {
  const { data } = useAnimations();
  const people = useCharacters().data?.characters;
  const component = people?.find((c) => c.id === like)?.component;
  const entries = useMemo(() => data && data.animations
    .filter((a) => (!component || a.components.includes(component)) && (face === null || a.face === face))
    .map((a) => ({ key: a.path, label: gameAnimationName(a), hint: `${groupLabel(a.group)} \u2013 ${fileStem(a.path)}` })), [data, component, face]);
  return <Picker title={t("What should it replace?")} placeholder={t("Search")} entries={entries} onPick={onPick} onCancel={onCancel}
    hint={component ? t("The animations of %1. A replacement plays for everyone who has it.", kindName(component)) : undefined} />;
}

export function NewAnimationDocument({ page }: { page: string }) {
  const doc = "newanimation:" + page;
  const again = page !== "new";
  const c = useAnimationChoices(page);
  const change = (next: Parameters<typeof changeAnimation>[1]) => changeAnimation(page, next);
  const all = useAnimations().data;
  const like = c.like || kFirstChoice;
  const [preview, setPreview] = useState<Preview | null>(null);
  const [whole, setWhole] = useState(0);  // the file's length, kept while a choice of times fails
  const [reading, setReading] = useState(false);
  const [trouble, setTrouble] = useState("");
  const [picking, setPicking] = useState(false);
  const [busy, setBusy] = useState(false);
  const replaced = all?.animations.find((a) => a.path === c.replace[0]);
  const recorded = c.recorded;

  // the description the host takes; a recorded clip goes as the notes keep it
  const spec = useMemo(() => {
    const s: Record<string, unknown> = { ...c, like, id: c.id || "preview", recorded: undefined };
    if (recorded) s.recorded = {
      name: recorded.name, fps: recorded.fps, duration: recorded.duration,
      bones: recorded.bones.map((b) => ({ bone: b.bone, ...(b.rotation ? { rotation: { times: Array.from(b.rotation.times), values: Array.from(b.rotation.values) } } : {}), ...(b.position ? { position: { times: Array.from(b.position.times), values: Array.from(b.position.values) } } : {}) })),
      morphs: recorded.morphs.map((m) => ({ morph: m.morph, times: Array.from(m.times), weights: Array.from(m.weights) })),
    };
    return s;
  }, [c, like, recorded]);
  const asked = useRef(0);
  const question = JSON.stringify([c.source, c.clip, like, c.bones, c.face, c.from, c.to, c.speed, c.loop, c.way, c.replace, c.gesture, !!c.name, recorded?.duration]);
  useEffect(() => {
    const mine = ++asked.current;
    if (!c.source && !recorded && !again) return setPreview(null);
    setReading(true);
    const timer = setTimeout(() => {
      request<Preview>("animation.preview", { animation: spec }).then((p) => {
        if (asked.current !== mine) return;
        setPreview(p);
        if (p.whole) setWhole(p.whole);
        setTrouble("");
        setReading(false);
      }, (e: Error) => {
        if (asked.current !== mine) return;
        setPreview(null);
        setTrouble(e.message);
        setReading(false);
      });
    }, 200);
    return () => clearTimeout(timer);
  }, [question]);  // eslint-disable-line react-hooks/exhaustive-deps

  const clip = useMemo<MotionClip | null>(() => (preview?.clip ? unpackClip(preview.clip) : null), [preview]);
  const made = useMemo(() => (clip ? [clip] : null), [clip]);
  const game = useMemo(() => (c.replace[0] ? [c.replace[0]] : null), [c.replace]);
  const id = useMemo(() => {
    if (again) return page;
    const taken = new Set(all?.mine.map((m) => m.id));
    const wish = idFrom(c.title || fileStem(c.source.replace(/\\/g, "/")).replace(/\.(glb|gltf|fbx)$/i, "") || "animation");
    let free = wish;
    for (let n = 2; taken.has(free); n++) free = `${wish}_${n}`;
    return free;
  }, [again, page, c.title, c.source, all]);

  const pickFile = async () => {
    const file = await request<string | null>("dialog.pickFile", { title: t("Choose an animation"), kind: t("3D scene with animation"), patterns: "*.glb;*.gltf;*.fbx" });
    if (file) setWhole(0);
    if (file) change({ source: file, clip: 0, recorded: null, from: 0, to: 0, title: c.title || fileStem(file.replace(/\\/g, "/")).replace(/\.(glb|gltf|fbx)$/i, "") });
  };
  const save = async () => {
    if (!gameState().project && !(await askForMod())) return;
    setBusy(true);
    try {
      const r = await request<{ id: string; notes: Message[] }>("animation.save", { animation: { ...spec, id, title: c.title || id }, again });
      toast(t("Saved to your mod"), { severity: "success" });
      endAnimation(page);
      closeDocument(doc);
      openDocument(myAnimationDoc(r.id));
    } catch (e) {
      fail(e as Error);
    }
    setBusy(false);
  };
  const problems: string[] = [
    ...(preview?.lost ?? []).map((b) => t("%1 moves in the file and has no counterpart here.", b)),
    ...(preview?.slide && preview.slide > 3 ? [t("Feet that stand still in the file slide %1 cm a second here.", preview.slide.toFixed(1))] : []),
    ...(preview?.notes ?? []).map(say),
  ];
  // as the host has it: the end lies more than 0.03 s after the beginning, and leading over takes at most half of what is left
  const down = (n: number) => Math.max(0, Math.floor(n * 100 + 1e-6) / 100);
  const end = c.to || down(whole), half = down((end - c.from) / c.speed / 2);
  const badName = !!c.name && !/^[a-z][a-z0-9_]*$/.test(c.name);
  const lacks = !preview?.clip ? (!c.source && !recorded && !again ? t("Choose a file first.") : "") : !c.replace.length && !c.name ? t("Say what it replaces, or give it a name for scripts.") : badName ? t("Only a-z, 0-9 and _, starting with a letter") : "";
  const canSave = !!preview?.clip && !badName && (c.replace.length > 0 || !!c.name) && !busy;
  return (
    <div className="entity-page">
      <Toolbar label={t("New animation")} className="entity-toolbar">
        <Button icon={Glyph.Save} variant="primary" disabled={!canSave} title={lacks || undefined} onClick={() => void save()}>{again ? t("Save") : t("Add to mod")}</Button>
        {reading && <span className="character-reading"><Spinner />{t("Reading")}</span>}
        <ToolbarSpacer />
        <Button variant="quiet" icon={Glyph.Discard} disabled={busy} onClick={() => void requestClose(doc)}>{t("Discard")}</Button>
      </Toolbar>
      <div className="entity-scroll">
        <Cards>
          <Section title={t("The animation")} className="entity-section">
            <div className="animation-form">
              <Field label={t("Made from")}>
                {recorded ? <span>{t("recorded in X4Kit, %1 s", recorded.duration.toFixed(1))}</span>
                  : <div className="animation-file"><span className="character-file" title={c.source}>{c.source || t("no file chosen")}</span><Button icon={Glyph.Open} onClick={() => void pickFile()}>{t("Choose")}</Button></div>}
              </Field>
              {preview?.clips && preview.clips.length > 1 && (
                <Field label={t("Which one")}>
                  <SelectField value={String(c.clip)} onChange={(v) => change({ clip: Number(v), from: 0, to: 0 })} options={preview.clips.map((n, i) => ({ value: String(i), label: n || String(i + 1) }))} />
                </Field>
              )}
              <Field label={t("Name")}><TextField value={c.title} onChange={(v) => change({ title: v })} placeholder={t("as you call it")} /></Field>
              <Field label={t("Made for")}><Who like={like} onChange={(v) => change({ like: v, replace: [] })} /></Field>
              {preview?.hasFace && preview.hasBody && !c.replace.length && (
                <Field label={t("Take")}>
                  <SelectField value={c.face ? "face" : "body"} onChange={(v) => change({ face: v === "face" })} options={[{ value: "body", label: t("the movement") }, { value: "face", label: t("the face") }]} />
                </Field>
              )}
            </div>
          </Section>
          <Section title={t("Preview")} className="entity-section entity-section-wide">
            {trouble && <p className="form-warning">{trouble}</p>}
            {preview?.error && <p className="form-warning">{say(preview.error)}</p>}
            {problems.length > 0 && <ul className="character-notes animation-problems">{problems.map((p, i) => <li key={i}>{p}</li>)}</ul>}
            {preview?.fitted && <p className="form-note">{t("Made for another skeleton: moved over, the game's body %1 times as large.", (preview.scale ?? 1).toFixed(2))}</p>}
            {made ? (
              <div className={game ? "animation-pair" : "animation-stage"}>
                <Suspense fallback={<Skeleton />}><AnimationPlayer character={like} motion={made} view={c.face ? "face" : "body"} label={t("Yours")} /></Suspense>
                {game && <Suspense fallback={<Skeleton />}><AnimationPlayer character={like} motion={game} view={c.face ? "face" : "body"} label={t("The game's")} /></Suspense>}
              </div>
            ) : !trouble && !preview?.error && <EmptyState title={t("Choose a file with an animation")} text={t("Blender, Mixamo and most 3D programs write glTF (.glb). Export with animations switched on.")} />}
            {preview?.bones && preview.bones.length > 0 && <p className="form-note">{t("Bones taken over: %1", preview.bones.length)}{" \u2013 "}{preview.bones.slice(0, 6).map((b) => boneName(b.target) ?? b.target).join(", ")}{preview.bones.length > 6 ? " \u2026" : ""}</p>}
          </Section>
          <Section title={t("Where it plays")} className="entity-section">
            <div className="animation-form">
              <Field label={t("Replaces")}>
                <div className="animation-file">
                  <span>{replaced ? `${gameAnimationName(replaced)} (${whoHasIt(replaced)})` : t("nothing of the game")}</span>
                  <Button icon={Glyph.Replace} onClick={() => setPicking(true)}>{t("Choose")}</Button>
                  {c.replace.length > 0 && <Button variant="quiet" icon={Glyph.Cancel} onClick={() => change({ replace: [] })}>{t("None")}</Button>}
                </div>
              </Field>
              <Field label={t("Name for scripts")} hint={t("Optional: scripts start it by this name.")} error={badName ? t("Only a-z, 0-9 and _, starting with a letter") : undefined}>
                <TextField value={c.name} maxLength={60} invalid={badName} ariaLabel={t("Name for scripts")} onChange={(v) => change({ name: v.toLowerCase().replace(/[^a-z0-9_]/g, "_") })} placeholder="my_wave" />
              </Field>
              {c.name && !c.face && (
                <Field label={t("Kind")}>
                  <SelectField value={c.gesture ? "gesture" : "sequence"} onChange={(v) => change({ gesture: v === "gesture" })}
                    options={[{ value: "sequence", label: t("the whole body, instead of what it does") }, { value: "gesture", label: t("a gesture of the upper body, over what it does") }]} />
                </Field>
              )}
              {preview?.script && <ScriptLine text={preview.script} />}
            </div>
          </Section>
          <Section title={t("Timing")} className="entity-section">
            <div className="animation-form">
              <Field label={t("Begins at")} hint={t("seconds of the file")}>
                {whole ? <NumberBar label={t("Begins at")} value={c.from} min={0} max={down(end - 0.04)} to={down(whole)} digits={2} step={0.1} unit={t("s")} onCommit={(v) => change({ from: v })} />
                  : <NumberField ariaLabel={t("Begins at")} value={c.from} min={0} digits={2} onCommit={(v) => change({ from: v })} />}
              </Field>
              <Field label={t("Ends at")} hint={whole ? t("The file lasts %1 s.", formatDecimal(whole, 2)) : undefined}>
                {/* (0 is the file's end, whatever its length) */}
                {whole ? <NumberBar label={t("Ends at")} value={end} min={Math.min(down(whole), down(c.from + 0.05))} max={down(whole)} from={0} digits={2} step={0.1} unit={t("s")} onCommit={(v) => change({ to: v >= down(whole) ? 0 : v })} />
                  : <NumberField ariaLabel={t("Ends at")} value={c.to || null} min={0} digits={2} onClear={() => change({ to: 0 })} onCommit={(v) => change({ to: v })} />}
              </Field>
              <Field label={t("Speed")}><span className="number-bar"><NumberField ariaLabel={t("Speed")} value={Math.round(c.speed * 1000) / 10} min={5} max={2000} step={5} onCommit={(v) => change({ speed: v / 100 })} /><span className="form-unit">%</span></span></Field>
              <Field label={t("Loop")} hint={t("seconds at the end that lead over to the beginning; 0: none")}>
                {whole ? <NumberBar label={t("Loop")} value={c.loop} min={0} max={half} to={Math.min(5, half)} digits={2} step={0.1} unit={t("s")} onCommit={(v) => change({ loop: v })} />
                  : <NumberField ariaLabel={t("Loop")} value={c.loop} min={0} digits={2} onCommit={(v) => change({ loop: v })} />}
              </Field>
              {!c.face && (
                <Field label={t("Over the floor")}>
                  <SelectField value={c.way} onChange={(v) => change({ way: v as typeof c.way })} options={[
                    { value: "keep", label: t("as in the file") }, { value: "stay", label: t("on the spot") }, { value: "game", label: t("as far as the game's") },
                  ]} />
                </Field>
              )}
            </div>
          </Section>
        </Cards>
      </div>
      {picking && <ReplacePicker like={like} face={preview?.hasBody === false ? true : preview?.hasFace && !preview.hasBody ? true : c.face ? true : preview ? false : null}
        onPick={(p) => (change({ replace: [p], face: p.endsWith(".xpm") }), setPicking(false))} onCancel={() => setPicking(false)} />}
    </div>
  );
}
