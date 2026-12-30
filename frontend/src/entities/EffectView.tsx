// A muzzle flash or a hit in 3D, played where it is chosen (core: x4::effect_layers)
import { lazy, Suspense, useState } from "react";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { Button, Dialog, IconButton, Skeleton } from "../ui";

const ModelView = lazy(() => import("../ModelView"));

export const Effect = ({ id }: { id: string }) => <div className="effect-box" data-effect={id}><Suspense fallback={<Skeleton />}><ModelView effect={id} panel={false} /></Suspense></div>;

export function EffectButton({ id, name }: { id: string; name: string }) {
  const [open, setOpen] = useState(false);
  return (
    <>
      <IconButton icon={Glyph.Play} label={t("Watch")} data-watch-effect onClick={() => setOpen(true)} />
      {open && <Dialog title={name} className="film-dialog" onClose={() => setOpen(false)} footer={<Button onClick={() => setOpen(false)}>{t("Close")}</Button>}><Effect id={id} /></Dialog>}
    </>
  );
}
