// On a ship's page: whether the game can build it at all (core: x4::ship_buildable), and "New variant"
import { useEffect, useState } from "react";
import { request } from "../bridge";
import { gameLanguage, gameState, useGame, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { fail } from "../shell/documents";
import { askForMod } from "../shell/ModDialogs";
import { untilReloaded } from "../shell/reload";
import { openDocument } from "../shell/workbench";
import { Button, cx, Dialog, plainText, Section, SelectField, Skeleton, Spinner, TextField } from "../ui";
import { entityDoc } from "./drafts";
import { useEntities, useRemoved, type Entity } from "./model";
import { idFrom } from "./newId";
import { shortOf, variantValues, type Sort } from "./variant";

interface Check { id: string; state: "yes" | "look" | "no"; message: { text: string; args: string[] } }
const kGlyph = { yes: Glyph.CheckMark, look: Glyph.Warning, no: Glyph.Error };

export function Buildable({ id }: { id: string }) {
  const generation = useGeneration();
  const [checks, setChecks] = useState<Check[] | null>(null);
  useEffect(() => {
    let live = true;
    request<Check[]>("entity.buildable", { id, lang: gameLanguage() }).then((c) => live && setChecks(c), () => live && setChecks([]));
    return () => void (live = false);
  }, [id, generation]);
  if (checks && !checks.length) return null;
  const worst = checks?.some((c) => c.state === "no") ? "no" : checks?.some((c) => c.state === "look") ? "look" : "yes";
  return (
    <Section title={t("Can it be built?")} className="entity-section" hint={t("As it is saved, in a new game.")}>
      {!checks ? <Skeleton /> : <>
        <p className="form-note" data-buildable={worst}>{worst === "no" ? t("No, something is missing.") : worst === "look" ? t("Yes, with limits.") : t("Yes, everything is there.")}</p>
        <ul className="build-checks">
          {checks.map((c) => <li key={c.id} data-check={c.id}><span className={cx("ui-glyph", `build-${c.state}`)} aria-hidden="true">{glyph(kGlyph[c.state])}</span><span>{t(c.message.text, ...c.message.args)}</span></li>)}
        </ul>
      </>}
    </Section>
  );
}

export function VariantDialog({ entity, onClose }: { entity: Entity; onClose: () => void }) {
  const { project } = useGame();
  const { rows } = useEntities("ship"), gone = useRemoved("ship");
  const model = plainText(entity.values.basename?.display || entity.values.basename?.text || entity.summary.name);
  const [variant, setVariant] = useState(""), [typedName, setName] = useState(""), [typed, setTyped] = useState("");
  const [sort, setSort] = useState<Sort>("sturdy");
  const [busy, setBusy] = useState(false);
  const name = typedName || (variant.trim() ? `${model} ${variant.trim()}` : "");
  const id = typed || (variant.trim() ? idFrom(`ship ${project?.id ?? ""} ${name}`, [...(rows ?? []), ...gone]) : "");
  const badId = !id ? "" : !/^[A-Za-z0-9_]+$/.test(id) ? t("Only the letters a to z, digits and _ are possible.")
    : [...(rows ?? []), ...gone].some((r) => r.id.toLowerCase() === id.toLowerCase()) ? t("The game or your mod already has something with this id.") : "";
  const create = async () => {
    if (!gameState().project && !(await askForMod())) return;
    setBusy(true);
    const doc = entityDoc("ship", id);
    try {
      await untilReloaded(doc, () => request("entity.duplicate", { kind: "ship", id: entity.summary.id, newId: id, name: name.trim(), without: [], lang: gameLanguage() }));
    } catch (e) {
      return (setBusy(false), fail(e as Error));
    }
    // (the ship is there now: should its values be refused, its page shows it as the original)
    const changes = { variation: { text: variant.trim() }, shortvariation: { text: shortOf(variant) }, ...variantValues(entity.values, sort) };
    await untilReloaded(doc, () => request("entity.save", { kind: "ship", id, changes, lang: gameLanguage() })).catch(fail);
    onClose();
    openDocument(doc);
  };
  return (
    <Dialog title={t("New variant of %1", model)} onClose={busy ? null : onClose} size="narrow"
      footer={<><Button onClick={onClose} disabled={busy}>{t("Cancel")}</Button><Button variant="primary" data-create-variant onClick={() => void create()} disabled={!variant.trim() || !name.trim() || !id || !!badId || busy}>{busy ? <><Spinner /> {t("Creating")}</> : t("Create")}</Button></>}>
      <div className="form-row"><span className="form-label">{t("Variant")}</span><div className="form-control"><TextField value={variant} onChange={setVariant} autoFocus placeholder="Sentinel" ariaLabel={t("Variant")} /></div></div>
      <div className="form-row"><span className="form-label">{t("Name")}</span><div className="form-control"><TextField value={name} onChange={setName} ariaLabel={t("Name")} /></div></div>
      <div className="form-row" title={t("As the game's own variants differ: a fifth more or less hull, hold, mass and price, a tenth in drag.")}><span className="form-label">{t("Values")}</span><div className="form-control">
        <SelectField value={sort} ariaLabel={t("Values")} onChange={(v) => setSort(v as Sort)} options={[
          { value: "sturdy", label: t("Sturdier and roomier, but slower") }, { value: "fast", label: t("Lighter and faster, but weaker") }, { value: "same", label: t("Like the original") },
        ]} /></div></div>
      <div className="form-row" title={t("The id is the internal name; players never see it.")}><span className="form-label">{t("Id")}</span><div className="form-control"><TextField value={id} onChange={setTyped} invalid={!!badId} ariaLabel={t("Id")} /></div></div>
      {badId && <p className="form-warning" role="alert">{badId}</p>}
    </Dialog>
  );
}
