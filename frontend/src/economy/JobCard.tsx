// "So many fly": how many ships a job keeps in the galaxy, beside what the other factions send out for the same
import { useEffect, useMemo, useState } from "react";
import { request } from "../bridge";
import { textValue, useEntities, type Value } from "../entities/model";
import { Border } from "../figures/Border";
import { useSliding } from "../figures/FigureRow";
import { gameLanguage, useGeneration } from "../game";
import { t } from "../i18n";
import { fail } from "../shell/documents";
import { cx, plainText, Section, Skeleton } from "../ui";
import { escortsOf, roleOf, totals, type JobCount } from "./jobCounts";

type Cell = null | string | { text: string };
const text = (c: Cell) => (typeof c === "string" ? c : c?.text ?? "");
interface Table { rows: { summary: { id: string }; values: Cell[] }[] }
const words = (v: string) => v.split(/[\s,[\]]+/).filter(Boolean);
const kShown = 12;

export function JobCard({ id, value, game, onChanges }: { id: string; value: (key: string) => Value; game: (key: string) => Value | undefined; onChanges: (fields: Record<string, Value>) => void }) {
  const generation = useGeneration();
  const [jobs, setJobs] = useState<(JobCount & { wing: number; variation: number })[] | null>(null);
  const factions = useEntities("faction").rows;
  useEffect(() => {
    let live = true;
    request<Table>("entity.table", { kind: "job", fields: ["faction", "ship_size", "ship_tags", "quota_galaxy", "disabled", "quota_wing", "quota_variation"], lang: gameLanguage() }).then((x) => live && setJobs(x.rows.map((r) => {
      const [faction, size, tags, galaxy, off, wing, variation] = r.values.map(text);
      return { id: r.summary.id, faction, size, tags: words(tags), galaxy: Number(galaxy) || 0, off: off === "true" || off === "1", wing: Number(wing) || 0, variation: Number(variation) || 0 };
    })), (e: Error) => live && fail(e));
    return () => void (live = false);
  }, [generation]);
  const { sliding, slide, done } = useSliding<Record<string, number>>((v) => Object.entries(v).some(([k, x]) => Number(value(k).text) !== x) && onChanges(Object.fromEntries(Object.entries(v).map(([k, x]) => [k, textValue(String(x))]))));
  const saved = Number(value("quota_galaxy").text) || 0, limit = Number(value("quota_maxgalaxy").text) || 0, now = sliding?.quota_galaxy ?? saved, top = sliding?.quota_maxgalaxy ?? limit;
  const old = game("quota_galaxy")?.text ? Number(game("quota_galaxy")!.text) : null;
  const faction = value("faction").text, size = value("ship_size").text, role = roleOf(words(value("ship_tags").text)), off = value("disabled").text === "true";
  const all = useMemo(() => jobs && totals(jobs, { id, faction, size, role, galaxy: now, off }), [jobs, id, faction, size, role, now, off]);
  if (!value("quota_galaxy").text) return null;  // (an escort: as many as fly with the others)
  const title = t("So many fly");
  if (!all) return <Section title={title} className="entity-section entity-section-wide"><Skeleton /></Section>;

  const most = Math.max(10, Math.ceil(Math.max(saved, limit, old ?? 0) * 1.25)), names = new Map((factions ?? []).map((f) => [f.id, plainText(f.name)]));
  const escorts = (value("subordinates").rows ?? []).map((r) => jobs!.find((j) => j.id === r.job.text)).map((j) => escortsOf(j?.wing ?? 0, j?.variation ?? 0)).reduce(([a, b], [c, d]) => [a + c, b + d], [0, 0]);
  const range = (times: number) => (escorts[0] === escorts[1] ? String(escorts[0] * times) : t("%1 to %2", escorts[0] * times, escorts[1] * times));
  const longest = Math.max(1, ...all.map((x) => x.all)), at = all.findIndex((x) => x.faction === faction), shown = all.slice(0, kShown);
  if (at >= kShown) shown[kShown - 1] = all[at];
  const move = (key: "quota_galaxy" | "quota_maxgalaxy", v: number) => {
    const to = Math.round(Math.max(0, Math.min(most, v)));
    slide({ [key]: key === "quota_galaxy" ? (limit ? Math.min(limit, to) : to) : Math.max(saved, to) });
  };
  const sizes: Record<string, string> = { ship_xs: "XS", ship_s: "S", ship_m: "M", ship_l: "L", ship_xl: "XL" };
  const kinds: Record<string, string> = { military: t("warships"), trader: t("traders"), miner: t("miners"), builder: t("building ships"), resupplier: t("supply ships"), plunderer: t("plunderers"), police: t("police"), scout: t("scouts"), tug: t("tugs") };
  return (
    <Section title={title} className="entity-section entity-section-wide">
      <div className="flight" data-jobcount>
        <p className="form-note">{limit ? t("Left handle: how many the game keeps in the galaxy. Right handle: the limit.") : t("Drag the handle: how many the game keeps in the galaxy.")}</p>
        <div className="flight-row figure-wide">
          <span className="flight-label">{t("This job")}</span>
          <div>
            <div className="outcome-bar figure-rail">
              <span className="outcome-part outcome-1 outcome-thin" style={{ flex: `0 1 ${(now / most) * 100}%` }} />
              {old !== null && old !== now && <span className="figure-was" style={{ left: `${(old / most) * 100}%` }} title={t("In the game: %1", old)} />}
              <Border place={now / most} label={t("In the whole galaxy")} title={t("Drag to change it: %1", t("In the whole galaxy"))} onMove={(to) => move("quota_galaxy", to * most)} onKey={(by) => move("quota_galaxy", now + by)} onDone={done} />
              {limit > 0 && <Border place={top / most} label={t("At most in the galaxy")} title={t("Drag to change it: %1", t("At most in the galaxy"))} onMove={(to) => move("quota_maxgalaxy", to * most)} onKey={(by) => move("quota_maxgalaxy", top + by)} onDone={done} />}
            </div>
            <div className="flight-ends"><span>0</span><span>{most}</span></div>
          </div>
          <div className="flight-figure"><span>{limit ? t("%1, at most %2", now, top) : now}</span>{old !== null && old !== now && <small>{t("In the game: %1", old)}</small>}</div>
        </div>
        {escorts[1] > 0 && <p className="form-note">{t("Escorts come on top: %1 with each, %2 in all.", range(1), range(now))}</p>}
        {off && <p className="form-note">{t("The job is switched off: none of them fly.")}</p>}
        {role && shown.length > 1 && <>
          <p className="form-note loot-contents">{t("What the factions send out by all their jobs, without escorts: %1", `${sizes[size] ?? ""} ${kinds[role]}`.trim())}</p>
          {shown.map((x) => (
            <div key={x.faction} className="job-total">
              <span className={cx(x.faction === faction && "outcome-mine")}>{names.get(x.faction) ?? x.faction}</span>
              <div className="outcome-bar figure-rail">
                {x.all - x.mine > 0 && <span className="outcome-part outcome-0 outcome-thin" style={{ flex: `0 1 ${((x.all - x.mine) / longest) * 100}%` }} />}
                {x.mine > 0 && <span className="outcome-part outcome-1 outcome-thin" style={{ flex: `0 1 ${(x.mine / longest) * 100}%` }} title={t("This job: %1", x.mine)} />}
              </div>
              <span className="flight-rank">{x.all}</span>
            </div>
          ))}
        </>}
      </div>
    </Section>
  );
}
