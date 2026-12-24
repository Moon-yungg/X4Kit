// "Import an NPC": a .glb of one's own onto a game skeleton. One page: the file, whose body it gets, how it will
// look beside the game's, only the bones that need a decision, its pictures, and where it appears.
import { lazy, Suspense, useEffect, useMemo, useRef, useState } from "react";
import { openInBlender, useBlender } from "../blender";
import { request } from "../bridge";
import { gameLanguage, gameState } from "../game";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { askForMod } from "../shell/ModDialogs";
import { fail, requestClose } from "../shell/documents";
import { closeDocument, openDocument } from "../shell/workbench";
import { Button, Checkbox, cx, EmptyState, ErrorState, Section, SelectField, Skeleton, Spinner, Switch, TextField, toast, Toolbar, ToolbarSpacer } from "../ui";
import { CharacterChips, CharacterPicker, GroupChips } from "./CharacterPickers";
import { ImportProgress } from "./ImportProgress";
import { changeImport, endImport, useImport } from "./importState";
import { shapeName } from "./shapes";
import { boneName, characterHint, characterName, idFrom, justMade, notesOf, say, useCharacter, useCharacters, type Message } from "./model";
import "./characters.css";

const ModelView = lazy(() => import("../ModelView"));
const GlbView = lazy(() => import("./GlbView"));

interface Bone {
  source: string;
  target: string;
  how: "given" | "same" | "known" | "parent" | "root";
  vertices: number;
}
interface Material {
  name: string;
  fromGame: boolean;
  color?: [number, number, number, number];
  maps?: { color: boolean; normal: boolean; rough: boolean; glow: boolean };
  twoSided?: boolean;
  size?: [number, number];
  picture?: string;
  damaged?: boolean;
}
interface Preview {
  gameBones?: string[];
  bones?: Bone[];
  notes?: Message[];
  materials?: Material[];
  fitted?: boolean;
  triangles?: number;
  levels?: number[];
  headClose?: boolean;  // no face shapes, but nearly the head of the game
  shapes?: { all: number; made: { name: string; from: string[]; same: boolean }[]; unused: string[] };
  glb?: string;
  error?: Message;
  needsBone?: boolean;  // a model without weights: one bone may carry it
}

// a male Argon: the body most models are made like
const kFirstChoice = "character_argon_male_cau_base_01_macro";

const fileName = (path: string) => path.replace(/\\/g, "/").split("/").pop() ?? "";
const srgb = (v: number) => Math.round(255 * Math.min(1, Math.max(0, v <= 0.0031308 ? v * 12.92 : 1.055 * v ** (1 / 2.4) - 0.055)));

function MaterialCard({ m }: { m: Material }) {
  const has = m.fromGame ? [t("the game's own")] : [
    m.maps?.color ? (m.size ? t("picture of %1 \u00D7 %2", m.size[0], m.size[1]) : t("picture")) : t("one colour"),
    m.maps?.normal && t("relief"), m.maps?.rough && t("gloss"), m.maps?.glow && t("glow"),
  ].filter(Boolean);
  const [r, g, b] = m.color ?? [0.5, 0.5, 0.5];
  return (
    <div className="character-material">
      {m.picture
        ? <img src={`data:image/png;base64,${m.picture}`} alt="" />
        : <span className="character-swatch" style={m.fromGame ? undefined : { backgroundColor: `rgb(${srgb(r)} ${srgb(g)} ${srgb(b)})` }} />}
      <div>
        <div className="character-material-name" title={m.name}>{m.name}</div>
        <div className="form-note">{has.join(", ")}</div>
        {m.damaged && <div className="form-warning">{t("The picture cannot be read.")}</div>}
      </div>
    </div>
  );
}

export function ImportDocument({ id: page }: { id: string }) {
  const doc = "newcharacter:" + page;
  const again = page !== "new";
  const c = useImport(page);
  const change = (next: Parameters<typeof changeImport>[1]) => changeImport(page, next);
  const { data, error } = useCharacters();
  const like = c.like || kFirstChoice;
  const base = useCharacter(like);
  const [preview, setPreview] = useState<Preview | null>(null);
  const [reading, setReading] = useState(false);
  const [trouble, setTrouble] = useState("");
  const [typed, setTyped] = useState(c.source);
  const [picking, setPicking] = useState(false);
  const [allBones, setAllBones] = useState(false);
  const [compare, setCompare] = useState(true);
  const [busy, setBusy] = useState(false);
  useEffect(() => setTyped(c.source), [c.source]);

  const asked = useRef(0);  // an answer to an older question is dropped
  const [saves, setSaves] = useState(0);  // how often Blender has written the file since
  useBlender(c.source, (source) => {
    change({ source });  // (the same model: the bones chosen for it stay)
    setSaves((n) => n + 1);
  });
  const question = JSON.stringify([saves, c.source, like, c.bones, c.rigidBone, c.bodyOnly && c.gameHead]);
  useEffect(() => {
    const mine = ++asked.current;
    if (!c.source) {
      setPreview(null);
      setTrouble("");
      setReading(false);
      return;
    }
    setReading(true);
    const timer = setTimeout(() => {
      setTrouble("");
      request<Preview>("character.preview", { character: { source: c.source, like, bones: c.bones, rigidBone: c.rigidBone, bodyOnly: c.bodyOnly, gameHead: c.gameHead }, lang: gameLanguage() }).then(
        (p) => {
          if (asked.current !== mine) return;
          setPreview((old) => ({ ...p, gameBones: p.gameBones ?? old?.gameBones }));
          setReading(false);
        },
        (e: Error) => {
          if (asked.current !== mine) return;
          setPreview(null);
          setTrouble(e.message);
          setReading(false);
        },
      );
    }, 150);
    return () => clearTimeout(timer);
  }, [question]);  // eslint-disable-line react-hooks/exhaustive-deps

  const id = useMemo(() => {
    if (again) return page;
    const taken = new Set(data?.mine.map((m) => m.id));
    const wish = idFrom(c.title);
    let free = wish;
    for (let n = 2; taken.has(free); n++) free = `${wish}_${n}`;
    return free;
  }, [again, page, c.title, data]);

  const bones = preview?.bones ?? [];
  const lost = bones.filter((b) => b.how === "root");
  const given = bones.filter((b) => b.how === "given");
  const carried = bones.filter((b) => b.how === "parent");
  const shown = allBones ? bones : [...lost, ...given, ...carried];
  const targets = useMemo(() => {
    const named = (preview?.gameBones ?? []).map((b) => ({ value: b, label: boneName(b) ?? b, known: !!boneName(b) }));
    named.sort((a, b) => Number(b.known) - Number(a.known) || (a.known ? 0 : a.label.localeCompare(b.label)));
    return named.map(({ value, label }) => ({ value, label }));
  }, [preview?.gameBones]);
  const ready = !!preview && !preview.error && !!id && !reading && !busy;
  const lacks = !c.source ? t("Choose a model first.") : !id ? (c.title.trim() ? t("The name needs at least one letter from a to z or a digit.") : t("Give it a name first.")) : "";

  const choose = (file: string) => {
    if (file === c.source) return;  // (Enter on the path as it is: the bones chosen for it stay)
    // another model has other bones; its file name is a proposal for the name
    const title = fileName(file).replace(/\.[^.]*$/, "").replace(/[_-]+/g, " ");
    change({ source: file, ...(again ? {} : { bones: {}, rigidBone: "" }), ...(c.title ? {} : { title: title.charAt(0).toUpperCase() + title.slice(1) }) });
  };
  const pick = async () => {
    const file = await request<string | null>("dialog.pickFile", { title: t("Choose your model"), kind: t("3D models (glTF, FBX, OBJ)"), patterns: "*.glb;*.gltf;*.fbx;*.obj" });
    if (file) choose(file);
  };
  const run = async () => {
    if (!gameState().project && !(await askForMod())) return;
    setBusy(true);
    try {
      const title = c.title.trim() || id;
      const r = await request<{ id: string; notes: Message[] }>("character.import", { character: { ...c, like, id, title }, again, lang: gameLanguage() });
      if (!again) justMade.add(r.id);
      notesOf.set(r.id, r.notes);
      toast(t("%1 is in your mod now", title), { severity: "success" });
      endImport(page);
      closeDocument(doc);
      openDocument("mycharacter:" + r.id);
    } catch (e) {
      fail(e as Error);
      setBusy(false);
    }
  };

  if (error && !data) return <ErrorState title={t("This could not be opened")} error={error} />;
  if (!data) return <Skeleton />;
  const boneRow = (b: Bone) => {
    const now = boneName(b.target) ?? b.target;
    const own = b.how === "root" ? t("Choose a bone") : b.how === "parent" ? t("moves with: %1", now) : b.how === "given" ? t("Find it by its name") : now;
    return (
      <div key={b.source} className={cx("character-bone", b.how === "root" && "character-bone-lost")} data-bone={b.source}>
        <span className="character-bone-name" title={b.source}>{b.source}</span>
        <span className="form-note">{t("%1 points", b.vertices.toLocaleString(document.documentElement.lang || undefined))}</span>
        <SelectField ariaLabel={b.source} value={c.bones[b.source] ?? ""} options={[{ value: "", label: own }, ...targets]}
          onChange={(v) => {
            const next = { ...c.bones };
            if (v) next[b.source] = v;
            else delete next[b.source];
            change({ bones: next });
          }} />
      </div>
    );
  };
  return (
    <div className="entity-page">
      <Toolbar label={t("Import an NPC")} className="entity-toolbar">
        <Button icon={Glyph.Import} variant="primary" disabled={!ready} title={lacks || undefined} onClick={() => void run()}>{again ? t("Import again") : t("Add to my mod")}</Button>
        {reading && <span className="character-reading"><Spinner />{t("Trying it on")}</span>}
        <ToolbarSpacer />
        <Button variant="quiet" icon={Glyph.Discard} disabled={busy} onClick={() => void requestClose(doc)}>{t("Discard")}</Button>
      </Toolbar>
      {busy && <ImportProgress />}
      <div className="entity-scroll">
        <header className="entity-head">
          <div className="entity-title">
            <h1>{again ? t("Change %1", c.title || page) : t("Import an NPC")}</h1>
            <div className="entity-sub">{t("Any 3D program can save glTF. In Blender: File, Export, glTF 2.0 (.glb). The model needs a skeleton with weights; its pose, size and direction do not matter.")}</div>
          </div>
        </header>
        <fieldset className="entity-sections character-import" disabled={busy}>
          <Section title={t("Your model")} className="entity-section entity-section-wide">
            <div className="form-row"><span className="form-label">{t("File")}</span><div className="form-control">
              <TextField value={typed} onChange={setTyped} ariaLabel={t("File")} placeholder={t("3D models (glTF, FBX, OBJ)")}
                onBlur={() => choose(typed.trim())} onKeyDown={(e) => e.key === "Enter" && choose(typed.trim())} />
              <Button icon={Glyph.Folder} onClick={() => void pick().catch(fail)}>{t("Choose\u2026")}</Button>
              <Button icon={Glyph.Cube} disabled={!c.source} title={t("Every save there shows here at once")} onClick={() => void openInBlender(c.source).catch(fail)}>{t("Open in Blender")}</Button>
            </div></div>
            <div className="form-row"><span className="form-label">{t("Name")}</span><div className="form-control">
              <TextField value={c.title} onChange={(title) => change({ title })} ariaLabel={t("Name")} placeholder={t("e.g. Stormtrooper")} />
            </div></div>
            {!id && c.title.trim() && <p className="form-warning" role="alert">{t("The name needs at least one letter from a to z or a digit.")}</p>}
            <div className="form-row"><span className="form-label">{t("In the game")}</span><div className="form-control">
              <Switch checked={c.randomName} onChange={(randomName) => change({ randomName })} label={c.randomName ? t("Everyone gets a random name") : t("Everyone is called %1", c.title || "\u2026")} />
            </div></div>
            <div className="form-row"><span className="form-label">{t("The model is")}</span><div className="form-control">
              <SelectField ariaLabel={t("The model is")} value={c.bodyOnly ? "body" : "all"} onChange={(v) => change({ bodyOnly: v === "body", gameHead: false, replace: [] })}
                options={[{ value: "all", label: t("a whole NPC") }, { value: "body", label: t("only a body, head and hair from the game") }]} />
            </div></div>
            {c.bodyOnly && (
              <div className="form-row"><span className="form-label">{t("Its own head")}</span><div className="form-control">
                <Switch checked={c.gameHead} onChange={(gameHead) => change({ gameHead })} label={c.gameHead ? t("Is left out, the game's takes its place") : t("The model has none")} />
              </div></div>
            )}
          </Section>
          <Section title={t("Moves like")} className="entity-section entity-section-wide" hint={t("The animations, race and gender come from this NPC of the game, and your model is fitted to its skeleton.")}>
            <div className="character-base">
              <div>
                <div>{base ? characterName(base) : like}</div>
                <div className="form-note">{base && characterHint(base)}</div>
              </div>
              <Button onClick={() => setPicking(true)}>{t("Choose another")}</Button>
            </div>
          </Section>

          <Section title={t("How it will look")} className="entity-section entity-section-wide"
            actions={preview?.glb && <Checkbox checked={compare} onChange={setCompare} label={t("Beside the game's")} />}>
            {trouble ? <ErrorState title={t("This model could not be read")} error={trouble} />
              : preview?.error ? (
                <div className="character-trouble">
                  <p className="form-warning" role="alert">{say(preview.error)}</p>
                  {preview.needsBone && (
                    <div className="form-row"><span className="form-label">{t("Carried by")}</span><div className="form-control">
                      <SelectField ariaLabel={t("Carried by")} value={c.rigidBone} options={[{ value: "", label: t("Choose a bone") }, ...targets]} onChange={(rigidBone) => change({ rigidBone })} />
                    </div></div>
                  )}
                </div>
              )
              : !preview ? (reading ? <Skeleton /> : <EmptyState icon={Glyph.People} title={t("Choose a model to see it here")} />)
              : (
                <div className={cx("character-stage", compare && "character-stage-two")}>
                  {preview.glb ? <Suspense fallback={<Skeleton />}><GlbView data={preview.glb} shapeName={shapeName} /></Suspense> : <EmptyState title={t("Too large to show, but it can be imported")} />}
                  {compare && <div className="character-beside"><Suspense fallback={<Skeleton />}><ModelView name={like} panel={false} /></Suspense></div>}
                </div>
              )}
            {preview && !preview.error && (
              <p className="character-facts">
                {t("%1 triangles", (preview.triangles ?? 0).toLocaleString(document.documentElement.lang || undefined))}{", "}{preview.fitted ? t("moved into the game's pose") : t("already in the game's pose")}
                {!!preview.levels?.length && <><br />{t("Simpler versions for further away: %1 triangles", preview.levels.map((n) => n.toLocaleString(document.documentElement.lang || undefined)).join(", "))}</>}
              </p>
            )}
            {preview?.headClose && !c.gameHead && (
              <div className="character-offer"><Button onClick={() => change({ bodyOnly: true, gameHead: true, replace: [] })}>{t("Use the game's head")}</Button></div>
            )}
            {!!preview?.notes?.length && <ul className="character-notes character-notes-page">{preview.notes.map((n, i) => <li key={i}>{say(n)}</li>)}</ul>}
          </Section>

          {bones.length > 0 && (
            <Section title={t("Bones")} className="entity-section entity-section-wide"
              actions={<Checkbox checked={allBones} onChange={setAllBones} label={t("Show all")} />}
              hint={lost.length ? t("%1 of %2 bones were recognised. Say what the others are, or these parts will not move.", bones.length - lost.length, bones.length)
                : carried.length ? t("All important bones were recognised. These move with their neighbour, which is usually right.")
                : t("All %1 bones were recognised.", bones.length)}>
              {shown.length > 0 && <div className="character-bones">{shown.map(boneRow)}</div>}
            </Section>
          )}

          {preview?.shapes && (
            <Section title={t("Face")} className="entity-section entity-section-wide"
              hint={preview.shapes.made.length ? t("%1 of the model's %2 face shapes are used: with them it blinks, speaks and shows feelings.", preview.shapes.all - preview.shapes.unused.length, preview.shapes.all)
                : t("The model has face shapes, but none the game knows.")}>
              {preview.shapes.made.some((s) => !s.same) && (
                <div className="character-shapes">{preview.shapes.made.filter((s, i, all) => !s.same && all.findIndex((x) => shapeName(x.name) === shapeName(s.name)) === i).map((s) => (
                  <div key={s.name} title={s.name}><span>{shapeName(s.name)}</span><span className="form-note">{s.from.join(", ")}</span></div>
                ))}</div>
              )}
              {preview.shapes.unused.length > 0 && <p className="character-facts">{t("Not used by the game: %1", preview.shapes.unused.join(", "))}</p>}
            </Section>
          )}

          {!!preview?.materials?.length && (
            <Section title={t("Surfaces")} className="entity-section entity-section-wide" hint={t("The pictures are converted for the game.")}>
              <div className="character-materials">{preview.materials.map((m) => <MaterialCard key={m.name} m={m} />)}</div>
              <div className="form-row"><span className="form-label">{t("Largest picture")}</span><div className="form-control">
                <SelectField ariaLabel={t("Largest picture")} value={String(c.maxTexture)} onChange={(v) => change({ maxTexture: Number(v) })}
                  options={[1024, 2048, 4096].map((n) => ({ value: String(n), label: n === 2048 ? t("%1 pixels, as the game's", n) : t("%1 pixels", n) }))} />
              </div></div>
              {preview.materials.some((m) => m.twoSided) && (
                <div className="form-row"><span className="form-label">{t("Thin parts")}</span><div className="form-control">
                  <Checkbox checked={c.twoSided} onChange={(twoSided) => change({ twoSided })} label={t("show their back, too (capes, skirts)")} />
                </div></div>
              )}
            </Section>
          )}

          <Section title={t("Where does it appear?")} className="entity-section entity-section-wide" hint={t("You can change this at any time. With nothing chosen, nobody in the game looks like this yet.")}>
            <div className="character-place">
              <div className="character-slot-name">{t("Joins these groups")}</div>
              <GroupChips ids={c.groups} onChange={(groups) => change({ groups })} />
            </div>
            <div className="character-place">
              <div className="character-slot-name">{t("Replaces these NPCs")}</div>
              <CharacterChips ids={c.replace} filter={(x) => (c.bodyOnly ? !!x.torso : !!x.models)} onChange={(replace) => change({ replace })} />
            </div>
          </Section>
        </fieldset>
      </div>
      {picking && (
        <CharacterPicker title={t("Whose body and animations?")} current={like} filter={(x) => !!x.models && !x.wears} onCancel={() => setPicking(false)}
          onPick={(next) => {
            change({ like: next });
            setPicking(false);
          }} />
      )}
    </div>
  );
}
