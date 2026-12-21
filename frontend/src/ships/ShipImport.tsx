// "Import a ship": a model of one's own (.glb, .gltf, .fbx, .obj) becomes the hull of a ship of the game. One page: the
// file, the template it borrows everything else from, front, top and size, a 3D view beside the template with the points
// to drag, checks in plain words, and the ship's name. host ship.* (docs/SHIPS.md)
import { useEffect, useMemo, useRef, useState } from "react";
import { on, request } from "../bridge";
import { entityDoc } from "../entities/drafts";
import { gameLanguage, gameState } from "../game";
import { GameIcon } from "../GameIcon";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { askForMod } from "../shell/ModDialogs";
import { fail } from "../shell/documents";
import { closeDocument, openDocument } from "../shell/workbench";
import { Button, Checkbox, cx, IconButton, EmptyState, ErrorState, Picker, RangeField, Section, SelectField, Skeleton, Spinner, Switch, TextField, toast, Toolbar, ToolbarSpacer } from "../ui";
import { ShipStage, type ShipPoint } from "./shipStage";
import "./ships.css";

interface Message {
  text: string;
  args: string[];
}
const say = (m: Message) => t(m.text, ...m.args);

interface Template {
  ware: string;
  macro: string;
  size: string;
  name: string;
}
interface Preview {
  glb?: string;
  points?: ShipPoint[];
  fromModel?: string[];
  checks?: Message[];
  notes?: Message[];
  triangles?: number;
  scale?: number;
  bounds?: { min: [number, number, number]; max: [number, number, number] };
  format?: string;
  skeleton?: boolean;
  error?: Message;
}
interface Options {
  id: string;
  like: string;
  forward: string;
  up: string;
  fit: boolean;
  scale: number;
  centre: boolean;
  points: Record<string, [number, number, number]>;
  name: string;
  description: string;
  allowOutside: boolean;
}

const kFirst = "ship_arg_s_fighter_01_a";  // an Argon Nova: a fighter most know
const axes = ["+z", "-z", "+x", "-x", "+y", "-y"];
const sizes: Record<string, string> = { s: "Small (S)", m: "Medium (M)", l: "Large (L)", xl: "Very large (XL)" };
const kinds = ["engine", "weapon", "turret", "shield", "dock", "cockpit", "camera", "exhaust", "storage", "other"];
const kindLabel = (k: string) => ({
  engine: t("Engines"), weapon: t("Weapons"), turret: t("Turrets"), shield: t("Shields"), dock: t("Docks"), cockpit: t("Cockpit"),
  camera: t("Camera and pilot"), exhaust: t("Exhaust trails"), storage: t("Storage"), other: t("Other points"),
} as Record<string, string>)[k] ?? k;
const fileName = (path: string) => path.replace(/\\/g, "/").split("/").pop() ?? "";
const idFrom = (s: string) => s.toLowerCase().normalize("NFKD").replace(/[^a-z0-9]+/g, "_").replace(/^_+|_+$/g, "").replace(/^([0-9])/, "s$1").slice(0, 30);
const pointLabel = (p: ShipPoint) => (p.name.startsWith("trail:") ? t("Trail %1", Number(p.name.slice(6)) + 1) : p.name.replace(/^con_/, "").replace(/_/g, " "));

export function ShipImport({ id: page }: { id: string }) {
  const doc = "newship:" + page;
  const again = page !== "new";
  const [source, setSource] = useState("");
  const [typed, setTyped] = useState("");
  const [o, setO] = useState<Options>({ id: "", like: kFirst, forward: "+z", up: "+y", fit: true, scale: 1, centre: true, points: {}, name: "", description: "", allowOutside: false });
  const change = (next: Partial<Options>) => setO((old) => ({ ...old, ...next }));
  const [templates, setTemplates] = useState<Template[] | null>(null);
  const [picking, setPicking] = useState(false);
  const [preview, setPreview] = useState<Preview | null>(null);
  const [reading, setReading] = useState(false);
  const [trouble, setTrouble] = useState("");
  const [selected, setSelected] = useState("");
  const [mirror, setMirror] = useState(true);
  const [beside, setBeside] = useState(true);
  const [busy, setBusy] = useState(false);
  const [step, setStep] = useState("");
  const box = useRef<HTMLDivElement>(null);
  const stage = useRef<ShipStage | null>(null);
  const [noGl, setNoGl] = useState("");

  useEffect(() => {
    request<Template[]>("ship.templates", { lang: gameLanguage() }).then(setTemplates, (e: Error) => setTrouble(e.message));
    if (again)
      request<{ id: string; source: string; options: Options & { points: Record<string, number[]> } }[]>("ship.list").then((all) => {
        const mine = all.find((s) => s.id === page);
        if (!mine) return;
        const points: Record<string, [number, number, number]> = {};
        for (const [k, v] of Object.entries(mine.options.points)) points[k] = [v[0], v[1], v[2]];
        setO({ ...mine.options, points, allowOutside: false });
        setSource(mine.source);
        setTyped(mine.source);
      }, fail);
  }, [again, page]);
  useEffect(() => {
    if (!box.current || noGl) return;
    try {
      stage.current = new ShipStage(box.current);
    } catch (e) {
      setNoGl((e as Error).message);
    }
    return () => {
      stage.current?.dispose();
      stage.current = null;
    };
  }, [box.current]);  // eslint-disable-line react-hooks/exhaustive-deps
  useEffect(() => {
    if (!stage.current) return;
    stage.current.onSelect = setSelected;
    stage.current.onMove = (name, position) => {
      setO((old) => {
        const points = { ...old.points, [name]: position };
        const p = preview?.points?.find((x) => x.name === name);
        if (mirror && p?.partner) points[p.partner] = [-position[0], position[1], position[2]];
        return { ...old, points };
      });
    };
  }, [preview, mirror]);
  useEffect(() => stage.current?.select(selected), [selected]);
  useEffect(() => stage.current?.setBeside(beside), [beside]);

  // the template in 3D: once per choice
  useEffect(() => {
    if (!o.like) return;
    request<{ glb?: string }>("ship.template", { ware: o.like }).then((r) => void stage.current?.showTemplate(r.glb || null), fail);
  }, [o.like]);

  // the preview after every change (points moved by hand included), the newest answer only
  const asked = useRef(0);
  const question = JSON.stringify([source, o.like, o.forward, o.up, o.fit, o.scale, o.centre, o.points, o.allowOutside]);
  useEffect(() => {
    const mine = ++asked.current;
    if (!source) {
      setPreview(null);
      return;
    }
    setReading(true);
    const timer = setTimeout(() => {
      setTrouble("");
      request<Preview>("ship.preview", { path: source, options: o }).then((p) => {
        if (asked.current !== mine) return;
        setPreview(p);
        setReading(false);
        if (p.glb) void stage.current?.showModel(p.glb);
        if (p.points && p.bounds) stage.current?.setPoints(p.points, p.bounds.max[2] - p.bounds.min[2]);
      }, (e: Error) => {
        if (asked.current !== mine) return;
        setTrouble(e.message);
        setReading(false);
      });
    }, 200);
    return () => clearTimeout(timer);
  }, [question]);  // eslint-disable-line react-hooks/exhaustive-deps

  const like = templates?.find((x) => x.ware === o.like);
  const id = again ? page : o.id || idFrom(o.name || fileName(source).replace(/\.[^.]*$/, ""));
  const ready = !!preview && !preview.error && !!id && !reading && !busy;
  const groups = useMemo(() => kinds.map((k) => [k, (preview?.points ?? []).filter((p) => p.kind === k)] as const).filter(([, l]) => l.length), [preview?.points]);

  const choose = (file: string) => {
    setSource(file);
    setTyped(file);
    if (!o.name) {
      const title = fileName(file).replace(/\.[^.]*$/, "").replace(/[_-]+/g, " ");
      change({ name: title.charAt(0).toUpperCase() + title.slice(1) });
    }
  };
  const pick = async () => {
    const file = await request<string | null>("dialog.pickFile", { title: t("Choose your model"), kind: t("3D models (glTF, FBX, OBJ)"), patterns: "*.glb;*.gltf;*.fbx;*.obj" });
    if (file) choose(file);
  };
  const run = async () => {
    if (!gameState().project && !(await askForMod())) return;
    setBusy(true);
    const off = on<{ step: string; done: number; all: number }>("ship", (s) => setStep(s.step));
    try {
      const picture = stage.current?.picture() ?? undefined;
      const r = await request<{ id: string; ware: string; notes: Message[] }>(again ? "ship.reimport" : "ship.import",
        again ? { id: page } : { path: source, options: { ...o, id }, picture, lang: gameLanguage() });
      for (const n of r.notes) toast(say(n), { severity: "info" });
      toast(t("%1 is in your mod now", o.name || id), { severity: "success" });
      closeDocument(doc);
      openDocument(entityDoc("ship", r.ware));
    } catch (e) {
      fail(e as Error);
      setBusy(false);
    } finally {
      off();
    }
  };

  const length = preview?.bounds ? preview.bounds.max[2] - preview.bounds.min[2] : 0;
  return (
    <div className="entity-page">
      <Toolbar label={t("Import a ship")} className="entity-toolbar">
        <Button icon={Glyph.Import} variant="primary" disabled={!ready} onClick={() => void run()}>{again ? t("Import again") : t("Add to my mod")}</Button>
        {(reading || busy) && <span className="ship-reading"><Spinner />{busy ? ({ read: t("Reading the model"), fit: t("Fitting it to the template"), pictures: t("Converting the pictures"), write: t("Writing into your mod") } as Record<string, string>)[step] ?? t("Working") : t("Trying it on")}</span>}
        <ToolbarSpacer />
        <Button variant="quiet" icon={Glyph.Discard} disabled={busy} onClick={() => closeDocument(doc)}>{t("Discard")}</Button>
      </Toolbar>
      <div className="entity-scroll">
        <header className="entity-head">
          <div className="entity-title">
            <h1>{again ? t("Change %1", o.name || page) : t("Import a ship")}</h1>
            <div className="entity-sub">{t("A model from Blender or any other 3D program becomes the hull of a new ship. Everything else, cockpit, docks, engines, weapons, flight, comes from a ship of the game you choose.")}</div>
          </div>
        </header>
        <fieldset className="entity-sections ship-import" disabled={busy}>
          <Section title={t("Your model")} className="entity-section entity-section-wide">
            <div className="form-row"><span className="form-label">{t("File")}</span><div className="form-control">
              <TextField value={typed} onChange={setTyped} ariaLabel={t("File")} placeholder={t("a .glb, .gltf, .fbx or .obj file")} disabled={again}
                onBlur={() => typed.trim() !== source && choose(typed.trim())} onKeyDown={(e) => e.key === "Enter" && choose(typed.trim())} />
              {!again && <Button icon={Glyph.Folder} onClick={() => void pick().catch(fail)}>{t("Choose\u2026")}</Button>}
            </div></div>
            <div className="form-row"><span className="form-label">{t("Name")}</span><div className="form-control">
              <TextField value={o.name} onChange={(name) => change({ name })} ariaLabel={t("Name")} placeholder={t("e.g. Kestrel")} disabled={again} />
            </div></div>
            <div className="form-row"><span className="form-label">{t("Description")}</span><div className="form-control">
              <TextField value={o.description} onChange={(description) => change({ description })} ariaLabel={t("Description")} placeholder={t("What the encyclopedia says about it")} disabled={again} />
            </div></div>
            {preview?.notes?.some((n) => n.text.includes("outside its folder")) && (
              <div className="form-row"><span className="form-label">{t("Other folders")}</span><div className="form-control">
                <Checkbox checked={o.allowOutside} onChange={(allowOutside) => change({ allowOutside })} label={t("Read the pictures the model names in other folders")} />
              </div></div>
            )}
          </Section>

          <Section title={t("Built like")} className="entity-section entity-section-wide"
            hint={t("Cockpit, docks, cargo, flight, engines, weapons and shields come from this ship of the game; its hull is replaced by your model.")}>
            <div className="ship-template">
              <GameIcon name={like ? "ship_" + like.macro : null} size={96} fallbackGlyph={Glyph.Ship} />
              <div>
                <div>{like?.name ?? o.like}</div>
                <div className="form-note">{like ? t(sizes[like.size] ?? like.size) : ""}</div>
              </div>
              <Button onClick={() => setPicking(true)} disabled={again}>{t("Choose another")}</Button>
            </div>
          </Section>

          <Section title={t("How it will look")} className="entity-section entity-section-wide"
            actions={<Checkbox checked={beside} onChange={setBeside} label={t("Beside the template")} />}>
            <div className="form-row"><span className="form-label">{t("Front of the model")}</span><div className="form-control">
              <SelectField ariaLabel={t("Front of the model")} value={o.forward} onChange={(forward) => change({ forward })} options={axes.map((a) => ({ value: a, label: a }))} />
              <span className="form-label ship-inline">{t("Top")}</span>
              <SelectField ariaLabel={t("Top")} value={o.up} onChange={(up) => change({ up })} options={axes.map((a) => ({ value: a, label: a }))} />
            </div></div>
            <div className="form-row"><span className="form-label">{t("Size")}</span><div className="form-control">
              <Switch checked={o.fit} onChange={(fit) => change({ fit })} label={o.fit ? t("As long as the template") : t("As the file says (metres)")} />
            </div></div>
            <RangeField label={t("Larger or smaller")} ariaLabel={t("Larger or smaller")} min={0.25} max={4} step={0.05} value={o.scale} onChange={(scale) => change({ scale })}
              displayValue={length ? t("%1 m long", length.toFixed(1)) : `${Math.round(o.scale * 100)} %`} />
            {trouble ? <ErrorState title={t("This model could not be read")} error={trouble} />
              : preview?.error ? <p className="form-warning" role="alert">{say(preview.error)}</p>
              : !source ? <EmptyState icon={Glyph.Ship} title={t("Choose a model to see it here")} />
              : null}
            <div className={cx("ship-stage", !source && "ship-stage-empty")} ref={box}>{noGl && <ErrorState title={t("No 3D view")} error={noGl} />}</div>
            {preview && !preview.error && (
              <p className="ship-facts">{t("%1 triangles", (preview.triangles ?? 0).toLocaleString(document.documentElement.lang || undefined))}{", "}{preview.format}
                {preview.skeleton && <>{", "}{t("its skeleton is not needed for a ship and left out")}</>}</p>
            )}
            {!!preview?.checks?.length && <ul className="ship-checks">{preview.checks.map((c, i) => <li key={i} className="form-warning">{say(c)}</li>)}</ul>}
            {!!preview?.notes?.length && <ul className="ship-notes">{preview.notes.map((n, i) => <li key={i}>{say(n)}</li>)}</ul>}
          </Section>

          {groups.length > 0 && (
            <Section title={t("Points")} className="entity-section entity-section-wide"
              actions={<Checkbox checked={mirror} onChange={setMirror} label={t("Move both sides together")} />}
              hint={preview?.fromModel?.length ? t("%1 points were placed by empties of the same name in your model.", preview.fromModel.length)
                : t("The template's points were moved onto your hull. Choose one and drag it in the view; name an empty in your model like a point to place it exactly.")}>
              <div className="ship-points">
                {groups.map(([k, list]) => (
                  <div key={k} className="ship-point-group">
                    <div className="ship-point-kind"><span className="ship-dot" data-kind={k} />{kindLabel(k)}</div>
                    {list.map((p) => (
                      <div key={p.name} className={cx("ship-point", selected === p.name && "ship-point-on")} role="button" tabIndex={0}
                        onClick={() => setSelected(selected === p.name ? "" : p.name)} onKeyDown={(e) => e.key === "Enter" && setSelected(p.name)}>
                        <span>{pointLabel(p)}</span>
                        <span className="form-note">{p.position.map((v) => v.toFixed(1)).join(" / ")}</span>
                        {o.points[p.name] && (
                          <IconButton icon={Glyph.Reset} label={t("Back to where the template has it")} onClick={(e) => {
                            e.stopPropagation();
                            const points = { ...o.points };
                            delete points[p.name];
                            if (mirror && p.partner) delete points[p.partner];
                            change({ points });
                          }} />
                        )}
                      </div>
                    ))}
                  </div>
                ))}
              </div>
            </Section>
          )}
          <Section title={t("Prices and who builds it")} className="entity-section entity-section-wide"
            hint={t("After adding, the ship opens as a page of its own: there you set its price, who builds and sells it, hull, speed and cargo, as for any ship.")} />
        </fieldset>
      </div>
      {picking && (
        <Picker title={t("Built like")} placeholder={t("Search ships")} current={o.like} loading={t("Reading the ships")}
          entries={templates ? templates.map((x) => ({ key: x.ware, label: x.name || x.ware, hint: `${t(sizes[x.size] ?? x.size)} \u00B7 ${x.ware}`, icon: <GameIcon name={"ship_" + x.macro} size={20} fallbackGlyph={Glyph.Ship} /> })) : null}
          preview={(e) => <div className="ship-pick-preview"><GameIcon name={"ship_" + (templates?.find((x) => x.ware === e.key)?.macro ?? "")} size={160} fallbackGlyph={Glyph.Ship} /></div>}
          onPick={(like) => { change({ like, points: {} }); setPicking(false); }} onCancel={() => setPicking(false)} />
      )}
      {!templates && !trouble && <Skeleton />}
    </div>
  );
}
