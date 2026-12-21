// Layout values the user dragged or picked, kept across restarts in the browser storage of X4Kit's WebView2 profile
import { useState } from "react";

const prefix = "x4kit.";

export function readView<T>(key: string, fallback: T): T {
  try {
    const text = localStorage.getItem(prefix + key);
    return text === null ? fallback : (JSON.parse(text) as T);
  } catch {
    return fallback;
  }
}

export function writeView(key: string, value: unknown): void {
  try {
    localStorage.setItem(prefix + key, JSON.stringify(value));
  } catch {
    // only this session
  }
}

export function useViewState<T>(key: string, fallback: T): [T, (v: T) => void] {
  const [value, setValue] = useState<T>(() => readView(key, fallback));
  return [value, (v: T) => {
    setValue(v);
    writeView(key, v);
  }];
}

export function usePaneWidth(key: string, fallback: number, min: number, max: number, side: "left" | "right" = "left") {
  const [saved, setSaved] = useViewState("pane." + key, fallback);
  const [drag, setDrag] = useState<number | null>(null);
  const width = drag ?? Math.min(max, Math.max(min, Math.round(Number.isFinite(saved) ? saved : fallback)));
  return {
    width,
    sash: {
      value: width, min, max, side,
      onChange: setDrag,
      onCommit: (w: number) => {
        setSaved(w);
        setDrag(null);
      },
    },
  };
}
