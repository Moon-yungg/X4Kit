// Picks what hangs in a ship's slots in the 3D view, by group (every medium turret at once) or slot by slot. It only
// changes the view, never the mod.
import { useMemo, useState } from "react";
import { byLabel, chosen, fillEmpty, groupSlots, setSlots, sizeShort, slotLabels, type Choices, type Item, type Slot, type SlotGroup, type Slots } from "./equipment";
import { GameIcon } from "./GameIcon";
import { t } from "./i18n";
import { Glyph } from "./icons";
import { Button, IconButton, Picker } from "./ui";
import "./EquipmentPanel.css";

const EMPTY = "-";  // the picker's key for "nothing": no macro is called so
const PICTURE = 160;

const kindLabel = { engine: "Engine", weapon: "Weapon", turret: "Turret", shield: "Shield" } as const;

// `saved`: the choices go into the mod (a station plan), which has nothing of the game's to go back to
export function EquipmentPanel({ data, choices, onChange, saved }: {
  data: Slots;
  choices: Choices;
  onChange: (choices: Choices) => void;
  saved?: boolean;
}) {
  const count = (slots: Slot[]) => slots.reduce((n, s) => n + (s.count ?? 1), 0);
  const groups = useMemo(() => groupSlots(data), [data]);
  const labels = slotLabels(data.slots);
  const [open, setOpen] = useState<ReadonlySet<string>>(new Set());
  const [picking, setPicking] = useState<{ group: SlotGroup; slots: Slot[] } | null>(null);
  const items = useMemo(() => new Map(data.items.map((i) => [i.macro.toLowerCase(), i])), [data]);
  const itemOf = (macro: string) => items.get(macro.toLowerCase());
  const nameOf = (macro: string) => (macro ? itemOf(macro)?.name || macro : t("Empty"));
  const title = (g: SlotGroup) => [t(kindLabel[g.kind]), sizeShort(g.size)].filter(Boolean).join(" ");
  const filled = data.slots.some((s) => chosen(s, choices));
  const gaps = groups.some((g) => g.choices.length && g.slots.some((s) => !chosen(s, choices)));

  const pick = (group: SlotGroup, slots: Slot[]) => {
    const macros = new Set(slots.map((s) => chosen(s, choices).toLowerCase()));
    const macro = macros.size === 1 ? chosen(slots[0], choices) : null;
    const item = macro ? itemOf(macro) : undefined;
    return (
      <Button className="equipment-pick" disabled={!group.choices.length && !macro} title={macro || undefined} onClick={() => setPicking({ group, slots })}>
        {macro && <GameIcon name={item?.icon ?? `upgrade_${macro}`} size={24} fallbackGlyph={Glyph.Cube} />}
        <span>{macro === null ? t("Different equipment") : nameOf(macro)}</span>
      </Button>
    );
  };

  const current = picking && chosen(picking.slots[0], choices);
  return (
    <aside className="equipment" aria-label={t("Equipment")}>
      <div className="equipment-head">
        <Button disabled={!gaps} onClick={() => onChange(fillEmpty(groups, data.macro, choices))}>{t("Fill empty slots")}</Button>
        <Button disabled={!filled} onClick={() => onChange(setSlots(data.slots, "", choices))}>{t("Empty all")}</Button>
        {!saved && <Button icon={Glyph.Reset} disabled={!Object.keys(choices).length} onClick={() => onChange({})}>{t("As in the game")}</Button>}
      </div>
      {!saved && <div className="equipment-note">{t("Only for this view: your mod does not change.")}</div>}
      <div className="equipment-list">
        {groups.map((g) => (
          <div key={g.key} className="equipment-group" data-group={`${g.kind}-${g.size}`}>
            <div className="equipment-title">
              <span>{title(g)}{count(g.slots) > 1 && ` \u00D7 ${count(g.slots)}`}</span>
              {g.slots.length > 1 && (
                <IconButton
                  icon={open.has(g.key) ? Glyph.ChevronUp : Glyph.ChevronDown}
                  label={open.has(g.key) ? t("Hide the single slots") : t("Show the single slots")}
                  aria-expanded={open.has(g.key)}
                  onClick={() => {
                    const next = new Set(open);
                    if (!next.delete(g.key)) next.add(g.key);
                    setOpen(next);
                  }}
                />
              )}
            </div>
            {pick(g, g.slots)}
            {open.has(g.key) && byLabel(g.slots, labels).map((s) => (
              <div key={s.name} className="equipment-slot" data-slot={s.name}>
                <div className="equipment-slot-name" title={s.name}>{labels.get(s.name)}{(s.count ?? 1) > 1 && ` \u00D7 ${s.count}`}</div>
                {pick(g, [s])}
              </div>
            ))}
          </div>
        ))}
        {groups.some((g) => g.kind === "engine") && (
          <div className="equipment-group" data-group="thruster">
            <div className="equipment-title"><span>{t("Thrusters")}</span></div>
            <div className="equipment-fixed">{t("Nothing to choose here: the game has no models for thrusters. The nozzles on the ship belong to its hull.")}</div>
          </div>
        )}
      </div>
      {picking && (
        <Picker<{ key: string; label: string; hint?: string; icon?: React.ReactNode; item?: Item }>
          title={t("Choose: %1", title(picking.group))}
          placeholder={t("Search by name")}
          current={current || EMPTY}
          entries={[
            { key: EMPTY, label: t("Empty") },
            ...picking.group.choices.map((item) => ({
              key: item.macro, label: item.name || item.macro, item,
              icon: <GameIcon name={item.icon} size={18} fallbackGlyph={Glyph.Cube} />,
            })),
          ]}
          preview={(e) => e.item && (
            <div className="equipment-preview">
              <GameIcon name={e.item.icon} size={PICTURE} />
              <span>{e.label}</span>
              <span className="equipment-preview-macro">{e.item.macro}</span>
            </div>
          )}
          onPick={(key) => {
            onChange(setSlots(picking.slots, key === EMPTY ? "" : key, choices));
            setPicking(null);
          }}
          onCancel={() => setPicking(null)}
        />
      )}
    </aside>
  );
}
