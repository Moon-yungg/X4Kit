// The movements of a ship of the game: played in the 3D view above, and changed: how long each takes, how far each part goes
import { useCallback, useEffect, useMemo, useRef, useState } from "react";
import { request } from "../bridge";
import type { ModelScene, MotionWays } from "../modelScene";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { Fields } from "../ships/OwnMoves";
import { motionLabel, motionWhen } from "../ships/motions";
import { FoldHead, useFold } from "./Fold";
import { IconButton, NumberField } from "../ui";
import { asGame, differs, gameRow, movements, shiftOf, three, withSeconds, withShift, withTurn } from "./motionRows";
import type { Value } from "./model";

// the scene beside the controls, and how the unsaved rows move its parts
export function useMotions(id: string, value: Value | undefined) {
  const [scene, setScene] = useState<ModelScene | null>(null);
  const onScene = useCallback((s: ModelScene | null) => setScene(s), []);
  const [ways, setWays] = useState<MotionWays | null>(null);
  const [error, setError] = useState("");
  // (once something changed they are asked for even when saved: the model on show may still be the one from before)
  const text = JSON.stringify(value?.rows ?? []), first = useRef({ id, text, changed: false });
  if (first.current.id !== id) first.current = { id, text, changed: false };
  if (first.current.text !== text) first.current.changed = true;
  const same = !first.current.changed;
  useEffect(() => {
    setError("");
    if (same) return setWays(null);
    let live = true;
    const soon = setTimeout(() => void request<MotionWays>("entity.motions", { kind: "ship", id, motions: value }).then((w) => live && setWays(w), (e: Error) => live && setError(e.message)), 200);
    return () => {
      live = false;
      clearTimeout(soon);
    };
  }, [id, text, same]);
  useEffect(() => scene?.setMotions(ways), [scene, ways]);
  return { scene, onScene, error };
}

export function Motions({ scene, error, value, game, onChange }: { scene: ModelScene | null; error: string; value: Value; game?: Value; onChange: (v: Value) => void }) {
  const all = useMemo(() => movements(value), [value]);
  const [unfolded, setUnfolded] = useFold("motions");
  const [open, setOpen] = useState("");
  const [, redraw] = useState(0);
  const last = useRef("");
  useEffect(() => {
    if (!scene) return;
    // (the sliders follow by themselves; the page is drawn anew only when something starts or stops)
    scene.onMotion = () => {
      const states = scene.motions, runs = states.map((m) => `${m.id}${m.runs}${m.at > 0.5}`).join();
      for (const m of states) {
        const bar = bars.current.get(m.id);
        if (bar) bar.value = String(m.at);
      }
      if (runs !== last.current) last.current = runs, redraw((n) => n + 1);
    };
    redraw((n) => n + 1);
    return () => void (scene.onMotion = null);
  }, [scene]);
  const bars = useRef(new Map<string, HTMLInputElement>());
  const states = new Map(scene?.motions.map((m) => [m.id, m]));
  const seconds = (id: string, key: "there" | "back", v: number, label: string) => (
    <label title={label}>
      <span className="form-note">{label}</span>
      <NumberField value={v} min={0.1} max={3600} digits={2} step={0.5} ariaLabel={`${motionLabel(id) ?? id}: ${label}`} onCommit={(to) => onChange(withSeconds(value, id, key, to))} />
      <span className="form-unit">{t("s")}</span>
    </label>
  );
  if (!all.length) return null;
  return (
    <div className="motions">
      <FoldHead id="motions" title={t("Movements")} count={all.length} changed={all.some((m) => m.parts.some((p) => differs(p.row, gameRow(game, p.row))))} open={unfolded} onOpen={setUnfolded} />
      {unfolded && <p className="form-note">{t("Play what the ship moves in the game, at the same speed, and change it. All ships with this model share its movements.")}</p>}
      {error && <p className="form-warning" role="alert">{error}</p>}
      {unfolded && all.map((m) => {
        const state = states.get(m.id), label = motionLabel(m.id) ?? m.id, shown = open === m.id;
        const runs = !!state?.runs, back = !m.loop && (state?.at ?? 0) > 0.5;
        const changed = m.parts.some((p) => differs(p.row, gameRow(game, p.row)));
        return (
          <div key={m.id} className="motion" data-motion={m.id}>
            <div className="motion-row">
              <IconButton icon={runs ? Glyph.Pause : back ? Glyph.Undo : Glyph.Play} label={runs ? t("Stop") : back ? t("Play the way back") : t("Play")} disabled={!state}
                onClick={() => scene?.runMotion(m.id, runs ? null : back ? 0 : 1)} />
              <span className={changed ? "motion-name motion-changed" : "motion-name"} title={motionWhen(m.id)}>{label}</span>
              <input ref={(e) => void (e ? bars.current.set(m.id, e) : bars.current.delete(m.id))} className="ui-range" type="range" min={0} max={1} step={0.001} defaultValue={state?.at ?? 0} disabled={!state} aria-label={t("%1: how far", label)}
                onInput={(e) => scene?.setMotion(m.id, Number(e.currentTarget.value))} />
              {seconds(m.id, "there", m.there, m.loop ? t("Seconds a round") : t("Seconds there"))}
              {m.back !== null && seconds(m.id, "back", m.back, t("Seconds back"))}
              {changed && game && <IconButton icon={Glyph.Reset} label={t("As in the game")} onClick={() => onChange(asGame(value, game, m.id))} />}
              {!m.loop && <IconButton icon={shown ? Glyph.ChevronUp : Glyph.ChevronDown} aria-expanded={shown} label={shown ? t("Hide the parts") : t("Change how far the parts go")} onClick={() => setOpen(shown ? "" : m.id)} />}
            </div>
            {motionWhen(m.id) && <p className="form-note motion-when">{motionWhen(m.id)}</p>}
            {shown && m.parts.map(({ name, row }) => {
              const g = gameRow(game, row), moved = !!g && (["turn", "x", "y", "z"] as const).some((k) => row[k]?.text !== g[k]?.text);
              // (what one changes is to be seen: the movement stands at its end then)
              const change = (v: Value) => (scene?.setMotion(m.id, 1), onChange(v));
              return (
                <div key={name} className="motion-part" data-motion-part={name}>
                  <div className="motion-part-head">
                    <span className={moved ? "motion-changed" : undefined}>{name}</span>
                    {moved && <IconButton icon={Glyph.Reset} label={t("As in the game")} onClick={() => change(asGame(value, game, m.id, name))} />}
                  </div>
                  <Fields label={t("Turned by")} unit={"\u00B0"} step={5} most={3600} value={three(row.turn?.text)} onChange={(v) => change(withTurn(value, m.id, name, v))} />
                  <Fields label={t("Shifted by")} unit={t("m")} step={0.1} most={10000} value={shiftOf(row)} onChange={(v) => change(withShift(value, m.id, name, v))} />
                </div>
              );
            })}
          </div>
        );
      })}
    </div>
  );
}
