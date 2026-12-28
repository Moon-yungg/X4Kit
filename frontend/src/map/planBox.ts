// The box a sector or cluster is seen in from above: its size, the part shown, the wheel. Metres, x to the east and z to the north
import { useEffect, useRef, useState } from "react";
import type { Extent } from "./plan";

export function usePlanBox(whole: Extent, least: number, most: number, unit = 1) {
  const box = useRef<HTMLDivElement>(null);
  const [shown, setShown] = useState<Extent | null>(null);
  const [size, setSize] = useState({ w: 1, h: 1 });
  const v = shown ?? whole, scale = Math.min(size.w, size.h) / v.across;  // pixels per metre
  const wheel = useRef<(e: WheelEvent) => void>(() => {});
  wheel.current = (e) => {
    e.preventDefault();  // (else the page scrolls along)
    const r = box.current!.getBoundingClientRect();
    const dx = e.clientX - r.left - size.w / 2, dy = e.clientY - r.top - size.h / 2;
    const across = Math.min(most, Math.max(least, v.across * Math.exp(e.deltaY / 500))), next = Math.min(size.w, size.h) / across;
    // the point under the pointer stays there
    setShown({ x: v.x + dx / scale - dx / next, z: v.z - dy / scale + dy / next, across });
  };
  useEffect(() => {
    const at = box.current!;
    const watch = new ResizeObserver(([e]) => setSize({ w: Math.max(1, e.contentRect.width), h: Math.max(1, e.contentRect.height) }));
    const turned = (e: WheelEvent) => wheel.current(e);
    watch.observe(at);
    at.addEventListener("wheel", turned, { passive: false });
    return () => {
      watch.disconnect();
      at.removeEventListener("wheel", turned);
    };
  }, []);
  const w = size.w / scale, h = size.h / scale;
  // where the pointer is, in metres
  const under = (e: { clientX: number; clientY: number }) => {
    const r = box.current!.getBoundingClientRect();
    return { x: v.x + (e.clientX - r.left - size.w / 2) / scale, z: v.z - (e.clientY - r.top - size.h / 2) / scale };
  };
  // (in `unit` metres: a browser misplaces what lies beyond some 30 million)
  return { box, size, v, scale, setShown, under, viewBox: [v.x - w / 2, -v.z - h / 2, w, h].map((n) => n / unit).join(" ") };
}
