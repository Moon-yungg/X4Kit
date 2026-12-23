import { expect, it } from "vitest";
import { fliesFrom } from "./PlayPanel";

it("keys fly the ship wherever nothing else wants them", () => {
  document.body.innerHTML = `<div id="tab" tabindex="-1"><div id="view"><canvas></canvas><button></button><input type="checkbox"><input id="number"></div></div>
    <button id="other"></button><input id="text"><div role="dialog"><p id="said"></p></div>`;
  const at = (s: string) => fliesFrom(document.querySelector(s)!, document.querySelector("#view")!);
  // (a click into the picture leaves the focus on the tab around it)
  for (const s of ["body", "#tab", "canvas", "#view button", "#view input[type=checkbox]"]) expect(at(s), s).toBe(true);
  for (const s of ["#number", "#other", "#text", "#said"]) expect(at(s), s).toBe(false);
});
