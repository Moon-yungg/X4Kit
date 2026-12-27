// A 3D view over the whole window and back: one button in its top right corner, Escape closes it (ModelView, the
// character preview, the animation player, the import's stage), and beside it which keys move through the view
import { useEffect, useState, type ReactNode } from "react";
import { t } from "./i18n";
import { Glyph } from "./icons";
import { IconButton } from "./ui";
import { useViewState } from "./services/viewState";
import { kBackdrops } from "./useEscape";
import "./LargeView.css";

const L = (text: string) => text;  // marks a text for the catalogs (i18n.test.ts)
const controls: { keys: string[]; what: string }[] = [
  { keys: [L("Left mouse button")], what: L("Turn the model") },
  { keys: [L("Middle mouse button")], what: L("Shift the view") },
  { keys: [L("Mouse wheel")], what: L("Closer and further") },
  { keys: [L("Hold the right mouse button")], what: L("Look around") },
  { keys: ["W", "A", "S", "D"], what: L("with it: fly") },
  { keys: ["Q", "E"], what: L("with it: down and up") },
  { keys: [L("Shift")], what: L("with it: four times as fast") },
  { keys: [L("Mouse wheel")], what: L("with it: set the speed") },
];
const walks: typeof controls = [
  { keys: [L("Mouse")], what: L("Look around") },
  { keys: ["W", "A", "S", "D"], what: L("Walk") },
  { keys: [L("Shift")], what: L("Run") },
  { keys: [L("Space bar")], what: L("Jump") },
  { keys: ["C"], what: L("Crouch") },
  { keys: ["E"], what: L("Open or shut a hatch or locker; most doors open by themselves") },
  { keys: [L("Esc")], what: L("Stop walking") },
];
const looks: typeof controls = [
  { keys: [L("Left mouse button")], what: L("Look around") },
  { keys: [L("Mouse wheel")], what: L("Closer and further") },
];
function ViewKeys({ open, walking, opens, looking, onClose }: { open: boolean; walking: boolean; opens: boolean; looking: boolean; onClose: () => void }) {
  if (open)
    return (
      <div className="view-keys" role="note" data-view-keys onClick={onClose}>
        {(walking ? walks : looking ? looks : controls).map((c) => (
          <div key={c.what} className="view-key-row">
            <span>{c.keys.map((k) => <kbd key={k}>{k.length > 1 ? t(k) : k}</kbd>)}</span>
            <span>{t(c.what)}</span>
          </div>
        ))}
      </div>
    );
  if (walking && opens) return <div className="view-hint" data-view-hint>{t("Open or shut with E")}</div>;
  if (walking) return <div className="view-hint" data-view-hint>{t("Walk with W A S D, run with Shift, Esc ends it")}</div>;
  // the short legend stays; "?" has the rest
  return (
    <div className="view-hint" data-view-hint>
      <span>{t("Left mouse button")}: {looking ? t("Look around") : t("Turn the model")}</span>
      <span>{t("Mouse wheel")}: {t("Closer and further")}</span>
      {!looking && <span>{t("Hold the right mouse button and fly with W A S D")}</span>}
    </div>
  );
}

// [large, the button for the canvas' box]; the view's own element takes the class "view-large" while large
// (`looking`: from one place, a sky's middle)
export function useLargeView(walking = false, opens = false, looking = false): [boolean, ReactNode] {
  const [large, setLarge] = useState(false);
  const [keys, setKeys] = useViewState("viewKeys", false);  // (whoever wants the whole legend has it in every view)
  useEffect(() => {
    if (!large) return;
    const key = (e: KeyboardEvent) => {
      if (e.key !== "Escape" || e.defaultPrevented || document.querySelector(kBackdrops)) return;  // (a dialog answers first)
      e.preventDefault();
      setLarge(false);
    };
    window.addEventListener("keydown", key);
    return () => window.removeEventListener("keydown", key);
  }, [large]);
  return [large, (
    <>
    <span className="view-size">
      <IconButton icon={Glyph.Help} label={t("Mouse and keys in this view")} aria-pressed={keys} data-keys-help onClick={() => setKeys(!keys)} />
      <IconButton icon={large ? Glyph.FullScreenEnd : Glyph.FullScreen} label={large ? t("Normal size") : t("Large view")} aria-pressed={large} onClick={() => setLarge(!large)} />
    </span>
    <ViewKeys open={keys} walking={walking} opens={opens} looking={looking} onClose={() => setKeys(false)} />
    </>
  )];
}
