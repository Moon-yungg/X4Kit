// Moving parts of the modder's own on an imported ship: when an animation of the file plays, or how an object moves without
// one. The host turns both into the game's animations and sends their way back for the 3D view (docs/SHIPS.md)
import { t } from "../i18n";
import { Glyph } from "../icons";
import { Button, Checkbox, IconButton, NumberField, Section, SelectField } from "../ui";
import { formatDecimal } from "../ui/numbers";
import type { OwnWay } from "./shipStage";

export type When = "landing" | "always" | "travel" | "boost" | "script";
type Three = [number, number, number];
export interface Pose {
  when: When;
  turn: Three;   // degrees
  shift: Three;  // metres
  seconds: number;
}
export interface Moves {
  clips: Record<string, { when: When; reverse: boolean }>;
  poses: Record<string, Pose>;
}
export interface FileClip {
  name: string;
  seconds: number;
  moves: string[];
}

const occasions = () => [
  { value: "landing", label: t("On landing, with the landing gear") },
  { value: "travel", label: t("While the travel drive runs") },
  { value: "boost", label: t("While it boosts") },
  { value: "always", label: t("Always, over and over") },
  { value: "script", label: t("When a script asks for it") },
];
const first: Pose = { when: "landing", turn: [0, 0, 90], shift: [0, 0, 0], seconds: 2 };

export function Fields({ label, unit, step, most, value, onChange }: { label: string; unit: string; step: number; most: number; value: Three; onChange: (v: Three) => void }) {
  const axes = [t("Side axis (x)"), t("Upright axis (y)"), t("Lengthwise axis (z)")];
  return (
    <div className="ship-move-fields">
      <span className="ship-move-label">{label}</span>
      {axes.map((axis, i) => (
        <label key={axis}>
          <span className="form-note">{axis}</span>
          <NumberField value={value[i]} min={-most} max={most} digits={2} step={step} ariaLabel={`${label}: ${axis}`} onCommit={(v) => onChange(value.map((old, k) => (k === i ? v : old)) as Three)} />
          <span className="form-unit">{unit}</span>
        </label>
      ))}
    </div>
  );
}

export function OwnMoves({ clips, objects, own, moves, playing, onPlay, onChange, onPoint }: {
  clips: FileClip[];
  objects: string[];  // of the file, with a mesh
  own: OwnWay[];
  moves: Moves;
  playing: boolean;
  onPlay: (on: boolean) => void;
  onChange: (next: Partial<Moves>) => void;
  onPoint: (part: string) => void;  // shows a part's turning point
}) {
  const whens = [...Object.values(moves.clips), ...Object.values(moves.poses)].map((x) => x.when);
  // (one that is gone from the file since it was chosen stays in the list, to be taken out)
  const rows = [...clips, ...Object.keys(moves.clips).filter((name) => !clips.some((c) => c.name === name)).map((name) => ({ name, seconds: 0, moves: [] as string[] }))];
  const free = objects.filter((name) => name && !(name in moves.poses) && !own.some((p) => p.object === name));
  const pose = (name: string, next: Partial<Pose>) => onChange({ poses: { ...moves.poses, [name]: { ...moves.poses[name], ...next } } });
  return (
    <Section title={t("Movements of your own")} className="entity-section entity-section-wide"
      actions={own.length > 0 && <Button icon={playing ? Glyph.Pause : Glyph.Play} onClick={() => onPlay(!playing)}>{playing ? t("Stop") : t("Show it moving")}</Button>}
      hint={t("Folding wings, a ramp, a turning dish: choose when it moves. An animation of your file begins as the ship flies and ends as it should be on that occasion; the way back is made for you.")}>
      <div className="ship-moves">
        {rows.map((c) => {
          const use = moves.clips[c.name];
          return (
            <div key={c.name} className="form-row"><span className="form-label" title={c.name}>{c.name}</span><div className="form-control">
              <SelectField ariaLabel={t("When %1 plays", c.name)} value={use?.when ?? ""} options={[{ value: "", label: t("Not used") }, ...occasions()]}
                onChange={(when) => {
                  const next = { ...moves.clips };
                  if (when) next[c.name] = { when: when as When, reverse: use?.reverse ?? false };
                  else delete next[c.name];
                  onChange({ clips: next });
                }} />
              {use && <Checkbox checked={use.reverse} onChange={(reverse) => onChange({ clips: { ...moves.clips, [c.name]: { ...use, reverse } } })} label={t("The other way round")} />}
              {c.moves.length > 0 && <span className="form-note ship-move-what" title={c.moves.join(", ")}>{t("%1 s, moves %2", formatDecimal(c.seconds, 1), c.moves.join(", "))}</span>}
            </div></div>
          );
        })}
        {!rows.length && <p className="form-note ship-hint">{t("Your file has no animation. Make one in your 3D program, or let single objects move here.")}</p>}
        {Object.entries(moves.poses).map(([name, p]) => {
          const part = own.find((x) => x.object === name && !x.clip)?.part;
          return (
            <div key={name} className="ship-move">
              <div className="form-row"><span className="form-label" title={name}>{name}</span><div className="form-control">
                <SelectField ariaLabel={t("When %1 moves", name)} value={p.when} options={occasions()} onChange={(when) => pose(name, { when: when as When })} />
                <NumberField value={p.seconds} min={0.1} max={60} digits={1} step={0.5} ariaLabel={t("Seconds one way")} onCommit={(seconds) => pose(name, { seconds })} />
                <span className="form-note ship-move-what">{t("Seconds one way")}</span>
                {part && <Button variant="quiet" icon={Glyph.Search} onClick={() => onPoint(part)}>{t("Turning point")}</Button>}
                <IconButton icon={Glyph.Delete} label={t("%1 stays still", name)} onClick={() => {
                  const next = { ...moves.poses };
                  delete next[name];
                  onChange({ poses: next });
                }} />
              </div></div>
              <Fields label={t("Turned by")} unit={"\u00B0"} step={5} most={3600} value={p.turn} onChange={(turn) => pose(name, { turn })} />
              <Fields label={t("Shifted by")} unit={t("m")} step={0.1} most={10000} value={p.shift} onChange={(shift) => pose(name, { shift })} />
            </div>
          );
        })}
        {free.length > 0 && (
          <div className="form-row"><span className="form-label">{t("Another object")}</span><div className="form-control">
            <SelectField ariaLabel={t("Another object")} value="" options={[{ value: "", label: t("Choose what moves\u2026") }, ...free.map((name) => ({ value: name, label: name }))]}
              onChange={(name) => name && onChange({ poses: { ...moves.poses, [name]: first } })} />
          </div></div>
        )}
        {(whens.includes("travel") || whens.includes("boost")) && (
          <p className="form-note ship-hint">{t("The game itself moves nothing for travel drive and boost. Your mod gets a small script for it, which works on the ship the player is aboard; ships flown by others keep the part still.")}</p>
        )}
        {whens.includes("script") && (
          <p className="form-note ship-hint">{t("In a mission or AI script, with \"deactivate\" for the way back:")} <code>{"<trigger_animation object=\"$Ship\" group=\"'x4kit_script'\" trigger=\"activate\"/>"}</code></p>
        )}
      </div>
    </Section>
  );
}
