// The 3D view on a sky's page: reads its meshes and pictures; the scene draws (skyScene.ts)
import { useEffect, useRef, useState, type RefObject } from "react";
import { requestBuffers } from "../buffers";
import { request } from "../bridge";
import { loadTextures } from "../gameMaterials";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { useLargeView } from "../LargeView";
import { readParts, type MeshData, type ShownPart } from "../modelScene";
import { ErrorState, IconButton, Spinner, cx } from "../ui";
import type { Edits, Sky } from "./model";
import { SkyScene, type Choice, type Moved } from "./skyScene";
import type { MaterialData } from "../gameMaterials";
import type { SkyLight, Place } from "./model";

export interface SkyShape { sky: Sky; parts: ShownPart[]; materials: Record<string, MaterialData>; stars: number[] }
export async function readShape(sky: Sky): Promise<SkyShape> {
  const [mesh, stars] = await Promise.all([requestBuffers<MeshData>("model.mesh", { name: sky.id, connected: false, sky: true }), sky.stars ? request<number[]>("sky.stars", { id: sky.id }) : []]);
  return { sky, parts: readParts(mesh), materials: mesh.materials ?? {}, stars };
}

export default function SkyView({ shape, edits, choice, inside, scene, onPick, onDrag, onMoved, onInside }: {
  shape: SkyShape; edits: Edits; choice: Choice; inside: boolean; scene: RefObject<SkyScene | null>;
  onPick: (c: Choice) => void; onDrag: (m: Moved) => { places: Record<string, Place>; light?: SkyLight }; onMoved: (m: Moved) => void; onInside: (v: boolean) => void;
}) {
  const host = useRef<HTMLDivElement>(null);
  const [error, setError] = useState("");
  const [round, setRound] = useState(0);
  const [painted, setPainted] = useState(0);
  const [large, sizeButton] = useLargeView(false, false, inside);
  const calls = useRef({ onPick, onDrag, onMoved });
  calls.current = { onPick, onDrag, onMoved };
  useEffect(() => {
    try {
      const s = (scene.current = new SkyScene(host.current!));
      s.onPick = (c) => calls.current.onPick(c);
      s.onDrag = (m) => calls.current.onDrag(m);
      s.onMoved = (m) => calls.current.onMoved(m);
      s.onLost = () => (round < 3 ? setTimeout(() => setRound((n) => n + 1), 500) : setError(t("The graphics card stopped the 3D view several times. Close and open this page to try again.")));
      return () => {
        scene.current = null;
        s.dispose();
      };
    } catch (e) {
      setError((e as Error).message);
    }
  }, [round, scene]);
  useEffect(() => {
    const s = scene.current;
    if (!s) return;
    let live = true;
    s.show(shape.sky, shape.parts, shape.materials, shape.stars);
    const arrived = () => {
      s.refresh();
      const { ready, all } = s.progress();
      setPainted(all ? ready / all : 1);
    };
    const read = async () => {
      arrived();
      await loadTextures(s.wanted(), 1024, () => live, arrived);
      if (live) arrived(), await loadTextures(s.wanted(), 4096, () => live, () => s.refresh());
    };
    read().catch(() => live && setPainted(1));
    return () => {
      live = false;
    };
  }, [shape, round, scene]);
  useEffect(() => scene.current?.edit(edits), [edits, shape, round, scene]);
  useEffect(() => scene.current?.choose(choice), [choice, shape, round, scene]);
  useEffect(() => scene.current?.view(inside), [inside, round, scene]);
  if (error) return <ErrorState title={t("The 3D view could not start")} error={error} />;
  return (
    <div className={cx("model-canvas sky-canvas", large && "view-large")} data-sky-view data-painted={painted === 1 || undefined}>
      <div ref={host} className="sky-host" />
      <div className="sky-ways" role="radiogroup" aria-label={t("View")}>
        {([[true, t("As in the game")], [false, t("From outside")]] as const).map(([v, label]) => <button key={label} type="button" role="radio" aria-checked={inside === v} data-inside={v} className={cx("sky-way", inside === v && "sky-way-on")} onClick={() => onInside(v)}>{label}</button>)}
      </div>
      {choice && <span className="sky-find"><IconButton icon={Glyph.Target} label={t("Look there")} onClick={() => scene.current?.find()} /></span>}
      {painted < 1 && <div className="model-wait model-wait-corner"><Spinner />{t("Textures: %1 %", Math.round(painted * 100))}</div>}
      {sizeButton}
    </div>
  );
}
