// The parts of an NPC: seen on the whole person, exchanged for parts other NPCs of the game wear. Each offer says
// whether the game itself wears it with this head or body (host character.offers)
import { lazy, Suspense, useDeferredValue, useEffect, useMemo, useState } from "react";
import { useGame } from "../game";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { Button, cx, IconButton, Picker, Skeleton } from "../ui";
import { PersonGlyph } from "./CharacterPickers";
import { addChoice, choices, foreignMods, freeSlot, isNothing, isProp, kindName, kindOf, partModel, partName, removePart, shownRefs, slotKinds, swapPart, useOffers, type Look, type Offer } from "./parts";
import "./characters.css";

const GlbView = lazy(() => import("./GlbView"));

export function LookView({ refs }: { refs: string[] }) {
  const [state, setState] = useState<{ data: string[]; error: string } | null>(null);
  const key = refs.join("|");
  useEffect(() => {
    let live = true;
    Promise.all(refs.filter((r) => !isNothing(r)).map(partModel)).then(
      (data) => live && setState({ data, error: "" }),
      (e: Error) => live && setState({ data: [], error: e.message }),
    );
    return () => {
      live = false;
    };
  }, [key]);  // eslint-disable-line react-hooks/exhaustive-deps
  if (!state) return <Skeleton />;
  if (state.error) return <p className="form-warning">{state.error}</p>;
  return <Suspense fallback={<Skeleton />}><GlbView data={state.data} /></Suspense>;
}

function PartPicker({ id, look, shown, kinds, slot, title, onPick, onCancel }: {
  id: string;
  look: Look;
  shown: Record<string, string>;
  kinds: string[] | null;  // null: something to wear besides
  slot: string | null;
  title: string;
  onPick: (o: Offer) => void;
  onCancel: () => void;
}) {
  const offers = useOffers(id, look, true);
  const worn = useMemo(() => new Set(look.flatMap((s) => s.parts.map((p) => p.ref.toLowerCase()))), [look]);
  // one head of hair, one beard, one pair of glasses: gear there may be more of
  const has = useMemo(() => new Set(look.flatMap(slotKinds).filter((k) => k !== "gear")), [look]);
  const entries = useMemo(() => offers && offers
    .filter((o) => (kinds ? kinds.includes(o.kind) : isProp(o.slot) && !has.has(o.kind)) && !worn.has(o.ref.toLowerCase()))
    .map((o) => ({
      key: o.ref, icon: <PersonGlyph />, label: kinds ? partName(o.ref, o.kind) : `${kindName(o.kind)}: ${partName(o.ref, o.kind)}`,
      hint: o.proof === "together" ? t("fits: the game wears it like this") : o.proof === "alike" ? t("untested together") : t("untested, from others: %1", o.race),
    })), [offers, kinds, worn, has]);
  const rest = shownRefs(look.filter((s) => s.slot !== slot), shown);
  return (
    <Picker title={title} placeholder={t("Search")} entries={entries} onCancel={onCancel} onPick={(ref) => onPick(offers!.find((o) => o.ref === ref)!)}
      hint={t("Only parts made for the same skeleton. Untested ones may cut through each other: look at them from all sides.")}
      preview={(e) => <Tried refs={[...rest, e.key]} />} />
  );
}
// (the arrow keys run through the list faster than models load)
function Tried({ refs }: { refs: string[] }) {
  const key = useDeferredValue(refs.join("|"));
  return <div className="character-look"><LookView refs={key.split("|")} /></div>;
}

export function PartsEditor({ id, look, shown, onShow, onChange }: {
  id: string;  // whose fellows give the offers
  look: Look;
  shown: Record<string, string>;
  onShow: (slot: string, ref: string) => void;
  onChange?: (look: Look) => void;
}) {
  const [picking, setPicking] = useState<{ slot: number; part: string } | { slot: number } | "new" | null>(null);
  const at = picking && picking !== "new" ? look[picking.slot] : null;
  const visible = shownRefs(look, shown);
  const foreign = foreignMods(look, useGame().project?.id);
  const take = (o: Offer) => {
    if (!onChange || !picking) return;
    let slot = o.slot;
    if (picking === "new") {
      const free = freeSlot(look, o.slot);
      if (!free) return setPicking(null);
      slot = free;
      onChange([...look, { slot, parts: [{ ref: o.ref, weight: 0 }] }]);
    } else {
      slot = look[picking.slot].slot;
      onChange("part" in picking ? swapPart(look, picking.slot, picking.part, o.ref) : addChoice(look, picking.slot, o.ref));
    }
    onShow(slot, o.ref);
    setPicking(null);
  };
  return (
    <div className="character-parts">
      {onChange && foreign.length > 0 && <p className="form-warning">{t("Some of these parts belong to another mod (%1). Kept in your mod, they need it, too.", foreign.join(", "))}</p>}
      {look.map((s, i) => {
        const all = s.parts.reduce((a, p) => a + p.weight, 0), list = choices(s.parts), solid = list.filter((p) => !isNothing(p.ref)).length;
        return (
          <div key={s.slot} className="character-slot" data-slot={s.slot}>
            <div className="character-slot-name">{slotKinds(s).map(kindName).join(", ")}{list.length > 1 && <span className="nav-id">{t("the game picks one")}</span>}</div>
            {list.map((p) => (
              <div key={p.ref} className={cx("character-choice", visible[i] === p.ref && "character-choice-active")}>
                <button type="button" className="character-choice-name" title={p.ref} aria-pressed={visible[i] === p.ref} onClick={() => onShow(s.slot, p.ref)}>{partName(p.ref, kindOf(s.slot, p.ref))}</button>
                {list.length > 1 && all > 0 && <span className="form-note">{t("%1 %", Math.round((100 * p.weight) / all))}</span>}
                {onChange && (!isNothing(p.ref) || (isProp(s.slot) && !solid)) && <IconButton icon={Glyph.ArrowSwap} label={t("Exchange %1", partName(p.ref))} onClick={() => setPicking({ slot: i, part: p.ref })} />}
                {onChange && (solid > 1 || isProp(s.slot) || isNothing(p.ref)) && <IconButton icon={Glyph.Cancel} label={t("Remove %1", partName(p.ref))} onClick={() => onChange(removePart(look, i, p.ref))} />}
              </div>
            ))}
            {onChange && <Button variant="quiet" icon={Glyph.Add} onClick={() => setPicking({ slot: i })}>{t("One more to choose from")}</Button>}
          </div>
        );
      })}
      {onChange && <Button icon={Glyph.Add} disabled={!freeSlot(look, "props")} onClick={() => setPicking("new")}>{t("Something else to wear")}</Button>}
      {picking && onChange && (
        <PartPicker id={id} look={look} shown={shown} onPick={take} onCancel={() => setPicking(null)} slot={at?.slot ?? null}
          kinds={at ? ("part" in (picking as object) ? (isNothing((picking as { part: string }).part) ? null : [kindOf(at.slot, (picking as { part: string }).part)]) : slotKinds(at)) : null}
          title={!at ? t("What else to wear?") : "part" in (picking as object) ? t("What instead?") : t("What may it be, too?")} />
      )}
    </div>
  );
}
