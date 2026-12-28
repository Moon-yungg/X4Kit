// What the game's mission offers pay, as a page: a factor per difficulty with what comes out of it, the rules all of them
// share, and the share of the sum each kind of mission takes (docs/MISSIONS.md, "Rewards")
import { useEffect, useMemo, useState } from "react";
import { request } from "../bridge";
import { discard, endStep, forgetSaved, isDirty, justSaved, missionDoc, redo, setField, undo, useDraft, useSaving } from "../entities/drafts";
import { PatchDialog } from "../entities/EntityDocument";
import { FieldRow, NumberInput, showNumber, showValue } from "../entities/fields";
import type { Field, Value } from "../entities/model";
import { gameLanguage, useGame, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { shortcutText } from "../shell/commands";
import { fail, saveDocument } from "../shell/documents";
import { askForMod } from "../shell/ModDialogs";
import { untilReloaded, useWorking } from "../shell/reload";
import { openDocument, pinDocument } from "../shell/workbench";
import { Button, cx, EntityLink, ErrorState, IconButton, Section, Skeleton, Spinner, toast, Toolbar, ToolbarSpacer, ToolbarText } from "../ui";
import { kRewards, type MissionSummary, type MissionValue } from "./model";
import { useLevels } from "./parts";
import { Cards } from "../entities/Cards";
import "./missions.css";

interface Rewards {
  values: { group: "money" | "relation" | "rules"; level: string; value: MissionValue }[];
  shares: { mission: MissionSummary; value: MissionValue; refunded: boolean }[];
}

const kSpread = 1.3;  // the script rolls up to this much on top (Reward_Money, its last set_value of $Value)

export function RewardsDocument() {
  const doc = missionDoc(kRewards);
  const draft = useDraft(doc);
  const saving = useSaving(), working = useWorking(doc);
  const generation = useGeneration();
  const project = useGame().project;
  const levels = useLevels();
  const [state, setState] = useState<{ rewards: Rewards | null; error: string }>({ rewards: null, error: "" });
  const [patch, setPatch] = useState(false);
  useEffect(() => {
    let live = true;
    request<Rewards>("mission.rewards", { lang: gameLanguage() }).then(
      (rewards) => {
        if (!live) return;
        forgetSaved(doc);
        setState({ rewards, error: "" });
      },
      (e: Error) => live && setState((s) => ({ ...s, error: e.message })),
    );
    return () => {
      live = false;
    };
  }, [doc, generation]);
  const shares = useMemo(
    () => (state.rewards?.shares ?? []).map((s) => ({ ...s, name: s.mission.nameKey ? t(s.mission.name) : s.mission.name })).sort((a, b) => a.name.localeCompare(b.name)),
    [state.rewards],
  );
  const { rewards, error } = state;
  if (error && !rewards) return <ErrorState title={t("This could not be opened")} error={error} />;
  if (!rewards) return <Skeleton />;

  const saved = (v: MissionValue): Value => justSaved(doc)?.[v.key] ?? { text: v.text };
  const value = (v: MissionValue): Value => draft.changes[v.key] ?? saved(v);
  const change = (v: MissionValue, next: Value) => {
    pinDocument(doc);
    setField(doc, v.key, { text: next.text, was: v.text }, saved(v));
  };
  const field = (v: MissionValue): Field => ({ key: v.key, label: v.label, type: "number", path: v.key, unit: v.unit, min: v.min, max: v.max, percent: v.percent });
  const rule = (label: string) => rewards.values.find((x) => x.group === "rules" && x.value.label === label)?.value;
  const number = (v: MissionValue | undefined, fallback: number) => (v ? Number(value(v).text) : fallback);
  const low = number(rule("Base sum, at least"), 0), high = number(rule("Base sum, at most"), 0);
  const perLevel = number(rule("More money per mission level"), 0), relation = number(rule("Base relation"), 0);
  // what a mission offer of this difficulty pays before the relation to the faction counts
  const pays = (factor: number, level: number) => {
    const by = factor * (1 + (level - 1) * perLevel);
    return `${showNumber(Math.round(low * by))} \u2013 ${showNumber(Math.round(high * by * kSpread))} Cr`;
  };
  const changed = (v: MissionValue) => v.game !== undefined && value(v).text !== v.game.text;
  const all = [...rewards.values.map((x) => x.value), ...rewards.shares.map((x) => x.value)];
  const dirty = isDirty(doc);
  const modified = all.some((v) => v.game !== undefined && v.text !== v.game.text);
  const back = (v: MissionValue) =>
    changed(v) && <IconButton icon={Glyph.Reset} label={t("Back to the original: %1", showValue({ text: v.game!.text }, field(v)))} onClick={() => change(v, { text: v.game!.text })} />;
  const revert = () =>
    untilReloaded(doc, () => request("mission.revert", { id: kRewards, lang: gameLanguage() })).then(() => {
      discard(doc);
      toast(t("%1 is back to the game's own", t("What missions pay")), { severity: "success" });
    }, fail);
  const money = rewards.values.filter((x) => x.group === "money");

  return (
    <div className="entity-page" onBlur={() => endStep(doc)}>
      <Toolbar label={t("What missions pay")} className="entity-toolbar">
        <Button icon={Glyph.Save} variant={dirty ? "primary" : "default"} disabled={!dirty || saving || working} title={shortcutText("Ctrl+S")} onClick={() => void saveDocument(doc)}>{t("Save")}</Button>
        <Button icon={Glyph.Discard} variant="quiet" disabled={!dirty || saving} onClick={() => discard(doc)}>{t("Discard")}</Button>
        <IconButton icon={Glyph.Undo} label={t("Undo")} disabled={!draft.past.length} onClick={() => undo(doc)} />
        <IconButton icon={Glyph.Redo} label={t("Redo")} disabled={!draft.future.length} onClick={() => redo(doc)} />
        {working && <ToolbarText><Spinner /> {t("X4Kit reads the game with the change")}</ToolbarText>}
        <ToolbarSpacer />
        <Button icon={Glyph.Reset} variant="quiet" disabled={!project || dirty || working || !modified} onClick={() => void revert()}>{t("Reset to game")}</Button>
        <IconButton icon={Glyph.Code} label={t("What gets written")} onClick={async () => (project || (await askForMod())) && setPatch(true)} />
      </Toolbar>
      <div className="entity-scroll" inert={working}>
        <header className="entity-head">
          <span className="entity-icon entity-icon-large mission-icon" aria-hidden="true"><span className="ui-glyph">{glyph(Glyph.Money)}</span></span>
          <div className="entity-title">
            <h1>{t("What missions pay")}</h1>
            <div className="entity-sub"><span>{t("The game works this out for every offer: base sum, times the difficulty's factor, times the size of the mission.")}</span></div>
          </div>
        </header>
        <Cards>
          <Section title={t("By difficulty")} className="entity-section entity-section-wide" hint={t("A good relation to the faction raises the money further, up to twice or three times as much; that part cannot be changed here.")}>
            <table className="rows-grid mission-pay">
              <thead><tr><th>{t("Difficulty")}</th><th>{t("Factor for money")}</th><th>{t("A small mission pays")}</th><th>{t("A large mission pays")}</th><th>{t("Factor for relation")}</th><th>{t("Relation of a small mission")}</th></tr></thead>
              <tbody>
                {money.map((m) => {
                  const r = rewards.values.find((x) => x.group === "relation" && x.level === m.level)?.value;
                  const name = levels.find((l) => l.value === m.level)?.label ?? m.level;
                  const factor = Number(value(m.value).text);
                  return (
                    <tr key={m.level} data-level={m.level} className={cx((changed(m.value) || (r && changed(r))) && "mission-pay-changed")}>
                      <td>{name}</td>
                      <td><span className="rows-cell"><NumberInput field={field(m.value)} value={value(m.value)} label={`${t("Factor for money")}: ${name}`} onChange={(v) => change(m.value, v)} />{back(m.value)}</span></td>
                      <td className="mission-pay-sum">{pays(factor, 1)}</td>
                      <td className="mission-pay-sum">{pays(factor, 10)}</td>
                      <td>{r && <span className="rows-cell"><NumberInput field={field(r)} value={value(r)} label={`${t("Factor for relation")}: ${name}`} onChange={(v) => change(r, v)} />{back(r)}</span>}</td>
                      <td className="mission-pay-sum">{r && showNumber(relation * Number(value(r).text))}</td>
                    </tr>
                  );
                })}
              </tbody>
            </table>
          </Section>
          <Section title={t("Rules for all")} className="entity-section">
            {rewards.values.filter((x) => x.group === "rules").map((x) => (
              <FieldRow key={x.value.key} field={field(x.value)} value={value(x.value)} game={x.value.game} dirty={x.value.key in draft.changes} onChange={(v) => change(x.value, v)} />
            ))}
          </Section>
          <Section title={t("By kind of mission")} className="entity-section" hint={t("What share of that sum the mission pays. The difficulty is chosen by the game for each offer.")}>
            {shares.map((s) => (
              <div key={s.value.key} className={cx("mission-share", changed(s.value) && "mission-pay-changed")} data-share={s.mission.id}>
                <EntityLink onClick={() => openDocument(missionDoc(s.mission.id))}>{s.name}</EntityLink>
                {s.refunded && <span className="mission-condition" title={t("What the player has to buy for it is paid on top.")}>{t("plus costs")}</span>}
                <span className="rows-cell"><NumberInput field={field(s.value)} value={value(s.value)} label={s.name} onChange={(v) => change(s.value, v)} />%{back(s.value)}</span>
              </div>
            ))}
          </Section>
        </Cards>
      </div>
      {patch && <PatchDialog method="mission.preview" id={kRewards} changes={draft.changes} onClose={() => setPatch(false)} />}
    </div>
  );
}
