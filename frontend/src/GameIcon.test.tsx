// @vitest-environment jsdom
// GameIcon against a scripted host: one batch per frame, answers kept, fallback glyph, reload with the game view
import { act } from "react";
import { createRoot } from "react-dom/client";
import { expect, test } from "vitest";
import { Glyph, glyph } from "./icons";

interface Sent {
  id: number;
  method: string;
  params: { names: string[]; size: number };
}

const sent: Sent[] = [];
let listener: (e: { data: unknown }) => void = () => {};
Object.assign(window, {
  IS_REACT_ACT_ENVIRONMENT: true,
  chrome: {
    webview: {
      postMessage: (m: Sent) => sent.push(m),
      addEventListener: (_: string, fn: typeof listener) => (listener = fn),
    },
  },
});
const { GameIcon } = await import("./GameIcon");  // (after the fake host: bridge.ts looks for it once)

const tick = () => act(() => new Promise((r) => setTimeout(r, 5)));
const answer = (m: Sent, tag: string) =>
  act(async () =>
    listener({
      data: {
        type: "response", id: m.id,
        result: { icons: m.params.names.map((n) => (n === "none" ? null : { png: `${tag}${n}` })) },
      },
    }));

test("batches, caches, falls back, reloads", async () => {
  const at = document.body.appendChild(document.createElement("div"));
  const root = createRoot(at);
  const list = (names: string[]) => names.map((n, i) => <GameIcon key={i} name={n} size={20} fallbackGlyph={Glyph.Cube} />);
  await act(async () => root.render(list(["a", "none", "A", ""])));
  await tick();
  expect(sent.length).toBe(1);
  expect(sent[0]).toMatchObject({ method: "icon.many", params: { names: ["a", "none"], size: 20 } });
  // nothing shows while loading, except the glyph where no picture was asked for
  expect(at.querySelectorAll("img").length).toBe(0);
  expect(at.querySelectorAll(".ui-glyph").length).toBe(1);

  await answer(sent[0], "1");
  const pictures = () => [...at.querySelectorAll("img")].map((i) => i.getAttribute("src"));
  expect(pictures()).toEqual(["data:image/png;base64,1a", "data:image/png;base64,1a"]);
  expect([...at.querySelectorAll(".ui-glyph")].map((g) => g.textContent)).toEqual([glyph(Glyph.Cube), glyph(Glyph.Cube)]);

  // known names need no request; a new one asks only for itself
  await act(async () => root.render(list(["none", "a", "b"])));
  await tick();
  expect(sent.length).toBe(2);
  expect(sent[1].params.names).toEqual(["b"]);
  expect(pictures()).toEqual(["data:image/png;base64,1a"]);
  await answer(sent[1], "1");

  // another game view: everything on screen is asked for again, the old pictures stay until then
  await act(async () => listener({ data: { type: "event", name: "game", data: {} } }));
  await tick();
  expect(sent[2].params.names).toEqual(["none", "a", "b"]);
  expect(pictures().length).toBe(2);
  await answer(sent[2], "2");
  expect(pictures()).toEqual(["data:image/png;base64,2a", "data:image/png;base64,2b"]);

  // a host that fails: the glyph, and the next one shown asks again
  await act(async () => root.render(list(["c"])));
  await tick();
  await act(async () => listener({ data: { type: "error", id: sent[3].id, message: "x" } }));
  expect(at.querySelectorAll(".ui-glyph").length).toBe(1);
  await act(async () => root.render(list(["d", "c"])));
  await tick();
  expect(sent[4].params.names).toEqual(["d", "c"]);
  await act(async () => root.unmount());
});

test("long lists go out in parts", async () => {
  const from = sent.length;
  const root = createRoot(document.createElement("div"));
  await act(async () => root.render(Array.from({ length: 150 }, (_, i) => <GameIcon key={i} name={`n${i}`} />)));
  await tick();
  expect(sent.slice(from).map((s) => s.params.names.length)).toEqual([64, 64, 22]);
  await act(async () => root.unmount());
});
