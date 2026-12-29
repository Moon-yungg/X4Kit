// Whether a 3D view is to hold its graphics memory: once it has a size (a tab behind another has none), until it was out of
// sight for a while
import { useEffect, useState, type Dispatch, type RefObject, type SetStateAction } from "react";

const kSleep = 30_000;  // ms

export function useAwake(root: RefObject<HTMLElement | null>): [boolean, Dispatch<SetStateAction<boolean>>] {
  const [awake, setAwake] = useState(false);
  useEffect(() => {
    let timer = 0;
    const watch = new ResizeObserver(([e]) => {
      clearTimeout(timer);
      if (e.contentRect.width > 0) setAwake(true);
      else timer = window.setTimeout(() => setAwake(false), kSleep);
    });
    watch.observe(root.current!);
    return () => {
      clearTimeout(timer);
      watch.disconnect();
    };
  }, [root]);
  return [awake, setAwake];
}
