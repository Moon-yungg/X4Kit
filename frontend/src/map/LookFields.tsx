import { t } from "../i18n";
import { Glyph } from "../icons";
import { openDocument } from "../shell/workbench";
import { importDoc } from "../ships/ShipImport";
import { Button, SelectField } from "../ui";
import { chooseLook, partLabel, partsOf, savedLook, type HighwayLook, type LookChoices, type LookPart, type Looks } from "./looks";

// What stands on a highway, for the side of a sector's or cluster's view. `all`: the highways "for all" means
export function LookFields({ looks, highway, choices, onChange, all = [] }: { looks: Looks; highway: HighwayLook; choices: LookChoices; onChange: (next: LookChoices) => void; all?: HighwayLook[] }) {
  const label = (macro: string) => t(looks.models.find((m) => m.macro.toLowerCase() === macro.toLowerCase())?.label ?? macro);
  const chosen = (h: HighwayLook, part: LookPart) => (choices[h.id]?.[part] ?? savedLook(h, part)).toLowerCase();
  const differs = all.some((h) => partsOf(highway).some((p) => partsOf(h).includes(p) && chosen(h, p) !== chosen(highway, p)));
  return (
    <>
      {partsOf(highway).map((part) => {
        const now = chosen(highway, part), models = looks.models.filter((m) => m.part === part);
        return (
          <div key={part} className="form-row" data-look={part}><span className="form-label">{partLabel(part)}</span><div className="form-control">
            <SelectField ariaLabel={partLabel(part)} value={now} onChange={(m) => onChange(chooseLook(choices, [highway], part, m))}
              options={[{ value: "", label: t("As in the game: %1", label(highway.was[part])) }, ...models.filter((m) => m.macro.toLowerCase() !== highway.was[part].toLowerCase()).map((m) => ({ value: m.macro.toLowerCase(), label: t(m.label) })),
                ...(now && !models.some((m) => m.macro.toLowerCase() === now) ? [{ value: now, label: now }] : [])]} />
          </div></div>
        );
      })}
      {!highway.super && <p className="map-note">{t("The game puts up signs only where stations are near the road.")}</p>}
      {differs && <Button className="map-add" data-look="all" onClick={() => onChange(partsOf(highway).reduce((c, p) => chooseLook(c, all, p, chosen(highway, p)), choices))}>{t("Use for all highways here")}</Button>}
      <Button variant="quiet" icon={Glyph.Import} className="map-add" onClick={() => openDocument(importDoc("gatemodel", "new"))}>{t("Import your own model")}</Button>
    </>
  );
}
