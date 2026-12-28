import { useEffect, useRef, useState } from "react";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { Button, EmptyState } from "../ui";
import { SectorScene, type Seen } from "./sector3dScene";

// The sector in 3D, in place of the view from above: with what is changed and not saved yet
export default function Sector3d({ name, seen, selected, onSelect, onBack }: { name: string; seen: Seen[]; selected: string; onSelect: (key: string) => void; onBack: () => void }) {
  const host = useRef<HTMLDivElement>(null), scene = useRef<SectorScene | null>(null), pick = useRef(onSelect);
  const [error, setError] = useState("");
  pick.current = onSelect;
  useEffect(() => {
    if (error) return;
    try {
      const made = new SectorScene(host.current!);
      made.onPick = (key) => pick.current(key);
      made.onLost = () => setError(t("The graphics card stopped the 3D view."));
      scene.current = made;
    } catch (e) {
      setError(t("model.noWebgl", { error: (e as Error).message }));
    }
    return () => {
      scene.current?.dispose();
      scene.current = null;
    };
  }, [error]);
  useEffect(() => scene.current?.show(seen, selected), [seen, selected, error]);
  if (error) return <EmptyState title={error} action={{ label: t("From above"), onClick: onBack }} />;
  return (
    <div ref={host} className="plan-3d" role="img" aria-label={t("%1 in 3D", name)}>
      <div className="plan-3d-look">
        <Button icon={Glyph.Map} data-3d="off" onClick={onBack}>{t("From above")}</Button>
        <Button icon={Glyph.Reset} onClick={() => scene.current?.look(false)}>{t("Whole sector")}</Button>
        <span className="map-note">{t("Things are drawn larger than they are.")}</span>
      </div>
    </div>
  );
}
