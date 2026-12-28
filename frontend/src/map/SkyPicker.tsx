// Another sky for a cluster: that of another one or one of one's own. On its page a row like those of its fields, but written at once
import { useEffect, useState } from "react";
import { request } from "../bridge";
import { FieldLabel } from "../entities/fields";
import type { Field } from "../entities/model";
import { gameLanguage, gameState, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { fail } from "../shell/documents";
import { askForMod } from "../shell/ModDialogs";
import { untilReloaded } from "../shell/reload";
import { openDocument } from "../shell/workbench";
import { SkyChooser, SkyIcon, skyDoc, useSkies } from "../sky/Skies";
import { cx, IconButton, plainText, toast, ValueButton } from "../ui";

// `doc`: the page that rests while the game is read again
export function SkyPicker({ cluster, name, doc, onClose }: { cluster: string; name: string; doc: string; onClose: () => void }) {
  const [current, setCurrent] = useState<string | null>(null);  // the list scrolls to it when it opens: known first
  useEffect(() => {
    let live = true;
    void request<{ like: string }>("map.sky", { cluster }).then((r) => live && setCurrent(r.like), () => live && setCurrent(""));
    return () => { live = false; };
  }, [cluster]);
  if (current === null) return null;
  return (
    <SkyChooser current={current} onCancel={onClose}
      onPick={async (like, picked) => {
        if (!gameState().project && !(await askForMod())) return;
        onClose();
        void untilReloaded(doc, () => request("map.setSky", { cluster, like }))
          .then(() => toast(t("%1 now has the sky of %2.", name, picked), { severity: "success" }), (e: Error) => fail(e));
      }} />
  );
}

const kSky = { key: "sky", label: "Sky", help: "Planets, sun and nebula of all sectors in the cluster. For a cluster of the game only the view changes: its list of planets, missions and terraforming stay." } as Field;
export interface ClusterSky { like: string; name: string; changed: boolean }
export function useClusterSky(cluster: string | null): ClusterSky | null {
  const generation = useGeneration();
  const [sky, setSky] = useState<ClusterSky | null>(null);
  useEffect(() => {
    if (!cluster) return setSky(null);
    let live = true;
    void request<ClusterSky>("map.sky", { cluster, lang: gameLanguage() }).then((s) => live && setSky({ ...s, name: plainText(s.name) }), () => live && setSky(null));
    return () => { live = false; };
  }, [cluster, generation]);
  return sky;
}

export function SkyRowOfCluster({ cluster, name, doc, sky, resting }: { cluster: string; name: string; doc: string; sky: ClusterSky; resting: boolean }) {
  const [picking, setPicking] = useState(false);
  const { skies } = useSkies();
  const shown = skies?.find((s) => s.clusters.some((c) => c.id.toLowerCase() === cluster.toLowerCase()));
  const reset = () => void untilReloaded(doc, () => request("entity.revert", { kind: "cluster", id: cluster, field: "sky", lang: gameLanguage() }))
    .then(() => toast(t("Taken back"), { severity: "success" }), (e: Error) => fail(e));
  return (
    <div className={cx("form-row", sky.changed && "form-row-changed")} data-field="sky">
      <FieldLabel field={kSky} />
      <div className="form-control form-control-field">
        <div className="form-box">
          <ValueButton className="ref-value" data-sky aria-label={t("Sky")} disabled={resting} title={resting ? t("Save or discard your changes first.") : undefined} onClick={() => setPicking(true)}>
            {shown && <SkyIcon sky={shown} size={18} />}
            <span>{sky.name || t("Choose\u2026")}</span>
          </ValueButton>
          {shown && <IconButton icon={Glyph.Open} label={t("Open %1", sky.name)} onClick={() => openDocument(skyDoc(shown.id))} />}
        </div>
        <div className="form-slot" />
        {sky.changed && (
          <div className="form-changed">
            <span className="form-was" title={name}>{t("Original: %1", name)}</span>
            <IconButton icon={Glyph.Reset} label={t("Back to the original: %1", name)} disabled={resting} onClick={reset} />
          </div>
        )}
      </div>
      {picking && <SkyPicker cluster={cluster} name={name} doc={doc} onClose={() => setPicking(false)} />}
    </div>
  );
}
