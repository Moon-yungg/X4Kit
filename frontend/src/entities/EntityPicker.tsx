// Choosing another entity by its readable name (a ware for a recipe, a faction for a relation)
import { t } from "../i18n";
import { Picker } from "../ui";
import { EntityIcon } from "./EntityIcon";
import { Film } from "./FilmPlayer";
import { MusicPreview } from "./MusicPlayer";
import { kindById, useEntities, type Summary } from "./model";

export function EntityPicker({ kind, current, exclude = [], filter, size, title, onPick, onPickMany, onCancel }: {
  kind: string;
  current?: string;
  exclude?: string[];
  filter?: (row: Summary) => boolean;
  size?: number;  // of the pictures beside the list, for kinds chosen by their looks
  title?: string;  // what is chosen, when it is not the thing itself
  onPick: (id: string, name: string, row: Summary | undefined) => void;
  onPickMany?: (rows: Summary[]) => void;  // several at once
  onCancel: () => void;
}) {
  const { rows, error } = useEntities(kind);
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
      preview={kind === "music" || kind === "voicesequence" ? (e) => <MusicPreview kind={kind} id={e.key} /> : kind === "film" ? (e) => <Film id={e.key} /> : size ? (e) => <EntityIcon kind={kind} icon={e.picture} size={size} /> : undefined}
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
