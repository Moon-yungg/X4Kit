// Three pieces of the game's interface drawn in its colours: a menu, the view from the cockpit, the map. Not the game's
// own drawing: where each colour goes is taken from what the menus' scripts name (docs/formats/ui.md, "The preview").
// Every part is a place one clicks to change its colour
import type { CSSProperties, ReactNode } from "react";
import { t } from "../i18n";
import { cx } from "../ui";
import { css, type Colour, type Colours } from "./colours";

type Use = "text" | "fill" | "line" | "stroke";
interface Paint {
  colours: Colours;
  chosen: string;
  onChoose: (place: string) => void;
}

const glow = (c: Colour | null, size: number) => (c && c.glow > 0 ? `0 0 ${Math.round(size * (0.4 + c.glow))}px ${css(c, Math.min(1, 0.35 + c.glow))}` : undefined);

function useParts({ colours, chosen, onChoose }: Paint) {
  // `under`: the place behind the text or the frame, painted along but chosen by its own part
  const Part = ({ place, as = "fill", under, className, style, children }: { place: string; as?: Use; under?: string; className?: string; style?: CSSProperties; children?: ReactNode }) => {
    const c = colours.of(place);
    if (!colours.places?.has(place)) return <span className={className}>{children}</span>;
    const paint: CSSProperties = as === "text" ? { color: css(c), textShadow: glow(c, 10) } : as === "line" ? { borderColor: css(c), boxShadow: glow(c, 8) } : { backgroundColor: css(c), boxShadow: glow(c, 10) };
    return (
      <span role="button" tabIndex={0} data-place={place} title={place} className={cx("preview-part", className, chosen === place && "preview-chosen")}
        style={{ ...(under ? { backgroundColor: css(colours.of(under)) } : {}), ...paint, ...style }}
        onClick={(e) => {
          e.stopPropagation();
          onChoose(place);
        }}
        onKeyDown={(e) => {
          if (e.key !== "Enter" && e.key !== " ") return;
          e.preventDefault();
          e.stopPropagation();
          onChoose(place);
        }}>{children}</span>
    );
  };
  return Part;
}

export function MenuPreview(p: Paint) {
  const Part = useParts(p);
  const row = (name: string, value: string, place = "text_normal", back = "row_background") => (
    <Part place={back} className="preview-row"><Part place={place} as="text">{name}</Part><Part place={place} as="text">{value}</Part></Part>
  );
  return (
    <Part place="frame_background_semitransparent" className="preview-menu">
      <Part place="toplevel_background_default" className="preview-bar">
        {["icon_inactive", "icon_inactive", "icon_normal", "icon_inactive", "icon_inactive"].map((place, i) => (
          <Part key={i} place="toplevel_button_background" className="preview-tab"><Part place={place} className="preview-dot" /></Part>
        ))}
      </Part>
      <div className="preview-columns">
        <div className="preview-table">
          <Part place="row_title_background" className="preview-row preview-title"><Part place="text_normal" as="text">{t("Cargo hold")}</Part></Part>
          <Part place="row_title" className="preview-rule" />
          {row(t("Energy cells"), "1 200")}
          {row(t("Hull parts"), "340", "text_normal", "row_background_selected")}
          {row(t("In stock"), "+ 12 %", "text_positive")}
          {row(t("Missing"), "- 4 %", "text_negative")}
          {row(t("Running low"), "!", "text_warning")}
          {row(t("Not available"), "0", "text_inactive", "row_background_unselectable")}
        </div>
        <div className="preview-table">
          <Part place="row_title_background" className="preview-row preview-title"><Part place="text_normal" as="text">{t("Orders")}</Part></Part>
          <Part place="row_title" className="preview-rule" />
          <div className="preview-controls">
            <Part place="button_background_default" className="preview-button"><Part place="text_normal" as="text">{t("Button")}</Part></Part>
            <Part place="button_highlight_default" className="preview-button"><Part place="text_normal" as="text">{t("Button under the mouse")}</Part></Part>
            <Part place="button_background_inactive" className="preview-button"><Part place="text_inactive" as="text">{t("Button that is off")}</Part></Part>
            <Part place="dropdown_background_default" className="preview-field"><Part place="text_normal" as="text">{t("Choice")}</Part><Part place="icon_normal" className="preview-arrow" /></Part>
            <Part place="editbox_background_default" className="preview-field"><Part place="editbox_text_default" as="text">{t("Typed text")}</Part></Part>
            <Part place="slider_background_default" className="preview-track"><Part place="slider_value" className="preview-value" /></Part>
            <span className="preview-check"><Part place="checkbox_background_default" className="preview-box"><Part place="checkbox_symbol_active" className="preview-tick" /></Part><Part place="text_normal" as="text">{t("Switched on")}</Part></span>
            <Part place="slider_background_default" className="preview-track"><Part place="statusbar_value_default" className="preview-value preview-value-most" /></Part>
          </div>
        </div>
      </div>
    </Part>
  );
}

export function CockpitPreview(p: Paint) {
  const Part = useParts(p);
  const target = (at: string, relation: string, name: string, distance: string) => (
    <span className="preview-target" data-at={at}>
      <Part place={`targetsystem_relation_${relation}`} as="line" className="preview-bracket" />
      <Part place={`targetsystem_relation_${relation}_text`} as="text">{name}</Part>
      <Part place={`targetsystem_relation_${relation}_text`} as="text">{distance}</Part>
    </span>
  );
  return (
    <div className="preview-space">
      <Part place="messageticker_text_background_default" className="preview-ticker">
        <Part place="messageticker_mission" as="text">{t("Mission")}</Part>
        <Part place="messageticker_text" as="text">{t("A station is under attack")}</Part>
      </Part>
      {target("left", "hostile", t("Hostile"), "2.4 km")}
      {target("top", "neutral", t("Neutral"), "9.1 km")}
      {target("right", "friendly", t("Friendly"), "4.0 km")}
      {target("low", "player", t("Yours"), "1.2 km")}
      <span className="preview-cross">
        <Part place="crosshair_shield" as="line" className="preview-arc preview-arc-left" />
        <Part place="crosshair_crosshair" className="preview-aim" />
        <Part place="crosshair_hull" as="line" className="preview-arc preview-arc-right" />
        <Part place="crosshair_speedbar" className="preview-speed" />
      </span>
      <Part place="compass_background" className="preview-compass"><Part place="compass_1_ring_core" as="line" className="preview-ring" /><Part place="compass_1_ring_pointer" className="preview-pointer" /></Part>
      <Part place="targetmonitor_text_background_default" className="preview-monitor">
        <Part place="targetmonitor_text" as="text">{t("Target")}</Part>
        <Part place="shieldhullbar_shield" className="preview-gauge" />
        <Part place="shieldhullbar_hull" className="preview-gauge preview-gauge-less" />
        <Part place="targetmonitor_interact_text" as="text">{t("Interact")}</Part>
      </Part>
    </div>
  );
}

const sectors: [string, string][] = [["faction_argon", "Argon"], ["faction_teladi", "Teladi"], ["faction_paranid", "Paranid"], ["faction_split", "Split"], ["faction_terran", "Terran"], ["faction_boron", "Boron"], ["faction_xenon", "Xenon"], ["faction_player", ""]];

export function MapPreview(p: Paint) {
  const Part = useParts(p);
  return (
    <Part place="holomap_sectorbg" className="preview-map">
      <div className="preview-sectors">
        {sectors.map(([place, name]) => (
          <span key={place} className="preview-sector"><Part place={place} className="preview-hex" /><Part place="holomap_sectorname" as="text">{name || t("Yours")}</Part></span>
        ))}
      </div>
      <div className="preview-legend">
        {[["resource_ore", t("Ore")], ["resource_silicon", t("Silicon")], ["resource_nividium", t("Nividium")], ["resource_ice", t("Ice")]].map(([place, name]) => (
          <span key={place} className="preview-check"><Part place={place} className="preview-dot" /><Part place="text_normal" as="text">{name}</Part></span>
        ))}
      </div>
      <div className="preview-legend">
        {[["holomap_orderline_active", t("Order under way")], ["holomap_orderline_inactive", t("Order that waits")], ["holomap_order_failed", t("Order that failed")]].map(([place, name]) => (
          <span key={place} className="preview-check"><Part place={place} className="preview-line" /><Part place="text_normal" as="text">{name}</Part></span>
        ))}
      </div>
    </Part>
  );
}
