import { useEffect, useMemo, useRef, useState } from "react";
import { layoutOf, wayAt } from "./fireLayout";
import type { Sight } from "./firingRange";
import { t } from "./i18n";

const kSize = 148;  // as --fire-map-size
const kAcross = 2;  // pixels of the picture for each of the page, so that edges are smooth

const degrees = (v: number) => Math.round(Math.abs(v));

// The gun's view all around, flat: blue is free, red is where its own ship is in the way. Pointing at it shoots that way in
// the 3D view.
export function FireMap({ sight, name, onPoint }: { sight: Sight; name: string; onPoint: (way: [number, number] | null) => void }) {
  const canvas = useRef<HTMLCanvasElement>(null);
  const [way, setWay] = useState<[number, number] | null>(null);
  const layout = useMemo(() => layoutOf(sight.aim.range), [sight]);

  useEffect(() => {
    const c = canvas.current, g = c?.getContext("2d");
    if (!c || !g) return;
    const n = kSize * kAcross, css = getComputedStyle(c);
    const colour = (token: string) => {
      const hex = css.getPropertyValue(token).trim();
      return [1, 3, 5].map((i) => parseInt(hex.slice(i, i + 2), 16));
    };
    const free = colour("--model-range"), blocked = colour("--model-range-blocked");
    c.width = c.height = n;
    const image = g.createImageData(n, n);
    for (let y = 0; y < n; ++y)
      for (let x = 0; x < n; ++x) {
        const w = wayAt(layout, (x + 0.5) / n, (y + 0.5) / n);
        if (!w) continue;
        const hit = sight.distance(...w) !== null;
        image.data.set([...(hit ? blocked : free), hit ? 190 : 90], (y * n + x) * 4);
      }
    g.putImageData(image, 0, 0);
  }, [sight, layout]);

  const point = (w: [number, number] | null) => {
    setWay(w);
    onPoint(w);
  };
  const far = way && sight.distance(...way);
  // (neither end is claimed while something, or something free, is left)
  const free = sight.free === 1 ? 100 : sight.free === 0 ? 0 : Math.min(99, Math.max(1, Math.round(sight.free * 100)));
  return (
    <div className="fire-map">
      <div className="fire-map-name" title={name}>{name}</div>
      <div className="fire-map-view">
        <canvas
          ref={canvas}
          className={layout.round ? "fire-map-round" : ""}
          role="img"
          aria-label={t("%1 % clear to fire", free)}
          onPointerMove={(e) => {
            const r = e.currentTarget.getBoundingClientRect();
            point(wayAt(layout, (e.clientX - r.left) / r.width, (e.clientY - r.top) / r.height));
          }}
          onPointerLeave={() => point(null)}
        />
        {layout.round && (
          <span className="fire-map-nose" style={{ rotate: `${sight.nose}deg` }}><i /></span>
        )}
      </div>
      <div className="fire-map-share">{t("%1 % clear to fire", free)}</div>
      <div>{t("For the equipment shown")}</div>
      <div className="fire-map-way">
        {!way ? (
          <>
            <div>{free < 100 ? t("Red: blocked by the ship itself") : t("Nothing in the way")}</div>
            {layout.round && <div>{t("Arrow: the ship's nose")}</div>}
          </>
        )
          : far === null ? t("%1° sideways, %2° up: free", degrees(way[0]), Math.round(way[1]))
          : t("Blocked by the ship after %1 m", Math.max(1, Math.round(far!)))}
      </div>
    </div>
  );
}
