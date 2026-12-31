import { act } from "react";
import { createRoot } from "react-dom/client";
import { expect, it, vi } from "vitest";

const rows = [{ id: "a", name: "A", group: "Small (S)", macro: "Shield_A_macro" }, { id: "b", name: "B", group: "Other", macro: "shield_b_macro" }];
const state: { rows: typeof rows | null; error: string } = { rows, error: "" };
const request = vi.fn(async (_method: string, params: { macros: string[] }) => params.macros.map((macro) => ({ macro, class: "shieldgenerator", values: {} })));
vi.mock("../bridge", () => ({ request: (m: string, p: { macros: string[] }) => request(m, p) }));
vi.mock("../entities/model", () => ({ useEntities: () => state }));
vi.mock("../game", () => ({ gameLanguage: () => 44, useGeneration: () => 1 }));
const { usePieces } = await import("./data");
(globalThis as { IS_REACT_ACT_ENVIRONMENT?: boolean }).IS_REACT_ACT_ENVIRONMENT = true;

async function shown(group: string | undefined, only?: ReadonlySet<string> | null) {
  const box = document.createElement("div"), root = createRoot(box);
  const Probe = () => {
    const { pieces, error } = usePieces("shield", group, only);
    return <>{error || (pieces ? `[${pieces.map((p) => p.id)}]` : "waiting")}</>;
  };
  await act(async () => root.render(<Probe />));
  const text = box.textContent;
  act(() => root.unmount());
  return text;
}

it("never waits for generators that do not exist", async () => {
  expect(await shown("Small (S)")).toBe("[a]");
  request.mockClear();
  expect(await shown("Very small (XS)")).toBe("[]");  // (a drone's page)
  expect(await shown(undefined)).toBe("[]");
  expect(await shown(undefined, new Set())).toBe("[]");
  expect(request).not.toHaveBeenCalled();
  expect(await shown(undefined, null)).toBe("waiting");  // what fits is still being read
  expect(await shown(undefined, new Set(["shield_a_macro", "shield_b_macro"]))).toBe("[a,b]");  // of any size
  state.rows = null;
  expect(await shown("Small (S)")).toBe("waiting");
  state.error = "no list";
  expect(await shown("Small (S)")).toBe("no list");
});
