// The operating system's icon for a file or folder name (host files.icon), cached per extension
import { useEffect, useRef } from "react";
import { request } from "./bridge";

interface Icon {
  width: number;
  height: number;
  rgba: string;
}

const cache = new Map<string, Promise<ImageData | null>>();

function keyOf(name: string, directory: boolean): string {
  if (directory) return "/";
  const dot = name.lastIndexOf(".");
  return dot < 0 ? "" : name.slice(dot).toLowerCase();
}

function load(name: string, directory: boolean): Promise<ImageData | null> {
  const key = keyOf(name, directory);
  let p = cache.get(key);
  if (!p) {
    p = request<Icon | null>("files.icon", { name: directory ? "folder" : `x${key}`, directory })
      .then((icon) => {
        if (!icon) return null;
        const bytes = Uint8ClampedArray.from(atob(icon.rgba), (c) => c.charCodeAt(0));
        return new ImageData(bytes, icon.width, icon.height);
      })
      .catch(() => null);
    cache.set(key, p);
  }
  return p;
}

export function FileIcon({ name, directory }: { name: string; directory: boolean }) {
  const canvas = useRef<HTMLCanvasElement>(null);
  useEffect(() => {
    let live = true;
    load(name, directory).then((img) => {
      const c = canvas.current;
      if (!live || !img || !c) return;
      c.getContext("2d")?.putImageData(img, 0, 0);
    });
    return () => {
      live = false;
    };
  }, [name, directory]);
  return <canvas ref={canvas} width={16} height={16} className="file-icon" aria-hidden="true" />;
}
