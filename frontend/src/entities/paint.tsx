// The page of a paint (libraries/paintmods.xml): a ship that wears it with the unsaved changes, its pattern picked by its
// looks, and the pattern's red, green and blue as one colour
import { lazy, Suspense, useEffect, useMemo, useState } from "react";
import { request } from "../bridge";
import { useGame, useGeneration } from "../game";
import { GameIcon } from "../GameIcon";
import type { Paint } from "../gameMaterials";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { useViewState } from "../services/viewState";
import { cx, IconButton, Picker, Skeleton, ValueButton } from "../ui";
import { ColourInput } from "./ColourInput";
import { EntityIcon } from "./EntityIcon";
import { EntityPicker } from "./EntityPicker";
import { FieldLabel, FieldRow } from "./fields";
import { textValue, useEntities, useSummary, type Value } from "./model";
import type { WidgetProps } from "./widgets";

const ModelView = lazy(() => import("../ModelView"));

interface Pattern {
  value: string;  // as the file writes it
  file: string;
}
function usePatterns(): Pattern[] | null {
  const generation = useGeneration();
  const ready = useGame().state === "ready";
  const [list, setList] = useState<Pattern[] | null>(null);
  useEffect(() => {
    if (!ready) return;
    let live = true;
    request<{ patterns: Pattern[] }>("model.patterns").then((d) => live && setList(d.patterns), () => live && setList([]));
    return () => {
      live = false;
    };
  }, [generation, ready]);
  return list;
}

const plain = (path: string) => path.toLowerCase().replace(/\\/g, "/").replace(/\.\w+$/, "");
export function patternName(value: string): string {
  const stem = plain(value).split("/").pop() ?? "";
  const number = /^pattern_(\d+)_diff$/.exec(stem);
  return number ? t("Pattern %1", Number(number[1])) : stem;
}

const kChannels = ["red", "green", "blue"] as const;
const kMissing = { red: 255, green: 0, blue: 255 };  // (the program's own colour for a pattern without one)
const hexOf = (value: (key: string) => Value | undefined) =>
  "#" + kChannels.map((k) => Math.max(0, Math.min(255, Math.round(Number(value(k)?.text || kMissing[k])) || 0)).toString(16).padStart(2, "0")).join("");

// what the shaders get for the form's values; what is missing counts as the game counts it (core/src/entities/masterdata.cpp)
export function paintOf(value: (key: string) => Value | undefined, patterns: readonly Pattern[]): Paint {
  const n = (key: string, missing = 0) => {
    const v = value(key)?.text ? Number(value(key)!.text) : NaN;
    return Number.isFinite(v) ? v : missing;
  };
  const wanted = plain(value("pattern")?.text ?? "");
  return {
    faction: "", hue: n("hue"), brightness: n("brightness"), saturation: n("saturation"), metal: n("metal"), smooth: n("smooth"),
    dirt: n("dirt"), extradirt: n("extradirt"), pattern: wanted ? (patterns.find((p) => plain(p.value) === wanted)?.file ?? "") : "",
    scale: n("scale", 5), strength: n("strength", 1), sharpness: n("sharpness", 100), invert: ["1", "true"].includes(value("invert")?.text ?? ""),
    color: [n("red", kMissing.red) / 255, n("green", kMissing.green) / 255, n("blue", kMissing.blue) / 255, 1],
  };
}

const kFirstShip = "ship_arg_s_fighter_01_a";
export function PaintPreview({ value }: { value: (key: string) => Value }) {
  const [ship, setShip] = useViewState("paint.ship", kFirstShip);
  const [picking, setPicking] = useState(false);
  const patterns = usePatterns();
  const { rows } = useEntities("ship");
  const wanted = useSummary("ship", ship);
  const shown = wanted?.macro ? wanted : rows?.find((r) => r.macro);  // (a total conversion may not have the first one)
  const now = paintOf(value, patterns ?? []), key = JSON.stringify(now);
  const paint = useMemo(() => now, [key]);  // eslint-disable-line react-hooks/exhaustive-deps
  return (
    <>
      <div className="form-row">
        <span className="form-label">{t("Shown on")}</span>
        <div className="form-control">
          <ValueButton className="ref-value" aria-label={t("Shown on")} onClick={() => setPicking(true)}>
            {shown && <EntityIcon kind="ship" icon={shown.icon} />}<span>{shown?.name ?? t("not set")}</span>
          </ValueButton>
        </div>
      </div>
      <div className="entity-model">
        {shown?.macro ? <Suspense fallback={<Skeleton />}><ModelView name={shown.macro} panel={false} wearing={paint} /></Suspense> : <Skeleton />}
      </div>
      {picking && <EntityPicker kind="ship" current={shown?.id} size={220} filter={(r) => !!r.macro} onCancel={() => setPicking(false)} onPick={(id) => (setPicking(false), setShip(id))} />}
    </>
  );
}

export function PaintPattern(p: WidgetProps) {
  const [picking, setPicking] = useState(false);
  const patterns = usePatterns();
  const field = p.section.fields.find((f) => f.key === "pattern");
  const now = p.value("pattern").text, was = p.game("pattern")?.text;
  const changed = was !== undefined && was !== now;
  const hex = hexOf(p.value), before = p.game("pattern") ? hexOf(p.game) : hex;
  const recoloured = before !== hex;
  const picture = (value: string, size: number) => <GameIcon name={value && "texture:" + value} size={size} />;
  const rest = p.section.fields.filter((f) => f.key !== "pattern" && !(kChannels as readonly string[]).includes(f.key));
  return (
    <>
      <div className={cx("form-row", changed && "form-row-changed", p.dirty("pattern") && "form-row-dirty")} data-field="pattern">
        <FieldLabel field={field} label={t("Picture")} />
        <div className="form-control form-control-field">
          <div className="form-box">
            <ValueButton className="ref-value" aria-label={t("Picture")} title={now} onClick={() => setPicking(true)}>
              {now && <span className="paint-pattern">{picture(now, 18)}</span>}<span>{now ? patternName(now) : t("none")}</span>
            </ValueButton>
          </div>
          <div className="form-slot" />
          {changed && (
            <div className="form-changed">
              <span className="form-was">{t("In the game: %1", was ? patternName(was) : t("none"))}</span>
              <IconButton icon={Glyph.Reset} label={t("Back to the game's value: %1", was ? patternName(was) : t("none"))} onClick={() => p.onChange("pattern", textValue(was))} />
            </div>
          )}
        </div>
      </div>
      <div className={cx("form-row", recoloured && "form-row-changed", kChannels.some(p.dirty) && "form-row-dirty")} data-field="rgb">
        <FieldLabel label={t("Colour")} />
        <div className="form-control form-control-field">
          <div className="form-box">
            <ColourInput value={hex} label={t("Choose any colour")} onCommit={(to) =>
              to !== hex && p.onChanges(Object.fromEntries(kChannels.map((k, i) => [k, textValue(String(parseInt(to.slice(1 + i * 2, 3 + i * 2), 16)))])))} />
            <span>{hex}</span>
          </div>
          <div className="form-slot" />
          {recoloured && (
            <div className="form-changed">
              <span className="form-was">{t("In the game: %1", before)}</span>
              <span className="entity-swatch" style={{ width: 14, height: 14, background: before }} />
              <IconButton icon={Glyph.Reset} label={t("Back to the game's value: %1", before)} onClick={() => p.onChanges(Object.fromEntries(kChannels.map((k) => [k, p.game(k) ?? textValue("")])))} />
            </div>
          )}
        </div>
      </div>
      {rest.map((f) => <FieldRow key={f.key} own field={f} value={p.value(f.key)} game={p.game(f.key)} dirty={p.dirty(f.key)} onChange={(v) => p.onChange(f.key, v)} />)}
      {picking && (
        <Picker title={t("Choose: %1", t("Pattern"))} placeholder={t("Search by name")} current={patterns?.find((x) => plain(x.value) === plain(now))?.value ?? ""}
          entries={patterns && [{ key: "", label: t("none") }, ...patterns.map((x) => ({ key: x.value, label: patternName(x.value), hint: x.value.startsWith("extensions") ? x.value.split("\\")[1] : undefined, icon: <span className="paint-pattern">{picture(x.value, 18)}</span> }))]}
          preview={(e) => (e.key ? <span className="paint-pattern">{picture(e.key, 220)}</span> : null)}
          onCancel={() => setPicking(false)}
          onPick={(key) => {
            setPicking(false);
            if (plain(key) !== plain(now)) p.onChange("pattern", textValue(key));
          }} />
      )}
    </>
  );
}
