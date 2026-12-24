import { act } from "react";
import { createRoot, type Root } from "react-dom/client";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { NumberBar } from "./NumberBar";
import { modId } from "./shell/ModDialogs";

(globalThis as { IS_REACT_ACT_ENVIRONMENT?: boolean }).IS_REACT_ACT_ENVIRONMENT = true;
let root: Root, box: HTMLElement;
beforeEach(() => {
  document.body.append((box = document.createElement("div")));
  root = createRoot(box);
});
afterEach(() => {
  act(() => root.unmount());
  box.remove();
});
const show = (props: Partial<Parameters<typeof NumberBar>[0]> = {}) => {
  const onCommit = vi.fn();
  act(() => root.render(<NumberBar label="Size" value={50} min={0} max={100} digits={0} onCommit={onCommit} {...props} />));
  const bar = box.querySelector<HTMLInputElement>("input[type=range]")!;
  const slide = (to: string) => act(() => {
    Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, "value")!.set!.call(bar, to);
    bar.dispatchEvent(new Event("input", { bubbles: true }));
  });
  const drop = () => act(() => void bar.dispatchEvent(new Event("pointerup", { bubbles: true })));
  return { onCommit, bar, slide, drop, typed: box.querySelector<HTMLInputElement>("input:not([type=range])")! };
};

describe("a slider with its number", () => {
  it("shows the number while it moves and takes the one it is let go at", () => {
    const { onCommit, slide, drop, typed } = show();
    slide("70");
    expect(typed.value).toBe("70");
    expect(onCommit).not.toHaveBeenCalled();
    drop();
    expect(onCommit.mock.calls).toEqual([[70]]);
  });
  it("takes every place under the mouse when it is live, and each once", () => {
    const { onCommit, slide, drop } = show({ live: true });
    slide("70");
    drop();
    expect(onCommit.mock.calls).toEqual([[70]]);
  });
  it("stops at the limits where its ends lie further out", () => {
    const { onCommit, slide, drop } = show({ max: 60, to: 100 });
    slide("90");
    drop();
    expect(onCommit.mock.calls).toEqual([[60]]);
  });
  it("leaves only the box where there is nothing to slide through", () => {
    const { bar, typed } = show({ value: 0, max: 0 });
    expect(bar).toBeNull();
    expect(typed.value).toBe("0");
  });
});

describe("a mod's id", () => {
  it("comes from its name and keeps clear of Egosoft's and of Windows' names", () => {
    expect(["Better freighters!", "Größe", "Ego Weapons", "CON", "Console", "漢字"].map(modId)).toEqual(["better_freighters", "grosse", "mod_ego_weapons", "mod_con", "console", ""]);
    expect(modId("a".repeat(90))).toHaveLength(60);
  });
});
