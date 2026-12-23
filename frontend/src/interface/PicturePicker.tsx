// Choosing one of the game's pictures by its look
import { GameIcon } from "../GameIcon";
import { t } from "../i18n";
import { Picker } from "../ui";
import { useAnswer, type Picture } from "./model";

export function PicturePicker({ current, onPick, onCancel }: { current?: string; onPick: (name: string) => void; onCancel: () => void }) {
  const { data, error } = useAnswer<Picture[]>("ui.pictures");
  return (
    <Picker title={t("Choose a picture")} placeholder={t("Search by name")} current={current} error={error || undefined}
      entries={data && data.map((p) => ({ key: p.name, label: p.name, hint: `${p.width} \u00D7 ${p.height}`, icon: <GameIcon name={p.name} size={20} /> }))}
      preview={(e) => <GameIcon name={e.key} size={160} />} onPick={onPick} onCancel={onCancel} />
  );
}
