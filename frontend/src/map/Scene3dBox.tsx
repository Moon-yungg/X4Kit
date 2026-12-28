// The frame of a picture in 3D: makes its scene, tells it what to show, and says so when the graphics card gives none
import { useEffect, useRef, useState, type ReactNode } from "react";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { Button, EmptyState } from "../ui";
import type { Scene3d } from "./scene3d";

export function Scene3dBox<S extends Scene3d>({ name, make, show, onPick, onOpen, onBack, whole, children }: {
  name: string;
  make: (host: HTMLElement) => S;
  show: (scene: S) => void;  // a new one each time there is something else to show
  onPick: (key: string) => void;
  onOpen?: (key: string) => void;
  onBack: () => void;
  whole: string;  // the button that shows all of it again
  children?: ReactNode;
}) {
  const host = useRef<HTMLDivElement>(null), scene = useRef<S | null>(null), told = useRef({ onPick, onOpen, make });
  const [error, setError] = useState("");
  told.current = { onPick, onOpen, make };
  const opens = !!onOpen;
  useEffect(() => {
    if (error) return;
    try {
      const made = told.current.make(host.current!);
      made.onPick = (key) => told.current.onPick(key);
      if (opens) made.onOpen = (key) => told.current.onOpen?.(key);
      made.onLost = () => setError(t("The graphics card stopped the 3D view."));
      scene.current = made;
    } catch (e) {
      setError(t("model.noWebgl", { error: (e as Error).message }));
    }
    return () => {
      scene.current?.dispose();
      scene.current = null;
    };
  }, [error, opens]);
  useEffect(() => void (scene.current && show(scene.current)), [show, error, opens]);
  if (error) return <EmptyState title={error} action={{ label: t("From above"), onClick: onBack }} />;
  return (
    <div ref={host} className="plan-3d" role="img" aria-label={t("%1 in 3D", name)}>
      <div className="plan-3d-look">
        <Button icon={Glyph.Map} data-3d="off" onClick={onBack}>{t("From above")}</Button>
        <Button icon={Glyph.Reset} data-3d="whole" onClick={() => scene.current?.look()}>{whole}</Button>
        {children}
      </div>
    </div>
  );
}
