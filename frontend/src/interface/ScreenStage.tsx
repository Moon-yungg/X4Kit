// A game screen one places things on with the mouse or the arrow keys: the whole screen, made to fit the space there is
import { useEffect, useLayoutEffect, useRef, useState, type CSSProperties, type KeyboardEvent, type PointerEvent, type ReactNode } from "react";
import { t } from "../i18n";
import { SelectField } from "../ui";
import { bounds, resized, screens, screenWidth, snap, type Guides, type Handle, type Rect } from "./panels";

export interface StageItem {
  id: string;
  name: string;
  rect: Rect;        // on this screen
  angle?: number;
  handles: Handle[];
  content: ReactNode;
}
type Drag = { kind: "move" | Handle; id: string; ids: string[]; x: number; y: number; dx: number; dy: number; guides: Guides };

export function ScreenStage({ items, chosen, onChoose, onMove, onResize, onDelete, behind, screen, onScreen, note }: {
  items: StageItem[];
  chosen: string[];
  onChoose: (ids: string[]) => void;
  onMove: (ids: string[], dx: number, dy: number, step?: string) => void;
  onResize: (id: string, rect: Rect, handle: Handle) => void;
  onDelete?: () => void;
  behind?: ReactNode;
  screen: string;
  onScreen: (id: string) => void;
  note: string;
}) {
  const width = screenWidth(screen);
  const frame = useRef<HTMLDivElement>(null);
  const [scale, setScale] = useState(0.5);
  const [drag, setDrag] = useState<Drag | null>(null);
  useLayoutEffect(() => {
    if (!frame.current) return;
    const watch = new ResizeObserver(([e]) => setScale(Math.max(0.05, Math.min(e.contentRect.width / width, e.contentRect.height / 1080))));
    watch.observe(frame.current);
    return () => watch.disconnect();
  }, [width]);
  // Escape drops what is being dragged
  const dragging = drag !== null;
  useEffect(() => {
    if (!dragging) return;
    const key = (e: globalThis.KeyboardEvent) => {
      if (e.key !== "Escape") return;
      e.stopPropagation();
      setDrag(null);
    };
    window.addEventListener("keydown", key, true);
    return () => window.removeEventListener("keydown", key, true);
  }, [dragging]);

  const rectOf = (i: StageItem): Rect => {
    if (!drag || !drag.ids.includes(i.id)) return i.rect;
    return drag.kind === "move" ? { ...i.rect, x: i.rect.x + drag.dx, y: i.rect.y + drag.dy } : resized(i.rect, drag.kind, drag.dx, drag.dy);
  };
  const start = (e: PointerEvent, id: string, kind: Drag["kind"]) => {
    if (e.button !== 0) return;
    e.stopPropagation();
    const more = e.shiftKey || e.ctrlKey;
    let ids = chosen;
    if (kind !== "move") ids = [id];
    else if (more) ids = chosen.includes(id) ? chosen.filter((c) => c !== id) : [...chosen, id];
    else if (!chosen.includes(id)) ids = [id];
    if (ids !== chosen) onChoose(ids);
    if (!ids.includes(id)) return;
    e.currentTarget.setPointerCapture(e.pointerId);
    setDrag({ kind, id, ids, x: e.clientX, y: e.clientY, dx: 0, dy: 0, guides: {} });
  };
  const move = (e: PointerEvent) => {
    if (!drag) return;
    let dx = Math.round((e.clientX - drag.x) / scale), dy = Math.round((e.clientY - drag.y) / scale), guides: Guides = {};
    if (drag.kind === "move" && !e.altKey && (dx || dy)) {
      const mine = bounds(items.filter((i) => drag.ids.includes(i.id)).map((i) => i.rect));
      ({ dx, dy, guides } = snap(mine, dx, dy, items.filter((i) => !drag.ids.includes(i.id)).map((i) => i.rect), width, 5 / scale));
      dx = Math.round(dx), dy = Math.round(dy);
    }
    setDrag({ ...drag, dx, dy, guides });
  };
  const end = () => {
    if (!drag) return;
    setDrag(null);
    if (!drag.dx && !drag.dy) return;
    if (drag.kind === "move") return onMove(drag.ids, drag.dx, drag.dy);
    const item = items.find((i) => i.id === drag.id);
    if (item) onResize(drag.id, resized(item.rect, drag.kind, drag.dx, drag.dy), drag.kind);
  };
  const keys = (e: KeyboardEvent, id: string) => {
    const by = e.shiftKey ? 10 : 1;
    const step = { ArrowLeft: [-by, 0], ArrowRight: [by, 0], ArrowUp: [0, -by], ArrowDown: [0, by] }[e.key];
    if (step) {
      const ids = chosen.includes(id) ? chosen : [id];
      if (ids !== chosen) onChoose(ids);
      onMove(ids, step[0], step[1], "keys");
    } else if (e.key === "Enter" || e.key === " ") onChoose([id]);
    else if (e.key === "Delete" && onDelete && chosen.includes(id)) onDelete();
    else return;
    e.preventDefault();
  };
  // on a thin part only the handles along it, or they would cover it
  const roomy = (h: Handle, r: Rect) => (h === "e" || h === "w" || r.h * scale >= 24) && (h === "n" || h === "s" || r.w * scale >= 24) || (h === "se" && (r.h * scale >= 24 || r.w * scale < 24));
  const px = (r: Rect): CSSProperties => ({ left: r.x, top: r.y, width: r.w, height: r.h });
  return (
    <div className="stage">
      <div className="stage-frame" ref={frame} onPointerDown={() => onChoose([])}>
        <div className="stage-size" style={{ width: width * scale, height: 1080 * scale }}>
          <div className="stage-screen" data-stage style={{ width, height: 1080, transform: `scale(${scale})`, "--stage-line": `${1 / scale}px` } as CSSProperties}>
            {behind}
            {items.map((i) => (
              <div key={i.id} role="button" tabIndex={0} aria-label={i.name} aria-pressed={chosen.includes(i.id)} data-part={i.id} className="stage-item"
                style={{ ...px(rectOf(i)), transform: i.angle ? `rotate(${i.angle}deg)` : undefined }}
                onPointerDown={(e) => start(e, i.id, "move")} onPointerMove={move} onPointerUp={end} onPointerCancel={() => setDrag(null)}
                onKeyDown={(e) => keys(e, i.id)}>{i.content}</div>
            ))}
            {/* over everything, so that a part below others keeps its frame and handles */}
            {items.filter((i) => chosen.includes(i.id)).map((i) => (
              <div key={i.id} className="stage-chosen" style={{ ...px(rectOf(i)), transform: i.angle ? `rotate(${i.angle}deg)` : undefined }}>
                {chosen.length === 1 && !i.angle && i.handles.filter((h) => roomy(h, i.rect)).map((h) => (
                  <span key={h} data-handle={h} className="stage-handle" onPointerDown={(e) => start(e, i.id, h)} onPointerMove={move} onPointerUp={end} onPointerCancel={() => setDrag(null)} />
                ))}
              </div>
            ))}
            {drag?.guides.x !== undefined && <span className="stage-guide" style={{ left: drag.guides.x, top: 0, width: "var(--stage-line)", height: "100%" }} />}
            {drag?.guides.y !== undefined && <span className="stage-guide" style={{ top: drag.guides.y, left: 0, height: "var(--stage-line)", width: "100%" }} />}
          </div>
        </div>
      </div>
      <div className="stage-foot">
        <span className="form-note">{note}</span>
        <span className="stage-shape"><span className="form-note">{t("Screen")}</span><SelectField value={screen} options={screens.map((s) => ({ value: s.id, label: s.id }))} ariaLabel={t("Shape of the screen")} onChange={onScreen} /></span>
      </div>
    </div>
  );
}
