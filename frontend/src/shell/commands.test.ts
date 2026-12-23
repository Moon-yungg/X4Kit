import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { commitTyping, installKeys, registerCommands } from "./commands";

const run = { save: vi.fn(), undo: vi.fn(), close: vi.fn() };
registerCommands([
  { id: "save", label: "Save", shortcut: "Ctrl+S", run: run.save },
  { id: "undo", label: "Undo", shortcut: "Ctrl+Z", run: run.undo },
  { id: "close", label: "Close tab", shortcut: "Ctrl+W", run: run.close },
]);
const press = (key: string, at: Element = document.body, more: KeyboardEventInit = {}) => {
  const e = new KeyboardEvent("keydown", { key, ctrlKey: true, bubbles: true, cancelable: true, ...more });
  at.dispatchEvent(e);
  return e;
};
const add = (html: string) => {
  document.body.innerHTML = html;
  return document.body.firstElementChild as HTMLElement;
};

describe("the shortcuts", () => {
  let off: () => void;
  beforeEach(() => {
    off = installKeys();
    document.body.innerHTML = "";
    Object.values(run).forEach((f) => f.mockReset());
  });
  afterEach(() => off());

  it("leave undo to the field one types in", () => {
    for (const html of ["<input>", "<input type='search'>", "<textarea></textarea>", "<div class='monaco-editor'></div>"]) {
      expect(press("z", add(html)).defaultPrevented).toBe(false);
    }
    expect(run.undo).not.toHaveBeenCalled();
    for (const html of ["<input type='checkbox'>", "<input type='range'>", "<input readonly>", "<button></button>"]) press("z", add(html));
    expect(run.undo).toHaveBeenCalledTimes(4);
  });
  it("do nothing beneath a dialog, and the browser's own neither", () => {
    add("<div class='ui-dialog-backdrop'><input></div>");
    expect(press("s").defaultPrevented).toBe(true);
    expect(press("w", document.querySelector("input")!).defaultPrevented).toBe(true);
    expect(run.save).not.toHaveBeenCalled();
    expect(run.close).not.toHaveBeenCalled();
  });
  it("run once however long the key is held", () => {
    press("s");
    expect(press("s", document.body, { repeat: true }).defaultPrevented).toBe(true);
    expect(run.save).toHaveBeenCalledTimes(1);
  });
  it("take what is being typed first", () => {
    const input = add("<input>");
    const order: string[] = [];
    input.addEventListener("blur", () => order.push("commit"));
    run.save.mockImplementation(() => order.push("save"));
    input.focus();
    press("s", input);
    expect(order).toEqual(["commit", "save"]);
    expect(document.activeElement).toBe(input);
  });
});

it("commitTyping leaves other controls alone", () => {
  const button = add("<button></button>");
  const blurred = vi.fn();
  button.addEventListener("blur", blurred);
  button.focus();
  commitTyping();
  expect(blurred).not.toHaveBeenCalled();
});
