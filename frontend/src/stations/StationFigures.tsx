// What the station costs, makes and uses: summed up by the host (station.check) a moment after each change
import { useEffect, useMemo, useState } from "react";
import { request } from "../bridge";
import { entityDoc } from "../entities/drafts";
import { EntityIcon } from "../entities/EntityIcon";
import { useEntities, type Row, type Summary } from "../entities/model";
import { useGeneration } from "../game";
import { t } from "../i18n";
import { fail } from "../shell/documents";
import { openDocument } from "../shell/workbench";
import { EntityLink } from "../ui";
import { hungAt } from "./equip";
import { macroOf, placeOf } from "./plan";

interface Amount { ware: string; amount: number }
interface Flow { ware: string; made: number; used: number; eaten: number; sunlight: boolean }
export interface Figures {
  cost: Amount[]; credits: number; seconds: number; flows: Flow[]; workers: number; housing: number;
  storage: { kind: string; volume: number }[];
  clashes: [number, number][];  // places in the list of modules
  of: readonly Row[];           // the modules these figures are about
}

export function useFigures(rows: readonly Row[]): Figures | null {
  const generation = useGeneration();
  const [figures, setFigures] = useState<Figures | null>(null);
  useEffect(() => {
    let live = true;
    const wait = setTimeout(() => {
      const equipment = new Map<string, number>();
      for (const r of rows) for (const h of hungAt(r)) equipment.set(h.macro, (equipment.get(h.macro) ?? 0) + h.count);
      request<Omit<Figures, "of">>("station.check", { modules: rows.map((r) => ({ macro: macroOf(r), ...placeOf(r) })), equipment: [...equipment].map(([macro, count]) => ({ macro, count })) })
        .then((f) => live && setFigures({ ...f, of: rows }), (e: Error) => live && fail(e));
    }, 300);
    return () => {
      live = false;
      clearTimeout(wait);
    };
  }, [rows, generation]);
  return figures;
}

const number = (v: number) => Math.round(v).toLocaleString(document.documentElement.lang || undefined);
const storageName = (kind: string) => (kind === "container" ? t("Container") : kind === "solid" ? t("Solid") : kind === "liquid" ? t("Liquid") : kind === "condensate" ? t("Condensate") : kind);

export function StationFigures({ figures }: { figures: Figures }) {
  const { rows } = useEntities("ware");
  const wares = useMemo(() => new Map((rows ?? []).map((s) => [s.id, s])), [rows]);
  const f = figures, minutes = Math.round(f.seconds / 60);
  return (
    <div className="station-figures">
      <section data-figures="cost">
        <h4>{t("Costs")}</h4>
        <dl>
          <dt title={t("The material at average prices, turrets and shields included")}>{t("Material")}</dt><dd>{t("%1 Cr", number(f.credits))}</dd>
          <dt title={t("One module after the other")}>{t("Build time")}</dt><dd>{t("%1 h %2 min", Math.floor(minutes / 60), minutes % 60)}</dd>
        </dl>
        <table><tbody>{f.cost.map((w) => <tr key={w.ware}><th scope="row"><Ware of={wares.get(w.ware)} id={w.ware} /></th><td>{number(w.amount)}</td></tr>)}</tbody></table>
      </section>
      <section data-figures="production">
        <h4>{t("Production per hour")}</h4>
        {f.flows.length ? (
          <table>
            <thead><tr><th scope="col">{t("Ware")}</th><th scope="col">{t("Made")}</th><th scope="col">{t("Used")}</th><th scope="col" title={t("What is left over or has to be delivered")}>{t("Balance")}</th></tr></thead>
            <tbody>{f.flows.map((w) => {
              const used = w.used + w.eaten, left = Math.round(w.made - used);
              return (
                <tr key={w.ware}>
                  <th scope="row"><Ware of={wares.get(w.ware)} id={w.ware} /></th>
                  <td title={w.sunlight ? t("At 100 % sunlight in the sector") : undefined}>{w.made ? number(w.made) + (w.sunlight ? " \u2600" : "") : ""}</td>
                  <td title={w.eaten ? t("%1 of it for the workers", number(w.eaten)) : undefined}>{used ? number(used) : ""}</td>
                  <td className={left < 0 ? "station-short" : undefined}>{left > 0 ? "+" : ""}{number(left)}</td>
                </tr>
              );
            })}</tbody>
          </table>
        ) : <p className="form-note">{t("This station makes nothing.")}</p>}
      </section>
      <section data-figures="people">
        <h4>{t("Workers and storage")}</h4>
        <dl>
          <dt title={t("With all of them production modules make more")}>{t("Workers needed")}</dt><dd>{number(f.workers)}</dd>
          <dt>{t("Places to live")}</dt><dd className={f.workers > f.housing ? "station-short" : undefined}>{number(f.housing)}</dd>
          {f.storage.map((s) => <Line key={s.kind} name={storageName(s.kind)} text={t("%1 m\u00B3", number(s.volume))} />)}
        </dl>
      </section>
    </div>
  );
}
const Line = ({ name, text }: { name: string; text: string }) => <><dt>{name}</dt><dd>{text}</dd></>;
const Ware = ({ of, id }: { of?: Summary; id: string }) => (
  <span className="station-ware"><EntityIcon kind="ware" icon={of?.icon} />{of ? <EntityLink onClick={() => openDocument(entityDoc("ware", id))}>{of.name}</EntityLink> : id}</span>
);
