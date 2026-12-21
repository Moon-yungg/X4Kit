// One of the game's own pictures by icon name (host icon.many): wares, ship classes, factions ... The names asked for in
// one frame go out together; answers are kept, also "the game has no such icon".
import { useEffect, useState } from "react";
import { on, request } from "./bridge";
import { glyph } from "./icons";

type Url = string | null;  // null: no picture

const CHUNK = 64;  // names per request, so that a long list fills in from the top
const KEEP = 4000;

const known = new Map<string, Url>();  // least recently used first
let waiting = new Map<string, { name: string; pixels: number; done: ((url: Url) => void)[] }>();
let scheduled = false;
let generation = 0;
const reloads = new Set<() => void>();

const keyOf = (name: string, pixels: number) => `${pixels}:${name.toLowerCase()}`;

function remember(key: string, url: Url): void {
  known.delete(key);
  known.set(key, url);
  if (known.size > KEEP) known.delete(known.keys().next().value!);
}

function send(): void {
  scheduled = false;
  const batch = waiting;
  waiting = new Map();
  const bySize = new Map<number, string[]>();
  for (const [key, w] of batch) {
    const keys = bySize.get(w.pixels);
    if (keys) keys.push(key);
    else bySize.set(w.pixels, [key]);
  }
  const asked = generation;
  for (const [size, keys] of bySize)
    for (let at = 0; at < keys.length; at += CHUNK) {
      const part = keys.slice(at, at + CHUNK);
      request<{ icons: ({ png: string } | null)[] }>("icon.many", { names: part.map((k) => batch.get(k)!.name), size })
        .then(({ icons }) =>
          part.forEach((key, i) => {
            const png = icons[i]?.png;
            const url = png ? `data:image/png;base64,${png}` : null;
            if (asked === generation) remember(key, url);
            batch.get(key)!.done.forEach((fn) => fn(url));
          }),
        )
        // (not remembered: the next one shown asks again)
        .catch(() => part.forEach((key) => batch.get(key)!.done.forEach((fn) => fn(null))));
    }
}

function load(name: string, pixels: number, done: (url: Url) => void): void {
  const key = keyOf(name, pixels);
  const w = waiting.get(key);
  if (w) w.done.push(done);
  else waiting.set(key, { name, pixels, done: [done] });
  if (scheduled) return;
  scheduled = true;
  setTimeout(send, 0);
}

// another game view (a project opened, edited or closed) can have other icons
on("game", () => {
  ++generation;
  known.clear();
  reloads.forEach((fn) => fn());
});

export function GameIcon({ name, size = 32, fallbackGlyph }: {
  name: string | null | undefined;  // as game data writes it; empty: no picture
  size?: number;                    // the square it is shown in, CSS pixels
  fallbackGlyph?: number;           // a Glyph shown when the game has no such picture
}) {
  const pixels = Math.min(1024, Math.max(1, Math.ceil(size * (window.devicePixelRatio || 1))));
  const key = name ? keyOf(name, pixels) : "";
  const [loaded, setLoaded] = useState<{ key: string; url: Url }>();
  const [reload, setReload] = useState(0);

  useEffect(() => {
    const again = () => setReload((n) => n + 1);
    reloads.add(again);
    return () => {
      reloads.delete(again);
    };
  }, []);

  useEffect(() => {
    if (!name) return;
    const url = known.get(key);
    if (url !== undefined) {
      remember(key, url);
      setLoaded({ key, url });
      return;
    }
    let live = true;
    load(name, pixels, (u) => {
      if (live) setLoaded({ key, url: u });
    });
    return () => {
      live = false;
    };
  }, [name, key, pixels, reload]);

  // (what is already known shows in the first paint; after a reload the old picture stays until the new one is there)
  const url = !name ? null : loaded?.key === key ? loaded.url : known.get(key);
  const box = { width: size, height: size, flex: "none" } as const;
  if (url)
    return <img src={url} alt="" aria-hidden="true" draggable={false} style={{ ...box, objectFit: "contain" }} />;
  if (url === null && fallbackGlyph !== undefined)
    return (
      <span className="ui-glyph" aria-hidden="true"
        style={{ ...box, display: "inline-grid", placeItems: "center", fontSize: Math.round(size * 0.75) }}>
        {glyph(fallbackGlyph)}
      </span>
    );
  return <span aria-hidden="true" style={{ ...box, display: "inline-block" }} />;
}
