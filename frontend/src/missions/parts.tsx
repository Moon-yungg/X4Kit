// What the mission views share: one value as a form row, a step with its values, what a cue waits for and does
import { useEffect, useState } from "react";
import { request } from "../bridge";
import { FieldRow, showNumber } from "../entities/fields";
import type { Field, Value } from "../entities/model";
import { gameLanguage } from "../game";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { fail } from "../shell/documents";
import { Button, cx, IconButton } from "../ui";
import type { Block } from "./blocks";
import { headline, sentence, stepGlyph, type Ability, type MissionCondition, type MissionCue, type MissionOp, type MissionStep, type MissionValue, type ShownCue } from "./model";

const levels = ["trivial", "veryeasy", "easy", "medium", "hard", "veryhard", "impossible"];
// the difficulty names are the game's own texts {1001,4001} ...
export function useLevels(): { value: string; label: string }[] {
  const [names, setNames] = useState<string[]>(levels);
  useEffect(() => {
    let live = true;
    request<string[]>("text.resolve", { values: levels.map((_, i) => `{1001,${4001 + i}}`), lang: gameLanguage() }).then((x) => live && setNames(x), () => {});
    return () => {
      live = false;
    };
  }, []);
  return levels.map((l, i) => ({ value: "level." + l, label: names[i] ?? l }));
}

// what the page passes down: the value of a place now, and how to change it
export interface Edit {
  value: (v: MissionValue) => Value;
  dirty: (key: string) => boolean;
  change: (v: MissionValue, next: Value) => void;
  places: (key: string) => number;
  levels: { value: string; label: string }[];
  readonly: boolean;
  technical: boolean;  // the inner workings show, computed values too
  operate: (op: MissionOp) => Promise<void>;  // a change of the steps; refused ones reject
  insert: (at: string, steps: boolean) => void;  // asks what to put there
  blocks: Block[];
}

// what may be done with a step as a whole
export function StepActions({ place, can, step, edit }: { place: string; can: Ability[]; step?: boolean; edit: Edit }) {
  const run = (op: MissionOp) => void edit.operate(op).catch(fail);
  const has = (a: Ability) => can.includes(a);
  if (!can.some((a) => a !== "insert")) return null;
  return (
    <span className="mission-actions" onClick={(e) => e.stopPropagation()}>
      {(has("up") || has("down")) && <IconButton icon={Glyph.Up} label={t("Move up")} disabled={!has("up")} onClick={() => run({ kind: "move", at: place, by: -1 })} />}
      {(has("up") || has("down")) && <IconButton icon={Glyph.ChevronDown} label={t("Move down")} disabled={!has("down")} onClick={() => run({ kind: "move", at: place, by: 1 })} />}
      {has("duplicate") && <IconButton icon={Glyph.Duplicate} label={t("Duplicate")} onClick={() => run({ kind: "duplicate", at: place })} />}
      {has("remove") && <IconButton icon={Glyph.Delete} label={t("Remove")} onClick={() => run({ kind: "remove", at: place })} />}
      {has("after") && <IconButton icon={Glyph.Add} label={step ? t("Add a step after this one") : t("Add an action after this one")} onClick={() => edit.insert(place, !!step)} />}
    </span>
  );
}

const fieldTypes = { text: "name", gametext: "name", string: "name", number: "number", integer: "integer", bool: "bool", choice: "choice", ref: "ref", expression: "text" } as const;

export function ValueRow({ v, edit }: { v: MissionValue; edit: Edit }) {
  const places = edit.places(v.key);
  const help = [
    v.via && t("Set in the step \u201c%1\u201d", v.via),
    v.type === "expression" && t("The game computes this while the mission runs. Change it only if you know the script's language."),
    v.spoken && t("Only the written line changes: the recorded voice stays as it is."),
    v.type === "gametext" && t("Changes the game's own text, in this language only."),
    places > 1 && t("The same text stands at %1 places of this script; all of them change together.", places),
  ].filter(Boolean).join("\n");
  const field: Field = {
    key: v.key, label: v.label, type: fieldTypes[v.type], path: v.key, unit: v.unit, ref: v.ref, min: v.min, max: v.max, standing: v.standing, percent: v.percent, bar: v.bar, help: help || undefined,
    choices: v.type === "choice" ? edit.levels : undefined,
  };
  return (
    <fieldset disabled={edit.readonly} className={cx("mission-value", v.type === "expression" && "mission-computed")}>
      <FieldRow field={field} value={edit.value(v)} game={v.game} dirty={edit.dirty(v.key)} onChange={(next) => edit.change(v, next)} />
    </fieldset>
  );
}

function Step({ step, edit }: { step: MissionStep; edit: Edit }) {
  // what the game computes is named, its formula is part of the inner workings (unless the mod has changed it)
  const hidden = (v: MissionValue) => v.type === "expression" && !edit.technical && !edit.dirty(v.key) && (!v.game || v.game.text === v.text);
  const computed = [...new Set(step.values.filter(hidden).map((v) => t(v.label)))];
  return (
    <div className="mission-step" data-step={step.kind}>
      {step.kind !== "task" && <span className="ui-glyph mission-step-glyph" aria-hidden="true">{glyph(stepGlyph(step.kind))}</span>}
      <div className="mission-step-body">
        <div className="mission-step-head" hidden={step.kind === "task"}>
          <span>{t(step.label)}</span>
          {step.kind === "if" && step.words && <span className="mission-words">{sentence(step.words)}</span>}
          {step.caption && (step.kind !== "text" || edit.technical) && <span className="mission-caption" title={step.caption}>{step.caption}</span>}
          {step.condition && (
            <span className="mission-condition" title={step.condition === "else" ? t("Only when the condition before it does not hold") : t("Only when: %1", step.words?.length ? sentence(step.words) : step.condition)}>
              {step.condition === "else" ? t("otherwise") : t("conditional")}
            </span>
          )}
          {step.place && step.can && <StepActions place={step.place} can={step.can} edit={edit} />}
        </div>
        {step.values.filter((v) => !hidden(v)).map((v) => <ValueRow key={v.key} v={v} edit={edit} />)}
        {step.values.some((v) => v.spoken) && <div className="mission-computed-note">{t("The recorded voice stays as it is.")}</div>}
        {computed.length > 0 && <div className="mission-computed-note">{t("The game works out: %1", computed.join(", "))}</div>}
      </div>
    </div>
  );
}

// what starts a step, in words; the things and numbers it asks for can be changed right there
function Conditions({ conditions, edit }: { conditions: MissionCondition[]; edit: Edit }) {
  return (
    <div className="mission-conditions">
      {conditions.map((k, i) => (
        <div key={i} className="mission-when" style={{ paddingLeft: `calc(${Math.min(k.depth, 4)} * var(--mission-indent))` }}>
          <div className={cx("mission-when-words", (k.kind === "any" || k.kind === "all") && "mission-when-group")}>{sentence(k.words)}</div>
          {k.values.map((v) => <ValueRow key={v.key} v={v} edit={edit} />)}
        </div>
      ))}
    </div>
  );
}

// a closed step in a few words: the first text a player would read there, else what happens
export function summaryOf(steps: MissionStep[]): string {
  const text = headline(steps);
  if (text) return text;
  const words = steps.map((s) => {
    const n = s.values.find((v) => v.type === "number" || v.type === "integer");
    if (s.kind === "if" && s.words?.length) return `${t(s.label)}: ${sentence(s.words)}`;
    const detail = s.caption || (n && (s.kind === "wait" || s.kind === "reward") ? `${showNumber(Number(n.text))} ${n.unit ?? ""}`.trim() : "");
    return detail ? `${t(s.label)}: ${detail}` : t(s.label);
  });
  return [...new Set(words)].slice(0, 3).join(" \u00b7 ");
}

export const blockOf = (cue: MissionCue, edit: Edit) => (cue.step ? edit.blocks.find((b) => b.id === cue.step) : undefined);
// a building block's name, a part of the frame of a mission made here, else the script's own name for it
export function cueTitle(cue: MissionCue, edit: Edit): string {
  const block = blockOf(cue, edit);
  return block ? t(block.label) : cue.frame ? t(cue.frame) : cue.title;
}

// when a cue starts and what it does
// (`quiet`: the page has its own button for a new action)
export function CueBody({ shown, edit, quiet }: { shown: ShownCue; edit: Edit; quiet?: boolean }) {
  const { cue, steps } = shown;
  const block = blockOf(cue, edit);
  const triggers = cue.triggers.map((x) => [x.label && t(x.label), x.detail && (x.label ? `(${x.detail})` : x.detail)].filter(Boolean).join(" "));
  return (
    <>
      {block && !edit.technical ? null : cue.conditions.length > 0 ? (
        <div className="mission-trigger">
          <span className="mission-trigger-label">{t("Starts when")}</span>
          <Conditions conditions={cue.conditions} edit={edit} />
        </div>
      ) : (triggers.length > 0 || cue.library) && (
        <div className="mission-trigger">
          <span className="mission-trigger-label">{t("Starts when")}</span>
          <span>{triggers.length ? triggers.join(` ${t("or")} `) : t("another step calls it")}</span>
        </div>
      )}
      {steps.map((s, i) => <Step key={i} step={s} edit={edit} />)}
      {cue.can?.includes("insert") && !cue.step && !cue.library && !quiet && (
        <Button variant="quiet" icon={Glyph.Add} className="mission-add" onClick={() => edit.insert(cue.name + ":", false)}>{t("Add an action")}</Button>
      )}
    </>
  );
}
