// The mouse wheel over a 3D view always zooms it and never scrolls the page. OrbitControls skips the wheel while a
// button is held (it is rotating or panning) and then leaves the event to the page, which scrolls under the view.
import type { OrbitControls } from "three/addons/controls/OrbitControls.js";

export function wheelZoomsAlways(controls: OrbitControls) {
  const el = controls.domElement as HTMLElement;
  el.addEventListener(
    "wheel",
    (e) => {
      e.preventDefault();
      if (!controls.enabled || !controls.enableZoom || e.buttons === 0) return;  // (no button: OrbitControls zooms itself)
      // the same step as OrbitControls: the distance to the target, scaled by its zoom speed
      const step = Math.pow(0.95, controls.zoomSpeed * Math.min(Math.abs(e.deltaY) / 100, 3));
      const scale = e.deltaY > 0 ? 1 / step : step;
      const offset = controls.object.position.clone().sub(controls.target);
      const distance = Math.min(controls.maxDistance, Math.max(controls.minDistance, offset.length() * scale));
      controls.object.position.copy(controls.target).add(offset.setLength(distance));
      controls.update();
    },
    { passive: false },
  );
}
