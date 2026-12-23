// How far a gun turns to the sides and tilts up and down: from and to, or all around. The 3D view shows it.
import type { FiringRange } from "../firingRange";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { Checkbox, cx, formatDecimal, IconButton, NumberField } from "../ui";
import { textValue, type Value } from "./model";
import type { WidgetProps } from "./widgets";

const limits = (value: (key: string) => Value | undefined, way: "yaw" | "tilt"): [number, number] | undefined => {
  const low = value(`${way}_min`)?.text, high = value(`${way}_max`)?.text;
  return low && high ? [Number(low), Number(high)] : undefined;
};

export function rangeOf(value: (key: string) => Value | undefined): FiringRange | null {
  const turns = !!value("turns")?.text, tilts = !!value("tilts")?.text;
  if (!turns && !tilts) return null;
  return { turns, tilts, yaw: limits(value, "yaw"), tilt: limits(value, "tilt") };
}

const degrees = (r: [number, number] | undefined) => (r ? t("%1° to %2°", formatDecimal(r[0]), formatDecimal(r[1])) : t("All around"));

export function RangeWidget({ value, game, dirty, onChanges }: WidgetProps) {
  const row = (way: "yaw" | "tilt", label: string, help: string) => {
    const now = limits(value, way), was = limits(game, way);
    const changed = game("turns") !== undefined && degrees(now) !== degrees(was);
    const set = (r: [number, number] | undefined) =>
      onChanges({ [`${way}_min`]: textValue(r ? String(r[0]) : ""), [`${way}_max`]: textValue(r ? String(r[1]) : "") });
    return (
      <div className={cx("form-row", changed && "form-row-changed", (dirty(`${way}_min`) || dirty(`${way}_max`)) && "form-row-dirty")} data-field={way}>
        <span className="form-label" title={help}>{label}</span>
        <div className="form-control form-control-field">
          <div className="form-box range-box">
            {now && <>
              <NumberField value={now[0]} min={-180} max={now[1]} digits={2} step={5} ariaLabel={t("%1, from", label)} onCommit={(v) => set([v, now[1]])} />
              <span className="form-unit">{t("to")}</span>
              <NumberField value={now[1]} min={now[0]} max={180} digits={2} step={5} ariaLabel={t("%1, to", label)} onCommit={(v) => set([now[0], v])} />
              <span className="form-unit">{"\u00B0"}</span>
            </>}
            <Checkbox checked={!now} onChange={(all) => set(all ? undefined : (was ?? (way === "yaw" ? [-90, 90] : [-10, 90])))} label={t("All around")} />
          </div>
          <div className="form-slot" />
          {changed && (
            <div className="form-changed">
              <span className="form-was">{t("In the game: %1", degrees(was))}</span>
              <IconButton icon={Glyph.Reset} label={t("Back to the game's value: %1", degrees(was))} onClick={() => set(was)} />
            </div>
          )}
        </div>
      </div>
    );
  };
  return (
    <>
      {!!value("turns").text && row("yaw", t("Sideways"), t("Degrees from straight ahead; to the right is positive."))}
      {!!value("tilts").text && row("tilt", t("Up and down"), t("Degrees from straight ahead; up is positive."))}
      <p className="form-note">{t("Holds for every weapon with the same model.")}</p>
    </>
  );
}
