// Choosing people of the game by name with a look at them, and groups the game picks from; both as chips on a form
import { lazy, Suspense, useDeferredValue, useMemo, useState } from "react";
import { characterDoc } from "../entities/drafts";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { openDocument } from "../shell/workbench";
import { Button, EntityLink, Picker, Skeleton } from "../ui";
import { characterHint, characterName, groupName, useCharacters, type Character, type Group } from "./model";
import "./characters.css";

const ModelView = lazy(() => import("../ModelView"));

export const PersonGlyph = () => <span className="ui-glyph character-glyph" aria-hidden="true">{glyph(Glyph.People)}</span>;

// (the arrow keys run through the list faster than models load)
function Look({ id }: { id: string }) {
  const name = useDeferredValue(id);
  return <div className="character-look"><Suspense fallback={<Skeleton />}><ModelView name={name} panel={false} /></Suspense></div>;
}

const kNone: string[] = [];

export function CharacterPicker({ title, current, filter, exclude = kNone, onPick, onPickMany, onCancel }: {
  title: string;
  current?: string;
  filter: (c: Character) => boolean;
  exclude?: string[];
  onPick?: (id: string) => void;
  onPickMany?: (ids: string[]) => void;
  onCancel: () => void;
}) {
  const { data, error } = useCharacters();
  const entries = useMemo(() => {
    const list = data?.characters.filter((c) => filter(c) && !exclude.includes(c.id));
    return list && list
      .map((c) => ({ key: c.id, label: characterName(c), hint: characterHint(c) + (c.player ? ", " + t("player") : ""), icon: <PersonGlyph /> }))
      .sort((a, b) => a.hint.localeCompare(b.hint) || a.label.localeCompare(b.label, undefined, { numeric: true }));
  }, [data, exclude]);  // eslint-disable-line react-hooks/exhaustive-deps
  return (
    <Picker title={title} placeholder={t("Search by name, race or gender")} entries={entries ?? null} error={error || undefined} current={current}
      multiple={!!onPickMany} onPick={(id) => onPick?.(id)} onPickMany={onPickMany} onCancel={onCancel} preview={(e) => <Look id={e.key} />} />
  );
}

export function GroupPicker({ exclude, onPickMany, onCancel }: { exclude: string[]; onPickMany: (ids: string[]) => void; onCancel: () => void }) {
  const { data, error } = useCharacters();
  // a group of groups ("Argon marines") only passes on: its men and women are what one joins
  const entries = data?.groups.filter((g) => g.members.length && !exclude.includes(g.id)).map((g) => ({
    key: g.id, label: groupName(g), hint: g.members.length === 1 ? t("1 look") : t("%1 looks", g.members.length), icon: <PersonGlyph />,
  })).sort((a, b) => a.label.localeCompare(b.label));
  return (
    <Picker title={t("Join groups")} placeholder={t("Search by faction or job")} entries={entries ?? null} error={error || undefined} multiple
      hint={t("Whenever the game needs someone of a group, it picks one of its looks at random.")}
      onPick={() => {}} onPickMany={onPickMany} onCancel={onCancel} />
  );
}

const Remove = ({ onClick }: { onClick: () => void }) => (
  <button type="button" aria-label={t("Remove")} title={t("Remove")} onClick={onClick}><span className="ui-glyph">{glyph(Glyph.Cancel)}</span></button>
);

export function CharacterChips({ ids, onChange, filter }: { ids: string[]; onChange: (ids: string[]) => void; filter: (c: Character) => boolean }) {
  const { data } = useCharacters();
  const [picking, setPicking] = useState(false);
  return (
    <div className="chips chips-large">
      {ids.map((id) => {
        const c = data?.characters.find((x) => x.id === id);
        return (
          <span key={id} className="chip chip-entity" title={id} data-replaced={id}>
            <PersonGlyph />
            <EntityLink onClick={() => openDocument(characterDoc(id))}>{c ? `${characterName(c)} (${characterHint(c)})` : id}</EntityLink>
            <Remove onClick={() => onChange(ids.filter((x) => x !== id))} />
          </span>
        );
      })}
      <Button icon={Glyph.Add} onClick={() => setPicking(true)}>{t("Choose NPCs")}</Button>
      {picking && (
        <CharacterPicker title={t("Who should look like this?")} filter={filter} exclude={ids} onCancel={() => setPicking(false)}
          onPickMany={(more) => {
            onChange([...ids, ...more]);
            setPicking(false);
          }} />
      )}
    </div>
  );
}

export function GroupChips({ ids, onChange, inherited = [] }: { ids: string[]; onChange: (ids: string[]) => void; inherited?: Group[] }) {
  const { data } = useCharacters();
  const [picking, setPicking] = useState(false);
  return (
    <>
      <div className="chips chips-large">
        {ids.map((id) => (
          <span key={id} className="chip chip-entity" title={id} data-group={id}>
            <PersonGlyph />
            <span>{groupName(data?.groups.find((g) => g.id === id), id)}</span>
            <Remove onClick={() => onChange(ids.filter((x) => x !== id))} />
          </span>
        ))}
        <Button icon={Glyph.Add} onClick={() => setPicking(true)}>{t("Join groups")}</Button>
      </div>
      {inherited.length > 0 && <p className="form-note">{t("These pass it on to: %1", inherited.map((g) => groupName(g)).join(", "))}</p>}
      {picking && (
        <GroupPicker exclude={ids} onCancel={() => setPicking(false)}
          onPickMany={(more) => {
            onChange([...ids, ...more]);
            setPicking(false);
          }} />
      )}
    </>
  );
}
