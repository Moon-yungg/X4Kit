// An entity's picture: the game's own icon, the kind's glyph where it has none. A reference only knows its id; the
// kind's list (already loaded or not) knows the icon.
import { GameIcon } from "../GameIcon";
import { cx } from "../ui";
import { kindById, kindGlyph, useSummary } from "./model";

export function EntityIcon({ kind, icon, id, size = 18 }: { kind: string; icon?: string; id?: string; size?: number }) {
  const found = useSummary(icon ? undefined : kind, id);
  const shown = icon || found?.icon;
  if (shown?.startsWith("#")) return <span className="entity-swatch" style={{ width: size > 24 ? size : 14, height: size > 24 ? size : 14, background: shown }} aria-hidden="true" />;
  return (
    <span className={cx("entity-icon", size > 24 && "entity-icon-large")} style={{ width: size, height: size }} aria-hidden="true">
      <GameIcon name={shown} size={size > 24 ? size - 12 : size} fallbackGlyph={kindGlyph(kindById(kind))} />
    </span>
  );
}
