// How much room rows and fields get (Settings > Appearance): `data-density` on the root element switches the height
// tokens (ui/tokens.css). Kept in the page's storage, as the theme.
import { readView, useViewState } from "./services/viewState";

export type Density = "compact" | "comfortable";
const valid = (value: string): Density => (value === "comfortable" ? "comfortable" : "compact");

export function applyDensity(next: Density = valid(readView("density", "compact"))) {
  document.documentElement.dataset.density = next;
}
export function useDensity(): [Density, (next: Density) => void] {
  const [value, set] = useViewState<string>("density", "compact");
  return [valid(value), (next) => {
    set(next);
    applyDensity(next);
  }];
}
