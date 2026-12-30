// The special editors of a game start (docs/ENTITIES.md): who plays, what the menu says, where it begins, the ship with
// its equipment, wares as chips, relations in the points the player sees. A loadout uses the ship's.
import { lazy, Suspense, useEffect, useMemo, useState, type ComponentType } from "react";
import { request } from "../bridge";
import { plainSlots, sizeShort, type Slot, type Slots } from "../equipment";
import { gameLanguage, useGeneration } from "../game";
import { GameIcon } from "../GameIcon";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { fail } from "../shell/documents";
import { openDocument } from "../shell/workbench";
import { Button, cx, EntityLink, IconButton, NumberField, Picker, Skeleton, TextField, ValueButton } from "../ui";
import { entityDoc } from "./drafts";
import { EntityIcon } from "./EntityIcon";
import { EntityPicker } from "./EntityPicker";
import { FieldLabel, FieldRow, numberText, showNumber } from "./fields";
import { mainGalaxy, useMainGalaxy } from "../map/galaxyChoice";
import { basicEquipment, basicThruster, equip, equipGroups, fromPoints, itemsByMacro, loadoutKeys, mergeRows, namedLoadout, slotKeys, strayRows, toPoints, unitMacro, units, viewChoices, type EquipGroup, type Unit, type Values } from "./loadout";
import { pageOf, plainEntity, sameValue, textValue, useSummary, type Entity, type Field, type Row, type Value } from "./model";
import { PropertyShips, PropertyStations } from "./property";
import { sectorOf } from "./sectorOf";
import { PlainFields, RowsWidget, standing, type WidgetProps } from "./widgets";
import "../EquipmentPanel.css";
import "./starts.css";

const ModelView = lazy(() => import("../ModelView"));

const empty: Value = { text: "" };
const fieldOf = (p: WidgetProps, key: string) => p.section.fields.find((f) => f.key === key)!;

// one plain field of a special section
function Plain({ p, field, set }: { p: WidgetProps; field: string; set?: (v: Value) => void }) {
  return <FieldRow own field={fieldOf(p, field)} value={p.value(field)} game={p.game(field)} dirty={p.dirty(field)} onChange={set ?? ((v) => p.onChange(field, v))} />;
}

// a referenced thing by name: a link where it has a page
function RefName({ kind, value }: { kind: string; value: Value }) {
  const row = useSummary(kind, value.text);
  const page = pageOf(kind, row, value.text);
  const name = value.display || row?.name || value.text;
  return (
    <>
      <EntityIcon kind={kind} icon={row?.icon} id={value.text} />
      {page ? <EntityLink title={value.text} onClick={() => openDocument(entityDoc(page.kind, page.id))}>{name}</EntityLink> : <span title={value.text}>{name}</span>}
    </>
  );
}

// --- the player -------------------------------------------------------------------------------------------------------

function PlayerWidget(p: WidgetProps) {
  const character = useSummary("playercharacter", p.value("character").text);
  // female has to match the character's body; the name comes along as long as it is the character's own
  const setCharacter = (v: Value) => {
    const named = p.value("player_name"), own = !named.text || named.display === character?.name;
    if (v.text === p.game("character")?.text)
      return p.onChanges({ character: v, female: p.game("female") ?? empty, ...(own ? { player_name: p.game("player_name") ?? empty } : {}) });
    request<Entity | null>("entity.get", { kind: "playercharacter", id: v.text, lang: gameLanguage() }).then(plainEntity).then((e) => {
      const female = e?.values.female?.text === "true";
      const name = e?.values.name;
      p.onChanges({
        character: v,
        female: female ? textValue("true") : p.value("female").text ? textValue("false") : empty,
        ...(own && name?.text ? { player_name: textValue(name.text, name.display) } : {}),
      });
    }, fail);
  };
  return (
    <div className="start-player">
      <EntityIcon kind="playercharacter" icon={character?.icon} size={72} />
      <div className="start-player-fields">
        <Plain p={p} field="character" set={setCharacter} />
        <Plain p={p} field="player_name" />
        <Plain p={p} field="female" />
        <Plain p={p} field="money" />
        <Plain p={p} field="clothing" />
        <Plain p={p} field="paint_theme" />
      </div>
    </div>
  );
}

// --- the menu's facts -------------------------------------------------------------------------------------------------

// "@name", "@playerimage" ... stand for what the game fills in, and rows without a name are gaps between the others
const isFact = (r: Row) => !!r.name?.text && !r.name.text.startsWith("@");

function FactsWidget({ section, value, onChange }: WidgetProps) {
  const field = section.fields[0];
  const rows = value(field.key).rows ?? [];
  return (
    <>
      <p className="form-note start-note">{t(field.help ?? "")}</p>
      {rows.map((r, i) => {
        if (!isFact(r)) return null;
        const label = r.name.display || r.name.text, shown = r.value?.source ?? r.value?.display ?? r.value?.text ?? "";
        return (
          <div key={i} className="form-row" data-fact={r.name.text}>
            <span className="form-label">{label}</span>
            <div className="form-control">
              <TextField ariaLabel={label} value={shown}
                onCommit={(v) => (v === shown || !v.trim() ? undefined : onChange(field.key, { text: "", rows: rows.map((x, k) => (k === i ? { ...x, value: textValue(v) } : x)) }))} />
            </div>
          </div>
        );
      })}
    </>
  );
}

// lists of plain texts, a line each
function LinesWidget({ section, value, onChange }: WidgetProps) {
  return (
    <>
      {section.fields.map((field) => {
        const rows = value(field.key).rows ?? [];
        const set = (next: Row[]) => onChange(field.key, { text: "", rows: next });
        return (
          <div key={field.key} className="form-row" data-field={field.key} title={field.help ? t(field.help) : undefined}>
            <span className="form-label">{t(field.label)}</span>
            <div className="form-control start-lines">
              {rows.map((r, i) => {
                const shown = r.text?.source || r.text?.display || r.text?.text || "";
                return (
                  <div key={i} className="start-line">
                    <TextField ariaLabel={`${t(field.label)} ${i + 1}`} value={shown} onCommit={(v) => (v === shown || !v.trim() ? undefined : set(rows.map((x, k) => (k === i ? { ...x, text: textValue(v) } : x))))} />
                    <IconButton icon={Glyph.Cancel} label={t("Remove %1", shown)} onClick={() => set(rows.filter((_, k) => k !== i))} />
                  </div>
                );
              })}
              <TextField key={`new${rows.length}`} ariaLabel={t("Add a line")} placeholder={t("Add a line")} value="" onCommit={(v) => (v.trim() ? set([...rows, { text: textValue(v.trim()) }]) : undefined)} />
            </div>
          </div>
        );
      })}
    </>
  );
}

// --- the place --------------------------------------------------------------------------------------------------------

const position = ["x", "y", "z"];

function PlaceWidget(p: WidgetProps) {
  const { value, game, onChanges } = p;
  const [picking, setPicking] = useState<"" | "sector" | "station">("");
  const zone = value("zone"), sector = value("sector");
  const at = zone.text ? zone : sector;
  const row = useSummary("sector", sectorOf(at.text));
  // everything that puts the player aboard a station: the fields that belong to "aboard" (goes_with in the core)
  const station = p.section.fields.map((f) => f.key).filter((k) => k === "aboard" || k === "interior" || k.startsWith("at_"));
  const isAboard = (of: (key: string) => Value | undefined) => !!of("aboard")?.rows?.length || !!of("at_station")?.text || !!of("at_stationgodentry")?.text;
  const aboard = isAboard(value);
  const moved = game("sector") !== undefined && !(sameValue(zone, game("zone")) && sameValue(sector, game("sector")));
  const docked = value("at_stationgodentry"), inShip = value("aboard").rows?.some((r) => r.disembarked?.text === "false");
  const off = Object.fromEntries(station.map((k) => [k, value(k).rows || k === "aboard" || k === "interior" ? { text: "", rows: [] } : empty]));
  // The way the game's own starts put a ship into a dock (tutorial_shipupgrade, scenario_tharkas_cascade): docked, the
  // player still aboard it. The station is named by its entry in god.xml, as pirate2's prison is
  const dockAt = (id: string) => {
    setPicking("");
    request<Entity | null>("entity.get", { kind: "dockstation", id, lang: gameLanguage() }).then(plainEntity).then((e) => {
      const where = e?.values.location_macro;
      if (!where) return;
      onChanges({
        ...off, ...Object.fromEntries([...position, "yaw", "pitch", "roll"].map((k) => [k, empty])), at_stationgodentry: textValue(id), at_docked: textValue("true"), aboard: { text: "", rows: [{ disembarked: textValue("false") }] },
        sector: textValue(where.text.slice(Math.max(0, where.text.toLowerCase().indexOf("cluster"))).toLowerCase(), where.display), zone: empty,
      });
    }, fail);
  };
  const middle = position.every((k) => !Number(value(k).text));
  useMainGalaxy();  // (ownMap needs it)
  if (ownMap(value)) return <p className="form-note start-note">{t("This start has a map of its own, so its place cannot be chosen here.")}</p>;
  return (
    <>
      <div className={cx("form-row", moved && "form-row-changed", (p.dirty("sector") || p.dirty("zone")) && "form-row-dirty")} data-field="sector">
        <FieldLabel field={p.section.fields.find((f) => f.key === "sector")} label={t("Sector")} />
        <div className="form-control">
          <ValueButton aria-label={t("Sector")} onClick={() => setPicking("sector")}>{row?.name ?? (at.display || at.text || t("none"))}</ValueButton>
          {row && <IconButton icon={Glyph.Open} label={t("Open %1", row.name)} onClick={() => openDocument(entityDoc("sector", row.id))} />}
          {moved && <IconButton icon={Glyph.Reset} label={t("Back to the game's sector")} onClick={() => onChanges({ sector: game("sector")!, zone: game("zone") ?? empty })} />}
        </div>
      </div>
      {aboard && (
        <p className={cx(moved && !docked.text ? "form-warning" : "form-note", "start-note")}>
          {docked.text && inShip ? t("The ship begins docked at the station %1, with the player in it.", docked.text) : docked.text ? t("The player begins aboard the station %1.", docked.text) : t("The player begins aboard a station: the sector has to have one that fits.")}{" "}
          {docked.text && inShip && !value("ship").text && <span className="form-warning">{t("That takes a ship: choose one below.")}{" "}</span>}
          <Button variant="quiet" onClick={() => onChanges(off)}>{t("Begin in space instead")}</Button>
        </p>
      )}
      {!aboard && isAboard(game) && (
        <p className={cx(value("ship").text ? "form-note" : "form-warning", "start-note")}>
          {value("ship").text ? t("The player begins in space, in the ship below.") : t("Beginning in space takes a ship: choose one below.")}{" "}
          <Button variant="quiet" onClick={() => onChanges(Object.fromEntries(station.map((k) => [k, game(k) ?? empty])))}>{t("Back aboard the station")}</Button>
        </p>
      )}
      {!aboard && moved && !middle && (
        <p className="form-note start-note">
          {t("The position inside the sector stayed the same.")}{" "}
          <Button variant="quiet" onClick={() => onChanges(Object.fromEntries(position.map((k) => [k, textValue("0")])))}>{t("To the middle")}</Button>
        </p>
      )}
      <p className="start-note"><Button variant="quiet" onClick={() => setPicking("station")}>{aboard ? t("Choose another station") : t("Begin docked at a station")}</Button></p>
      {!aboard && [...position, "yaw", "pitch", "roll"].map((k) => <Plain key={k} p={p} field={k} />)}
      {picking === "station" && <EntityPicker kind="dockstation" current={docked.text} onCancel={() => setPicking("")} onPick={dockAt} />}
      {picking === "sector" && (
        <EntityPicker kind="sector" current={row?.id} onCancel={() => setPicking("")}
          onPick={(picked, name) => {
            setPicking("");
            // (a zone would win over the sector)
            onChanges({ sector: textValue(picked.toLowerCase(), name), zone: empty });
          }} />
      )}
    </>
  );
}

// --- the ship ---------------------------------------------------------------------------------------------------------

function useSlots(ship: string): Slots | null {
  const generation = useGeneration();
  const [state, setState] = useState<{ ship: string; data: Slots | null }>({ ship: "", data: null });
  useEffect(() => {
    if (!ship) return;
    let live = true;
    request<Slots>("model.slots", { name: ship, lang: gameLanguage() }).then(plainSlots).then(
      (data) => live && setState({ ship, data }),
      () => live && setState({ ship, data: { macro: ship, loadout: "", slots: [], fits: [], items: [] } }),
    );
    return () => {
      live = false;
    };
  }, [ship, generation]);
  return state.ship === ship ? state.data : null;
}

// the values of a loadout the start only names, to show and to copy
function useLoadout(id: string): Values | null {
  const generation = useGeneration();
  const [state, setState] = useState<{ id: string; values: Values | null }>({ id: "", values: null });
  useEffect(() => {
    if (!id) return;
    let live = true;
    request<Entity | null>("entity.get", { kind: "loadout", id, lang: gameLanguage() }).then(plainEntity).then((e) => live && setState({ id, values: e?.values ?? null }), fail);
    return () => {
      live = false;
    };
  }, [id, generation]);
  return state.id === id ? state.values : null;
}

const copyOf = (values: Values, keys: readonly string[]): Values =>
  Object.fromEntries(keys.map((k) => [k, values[k]?.rows ? { text: "", rows: values[k].rows } : textValue(values[k]?.text ?? "", values[k]?.display)]));

// equipment for a ship just chosen: the game's own loadout for it, else something basic; supplies and software stay
export async function equipmentFor(ship: string, now: (key: string) => Value): Promise<Values> {
  const data = plainSlots(await request<Slots>("model.slots", { name: ship, lang: gameLanguage() }));
  const id = namedLoadout(data.loadout);
  const own = id ? await request<Entity | null>("entity.get", { kind: "loadout", id, lang: gameLanguage() }).then(plainEntity) : null;
  const values: Values = own
    ? { ...copyOf(own.values, [...slotKeys, "thruster", "drones"]), supplies: mergeRows(now("supplies"), own.values.supplies, "macro"), software: mergeRows(now("software"), own.values.software, "ware") }
    : { ...basicEquipment(data), drones: { text: "", rows: [] } };
  if (!values.thruster?.text) values.thruster = basicThruster(data);
  return { ...values, crew_service: empty, crew_marines: empty };
}

const EMPTY = "-";  // the picker's key for "nothing": no macro is called so
const kindLabel = { engine: "Engine", weapon: "Weapon", turret: "Turret", shield: "Shield" } as const;

function EquipmentRows({ groups, items, values, readonly, onEquip }: {
  groups: EquipGroup[];
  items: ReturnType<typeof itemsByMacro>;
  values: Values;
  readonly: boolean;
  onEquip: (into: Unit[], macro: string, name: string) => void;
}) {
  const [open, setOpen] = useState<ReadonlySet<string>>(new Set());
  const [picking, setPicking] = useState<{ group: EquipGroup; units: Unit[] } | null>(null);
  const title = (g: { kind: Slot["kind"]; size: string }) => [t(kindLabel[g.kind]), sizeShort(g.size)].filter(Boolean).join(" ");
  const nameOf = (list: Unit[], macro: string) =>
    items.get(macro.toLowerCase())?.name || list.flatMap((u) => values[u.key]?.rows ?? []).find((r) => r.macro?.text === macro)?.macro.display || macro;
  const control = (group: EquipGroup, list: Unit[]) => {
    const macros = new Set(list.map((u) => unitMacro(values, u).toLowerCase()));
    const macro = macros.size === 1 ? unitMacro(values, list[0]) : null;
    return (
      <Button className="equipment-pick" disabled={readonly || (!group.choices.length && !macro)} title={macro || undefined} onClick={() => setPicking({ group, units: list })}>
        {macro && <GameIcon name={`upgrade_${macro}`} size={24} fallbackGlyph={Glyph.Cube} />}
        <span>{macro === null ? t("Different equipment") : macro ? nameOf(list, macro) : t("Empty")}</span>
      </Button>
    );
  };
  return (
    <div className="start-slots">
      {groups.map((g) => (
        <div key={g.key} data-group={`${g.kind}-${g.size}`}>
          <div className="start-slot-title">
            <span>{title(g)}{g.slots.length > 1 && ` \u00D7 ${g.slots.length}`}</span>
            {g.units.length > 1 && (
              <IconButton icon={open.has(g.key) ? Glyph.ChevronUp : Glyph.ChevronDown} label={open.has(g.key) ? t("Hide the single slots") : t("Show the single slots")} aria-expanded={open.has(g.key)}
                onClick={() => {
                  const next = new Set(open);
                  if (!next.delete(g.key)) next.add(g.key);
                  setOpen(next);
                }} />
            )}
          </div>
          {control(g, g.units)}
          {open.has(g.key) && g.units.map((u, i) => (
            <div key={u.id} className="start-slot-one" title={u.id} data-slot={u.id}>
              <span>{i + 1}{u.slots.length > 1 && ` (\u00D7 ${u.slots.length})`}</span>
              {control(g, [u])}
            </div>
          ))}
        </div>
      ))}
      {picking && (
        <Picker
          title={t("Choose: %1", title(picking.group))}
          placeholder={t("Search by name")}
          current={unitMacro(values, picking.units[0]) || EMPTY}
          entries={[{ key: EMPTY, label: t("Empty") }, ...picking.group.choices.map((i) => ({ key: i.macro, label: i.name || i.macro, icon: <GameIcon name={i.icon} size={18} fallbackGlyph={Glyph.Cube} /> }))]}
          preview={(e) => e.key !== EMPTY && (
            <div className="equipment-preview">
              <GameIcon name={`upgrade_${e.key}`} size={160} />
              <span>{e.label}</span>
            </div>
          )}
          onPick={(key) => {
            onEquip(picking.units, key === EMPTY ? "" : key, key === EMPTY ? "" : (items.get(key.toLowerCase())?.name ?? ""));
            setPicking(null);
          }}
          onCancel={() => setPicking(null)}
        />
      )}
    </div>
  );
}

function ShipLink({ macro }: { macro: string }) {
  const row = useSummary("ship", macro);
  return row ? <IconButton icon={Glyph.Open} label={t("Open %1", row.name)} onClick={() => openDocument(entityDoc("ship", row.id))} /> : null;
}

export function ShipWidget(p: WidgetProps) {
  const { section, value, onChange, onChanges } = p;
  const [picking, setPicking] = useState<"" | "ship" | "thruster">("");
  const [busy, setBusy] = useState(false);
  const has = (key: string) => section.fields.some((f) => f.key === key);
  const ship = value("ship"), named = has("loadout") ? value("loadout") : empty;
  const slots = useSlots(ship.text);
  const template = useLoadout(named.text);
  const readonly = !!named.text;
  const values: Values = readonly ? (template ?? {}) : Object.fromEntries(loadoutKeys.map((k) => [k, value(k)]));
  // the 3D view reads anew when its choices are another object: they follow the equipment's content
  const content = JSON.stringify(slotKeys.map((k) => values[k]?.rows ?? []));
  const list = useMemo(() => units(slots?.slots ?? [], values), [slots, content]);
  const groups = useMemo(() => (slots ? equipGroups(slots, list) : []), [slots, list]);
  const items = useMemo(() => itemsByMacro(slots), [slots]);
  const thrusters = useMemo(() => new Set(slots?.thrusters?.map((x) => x.macro.toLowerCase())), [slots]);
  // (what no loadout holds, such as the cargo, is the start's own whichever loadout it names)
  const ofLoadout = (key: string) => (loadoutKeys as readonly string[]).includes(key);
  const choices = useMemo(() => (slots ? viewChoices(slots, list, values) : null), [slots, list, content]);
  const stray = slots?.slots.length ? strayRows(list, values) : [];

  const choose = async (macro: string, name: string) => {
    setPicking("");
    if (macro === ship.text.toLowerCase()) return;
    setBusy(true);
    try {
      const next = await equipmentFor(macro, (k) => values[k] ?? empty);
      onChanges({ ...next, ship: textValue(macro, name), ...(has("loadout") ? { loadout: empty } : {}) });
    } catch (e) {
      fail(e as Error);
    }
    setBusy(false);
  };

  return (
    <div className="start-ship">
      <div className="start-ship-head">
        <div className="start-ship-name">
          <ValueButton aria-label={t("Ship")} disabled={busy} onClick={() => setPicking("ship")}>{ship.display || ship.text || t("No ship")}</ValueButton>
          <ShipLink macro={ship.text} />
        </div>
        {p.game("ship") && !sameValue(ship, p.game("ship")) && (
          <IconButton icon={Glyph.Reset} label={t("Back to the game's ship and equipment")}
            onClick={() => onChanges(Object.fromEntries(["ship", ...(has("loadout") ? ["loadout"] : []), ...loadoutKeys].map((k) => [k, p.game(k) ?? empty])))} />
        )}
        {readonly && (
          <div className="start-ship-named">
            <span>{t("Equipped with the loadout")}</span>
            <EntityLink onClick={() => openDocument(entityDoc("loadout", named.text))}>{named.text}</EntityLink>
            <Button disabled={!template} onClick={() => template && onChanges({ ...copyOf(template, loadoutKeys), loadout: empty })}>{t("Change for this start")}</Button>
          </div>
        )}
      </div>
      {!ship.text ? <p className="form-note">{t("The player begins without a ship of their own. Choose one to add it.")}</p> : (
        <>
          <div className="start-ship-body">
            <div className="entity-model start-ship-model">
              {choices ? <Suspense fallback={<Skeleton />}><ModelView name={ship.text} panel={false} equip={choices} /></Suspense> : <Skeleton />}
            </div>
            <div className="start-ship-equipment">
              {!slots ? <Skeleton /> : (
                <EquipmentRows groups={groups} items={items} values={values} readonly={readonly} onEquip={(into, macro, name) => onChanges(equip(values, into, macro.toLowerCase(), name))} />
              )}
              <div>
                <div className="start-slot-title">{t("Thrusters")}</div>
                <Button className="equipment-pick" disabled={readonly} title={values.thruster?.text || undefined} onClick={() => setPicking("thruster")}>
                  {values.thruster?.text && <GameIcon name={`upgrade_${values.thruster.text}`} size={24} fallbackGlyph={Glyph.Cube} />}
                  <span>{values.thruster?.display || values.thruster?.text || t("Empty")}</span>
                </Button>
              </div>
              {stray.length > 0 && !readonly && (
                <div className="start-stray">
                  <span className="form-warning">{t("This ship has no such slots:")}</span>
                  {stray.map((r) => (
                    <span key={r.key + r.id} className="chip chip-entity" title={r.id}>
                      <span>{r.macro.display || r.macro.text}</span>
                      <RemoveButton name={r.macro.display || r.macro.text} onClick={() => onChange(r.key, { text: "", rows: (values[r.key]?.rows ?? []).filter((x) => (x.slot ?? x.group)?.text !== r.id) })} />
                    </span>
                  ))}
                </div>
              )}
            </div>
          </div>
          <div>
            {has("ship_name") && <Plain p={p} field="ship_name" />}
            {["software", "supplies", "drones", "cargo"].filter(has).map((key) => (
              <div key={key} className={cx("form-row", !(readonly && ofLoadout(key)) && p.game(key) && !sameValue(value(key), p.game(key)) && "form-row-changed", p.dirty(key) && "form-row-dirty")} data-field={key}>
                <FieldLabel field={fieldOf(p, key)} />
                <div className="form-control">
                  <WareChips {...p} section={{ ...section, fields: [fieldOf(p, key)] }} value={(k) => (ofLoadout(key) ? values[k] : value(k)) ?? empty} readonly={readonly && ofLoadout(key)} />
                </div>
              </div>
            ))}
            {!readonly && <Plain p={p} field="crew_service" />}
            {!readonly && <Plain p={p} field="crew_marines" />}
            {has("people") && <Plain p={p} field="people" />}
            {has("crew_fill") && (value("people").text || value("crew_fill").text) && <Plain p={p} field="crew_fill" />}
          </div>
        </>
      )}
      {picking === "ship" && <EntityPicker kind="ship" onCancel={() => setPicking("")} onPick={(id, name, row) => void choose((row?.macro ?? id).toLowerCase(), name)} />}
      {picking === "thruster" && (
        <EntityPicker kind="engine" filter={(r) => thrusters.has((r.macro ?? r.id).toLowerCase())} onCancel={() => setPicking("")}
          onPick={(id, name, row) => {
            setPicking("");
            onChange("thruster", textValue((row?.macro ?? id).toLowerCase(), name));
          }} />
      )}
    </div>
  );
}

// --- lists of wares and sectors ---------------------------------------------------------------------------------------

const RemoveButton = ({ name, onClick }: { name: string; onClick: () => void }) => (
  <button type="button" aria-label={t("Remove %1", name)} onClick={onClick}><span className="ui-glyph">{glyph(Glyph.Cancel)}</span></button>
);

// each row a chip: the thing (first column) and, where the list has one, its amount
export function WareChips({ section, value, onChange, readonly }: WidgetProps & { readonly?: boolean }) {
  const field = section.fields[0];
  const [first, amount] = field.columns as [Field, Field | undefined];
  const [adding, setAdding] = useState(false);
  const rows = value(field.key).rows ?? [];
  const set = (next: Row[]) => onChange(field.key, { text: "", rows: next });
  const taken = new Set(rows.map((r) => r[first.key]?.text.toLowerCase()));
  // (a sector's id is a macro name as well: lower case, as the game's files have it)
  const textOf = (id: string, macro?: string) => (first.refByMacro ? (macro ?? id).toLowerCase() : first.ref === "sector" ? id.toLowerCase() : id);
  return (
    <div className="chips chips-large">
      {rows.map((r, i) => {
        const v = r[first.key] ?? empty, name = v.display || v.text;
        if (!v.text) return null;  // (a row the form cannot name stays as it is)
        const count = amount && r[amount.key]?.text;
        return (
          <span key={v.text + i} className="chip chip-entity" data-chip={v.text}>
            <RefName kind={first.ref!} value={v} />
            {amount && (readonly ? <span className="chip-count">{count && `\u00D7 ${showNumber(Number(count))}`}</span> : (
              <NumberField className="chip-amount" value={count ? Number(count) || 0 : null} placeholder={amount.fallback ?? "\u2013"} title={amount.help && t(amount.help)} min={amount.min} digits={0} step={1} ariaLabel={t("Amount of %1", name)}
                onCommit={(n) => set(rows.map((x, k) => (k === i ? { ...x, [amount.key]: textValue(numberText(n)) } : x)))} />
            ))}
            {!readonly && <RemoveButton name={name} onClick={() => set(rows.filter((_, k) => k !== i))} />}
          </span>
        );
      })}
      {!rows.length && readonly && <span className="empty-part">{t("none")}</span>}
      {!readonly && <Button variant="quiet" icon={Glyph.Add} onClick={() => setAdding(true)}>{t("Add")}</Button>}
      {adding && (
        <EntityPicker kind={first.ref!} filter={(r) => !taken.has(textOf(r.id, r.macro).toLowerCase())} onCancel={() => setAdding(false)} onPick={() => {}}
          onPickMany={(picked) => {
            setAdding(false);
            set([...rows, ...picked.map((r): Row => ({ [first.key]: textValue(textOf(r.id, r.macro), r.name), ...(amount ? { [amount.key]: textValue("1") } : {}) }))]);
          }} />
      )}
    </div>
  );
}

function ChipsWidget(p: WidgetProps) {
  const help = p.section.fields[0].help;
  return (
    <>
      {help && <p className="form-note start-note">{t(help)}</p>}
      <div className="start-chips"><WareChips {...p} /></div>
    </>
  );
}

// --- relations --------------------------------------------------------------------------------------------------------

function StartRelations({ section, value, game, onChange }: WidgetProps) {
  const field = section.fields[0];
  const [adding, setAdding] = useState(false);
  const rows = value(field.key).rows ?? [];
  const pair = (r: Row) => [r.faction?.text, r.otherfaction?.text].sort().join("|");
  const before = new Map((game(field.key)?.rows ?? []).map((r) => [pair(r), r]));
  const set = (next: Row[]) => onChange(field.key, { text: "", rows: next });
  const plain = (v: Value | undefined) => v?.display || v?.text || "";
  const ids = new Map<string, Set<string>>();  // (two factions are called "Criminals": their ids tell them apart)
  for (const v of rows.flatMap((r) => [r.faction, r.otherfaction])) if (v) ids.set(plain(v), (ids.get(plain(v)) ?? new Set()).add(v.text));
  const nameOf = (v: Value | undefined) => ((ids.get(plain(v))?.size ?? 0) > 1 ? `${plain(v)} (${v!.text})` : plain(v));
  // the player's own relations first and without naming the player; then those among the factions
  const sides = (r: Row) => (r.faction?.text === "player" ? [r.otherfaction] : r.otherfaction?.text === "player" ? [r.faction] : [r.faction, r.otherfaction]);
  const withPlayer = rows.filter((r) => sides(r).length === 1).map((r) => sides(r)[0]?.text ?? "");
  const sorted = [...rows].sort((a, b) => sides(a).length - sides(b).length || nameOf(sides(a)[0]).localeCompare(nameOf(sides(b)[0])));
  return (
    <div className="relations start-relations">
      <p className="form-note">{t(field.help ?? "")}</p>
      {sorted.map((r) => {
        const relation = Number(r.relation?.text) || 0, n = toPoints(relation);
        const who = sides(r), name = who.map(nameOf).join(" \u2013 ");
        const change = (to: number) => set(rows.map((x) => (x === r ? { ...x, relation: textValue(fromPoints(to)) } : x)));
        const old = before.get(pair(r));
        return (
          <div key={pair(r)} className={cx("relation", game(field.key) && (!old || !sameValue(old.relation, r.relation)) && "relation-changed")}>
            <EntityIcon kind="faction" id={who[0]?.text} />
            <span className="start-relation-name">
              {who.map((v, i) => <span key={i}>{i > 0 && " \u2013 "}<EntityLink title={v?.text} onClick={() => openDocument(entityDoc("faction", v?.text ?? ""))}>{nameOf(v)}</EntityLink></span>)}
            </span>
            <input type="range" min={-30} max={30} step={1} value={n} aria-label={t("Relation to %1", name)} className={n < 0 ? "relation-bad" : n > 0 ? "relation-good" : undefined} onChange={(e) => change(Number(e.target.value))} />
            <NumberField value={n} min={-30} max={30} digits={0} step={1} ariaLabel={t("Relation to %1", name)} onCommit={change} />
            <span className="relation-word">{t(standing(relation))}</span>
            <IconButton icon={Glyph.Cancel} label={t("Remove %1", name)} onClick={() => set(rows.filter((x) => x !== r))} />
          </div>
        );
      })}
      <Button variant="quiet" icon={Glyph.Add} onClick={() => setAdding(true)}>{t("Add relation")}</Button>
      {adding && (
        <EntityPicker kind="faction" exclude={["player", ...withPlayer]} onCancel={() => setAdding(false)}
          onPick={(id, name) => {
            setAdding(false);
            set([...rows, { faction: textValue(id, name), otherfaction: textValue("player"), relation: textValue("0") }]);
          }} />
      )}
    </div>
  );
}

const ownMap = (value: WidgetProps["value"]) => !!value("galaxy").text && value("galaxy").text.toLowerCase() !== mainGalaxy().toLowerCase();
// (the templates of the game's editor for own starts)
const isCustomEditor = (value: WidgetProps["value"]) => /\bcustomeditor\b/.test(value("tags").text);

export interface StartWidget {
  widget: ComponentType<WidgetProps>;
  narrow?: boolean;  // half the width although it holds rows
  hidden?: (value: WidgetProps["value"], game: WidgetProps["game"]) => boolean;
}

export const startWidgets: Record<string, StartWidget | undefined> = {
  startplayer: { widget: PlayerWidget },
  startfacts: { widget: FactsWidget, narrow: true, hidden: (value) => !(value("facts").rows ?? []).some(isFact) },
  lines: { widget: LinesWidget },
  startplace: { widget: PlaceWidget, narrow: true },
  startship: { widget: ShipWidget },
  warechips: { widget: ChipsWidget },
  startrelations: { widget: StartRelations },
  startmods: { widget: PlainFields, hidden: (value) => !value("ship").text },
  startships: { widget: PropertyShips, hidden: (value) => ownMap(value) },
  startstations: { widget: PropertyStations, hidden: (value) => ownMap(value) },
  startquotas: { widget: RowsWidget, narrow: true, hidden: (value) => ownMap(value) },
  startbudget: { widget: RowsWidget, hidden: (value) => !isCustomEditor(value) },
  startunlock: { widget: RowsWidget, hidden: (value, game) => !value("unlock").rows?.length && !game("unlock")?.rows?.length },
};
