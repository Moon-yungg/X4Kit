// What a sky's page asks before it writes at once: a new sky, what is added to one, and which cluster gets it
import { useEffect, useMemo, useState } from "react";
import { request } from "../bridge";
import { idFrom, say, type Message } from "../characters/model";
import { EntityPicker } from "../entities/EntityPicker";
import { gameLanguage, gameState } from "../game";
import { t } from "../i18n";
import { fail, saveDocument } from "../shell/documents";
import { isDirty } from "../entities/drafts";
import { askForMod } from "../shell/ModDialogs";
import { untilReloaded } from "../shell/reload";
import { openDocument } from "../shell/workbench";
import { Button, Checkbox, ColorField, Dialog, NumberField, Radio, SelectField, Skeleton, TextField, toast, ValueButton, IconButton } from "../ui";
import { Glyph } from "../icons";
import { facingMiddle, membersOf, type Sky, type V3 } from "./model";
import { groupName } from "./names";
import { namesake, SkyChooser, skyDoc, useSkies } from "./Skies";

const Row = ({ label, title, children }: { label: string; title?: string; children: React.ReactNode }) => (
  <div className="form-row"><span className="form-label" title={title}>{label}</span><div className="form-control">{children}</div></div>
);
const notes = (r: { notes?: Message[] }) => r.notes?.length && toast(r.notes.map(say).join("\n"), { severity: "warning", duration: 0 });
export const pickPicture = () => request<string | null>("dialog.pickFile", { title: t("Choose your picture"), kind: t("Pictures"), patterns: "*.png;*.jpg;*.jpeg;*.bmp;*.dds" });
const fileName = (path: string) => path.split(/[\\/]/).pop() ?? path;

export function NewSkyDialog({ like, onClose }: { like?: { id: string; name: string }; onClose: () => void }) {
  const { skies } = useSkies();
  const [name, setName] = useState("");
  const [from, setFrom] = useState(like);
  const [picking, setPicking] = useState(false);
  const [busy, setBusy] = useState(false);
  const create = async () => {
    if (!from) return;
    if (!gameState().project && !(await askForMod())) return;
    setBusy(true);
    const wish = (idFrom(name) || "sky").slice(0, 34), there = new Set(skies?.map((s) => s.id.toLowerCase()));
    let id = wish;
    for (let n = 2; there.has(`sky_own_${id}`); n++) id = `${wish}_${n}`;
    try {
      const r = await untilReloaded("sky:new", () => request<{ id: string; notes: Message[] }>("sky.copy", { like: from.id, id, title: name.trim() }));
      notes(r);
      onClose();
      openDocument(skyDoc(r.id));
    } catch (e) {
      fail(e as Error);
      setBusy(false);
    }
  };
  if (picking) return <SkyChooser title={t("Sky")} current={from?.id} onCancel={() => setPicking(false)} onPick={(id, picked) => (setPicking(false), setFrom({ id, name: picked }))} />;
  return (
    <Dialog title={t("New sky")} size="narrow" onClose={busy ? null : onClose}
      footer={<><Button onClick={onClose} disabled={busy}>{t("Cancel")}</Button><Button variant="primary" onClick={() => void create()} disabled={busy || !name.trim() || !from}>{t("Create")}</Button></>}>
      <Row label={t("Name")}><TextField value={name} onChange={setName} autoFocus ariaLabel={t("Name")} /></Row>
      <Row label={t("Begins as")} title={t("A new sky begins as a copy. Afterwards you change, add and remove what you like.")}>
        <ValueButton aria-label={t("Begins as")} data-like onClick={() => setPicking(true)}>{from?.name ?? t("Choose\u2026")}</ValueButton>
      </Row>
    </Dialog>
  );
}

type What = "parts" | "planet" | "picture" | "backdrop" | "model";
const usual: Record<string, { size: number; far: number }> = { planet: { size: 40000, far: 200000 }, picture: { size: 150000, far: 300000 }, model: { size: 8000, far: 60000 } };  // kilometres

// `ahead`: where one looks; there it comes to stand
export function AddToSky({ sky, ahead, onClose }: { sky: Sky; ahead: V3; onClose: () => void }) {
  const doc = skyDoc(sky.id);
  const [what, setWhat] = useState<What>("planet");
  const [name, setName] = useState("");
  const [files, setFiles] = useState<Record<string, string>>({});
  const [size, setSize] = useState<number | null>(null);
  const [air, setAir] = useState<string | null>("#7fb4ff");
  const [from, setFrom] = useState<{ id: string; name: string } | null>(null);
  const [picking, setPicking] = useState(false);
  const [other, setOther] = useState<Sky | null>(null);
  const [group, setGroup] = useState("");
  const [busy, setBusy] = useState(false);
  const { skies } = useSkies();
  useEffect(() => {
    if (!from) return;
    let live = true;
    setOther(null), setGroup("");
    const id = skies?.find((s) => [s.id, ...namesake(s).map((c) => c.id)].some((x) => x.toLowerCase() === from.id.toLowerCase()))?.id ?? from.id;
    request<Sky>("sky.read", { id, lang: gameLanguage() }).then((s) => live && setOther(s), fail);
    return () => {
      live = false;
    };
  }, [from, skies]);
  const groups = useMemo(() => (other ? [...new Set(other.parts.filter((p) => p.kind !== "hidden").map((p) => p.group))] : []), [other]);
  const ready = what === "parts" ? !!group : what === "model" ? !!files.model : !!files.picture;
  const add = async () => {
    const { size: least, far } = usual[what] ?? { size: 0, far: 0 }, at = ahead.map((v) => v * far * 1000) as V3;
    const addition = what === "parts" ? { kind: what, from: other!.id, parts: membersOf(other!.parts, group).map((p) => p.id) }
      : { kind: what, name: name.trim() || fileName(files.model ?? files.picture).replace(/\.[^.]*$/, ""), ...files, ...(what !== "backdrop" && { radius: (size ?? least) * 1000, at, turn: what === "picture" ? facingMiddle(at) : [0, 0, 0, 1] }), ...(what === "planet" && air && { atmosphere: air }) };
    if (!gameState().project && !(await askForMod())) return;
    setBusy(true);
    try {
      if (isDirty(doc) && !(await saveDocument(doc))) return setBusy(false);
      notes(await untilReloaded(doc, () => request<{ notes: Message[] }>("sky.add", { id: sky.id, addition })));
      onClose();
    } catch (e) {
      fail(e as Error);
      setBusy(false);
    }
  };
  const choose = async (key: string) => {
    const file = key === "model" ? await request<string | null>("dialog.pickFile", { title: t("Choose your model"), kind: t("3D models (glTF, FBX, OBJ)"), patterns: "*.glb;*.gltf;*.fbx;*.obj" }) : await pickPicture();
    if (file) setFiles((f) => ({ ...f, [key]: file }));
  };
  const picture = (key: string, label: string, title?: string, needed = false) => (
    <Row label={label} title={title}>
      <ValueButton aria-label={label} data-file={key} onClick={() => void choose(key).catch(fail)}>{files[key] ? fileName(files[key]) : t("Choose\u2026")}</ValueButton>
      {!needed && files[key] && <IconButton icon={Glyph.Delete} label={t("Without")} onClick={() => setFiles(({ [key]: _, ...rest }) => rest)} />}
    </Row>
  );
  if (picking) return <SkyChooser current={from?.id} exclude={(s) => s.id === sky.id} onCancel={() => setPicking(false)} onPick={(id, picked) => (setPicking(false), setFrom({ id, name: picked }))} />;
  return (
    <Dialog title={t("Add to the sky")} onClose={busy ? null : onClose}
      footer={<><Button onClick={onClose} disabled={busy}>{t("Cancel")}</Button><Button variant="primary" data-add onClick={() => void add()} disabled={busy || !ready}>{t("Add")}</Button></>}>
      <Row label={t("What")}>
        <SelectField ariaLabel={t("What")} value={what} onChange={(v) => (setWhat(v as What), setSize(null), setFiles({}))} options={[
          { value: "planet", label: t("A planet of your own") }, { value: "parts", label: t("Something of another sky") }, { value: "picture", label: t("A picture in the sky (nebula, galaxy)") },
          { value: "backdrop", label: t("A picture all around") }, { value: "model", label: t("A 3D model of your own") },
        ]} />
      </Row>
      {what === "parts" ? <>
        <Row label={t("Sky")}><ValueButton aria-label={t("Sky")} data-like onClick={() => setPicking(true)}>{from?.name ?? t("Choose\u2026")}</ValueButton></Row>
        {from && (other ? (
          <div className="sky-choices" role="radiogroup" aria-label={t("What")}>
            {groups.map((g) => <Radio key={g} checked={group === g} onChange={() => setGroup(g)} label={groupName(other.parts, g)} />)}
          </div>
        ) : <Skeleton />)}
      </> : <>
        <Row label={t("Name")}><TextField value={name} onChange={setName} ariaLabel={t("Name")} placeholder={fileName(files.model ?? files.picture ?? "").replace(/\.[^.]*$/, "")} /></Row>
        {what === "model" ? picture("model", t("3D model"), undefined, true) : picture("picture", t("Picture"), what === "picture" ? t("Black is clear, everything else shines.") : t("Twice as wide as high, as maps of planets are"), true)}
        {what === "planet" && <>
          {picture("glow", t("Lights at night"), t("What shines on the dark side, as cities do. The same size as the picture."))}
          {picture("relief", t("Relief"), t("A normal map"))}
          <Row label={t("Atmosphere")}>
            <Checkbox checked={air !== null} onChange={(on) => setAir(on ? "#7fb4ff" : null)} ariaLabel={t("Atmosphere")} />
            {air !== null && <ColorField value={air} onChange={setAir} ariaLabel={t("Colour of the atmosphere")} showThemeColor={false} />}
          </Row>
        </>}
        {what !== "backdrop" && <Row label={t("Radius")}><NumberField value={size ?? usual[what].size} min={1} max={5e6} digits={0} ariaLabel={t("Radius")} onCommit={setSize} /><span className="form-unit">km</span></Row>}
        <p className="form-note">{what === "backdrop" ? t("It takes the place of the background.") : t("It comes to stand where you look.")}</p>
      </>}
    </Dialog>
  );
}

// a cluster gets the sky
export function UseSky({ sky, name, onClose }: { sky: string; name: string; onClose: () => void }) {
  return (
    <EntityPicker kind="cluster" size={220} onCancel={onClose} onPick={(cluster, picked) => {
      onClose();
      void untilReloaded(skyDoc(sky), () => request("map.setSky", { cluster, like: sky })).then(() => toast(t("%1 now has the sky of %2.", picked, name), { severity: "success" }), (e: Error) => fail(e));
    }} />
  );
}
