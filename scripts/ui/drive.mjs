// Drives the X4Kit editor's page through WebView2's DevTools protocol: no mouse, no keyboard, no focus taken from the
// user. Starts X4Kit.exe with --automation <port> --offscreen (a window outside every monitor; --visible shows it
// without taking the focus, --minimized keeps it on the taskbar but then it does not paint), runs the steps, closes it.
//
//   node scripts/ui/drive.mjs [--exe build/release/bin/X4Kit.exe] [--port 9333] [--attach] [--keep]
//                             [--visible | --minimized] [--args "--project C:/p"] <steps.json | inline JSON>
//
// Steps: an array of [command, ...args]:
//   ["wait", selector, timeoutMs?]      until an element matches (selector: CSS, or text=Exact visible text)
//   ["click", selector]                 element.click()
//   ["fill", selector, text]            set an input's/textarea's value the way React sees typing
//   ["fill", "monaco", text]            replace the text of the editable Monaco editor (window.__x4kitEditor, which
//                                       CodeEditor.tsx sets); its change event reaches the page as an edit would
//   ["press", selector, "Enter"]        a key press on an element (an offscreen window gets no focus, so leaving a
//                                       field does not happen by itself: Enter commits it)
//   ["text", "monaco"]                  prints that editor's text
//   ["drag", selector, dx, dy, ox?, oy?] press, move and release the page's mouse there, ox, oy beside its middle (0, 0: a real click)
//   ["fly", selector, dx, dy, codes, ms]  the right button held in a 3D view: looks around by dx, dy, then keys held
//   ["eval", "js expression"]           prints the JSON result
//   ["text", selector]                  prints the element's innerText
//   ["screenshot", "file.png"]          the page as PNG
//   ["viewport", width, height, scale?] the page laid out for a window of that size (pictures larger than the window)
//   ["focus", selector?]                the page behaves as if its window had the focus (Monaco's suggestions need it)
//   ["hold", code or codes, ms]        keys held down, by their code ("KeyW", "Space"), wherever the focus is
//   ["type", text]                      key presses into the page's focused element, after "focus"
//   ["pick", path or null]              what the next folder or file dialog answers (none opens in an automated run: without
//                                       this it counts as cancelled); several wait in their order
//   ["sleep", ms]
// On Linux --exe is the AppImage; without a screen run it under xvfb-run.
// Prints one line per step; exits 1 on the first failing step.
import { spawn } from "node:child_process";
import { readFileSync, writeFileSync, existsSync } from "node:fs";

const argv = process.argv.slice(2);
const opt = { exe: "build/release/bin/X4Kit.exe", port: 9333, attach: false, keep: false, show: "--offscreen", args: "" };
let stepsArg;
for (let i = 0; i < argv.length; i++) {
  const a = argv[i];
  if (a === "--exe") opt.exe = argv[++i];
  else if (a === "--port") opt.port = Number(argv[++i]);
  else if (a === "--attach") opt.attach = true;
  else if (a === "--keep") opt.keep = true;
  else if (a === "--visible") opt.show = "--no-activate";
  else if (a === "--minimized") opt.show = "--minimized";
  else if (a === "--args") opt.args = argv[++i];
  else stepsArg = a;
}
if (!stepsArg) {
  console.error("usage: node scripts/ui/drive.mjs [options] <steps.json | inline JSON>");
  process.exit(2);
}
const steps = JSON.parse(existsSync(stepsArg) ? readFileSync(stepsArg, "utf8") : stepsArg);

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
let child = null;
if (!opt.attach) {
  const extra = opt.args.match(/(?:[^\s"]+|"[^"]*")+/g)?.map((s) => s.replace(/^"|"$/g, "")) ?? [];
  const args = ["--automation", String(opt.port), opt.show, ...extra];
  child = spawn(opt.exe, args, { detached: false, stdio: "ignore" });
}

// the page target of the editor (the only page on that port)
async function target() {
  for (let i = 0; i < 150; i++) {
    try {
      const list = await (await fetch(`http://127.0.0.1:${opt.port}/json/list`)).json();
      const page = list.find((t) => t.type === "page" && t.url.startsWith("https://x4kit.local/"));
      if (page) return page.webSocketDebuggerUrl;
    } catch {}
    await sleep(200);
  }
  throw new Error("the editor's DevTools port did not answer");
}

const ws = new WebSocket(await target());
await new Promise((r, j) => {
  ws.onopen = r;
  ws.onerror = () => j(new Error("websocket failed"));
});
// (WebView2's channel, or that of the Linux window)
const kPost = "((m) => window.x4kitWindow ? window.x4kitWindow.send(JSON.stringify(m)) : window.chrome.webview.postMessage(m))";
let nextId = 1;
const pending = new Map();
ws.onmessage = (e) => {
  const m = JSON.parse(e.data);
  if (m.id && pending.has(m.id)) {
    const p = pending.get(m.id);
    pending.delete(m.id);
    m.error ? p.reject(new Error(m.error.message)) : p.resolve(m.result);
  }
};
const send = (method, params = {}) =>
  new Promise((resolve, reject) => {
    const id = nextId++;
    pending.set(id, { resolve, reject });
    ws.send(JSON.stringify({ id, method, params }));
  });

// (a file field would open Windows' dialog on the user's screen)
await send("Page.enable");
await send("Page.setInterceptFileChooserDialog", { enabled: true });

// runs in the page: find by CSS or by exact visible text
const FIND = `(sel) => {
  if (sel.startsWith("text=")) {
    const want = sel.slice(5);
    const all = [...document.querySelectorAll("button, a, label, span, h2, li, [role=tab], .tree-name")];
    const plain = (s) => (s ?? "").replace(/[\\u{E000}-\\u{F8FF}\\u{F0000}-\\u{10FFFF}]/gu, "").trim();  // without icon glyphs
    const hit = all.find((e) => plain(e.innerText) === want);
    return hit?.closest("button, [role=tab], a, li") ?? hit ?? null;
  }
  return document.querySelector(sel);
}`;
async function evalPage(expr) {
  const r = await send("Runtime.evaluate", { expression: expr, awaitPromise: true, returnByValue: true });
  if (r.exceptionDetails) throw new Error(r.exceptionDetails.exception?.description ?? r.exceptionDetails.text);
  return r.result.value;
}
const onEl = (sel, body) => evalPage(`(() => { const el = (${FIND})(${JSON.stringify(sel)}); if (!el) throw new Error("no element " + ${JSON.stringify(sel)}); ${body} })()`);

let failed = false;
try {
  for (const [cmd, ...a] of steps) {
    if (cmd === "wait") {
      const until = Date.now() + (a[1] ?? 30000);
      while (!(await evalPage(`!!(${FIND})(${JSON.stringify(a[0])})`))) {
        if (Date.now() > until) throw new Error(`timeout waiting for ${a[0]}`);
        await sleep(150);
      }
      console.log(`wait ${a[0]}: ok`);
    } else if (cmd === "click") {
      await onEl(a[0], "el.click(); return true;");
      console.log(`click ${a[0]}: ok`);
    } else if (cmd === "fill" && a[0] === "monaco") {
      await evalPage(`(() => { const ed = window.__x4kitEditor; if (!ed) throw new Error("no editable Monaco editor");
        ed.setValue(${JSON.stringify(a[1])}); return true; })()`);
      console.log("fill monaco: ok");
    } else if (cmd === "text" && a[0] === "monaco") {
      const v = await evalPage(`(() => { const ed = window.__x4kitEditor; if (!ed) throw new Error("no editable Monaco editor"); return ed.getValue(); })()`);
      console.log(`text monaco: ${JSON.stringify(v)}`);
    } else if (cmd === "fill") {
      // React tracks the value through the native setter; an input event then reaches onChange
      await onEl(a[0], `const proto = el instanceof HTMLTextAreaElement ? HTMLTextAreaElement.prototype : HTMLInputElement.prototype;
        Object.getOwnPropertyDescriptor(proto, "value").set.call(el, ${JSON.stringify(a[1])});
        el.dispatchEvent(new Event("input", { bubbles: true })); return true;`);
      console.log(`fill ${a[0]}: ok`);
    } else if (cmd === "press") {
      await onEl(a[0], `el.dispatchEvent(new KeyboardEvent("keydown", { key: ${JSON.stringify(a[1])}, bubbles: true, cancelable: true })); return true;`);
      console.log(`press ${a[0]} ${a[1]}: ok`);
    } else if (cmd === "eval") {
      console.log(`eval: ${JSON.stringify(await evalPage(a[0]))}`);
    } else if (cmd === "text") {
      console.log(`text ${a[0]}: ${JSON.stringify(await onEl(a[0], "return el.innerText;"))}`);
    } else if (cmd === "screenshot") {
      const r = await Promise.race([
        send("Page.captureScreenshot", { format: "png" }),
        sleep(15000).then(() => { throw new Error("no frame in 15 s (a minimized window does not paint)"); }),
      ]);
      writeFileSync(a[0], Buffer.from(r.data, "base64"));
      console.log(`screenshot ${a[0]}: ok`);
    } else if (cmd === "drag") {
      // through the page's DevTools protocol: the user's own pointer stays where it is
      const [x, y] = await evalPage(`(() => { const r = document.querySelector(${JSON.stringify(a[0])}).getBoundingClientRect(); return [r.x + r.width / 2 + ${a[3] ?? 0}, r.y + r.height / 2 + ${a[4] ?? 0}]; })()`);
      const mouse = (type, px, py, buttons) => send("Input.dispatchMouseEvent", { type, x: px, y: py, button: "left", buttons, clickCount: 1 });
      if (a[3] || a[4]) await mouse("mouseMoved", x, y, 0);  // (what lies there notices the pointer first)
      await mouse("mousePressed", x, y, 1);
      if (a[1] || a[2]) for (let i = 1; i <= 8; i++) await mouse("mouseMoved", x + (a[1] * i) / 8, y + (a[2] * i) / 8, 1);
      await mouse("mouseReleased", x + (a[1] ?? 0), y + (a[2] ?? 0), 0);
      console.log(`drag ${a[0]}: ok`);
    } else if (cmd === "fly") {
      const [x, y] = await evalPage(`(() => { const r = document.querySelector(${JSON.stringify(a[0])}).getBoundingClientRect(); return [r.x + r.width / 2, r.y + r.height / 2]; })()`);
      const mouse = (type, px, py, buttons) => send("Input.dispatchMouseEvent", { type, x: px, y: py, button: "right", buttons, clickCount: 1 });
      const keys = [a[3] ?? []].flat(), key = (type) => keys.reduce((p, code) => p.then(() => send("Input.dispatchKeyEvent", { type, code, key: code.slice(3).toLowerCase(), windowsVirtualKeyCode: code.charCodeAt(code.length - 1) })), Promise.resolve());
      await send("Emulation.setFocusEmulationEnabled", { enabled: true });
      await mouse("mousePressed", x, y, 2);
      for (let i = 1; i <= 8; i++) await mouse("mouseMoved", x + (a[1] * i) / 8, y + (a[2] * i) / 8, 2);
      await key("rawKeyDown");
      await sleep(a[4] ?? 500);
      await key("keyUp");
      await mouse("mouseReleased", x + a[1], y + a[2], 0);
      console.log(`fly ${a[0]}: ok`);
    } else if (cmd === "focus") {
      // the page believes its window has the focus (popups such as Monaco's suggestions need it); the real focus stays where it is
      await send("Emulation.setFocusEmulationEnabled", { enabled: true });
      if (a[0]) await onEl(a[0], "el.focus(); return true;");
      console.log(`focus ${a[0] ?? ""}: ok`);
    } else if (cmd === "type") {
      // key presses into the page's focused element (after "focus"), through the DevTools protocol like "drag"
      for (const text of a[0]) {
        await send("Input.dispatchKeyEvent", { type: "keyDown", text, key: text, unmodifiedText: text });
        await send("Input.dispatchKeyEvent", { type: "keyUp", key: text });
      }
      console.log(`type ${a[0]}: ok`);
    } else if (cmd === "hold") {
      // keys by their code (KeyW, ArrowLeft, Space), held for a while, to wherever the page's focus is
      const vk = (c) => ({ Space: 32, ArrowLeft: 37, ArrowUp: 38, ArrowRight: 39, ArrowDown: 40, ShiftLeft: 16 })[c] ?? c.charCodeAt(c.length - 1);
      const keyOf = (c) => (c === "Space" ? " " : c.startsWith("Key") ? c.slice(3).toLowerCase() : c.replace(/Left$|Right$/, (m) => (c.startsWith("Shift") ? "" : m)));
      await send("Emulation.setFocusEmulationEnabled", { enabled: true });
      for (const code of [a[0]].flat()) await send("Input.dispatchKeyEvent", { type: "rawKeyDown", code, key: keyOf(code), windowsVirtualKeyCode: vk(code) });
      await sleep(a[1] ?? 500);
      for (const code of [a[0]].flat()) await send("Input.dispatchKeyEvent", { type: "keyUp", code, key: keyOf(code), windowsVirtualKeyCode: vk(code) });
      console.log(`hold ${a[0]}: ok`);
    } else if (cmd === "viewport") {
      await send("Emulation.setDeviceMetricsOverride", { width: a[0], height: a[1], deviceScaleFactor: a[2] ?? 1, mobile: false });
      console.log(`viewport ${a[0]} x ${a[1]}: ok`);
    } else if (cmd === "pick") {
      await evalPage(`${kPost}({ type: "automationPick", path: ${JSON.stringify(a[0] ?? null)} }), true`);
      console.log(`pick ${a[0] ?? "nothing"}: ok`);
    } else if (cmd === "sleep") {
      await sleep(a[0]);
    } else throw new Error(`unknown step ${cmd}`);
  }
} catch (e) {
  console.error(`FAILED: ${e.message}`);
  failed = true;
}
if (child && !opt.keep) {
  // closed in order first: what it is writing gets finished, and the open mod does not count as one X4Kit crashed with
  const gone = new Promise((r) => child.once("exit", r));
  await evalPage(`${kPost}({ type: "command", name: "close" }), true`).catch(() => {});
  if (child.exitCode === null) await Promise.race([gone, sleep(8000)]);
  if (child.exitCode === null) child.kill();
}
ws.close();
process.exit(failed ? 1 : 0);
