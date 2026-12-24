import { act } from "react";
import { createRoot, type Root } from "react-dom/client";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { NumberInput, showNumber, showValue } from "./fields";
import type { Field } from "./model";
import { slideStep } from "../ui/Field";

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
const chance: Field = { key: "chance", label: "Chance", type: "number", path: "@chance", percent: true, bar: true, min: 0, max: 1 };
const show = (field: Field, text: string, bar = true) => {
  const onChange = vi.fn();
  act(() => root.render(<NumberInput field={field} value={{ text }} onChange={onChange} bar={bar} />));
  const enter = (input: HTMLInputElement, to: string) => act(() => {
    Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, "value")!.set!.call(input, to);
    input.dispatchEvent(new Event("input", { bubbles: true }));
  });
  return { onChange, enter, slider: box.querySelector<HTMLInputElement>("[type=range]"), number: box.querySelector<HTMLInputElement>("[inputmode=decimal]")! };
};

describe("a percentage", () => {
  it("is shown and typed in percent, and kept as the file has it", () => {
    const { number, enter, onChange } = show(chance, "0.07");
    expect(number.value).toBe("7");
    act(() => number.focus());
    enter(number, "12.5 %");
    act(() => number.blur());
    expect(onChange).toHaveBeenCalledExactlyOnceWith({ text: "0.125" });
  });
  it("has its limits in percent", () => {
    const { number, enter, onChange } = show(chance, "0.07");
    act(() => number.focus());
    enter(number, "101");
    act(() => number.blur());
    expect(onChange).not.toHaveBeenCalled();
    expect(box.querySelector("[role=alert]")).not.toBeNull();
  });
  it("reads as one where it only stands", () => expect([showValue({ text: "0.29" }, chance), showValue({ text: "0.29" })]).toEqual(["29 %", showNumber(0.29)]));
});

describe("the slider", () => {
  it("changes the value once, when it is let go", () => {
    const { slider, number, enter, onChange } = show(chance, "0.5");
    enter(slider!, "60.3");
    expect(number.value).toBe("60");
    expect(onChange).not.toHaveBeenCalled();
    act(() => void slider!.dispatchEvent(new Event("pointerup", { bubbles: true })));
    expect(onChange).toHaveBeenCalledExactlyOnceWith({ text: "0.6" });
  });
  it("stays out of tables and of fields without limits", () => {
    expect(show(chance, "0.5", false).slider).toBeNull();
    expect(show({ ...chance, max: undefined }, "0.5").slider).toBeNull();
  });
  it("moves in round steps", () => expect([slideStep(0, 100), slideStep(0, 1), slideStep(0, 30, true), slideStep(0, 5000)]).toEqual([1, 0.01, 1, 50]));
});
