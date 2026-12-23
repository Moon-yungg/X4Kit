// A 3D view over the whole window and back: one button in its top right corner, Escape closes it (ModelView, the
// character preview, the animation player, the import's stage)
import { useEffect, useState, type ReactNode } from "react";
import { t } from "./i18n";
import { Glyph } from "./icons";
import { IconButton } from "./ui";
import { kBackdrops } from "./useEscape";
import "./LargeView.css";

// [large, the button for the canvas' box]; the view's own element takes the class "view-large" while large
export function useLargeView(): [boolean, ReactNode] {
  const [large, setLarge] = useState(false);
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
    <span className="view-size">
      <IconButton icon={large ? Glyph.FullScreenEnd : Glyph.FullScreen} label={large ? t("Normal size") : t("Large view")} aria-pressed={large} onClick={() => setLarge(!large)} />
    </span>
  )];
}
