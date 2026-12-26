// Models of one's own bring collision shapes, and X4 9.00 reads another layout of them than 8.00 (docs/formats/jcs.md): the
// game crashes on the wrong one. Said where the mod is shown, and put right with one click
import { useEffect, useState } from "react";
import { useGame, useGeneration } from "../game";
import { t } from "../i18n";
import { convertShapes, projectShapes, type Shapes } from "../project";
import { Banner, Button, cx, toast } from "../ui";
import { fail } from "./documents";
import { askQuestion } from "./questions";
import { untilReloaded, useWorking } from "./reload";

const kShapes = "shapes";
export const versionName = (game: number) => `${Math.floor(game / 100)}.${String(game % 100).padStart(2, "0")}`;
const otherOf = (s: Shapes) => (s.game >= 900 ? "8.00" : "9.00");

export function useShapes(): Shapes | null {
  const folder = useGame().project?.folder;
  const generation = useGeneration();
  const [shapes, setShapes] = useState<Shapes | null>(null);
  useEffect(() => {
    setShapes(null);
    if (!folder || !generation) return;
    let live = true;
    projectShapes().then((s) => live && setShapes(s), () => {});
    return () => {
      live = false;
    };
  }, [folder, generation]);
  return shapes;
}

export function ShapesNote({ shapes, className }: { shapes: Shapes | null; className?: string }) {
  const working = useWorking(kShapes);
  if (!shapes?.other) return null;
  const convert = () =>
    untilReloaded(kShapes, convertShapes).then(() => toast(t("Converted. The mod now fits X4 %1.", versionName(shapes.game)), { severity: "success" }), fail);
  return (
    <Banner severity="danger" className={cx("shapes-note", className)}>
      {t("The models of this mod were made for X4 %1. X4 %2 crashes when it loads them.", otherOf(shapes), versionName(shapes.game))}
      {!shapes.packed && <Button variant="primary" disabled={working} onClick={() => void convert()}>{t("Convert to X4 %1", versionName(shapes.game))}</Button>}
    </Banner>
  );
}

// Which X4 a build is for: asked only when it makes a difference. undefined: it makes none; null: cancelled
export async function askVersion(): Promise<number | undefined | null> {
  const { count, game } = await projectShapes();
  if (!count) return undefined;
  const mine = game >= 900 ? 900 : 800;
  const chosen = await askQuestion({
    title: t("For which version of X4?"),
    text: t("Your mod brings its own models. X4 9.00 stores their collision shapes differently from 8.00, and each version crashes on those of the other. Your mod itself stays as it is; for both versions, build it twice."),
    choices: [mine, 1700 - mine].map((v) => ({ id: String(v), label: v === mine ? t("X4 %1 (installed)", versionName(v)) : t("X4 %1", versionName(v)), ...(v === mine ? { variant: "primary" as const } : {}) })),
  });
  return chosen ? Number(chosen) : null;
}
