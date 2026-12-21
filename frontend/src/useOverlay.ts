// CDKit's overlays cut holes into native 3D views; X4Kit draws its 3D in the page, so an overlay is simply shown
import type { RefObject } from "react";

export function useOverlay(_ref: RefObject<HTMLElement | null>, active = true): boolean {
  return active;
}
