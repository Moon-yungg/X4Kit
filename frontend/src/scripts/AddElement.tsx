// Choosing what to add at a place of a script: everything the game's schema allows there, the common first, in words
// where X4Kit has some, else with the schema's own explanation; then its values
import { useVirtualizer } from "@tanstack/react-virtual";
import { useEffect, useMemo, useRef, useState } from "react";
import { t } from "../i18n";
import { fail } from "../shell/documents";
import { Button, cx, Dialog, SearchField, Skeleton } from "../ui";
import { AttributeForm } from "./Attributes";
import { lacking, elementCounts, elementName, useDescribed } from "./model";
import { folded } from "../folded";

const rowHeight = 44;
export function ElementChooser({ names, only, chosen, onChoose }: { names: string[]; only?: (name: string) => boolean; chosen: string; onChoose: (name: string) => void }) {
  const help = useDescribed(names);
  const [counts, setCounts] = useState<Record<string, number>>({});
  const [query, setQuery] = useState("");
  const box = useRef<HTMLDivElement>(null);
  useEffect(() => {
    let live = true;
    void elementCounts(names).then((c) => live && setCounts(c));
    return () => {
      live = false;
    };
  }, [names[0]]);  // eslint-disable-line react-hooks/exhaustive-deps
  const rows = useMemo(() => {
    const words = folded(query).split(/\s+/).filter(Boolean);
    // (words of the name before words of the explanation, then what the game uses most)
    const score = (c: { name: string; label: string; help: string }) => {
      const title = folded(`${elementName(c)} ${c.name}`);
      return words.every((w) => title.includes(w)) ? 2 : words.every((w) => `${title} ${folded(c.help)}`.includes(w)) ? 1 : 0;
    };
    return (help?.children ?? []).filter((c) => !only || only(c.name)).map((c) => ({ c, s: score(c) })).filter((x) => x.s)
      .sort((a, b) => b.s - a.s || (counts[b.c.name] ?? 0) - (counts[a.c.name] ?? 0)).map((x) => x.c);
  }, [help, counts, query, only]);
  const virtual = useVirtualizer({ count: rows.length, getScrollElement: () => box.current, estimateSize: () => rowHeight, overscan: 8 });
  return (
    <div className="script-chooser">
      <SearchField value={query} onChange={setQuery} placeholder={t("What should happen?")} autoFocus list={box} />
      {!help ? <Skeleton /> : (
        <div ref={box} className="script-choices" role="listbox" aria-label={t("What can stand here")} tabIndex={0}
          onKeyDown={(e) => {
            const step = e.key === "ArrowDown" ? 1 : e.key === "ArrowUp" ? -1 : 0;
            if (!step) return;
            e.preventDefault();
            const next = Math.max(0, Math.min(rows.length - 1, rows.findIndex((r) => r.name === chosen) + step));
            if (rows[next]) onChoose(rows[next].name);
            virtual.scrollToIndex(next);
          }}>
          <div style={{ height: virtual.getTotalSize(), position: "relative" }}>
            {virtual.getVirtualItems().map((v) => {
              const c = rows[v.index];
              return (
                <div key={c.name} role="option" aria-selected={c.name === chosen} data-element={c.name} title={c.help} className={cx("script-choice", c.name === chosen && "script-choice-active")}
                  style={{ transform: `translateY(${v.start}px)`, height: v.size }} onClick={() => onChoose(c.name)}>
                  <span>{elementName(c)}{elementName(c) !== c.name.replace(/_/g, " ") && <span className="nav-id">{c.name}</span>}</span>
                  <span className="script-choice-help">{c.help}</span>
                </div>
              );
            })}
          </div>
          {!rows.length && <p className="form-note">{t("Nothing found")}</p>}
        </div>
      )}
    </div>
  );
}

export function AddDialog({ title, names, script, only, fixed = "", onAdd, onClose }: {
  title: string;
  names: string[];  // the elements from the root to where it goes
  only?: (name: string) => boolean;
  fixed?: string;  // this element: nothing to choose
  script: string;
  onAdd: (name: string, values: Record<string, string>) => Promise<void>;
  onClose: () => void;
}) {
  const [chosen, setChosen] = useState(fixed);
  const [values, setValues] = useState<Record<string, string>>({});
  const [busy, setBusy] = useState(false);
  const help = useDescribed(chosen ? [...names, chosen] : null);
  const add = () => {
    const missing = help && lacking(help, values);
    if (missing) return fail(new Error(`${chosen}: ${missing}`));
    setBusy(true);
    onAdd(chosen, values).then(onClose, (e: Error) => {
      setBusy(false);
      fail(e);
    });
  };
  return (
    <Dialog title={title} size="wide" className="script-add" onClose={busy ? null : onClose} closeOnBackdrop={false}
      footer={<><Button disabled={busy} onClick={onClose}>{t("Cancel")}</Button><Button variant="primary" disabled={busy || !help} onClick={add}>{t("Add")}</Button></>}>
      <div className={cx("script-add-body", fixed && "script-add-fixed")}>
        {!fixed && <ElementChooser names={names} only={only} chosen={chosen} onChoose={(name) => {
          if (name !== chosen) setValues({});
          setChosen(name);
        }} />}
        <div className="script-add-form">
          {!chosen ? <p className="form-note">{t("Choose on the left what to add.")}</p> : !help ? <Skeleton /> : (
            <>
              <p className="script-add-help">{help.help}</p>
              <AttributeForm key={chosen} help={help} values={values} script={script} onChange={(name, value) => setValues((v) => {
                const { [name]: _, ...rest } = v;
                return value === null ? rest : { ...rest, [name]: value };
              })} />
            </>
          )}
        </div>
      </div>
    </Dialog>
  );
}
