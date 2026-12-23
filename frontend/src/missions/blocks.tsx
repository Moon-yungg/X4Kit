// Building blocks for missions as the host describes them (core/src/mission_blocks.cpp): the dialog that puts one into a
// script, and the one that makes a mission of one's own from them
import { useEffect, useState } from "react";
import { request } from "../bridge";
import { missionDoc } from "../entities/drafts";
import { FieldRow } from "../entities/fields";
import { sameValue, type Field, type Value } from "../entities/model";
import { gameLanguage } from "../game";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { fail } from "../shell/documents";
import { askForMod } from "../shell/ModDialogs";
import { openDocument } from "../shell/workbench";
import { gameState } from "../game";
import { Button, cx, Dialog, IconButton, Skeleton, toast } from "../ui";
import { blockGlyph } from "./model";
import { templates, type MissionTemplate } from "./templates";

export interface Block {
  id: string;
  label: string;  // catalog key
  help?: string;
  where: "actions" | "step";
  fields: Field[];
}
interface Blocks {
  blocks: Block[];
  mission: Field[];  // what a new mission asks for
}
let known: Promise<Blocks> | null = null;
export function useBlocks(): Blocks | null {
  const [blocks, setBlocks] = useState<Blocks | null>(null);
  useEffect(() => {
    let live = true;
    known ??= request<Blocks>("mission.blocks");
    known.then((b) => live && setBlocks(b), () => (known = null));
    return () => {
      live = false;
    };
  }, []);
  return blocks;
}

type Values = Record<string, Value>;
const starts: Record<string, string> = { amount: "1", time: "10", distance: "5", money: "10000", value: "0.0051", difficulty: "level.easy", relation: "noenemy", minimum: "0", reputation: "0.0051" };
const startValues = (fields: Field[]): Values => Object.fromEntries(fields.map((f) => [f.key, { text: starts[f.key] ?? "" }]));
export const textsOf = (v: Values) => Object.fromEntries(Object.entries(v).filter(([, x]) => x.text !== "").map(([k, x]) => [k, x.text]));

// the task as the briefing says it, from what was chosen, until the user writes his own
export function taskText(block: string, v: Values): string {
  const name = (key: string) => v[key]?.display || v[key]?.text || "\u2026";
  switch (block) {
    case "visit": return t("Fly to %1", name("sector"));
    case "station": return t("Fly to a station of: %1", name("faction"));
    case "deliver": return t("Deliver %1 x %2", v.amount?.text || "\u2026", name("ware"));
    case "destroy": return t("Destroy %1 x %2 in %3", v.amount?.text || "\u2026", name("ship"), name("sector"));
    case "escort": return t("Escort %1 to %2", name("ship"), name("target"));
    case "talk": return t("Talk to the manager of a station of: %1", name("faction"));
    case "pause": return t("Wait");
    default: return "";
  }
}
const withTask = (block: Block, v: Values): Values => (block.where === "step" && !v.text?.text ? { ...v, text: { text: taskText(block.id, v) } } : v);
const complete = (fields: Field[], v: Values) => fields.every((f) => f.optional || (v[f.key]?.text ?? "").trim() !== "");

function BlockForm({ fields, block, values, onChange, levels }: { fields: Field[]; block?: Block; values: Values; onChange: (v: Values) => void; levels?: { value: string; label: string }[] }) {
  return (
    <div className="mission-form">
      {fields.map((f) => {
        const auto = block?.where === "step" && f.key === "text" && !values.text?.text;
        return (
          <FieldRow key={f.key} field={{ ...f, optional: !!f.optional, ...(f.key === "difficulty" && levels ? { choices: levels } : {}) }}
            value={auto ? { text: taskText(block.id, values) } : (values[f.key] ?? { text: "" })} dirty={false}
            onChange={(v) => !sameValue(v, values[f.key]) && onChange({ ...values, [f.key]: v })} />
        );
      })}
    </div>
  );
}

function BlockList({ blocks, chosen, onChoose }: { blocks: Block[]; chosen: string; onChoose: (b: Block) => void }) {
  return (
    <div className="mission-names" role="listbox" aria-label={t("Building blocks")}>
      {blocks.map((b) => (
        <button key={b.id} type="button" role="option" data-block={b.id} aria-selected={b.id === chosen} className={cx("mission-name", b.id === chosen && "mission-name-active")} onClick={() => onChoose(b)}>
          <span className="ui-glyph" aria-hidden="true">{glyph(blockGlyph(b.id))}</span>
          <span>{t(b.label)}</span>
        </button>
      ))}
    </div>
  );
}

// `onInsert` resolves when the script takes the block; what it refuses stays in the dialog
export function BlockDialog({ steps, onInsert, onClose }: { steps: boolean; onInsert: (block: string, values: Record<string, string>) => Promise<void>; onClose: () => void }) {
  const all = useBlocks();
  const list = all?.blocks.filter((b) => (b.where === "step") === steps) ?? [];
  const [chosen, setChosen] = useState("");
  const [forms, setForms] = useState<Record<string, Values>>({});
  const [error, setError] = useState("");
  const [busy, setBusy] = useState(false);
  const block = list.find((b) => b.id === chosen) ?? list[0];
  const values = block ? (forms[block.id] ?? startValues(block.fields)) : {};
  const insert = () => {
    setBusy(true);
    setError("");
    onInsert(block.id, textsOf(withTask(block, values))).then(onClose, (e: Error) => {
      setBusy(false);
      setError(e.message);
    });
  };
  return (
    <Dialog title={steps ? t("Add a step to the mission") : t("Add an action")} size="wide" onClose={busy ? null : onClose} closeOnBackdrop={false}
      footer={<><Button onClick={onClose} disabled={busy}>{t("Cancel")}</Button><Button variant="primary" onClick={insert} disabled={!block || busy || !complete(block.fields, withTask(block, values))}>{t("Add")}</Button></>}>
      {!block ? <Skeleton /> : (
        <div className="mission-split mission-split-dialog">
          <BlockList blocks={list} chosen={block.id} onChoose={(b) => { setChosen(b.id); setError(""); }} />
          <div>
            {block.help && <p className="form-note">{t(block.help)}</p>}
            <BlockForm key={block.id} fields={block.fields} block={block} values={values} onChange={(v) => setForms({ ...forms, [block.id]: v })} />
            {error && <p className="form-warning" role="alert">{error}</p>}
          </div>
        </div>
      )}
    </Dialog>
  );
}

// where a new mission begins: a template's steps, or none
function TemplateList({ kinds, onChoose }: { kinds: Block[]; onChoose: (template: MissionTemplate | null) => void }) {
  return (
    <div className="mission-templates">
      {templates.filter((x) => x.steps.every((s) => kinds.some((b) => b.id === s.block))).map((x) => (
        <button key={x.id} type="button" className="mission-template" data-template={x.id} onClick={() => onChoose(x)}>
          <span className="mission-template-glyphs" aria-hidden="true">{x.steps.map((s, i) => <span key={i} className="ui-glyph">{glyph(blockGlyph(s.block))}</span>)}</span>
          <span>{t(x.label)}</span>
          <span className="mission-caption">{t(x.help)}</span>
        </button>
      ))}
      <button type="button" className="mission-template" data-template="empty" onClick={() => onChoose(null)}>
        <span className="mission-template-glyphs" aria-hidden="true"><span className="ui-glyph">{glyph(Glyph.Add)}</span></span>
        <span>{t("Empty mission")}</span>
        <span className="mission-caption">{t("Choose every step yourself.")}</span>
      </button>
    </div>
  );
}

const fileFrom = (name: string) =>
  name.normalize("NFD").replace(/[\u0300-\u036f]/g, "").replace(/\u00df/g, "ss").toLowerCase().replace(/[^a-z0-9]+/g, "_").replace(/^_+|_+$/g, "").slice(0, 40);

interface NewStep { key: number; block: string; values: Values }
export function NewMissionDialog({ levels, onClose }: { levels: { value: string; label: string }[]; onClose: () => void }) {
  const all = useBlocks();
  const kinds = all?.blocks.filter((b) => b.where === "step") ?? [];
  const [values, setValues] = useState<Values | null>(null);
  const [steps, setSteps] = useState<NewStep[]>([]);
  const [open, setOpen] = useState(0);
  const [begun, setBegun] = useState(false);
  const [error, setError] = useState("");
  const [busy, setBusy] = useState(false);
  if (!all) return <Dialog title={t("New mission")} onClose={onClose} size="wide"><Skeleton /></Dialog>;
  const begin = (x: MissionTemplate | null) => {
    if (x) {
      setValues({ ...startValues(all.mission), name: { text: t(x.label) }, description: { text: t(x.description) } });
      setSteps(x.steps.map((s, i) => ({ key: i + 1, block: s.block, values: { ...startValues(kinds.find((b) => b.id === s.block)!.fields), ...Object.fromEntries(Object.entries(s.values ?? {}).map(([k, text]) => [k, { text }])) } })));
      setOpen(1);
    }
    setBegun(true);
  };
  if (!begun)
    return (
      <Dialog title={t("New mission")} size="wide" onClose={onClose} footer={<Button onClick={onClose}>{t("Cancel")}</Button>}>
        <p className="form-note">{t("What is it about? Every step can be changed, added or removed afterwards.")}</p>
        <TemplateList kinds={kinds} onChoose={begin} />
      </Dialog>
    );
  const form = values ?? startValues(all.mission);
  const file = fileFrom(form.name?.text ?? "");
  const add = (b: Block) => {
    const key = Math.max(0, ...steps.map((s) => s.key)) + 1;
    setSteps([...steps, { key, block: b.id, values: startValues(b.fields) }]);
    setOpen(key);
  };
  const blockOf = (id: string) => kinds.find((b) => b.id === id)!;
  // what is still needed, in the order it stands on the page
  const gap = steps.findIndex((s) => !complete(blockOf(s.block).fields, withTask(blockOf(s.block), s.values)));
  const lackOf = (fields: Field[], v: Values) => t(fields.find((f) => !f.optional && !(v[f.key]?.text ?? "").trim())?.label ?? "");
  const lacks = !complete(all.mission, form) ? t("Still missing: %1.", lackOf(all.mission, form))
    : !file ? t("The name needs at least one letter from a to z or a digit: the file of the mission is named after it.")
    : !steps.length ? t("Add at least one step: what the player has to do.")
    : gap >= 0 ? t("Still missing in step %1: %2.", gap + 1, lackOf(blockOf(steps[gap].block).fields, withTask(blockOf(steps[gap].block), steps[gap].values))) : "";
  const move = (i: number, by: number) => {
    const next = [...steps];
    [next[i], next[i + by]] = [next[i + by], next[i]];
    setSteps(next);
  };
  const create = async () => {
    setError("");
    if (!gameState().project && !(await askForMod())) return;
    setBusy(true);
    try {
      const { id } = await request<{ id: string }>("mission.create", {
        file, values: textsOf(form), lang: gameLanguage(),
        steps: steps.map((s) => ({ block: s.block, values: textsOf(withTask(blockOf(s.block), s.values)) })),
      });
      toast(t("Saved to your mod"), { severity: "success" });
      onClose();
      openDocument(missionDoc(id));
    } catch (e) {
      setBusy(false);
      setError((e as Error).message);
    }
  };
  return (
    <Dialog title={t("New mission")} size="wide" className="mission-new" onClose={busy ? null : onClose} closeOnBackdrop={false}
      footer={<><Button onClick={onClose} disabled={busy}>{t("Cancel")}</Button><Button variant="primary" onClick={() => void create().catch(fail)} disabled={busy || !!lacks} title={lacks || undefined}>{t("Create mission")}</Button></>}>
      <div className="mission-new-scroll">
      <p className="form-note">{t("Made from the building blocks of the game's own missions and checked against the game's rules for scripts. How it plays has not been tried: test it in the game.")}</p>
      <BlockForm fields={all.mission} values={form} onChange={setValues} levels={levels} />
      <div className="section-title mission-new-title">{t("What the player has to do, one after the other")}</div>
      {steps.map((s, i) => {
        const b = blockOf(s.block);
        return (
          <div key={s.key} className="mission-new-step" data-step={s.block}>
            <div className="mission-new-head">
              <button type="button" className="mission-cue-head" aria-expanded={open === s.key} onClick={() => setOpen(open === s.key ? 0 : s.key)}>
                <span className="ui-glyph" aria-hidden="true">{glyph(open === s.key ? Glyph.ChevronDown : Glyph.ChevronRight)}</span>
                <span className="ui-glyph" aria-hidden="true">{glyph(blockGlyph(s.block))}</span>
                <span>{`${i + 1}. ${t(b.label)}`}</span>
                <span className="mission-headline">{s.values.text?.text || taskText(s.block, s.values)}</span>
              </button>
              <IconButton icon={Glyph.Up} label={t("Move up")} disabled={i === 0} onClick={() => move(i, -1)} />
              <IconButton icon={Glyph.ChevronDown} label={t("Move down")} disabled={i === steps.length - 1} onClick={() => move(i, 1)} />
              <IconButton icon={Glyph.Cancel} label={t("Remove")} onClick={() => setSteps(steps.filter((x) => x !== s))} />
            </div>
            {open === s.key && (
              <div className="mission-new-body">
                {b.help && <p className="form-note">{t(b.help)}</p>}
                <BlockForm fields={b.fields} block={b} values={s.values} onChange={(v) => setSteps(steps.map((x) => (x === s ? { ...s, values: v } : x)))} />
              </div>
            )}
          </div>
        );
      })}
      <div className="mission-new-add">
        {kinds.map((b) => <Button key={b.id} icon={blockGlyph(b.id)} onClick={() => add(b)}>{t(b.label)}</Button>)}
      </div>
      </div>
      {error ? <p className="form-warning" role="alert">{error}</p> : lacks && <p className="form-note" role="status">{lacks}</p>}
    </Dialog>
  );
}
