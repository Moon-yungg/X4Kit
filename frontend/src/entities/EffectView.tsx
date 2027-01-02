// A muzzle flash or a hit in 3D, played where it is chosen (core: x4::effect_layers)
import { lazy, Suspense, useEffect, useState } from "react";
import { request } from "../bridge";
import { gameLanguage, useGeneration } from "../game";
import type { EffectLayer } from "../ModelView";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { Banner, Button, Dialog, IconButton, Skeleton } from "../ui";
import type { Value } from "./model";

const ModelView = lazy(() => import("../ModelView"));

export const Effect = ({ id }: { id: string }) => <div className="effect-box" data-effect={id}><Suspense fallback={<Skeleton />}><ModelView effect={id} panel={false} /></Suspense></div>;

// on the effect's own page: as its form says, saved or not
export function EffectPreview({ id, changes, base }: { id: string; changes: Record<string, Value>; base: unknown }) {
  const generation = useGeneration();
  const [layers, setLayers] = useState<EffectLayer[] | null>(null), [error, setError] = useState("");
  useEffect(() => {
    let live = true;
    const soon = setTimeout(() => void request<EffectLayer[]>("entity.effect", { kind: "effect", id, changes, base, lang: gameLanguage() }).then((l) => {
      if (!live) return;
      setError("");
      setLayers((was) => (JSON.stringify(was) === JSON.stringify(l) ? was : l));  // (a value that shows nothing leaves the view alone)
    }, (e: Error) => live && setError(e.message)), 250);
    return () => {
      live = false;
      clearTimeout(soon);
    };
  }, [id, changes, base, generation]);
  if (error) return <Banner severity="danger">{error}</Banner>;
  return layers ? <div className="effect-box" data-effect={id}><Suspense fallback={<Skeleton />}><ModelView effect={id} layers={layers} panel={false} /></Suspense></div> : <Skeleton />;
}

export function EffectButton({ id, name }: { id: string; name: string }) {
  const [open, setOpen] = useState(false);
  return (
    <>
      <IconButton icon={Glyph.Play} label={t("Watch")} data-watch-effect onClick={() => setOpen(true)} />
      {open && <Dialog title={name} className="film-dialog" onClose={() => setOpen(false)} footer={<Button onClick={() => setOpen(false)}>{t("Close")}</Button>}><Effect id={id} /></Dialog>}
    </>
  );
}
