// Choosing another entity by its readable name (a ware for a recipe, a faction for a relation)
import { lazy, Suspense, useContext, useEffect, useRef, useState, type ReactNode } from "react";
import { t } from "../i18n";
import { fail } from "../shell/documents";
import { pinDocument, useWorkbench, workbench } from "../shell/workbench";
import { Picker } from "../ui";
import { EntityIcon } from "./EntityIcon";
import { Effect } from "./EffectView";
import { Film } from "./FilmPlayer";
import { MusicPreview } from "./MusicPlayer";
import { beginMaking, currentMaking, dropMaking, enteredMaking, useMaking } from "./making";
import { kindById, useEntities, useSummary, type Summary } from "./model";
import { OwnFilm, OwnMusic, OwnPicture, pictureKinds } from "./OwnThings";
import { EntityPlace } from "./Translations";

const NewThing = lazy(() => import("./NewThing"));

export function EntityPicker({ kind, current, exclude = [], filter, size, title, forField, own, onPick, onPickMany, onCancel }: {
  kind: string;
  current?: string;
  exclude?: string[];
  filter?: (row: Summary) => boolean;
  size?: number;  // of the pictures beside the list, for kinds chosen by their looks
  title?: string;  // what is chosen, when it is not the thing itself
  forField?: string;  // the label of the form's field this is for: with it, a new one can be made for it on the way
  own?: { label: string; form: ReactNode };  // something of one's own that is no entry of the list, a free colour
  onPick: (id: string, name: string, row: Summary | undefined) => void;
  onPickMany?: (rows: Summary[]) => void;  // several at once
  onCancel: () => void;
}) {
  const { rows, error } = useEntities(kind);
  const [mode, setMode] = useState<"" | "own" | "new">("");
  const [like, setLike] = useState<{ id: string; name: string }>();
  const place = useContext(EntityPlace), home = useSummary(forField ? place?.kind : undefined, place?.id);
  const sort = kindById(kind);
  const small = !!own || (!!forField && (kind in pictureKinds || kind === "music" || kind === "film"));
  const large = !small && !!forField && !!place && !!sort && !sort.lookup && !sort.noCopy && !sort.only;

  // Something larger is made on a page of its own. Meanwhile this picker stays, unseen from other tabs: what was made goes
  // into the form as it is by then, and who comes back early finds the choice as they left it
  const { active } = useWorkbench();
  const [from] = useState(() => workbench().active);
  const making = useMaking(), waits = useRef(false);
  const made = waits.current && making && !making.entered ? making.made : "";
  const row = made ? rows?.find((r) => r.id === made) : undefined;
  useEffect(() => {
    if (!row) return;
    waits.current = false;
    if (exclude.includes(row.id) || (filter && !filter(row))) {
      dropMaking();
      fail(new Error(t("%1 is in your mod now, but it does not fit here.", row.name)));
      return;
    }
    enteredMaking();
    if (onPickMany) onPickMany([row]);
    else onPick(row.id, row.name, row);
  }, [row]);  // eslint-disable-line react-hooks/exhaustive-deps
  useEffect(() => () => void (waits.current && currentMaking() && !currentMaking()!.entered && dropMaking()), []);
  const makeNew = (highlighted: string | undefined) => {
    const r = rows?.find((x) => x.id === highlighted);
    setLike(r && { id: r.id, name: r.name });
    pinDocument(from);
    beginMaking(kind, from, home?.name ?? place!.id, forField!);
    waits.current = true;
    setMode("new");
  };
  if (mode === "new")
    return (
      <Suspense fallback={null}>
        <NewThing kind={kind} like={like} onClose={() => {
          setMode("");
          const m = currentMaking();
          if (m && !m.made && !m.at) dropMaking();
        }} />
      </Suspense>
    );
  if (made || (waits.current && making && active !== from)) return null;
  const taken = (id: string, name: string) => onPick(id, name, undefined);
  // (names given twice, as the custom starts' characters: the id tells them apart)
  const twice = new Set<string>(), seen = new Set<string>();
  for (const r of rows ?? []) (seen.has(r.name) ? twice : seen).add(r.name);
  const entries = rows && rows.filter((r) => !exclude.includes(r.id) && (!filter || filter(r))).map((r) => ({
    key: r.id, label: r.name, icon: <EntityIcon kind={kind} icon={r.icon} />, picture: r.icon,
    hint: r.groupName ? t(r.groupName) + (twice.has(r.name) ? " \u00B7 " + r.id : "") : r.id,
  }));
  return (
    <Picker
      title={t("Choose: %1", title ?? t(kindById(kind)?.label ?? kind))}
      placeholder={t("Search by name")}
      entries={entries}
      error={error || undefined}
      current={current}
      preview={kind === "music" || kind === "sound" || kind === "voicesequence" ? (e) => <MusicPreview kind={kind} id={e.key} /> : kind === "film" ? (e) => <Film id={e.key} /> : kind === "shoteffect" || kind === "effect" ? (e) => <Effect id={e.key} /> : size ? (e) => <EntityIcon kind={kind} icon={e.picture} size={size} /> : undefined}
      action={small ? { label: own?.label ?? (kind === "music" ? t("Own music\u2026") : kind === "film" ? t("Own film\u2026") : t("Own picture\u2026")), on: mode === "own", onClick: () => setMode(mode ? "" : "own") }
        : large ? { label: t("New\u2026"), onClick: makeNew } : undefined}
      aside={mode !== "own" ? undefined : own ? own.form : kind === "music" ? <OwnMusic taken={rows ?? []} onMade={taken} /> : kind === "film" ? <OwnFilm taken={rows ?? []} onMade={taken} />
        : <OwnPicture prefix={pictureKinds[kind]} like={current && rows?.some((r) => r.id === current) ? current : rows?.[0]?.id} taken={rows ?? []} onMade={taken} />}
      multiple={!!onPickMany}
      onPickMany={(keys) => onPickMany?.((rows ?? []).filter((r) => keys.includes(r.id)))}
      onPick={(key) => {
        const row = rows?.find((r) => r.id === key);
        onPick(key, row?.name ?? key, row);
      }}
      onCancel={onCancel}
    />
  );
}
