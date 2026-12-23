// A mission as its two everyday views (docs/MISSIONS.md, "The page"): the overview holds what the player reads and every
// number worth changing, the course only the steps with something to set. The full detail stays in MissionDocument.
import { useVirtualizer } from "@tanstack/react-virtual";
import { useMemo, useRef, useState } from "react";
import { missionDoc } from "../entities/drafts";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { openDocument } from "../shell/workbench";
import { Button, cx, EmptyState, Section, SelectField } from "../ui";
import { blockGlyph, courseRuns, kRewards, objectivesOf, sentence, settingsOf, stepGlyph, type Mission, type MissionEntry, type ShownCue } from "./model";
import { CueBody, cueTitle, StepActions, summaryOf, ValueRow, type Edit } from "./parts";

const kShown = 40;  // more settings than this are for the course: one page of them would be no overview

export function Overview({ mission, entries, edit, onCourse }: { mission: Mission; entries: MissionEntry[]; edit: Edit; onCourse: (cue?: string) => void }) {
  const [chosen, setChosen] = useState("");
  const settings = useMemo(() => settingsOf(mission), [mission]);
  const objectives = useMemo(() => (entries.length <= 1 && !mission.variants.length ? objectivesOf(mission) : []), [mission, entries]);
  const variants = mission.variants.length > 0;
  const entry = entries.find((e) => e.key === chosen) ?? entries[0];
  const nameOf = (e: MissionEntry) => (e.name ? edit.value(e.name).display ?? edit.value(e.name).text : t("In every variant"));
  const isText = (type: string) => type === "text" || type === "gametext" || type === "string";
  const texts = entry?.values.filter((v) => isText(v.type)) ?? [];
  let room = kShown;
  const shown = settings.groups.filter((g) => (room -= g.values.length) >= 0);
  const total = settings.groups.reduce((n, g) => n + g.values.length, 0);
  return (
    <div className="mission-overview">
      <div className="mission-overview-column">
        <Section title={t("What the player reads")} hint={variants ? t("The game picks one of these for each offer.") : undefined}>
          {entries.length > 1 && (
            <div className="form-row">
              <span className="form-label">{variants ? t("Variant") : t("Mission")}</span>
              <div className="form-control mission-pick">
                <SelectField ariaLabel={variants ? t("Variant") : t("Mission")} value={entry.key} onChange={setChosen} options={entries.map((e) => ({ value: e.key, label: nameOf(e) }))} />
              </div>
            </div>
          )}
          {texts.map((v) => <ValueRow key={v.key} v={{ ...v, label: v.label.replace(/^Objective ?(\d+)$/, (_, n: string) => t("Objective %1", n)) }} edit={edit} />)}
          {objectives.map((v, i) => <ValueRow key={v.key} v={{ ...v, label: objectives.length > 1 ? t("Objective %1", i + 1) : "Objective" }} edit={edit} />)}
          {!texts.length && !objectives.length && <p className="form-note">{t("The game puts these texts together while it runs. What can be changed stands in the course.")}</p>}
        </Section>
      </div>
      <div className="mission-overview-column">
        <Section title={t("What you can set")}>
          {shown.map((g) => (
            <div key={g.cue + g.values[0].key} className="mission-setting">
              <button type="button" className="mission-setting-head" title={t("Show in the course")} onClick={() => onCourse(g.cue)}>
                <span className="ui-glyph" aria-hidden="true">{glyph(g.step ? stepGlyph(g.step.kind) : Glyph.Filter)}</span>
                <span>{g.words ? sentence(g.words) : [t(g.step!.label), g.step!.kind === "if" ? sentence(g.step!.words ?? []) : g.step!.caption].filter(Boolean).join(": ")}</span>
              </button>
              {g.values.map((v) => <ValueRow key={v.key} v={v} edit={edit} />)}
            </div>
          ))}
          {total === 0 && <p className="form-note">{t("This mission has no numbers or things of its own to change.")}</p>}
          {shown.length < settings.groups.length && <Button variant="quiet" icon={Glyph.ArrowNext} onClick={() => onCourse()}>{t("All %1 settings in the course", total)}</Button>}
        </Section>
        <Section title={t("Reward")}>
          {settings.reward.map((v) => <ValueRow key={v.key} v={v} edit={edit} />)}
          {settings.computed && <p className="form-note">{t("The game works the payment out from difficulty, mission level and relation.")}</p>}
          {!settings.reward.length && !settings.computed && <p className="form-note">{t("This script pays nothing itself.")}</p>}
          {settings.computed && <Button variant="quiet" icon={Glyph.Money} onClick={() => openDocument(missionDoc(kRewards))}>{t("What missions pay")}</Button>}
        </Section>
      </div>
    </div>
  );
}

export function Course({ cues, all, chosen, onChoose, changed, edit }: { cues: ShownCue[]; all: boolean; chosen: string; onChoose: (cue: string) => void; changed: (c: ShownCue) => boolean; edit: Edit }) {
  const [opened, setOpened] = useState<ReadonlySet<string>>(new Set());
  const box = useRef<HTMLDivElement>(null);
  const rows = useMemo(() => courseRuns(cues, all, opened, chosen), [cues, all, opened, chosen]);
  const first = rows.find((r) => "shown" in r && !r.quiet);
  const current = cues.find((c) => c.cue.name === chosen) ?? (first && "shown" in first ? first.shown : cues[0]);
  const virtual = useVirtualizer({ count: rows.length, getScrollElement: () => box.current, estimateSize: (i) => ("shown" in rows[i] ? 52 : 30), getItemKey: (i) => rows[i].key, overscan: 10,
    initialOffset: Math.max(0, rows.findIndex((r) => r.key === chosen) - 2) * 45 });
  if (!current) return <EmptyState title={t("Nothing found")} />;
  const move = (by: number) => {
    let i = rows.findIndex((r) => r.key === current.cue.name) + by;
    while (rows[i] && !("shown" in rows[i])) i += by;
    if (!rows[i]) return;
    onChoose(rows[i].key);
    virtual.scrollToIndex(i);
  };
  return (
    <div className="mission-flow">
      <div ref={box} className="mission-flow-list" role="listbox" aria-label={t("Course of the mission")} tabIndex={0}
        onKeyDown={(e) => {
          if (e.key !== "ArrowDown" && e.key !== "ArrowUp") return;
          e.preventDefault();
          move(e.key === "ArrowDown" ? 1 : -1);
        }}>
        <div style={{ height: virtual.getTotalSize(), position: "relative" }}>
          {virtual.getVirtualItems().map((item) => {
            const r = rows[item.index];
            const style = { transform: `translateY(${item.start}px)` };
            if (!("shown" in r))
              return (
                <button key={r.key} ref={virtual.measureElement} data-index={item.index} type="button" style={style} className="mission-flow-gap" onClick={() => setOpened(new Set([...opened, r.key]))}>
                  {r.count === 1 ? t("1 step without settings") : t("%1 steps without settings", r.count)}
                </button>
              );
            const { cue, steps } = r.shown;
            const head = steps.find((s) => s.values.some((v) => v.type !== "expression")) ?? steps[0];
            const summary = summaryOf(steps) || sentence(cue.conditions.find((k) => k.values.length)?.words ?? []);
            return (
              <div key={r.key} ref={virtual.measureElement} data-index={item.index} data-cue={cue.name} role="option" aria-selected={r.shown === current} style={style}
                className={cx("mission-flow-step", r.shown === current && "mission-flow-active", r.quiet && "mission-flow-quiet")} title={[cue.name, cue.note].filter(Boolean).join("\n")} onClick={() => onChoose(cue.name)}>
                <span className="ui-glyph mission-step-glyph" aria-hidden="true">{glyph(cue.step ? blockGlyph(cue.step) : head ? stepGlyph(head.kind) : Glyph.Filter)}</span>
                <span className="mission-flow-words">
                  <span>{summary || cueTitle(cue, edit)}</span>
                  {summary && <span className="mission-flow-name">{cueTitle(cue, edit)}</span>}
                </span>
                {changed(r.shown) && <span className="nav-mark" title={t("Changed by your mod")} />}
              </div>
            );
          })}
        </div>
      </div>
      <div key={current.cue.name} className="mission-flow-detail">
        <div className="mission-flow-head">
          <h2>{cueTitle(current.cue, edit)}</h2>
          {current.cue.can?.includes("insert") && !current.cue.step && <Button icon={Glyph.Add} onClick={() => edit.insert(current.cue.name + ":", false)}>{t("Add an action")}</Button>}
          {current.cue.can && <StepActions place={current.cue.name + ":"} can={current.cue.can} step edit={edit} />}
        </div>
        {!current.cue.can?.includes("remove") && !current.cue.step && <p className="form-note">{t("This step cannot be removed as a whole, because other parts of the mission need it. What it does can be changed below.")}</p>}
        <CueBody shown={current} edit={edit} quiet />
      </div>
    </div>
  );
}
