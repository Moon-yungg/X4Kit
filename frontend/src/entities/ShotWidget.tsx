// What a gun fires: the values of its projectile's own file, which other guns may share
import { openDocument } from "../shell/workbench";
import { t } from "../i18n";
import { EntityLink } from "../ui";
import { entityDoc } from "./drafts";
import type { Value } from "./model";
import { PlainFields, type WidgetProps } from "./widgets";

// left out: what the file does not have, except the damage people like to add to a bullet
export const shotFieldShown = (key: string, value: (key: string) => Value | undefined, game: (key: string) => Value | undefined) =>
  !!value(key)?.text || !!game(key)?.text || ((key === "shot_shield" || key === "shot_hull") && (!!value("shot_damage")?.text || !!game("shot_damage")?.text));

// a bullet has other values than a missile: only those of its own sort can be added
export const sameSort = (key: string, shown: string[]) => shown.some((k) => k.split("_")[0] === key.split("_")[0]);

export function SameShot({ kind, others }: { kind: string; others: { id: string; name: string }[] }) {
  if (!others.length) return null;
  return (
    <p className="form-note" data-same-shot>
      {t("These fire the same projectile and change with it:")}{" "}
      {others.map((o, i) => <span key={o.id}>{i > 0 && ", "}<EntityLink title={o.id} onClick={() => openDocument(entityDoc(kind, o.id))}>{o.name}</EntityLink></span>)}
    </p>
  );
}

export function ShotWidget(props: WidgetProps) {
  return <><PlainFields {...props} /><SameShot kind="weapon" others={props.sameShot ?? []} /></>;
}
