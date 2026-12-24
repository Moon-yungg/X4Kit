import { act } from "react";
import { createRoot, type Root } from "react-dom/client";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { NumberField, type NumberFieldProps } from "./Field";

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
const type = (text: string, props: Partial<NumberFieldProps> = {}) => {
  const onCommit = vi.fn();
  act(() => root.render(<NumberField value={5} onCommit={onCommit} {...props} />));
  const input = box.querySelector("input")!;
  act(() => input.focus());
  act(() => {
    Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, "value")!.set!.call(input, text);
    input.dispatchEvent(new Event("input", { bubbles: true }));
  });
  act(() => input.blur());
  return { onCommit, input, why: () => box.querySelector("[role=alert]")?.textContent ?? "" };
};

describe("a typed number", () => {
  it("is taken when it fits", () => {
    const { onCommit, why } = type("7", { min: 0 });
    expect(onCommit).toHaveBeenCalledWith(7);
    expect(why()).toBe("");
  });
  it.each([["-5", { min: 0 }, "At least"], ["12", { max: 10 }, "At most"], ["abc", {}, "not a number"], ["", {}, "not a number"], ["1.5", { digits: 0 }, "whole"]])(
    "stays as typed, marked, when it cannot be taken: %s", (text, props, reason) => {
      const { onCommit, input, why } = type(text, props);
      expect(onCommit).not.toHaveBeenCalled();
      expect(input.value).toBe(text);
      expect(input.getAttribute("aria-invalid")).toBe("true");
      expect(why()).toContain(reason);
      act(() => void input.dispatchEvent(new KeyboardEvent("keydown", { key: "Escape", bubbles: true })));
      expect(input.value).toBe("5");
      expect(why()).toBe("");
    });
  it("is taken away by emptying the field, where it may be missing", () => {
    const onClear = vi.fn();
    const { onCommit, input, why } = type(" ", { onClear });
    expect(onClear).toHaveBeenCalledOnce();
    expect(onCommit).not.toHaveBeenCalled();
    expect(input.getAttribute("aria-invalid")).toBeNull();
    expect(why()).toBe("");
  });
  it("may be missing where there was none", () => {
    const { onCommit, why } = type("", { value: null });
    expect(onCommit).not.toHaveBeenCalled();
    expect(why()).toBe("");
  });
});
