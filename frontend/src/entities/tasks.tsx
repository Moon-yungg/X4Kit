// The settings of a ship's task (jobs): what the AI script of the task declares (host entity.orders), with its readable
// names and a control by type. A value the script would work out itself stays text.
import { useEffect, useState } from "react";
import { request } from "../bridge";
import { gameLanguage, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { Button, cx, IconButton, NumberField, Picker, SelectField, Switch, TextField } from "../ui";
import { numberText } from "./fields";
import { sameValue, textValue, type Row } from "./model";
import { addable, controlOf, labelOf, sentence, startValue, type Order, type Setting } from "./taskSettings";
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

function Control({ setting, value, label, onChange }: { setting: Setting | undefined; value: string; label: string; onChange: (value: string) => void }) {
  const c = controlOf(setting, value);
  switch (c.kind) {
    case "switch":
      return <Switch label={value === "true" ? t("Yes") : t("No")} checked={value === "true"} onChange={(on) => onChange(String(on))} />;
    case "number":
      return (
        <>
          <NumberField value={c.number} min={setting?.min} max={setting?.max} digits={c.whole ? 0 : undefined} step={c.whole ? 1 : undefined} ariaLabel={label} onCommit={(n) => onChange(numberText(n) + c.unit)} />
          {c.unit && <span className="form-unit">{t(c.unit)}</span>}
        </>
      );
    case "choice":
      return <SelectField ariaLabel={label} value={value} options={c.choices.map((x) => ({ value: x.value, label: t(x.label) }))} onChange={onChange} />;
    default:
      return <TextField ariaLabel={label} value={value} onCommit={(v) => (v.trim() ? onChange(v.trim()) : undefined)} />;
  }
}

export function TaskSettings({ section, value, game, onChange }: WidgetProps) {
  const field = section.fields[0];
  const orders = useOrders();
  const [adding, setAdding] = useState(false);
  const rows = value(field.key).rows ?? [];
  const before = new Map((game(field.key)?.rows ?? []).map((r) => [r.name.text, r]));
  const order = orders?.[value("order").text];
  const set = (next: Row[]) => onChange(field.key, { text: "", rows: next });
  const settings = new Map((order?.settings ?? []).map((s) => [s.name, s]));
  const free = order ? addable(order).filter((s) => !rows.some((r) => r.name.text === s.name)) : [];
  return (
    <div className="task-settings">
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
