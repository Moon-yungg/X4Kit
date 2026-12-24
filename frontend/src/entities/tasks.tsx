// The settings of a ship's task (jobs): what the AI script of the task declares (host entity.orders), with its readable
// names and a control by type. A value the script would work out itself stays text.
import { useEffect, useState } from "react";
import { request } from "../bridge";
import { gameLanguage, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { Button, cx, IconButton, NumberField, Picker, SelectField, Switch, TextField } from "../ui";
import { FieldControl, FieldRow, numberText } from "./fields";
import { kindById, sameValue, textValue, type Field, type Row } from "./model";
import { addable, controlOf, factionsText, factionText, labelOf, sentence, startValue, taskChoices, type Order, type Setting } from "./taskSettings";
import { splitTags } from "./tags";
import type { WidgetProps } from "./widgets";

let known: { generation: number; promise: Promise<Record<string, Order>> } | null = null;
function useOrders(): Record<string, Order> | null {
  const generation = useGeneration();
  const [orders, setOrders] = useState<Record<string, Order> | null>(null);
  useEffect(() => {
    let live = true;
    if (known?.generation !== generation) known = { generation, promise: request<Record<string, Order>>("entity.orders", { lang: gameLanguage() }) };
    known.promise.then((o) => live && setOrders(o), () => live && setOrders({}));
    return () => {
      live = false;
    };
  }, [generation]);
  return orders;
}

// (the page's own controls for a faction and for several)
const factionField = (label: string, type: "ref" | "tags"): Field => ({ key: "faction", path: "", label, type, ref: "faction" });

function Control({ setting, value, label, onChange }: { setting: Setting | undefined; value: string; label: string; onChange: (value: string) => void }) {
  const c = controlOf(setting, value);
  switch (c.kind) {
    case "switch":
      return <Switch label={value === "true" ? t("Yes") : t("No")} checked={value === "true"} onChange={(on) => onChange(String(on))} />;
    case "number":
      return (
        <>
          {/* (the script's most is only where the slider in the player's own menu ends: the game's jobs go beyond it) */}
          <NumberField value={c.number} min={setting?.min} digits={c.whole ? 0 : undefined} step={c.whole ? 1 : undefined} ariaLabel={label} onCommit={(n) => onChange(numberText(n) + c.unit)} />
          {c.unit && <span className="form-unit">{t(c.unit)}</span>}
        </>
      );
    case "choice":
      return <SelectField ariaLabel={label} value={value} options={c.choices.map((x) => ({ value: x.value, label: t(x.label) }))} onChange={onChange} />;
    case "faction":
      return <FieldControl field={factionField(label, "ref")} value={textValue(c.id)} onChange={(v) => v.text && onChange(factionText(v.text))} />;
    case "factions":
      return <FieldControl field={factionField(label, "tags")} value={textValue(c.ids.join(" "))} onChange={(v) => onChange(factionsText(splitTags(v.text)))} />;
    default:
      return <TextField ariaLabel={label} value={value} onCommit={(v) => (v.trim() ? onChange(v.trim()) : undefined)} />;
  }
}

export function TaskSettings({ section, value, game, dirty, onChange }: WidgetProps) {
  const field = section.fields[0];
  const orders = useOrders();
  // (from the kind: a section leaves out the fields its entity has nothing in, and 70 of the game's jobs have no task)
  const task = kindById("job")?.sections.flatMap((s) => s.fields).find((f) => f.key === "order");
  const [adding, setAdding] = useState(false);
  const rows = value(field.key).rows ?? [];
  const before = new Map((game(field.key)?.rows ?? []).map((r) => [r.name.text, r]));
  const order = orders?.[value("order").text];
  const set = (next: Row[]) => onChange(field.key, { text: "", rows: next });
  const settings = new Map((order?.settings ?? []).map((s) => [s.name, s]));
  const free = order ? addable(order).filter((s) => !rows.some((r) => r.name.text === s.name)) : [];
  return (
    <div className="task-settings">
      {/* (a task of a script that is not loaded stays as it is and is shown by its id) */}
      {task && <FieldRow own field={{ ...task, choices: taskChoices(task.choices ?? [], orders ?? {}) }} value={value("order")} game={game("order")} dirty={dirty("order")} onChange={(v) => onChange("order", v)} />}
      {rows.map((r, i) => {
        const s = settings.get(r.name.text), label = t(labelOf(r.name.text, s)), old = before.get(r.name.text);
        const change = (text: string) => set(rows.map((x, k) => (k === i ? { ...x, value: textValue(text) } : x)));
        return (
          <div key={r.name.text + i} className={cx("form-row", game(field.key) && (!old || !sameValue(old.value, r.value)) && "form-row-changed")} data-setting={r.name.text}>
            <span className="form-label task-label" title={[s?.comment, r.name.text].filter(Boolean).join("\n")}>
              {label}
              {s?.comment && <span className="ui-glyph form-help" aria-hidden="true">{glyph(Glyph.Info)}</span>}
            </span>
            <div className="form-control">
              <Control setting={s} value={r.value?.text ?? ""} label={label} onChange={change} />
              {order && !s && <span className="form-warning">{t("This task has no such setting.")}</span>}
              {old && !sameValue(old.value, r.value) && <IconButton icon={Glyph.Reset} label={t("Back to the game's value: %1", old.value.text)} onClick={() => change(old.value.text)} />}
              <IconButton icon={Glyph.Cancel} label={t("Remove %1", label)} onClick={() => set(rows.filter((_, k) => k !== i))} />
            </div>
          </div>
        );
      })}
      {!rows.length && <p className="form-note start-note">{t("The task runs with its own defaults.")}</p>}
      {free.length > 0 && <Button variant="quiet" icon={Glyph.Add} onClick={() => setAdding(true)}>{t("Add setting")}</Button>}
      {adding && (
        <Picker
          title={t("Choose: %1", t("Setting"))}
          placeholder={t("Search by name")}
          entries={free.map((s) => ({ key: s.name, label: t(labelOf(s.name, s)), hint: sentence(s) || s.name }))}
          onPick={(name) => {
            setAdding(false);
            set([...rows, { name: textValue(name), value: textValue(startValue(settings.get(name)!)) }]);
          }}
          onCancel={() => setAdding(false)}
        />
      )}
    </div>
  );
}
