// Runs a function of lab.html in a headless Edge of its own (own profile, no window, no camera): node lab.mjs <heads folder> <script.js>
// The script is the body of an async function (lab, save): `lab` is what lab.html offers, save(name, base64 | text)
// writes into the heads folder. Prints what it returns.
import { spawn } from "node:child_process";
import { createServer } from "node:http";
import { mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, extname, join, normalize, resolve } from "node:path";

const root = resolve(import.meta.dirname, "../../..");
const [heads, script] = process.argv.slice(2);
if (!script) {
  console.error("usage: node lab.mjs <heads folder> <script.js>");
  process.exit(2);
}
const mounts = { "/three/": join(root, "frontend/node_modules/three/"), "/mediapipe/": join(root, "third_party/mediapipe/"), "/heads/": resolve(heads) + "\\", "/": import.meta.dirname + "\\" };
const types = { ".html": "text/html", ".js": "text/javascript", ".mjs": "text/javascript", ".wasm": "application/wasm" };
const server = createServer((req, res) => {
  const url = decodeURIComponent(new URL(req.url, "http://x").pathname);
  if (req.method === "POST") {
    const parts = [];
    req.on("data", (d) => parts.push(d)).on("end", () => {
      const file = join(resolve(heads), normalize(url));
      mkdirSync(dirname(file), { recursive: true });
      writeFileSync(file, Buffer.concat(parts));
      res.end("ok");
    });
    return;
  }
  const mount = Object.keys(mounts).find((m) => url.startsWith(m));
  try {
    const data = readFileSync(join(mounts[mount], normalize(url.slice(mount.length) || "lab.html")));
    res.setHeader("content-type", types[extname(url)] ?? (url === "/" ? "text/html" : "application/octet-stream"));
    res.end(data);
  } catch {
    res.statusCode = 404;
    res.end();
  }
});
await new Promise((r) => server.listen(0, "127.0.0.1", r));
const profile = mkdtempSync(join(tmpdir(), "x4lab-"));
const edge = spawn("C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe", ["--headless=new", "--remote-debugging-port=0", `--user-data-dir=${profile}`, "--no-first-run",
  "--use-fake-device-for-media-stream", "--use-angle=d3d11", "--window-size=700,700", `http://127.0.0.1:${server.address().port}/`], { stdio: ["ignore", "ignore", "pipe"] });
let code = 0;
try {
  const port = await new Promise((r, j) => {
    let text = "";
    edge.stderr.on("data", (d) => {
      const m = /ws:\/\/127\.0\.0\.1:(\d+)/.exec((text += d));
      if (m) r(m[1]);
    });
    setTimeout(() => j(new Error("Edge did not start: " + text)), 20000);
  });
  let page;
  for (let i = 0; i < 50 && !page; ++i) {
    page = (await (await fetch(`http://127.0.0.1:${port}/json/list`)).json()).find((t) => t.type === "page" && t.url.startsWith("http://127"));
    if (!page) await new Promise((r) => setTimeout(r, 200));
  }
  const ws = new WebSocket(page.webSocketDebuggerUrl);
  await new Promise((r) => (ws.onopen = r));
  const waiting = new Map();
  let id = 0;
  ws.onmessage = (e) => {
    const m = JSON.parse(e.data);
    if (m.method === "Runtime.exceptionThrown") console.error(m.params.exceptionDetails.exception?.description ?? m.params.exceptionDetails.text);
    if (m.method === "Runtime.consoleAPICalled" && m.params.type === "log") console.error(m.params.args.map((a) => a.value ?? a.description).join(" "));
    waiting.get(m.id)?.(m);
  };
  const send = (method, params = {}) => new Promise((r) => {
    waiting.set(++id, r);
    ws.send(JSON.stringify({ id, method, params }));
  });
  await send("Runtime.enable");
  const run = () => send("Runtime.evaluate", { awaitPromise: true, returnByValue: true, expression: `(async () => {
    for (let i = 0; !window.lab; ++i) if (i > 300) throw new Error("lab.html did not start: " + (window.failed ?? "")); else await new Promise((r) => setTimeout(r, 50));
    const save = (name, data) => fetch("/" + name, { method: "POST", body: data });
    return await (async (lab, save) => { ${readFileSync(script, "utf8")} })(window.lab, save);
  })()` });
  let r = await run();
  // (the page is listed a moment before it has a context to run in)
  for (let i = 0; i < 50 && /context/.test(r.error?.message ?? ""); ++i) {
    await new Promise((f) => setTimeout(f, 200));
    r = await run();
  }
  if (r.error) throw new Error(r.error.message);
  if (r.result.exceptionDetails) throw new Error(r.result.exceptionDetails.exception?.description ?? r.result.exceptionDetails.text);
  console.log(typeof r.result.result.value === "string" ? r.result.result.value : JSON.stringify(r.result.result.value, null, 1));
} catch (e) {
  console.error(e.message);
  code = 1;
}
edge.kill();
server.close();
await new Promise((r) => setTimeout(r, 700));
try {
  rmSync(profile, { recursive: true, force: true });
} catch {}
process.exit(code);
