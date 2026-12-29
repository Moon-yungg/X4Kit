// X4Kit's window on Linux: Electron shows the page of bin/web and x4kit-host (host/linux/host_main.cpp) does the work, as
// host_window.cpp with WebView2 does on Windows. The page is the same one. docs/EDITOR.md, "Linux"
//   --game, --project, --data, --test-bench, --automation, --fake-camera, --offscreen, --no-activate, --minimized: host/main.cpp; --graphics: graphics.cjs
"use strict";
const { app, BrowserWindow, Menu, dialog, nativeTheme, protocol, session, ipcMain } = require("electron");
const { spawn } = require("node:child_process");
const { createReadStream, promises: fs, existsSync, readFileSync, mkdirSync } = require("node:fs");
const { Readable } = require("node:stream");
const os = require("node:os");
const path = require("node:path");
const { FrameReader } = require("./frames.cjs");
const { themeIcon } = require("./icons.cjs");
const { again } = require("./again.cjs");
const { Graphics } = require("./graphics.cjs");
const { Updates } = require("./updates.cjs");

const L = (sentence) => sentence;  // marks a sentence of the catalogs (i18n/locales)
const kPage = "https://x4kit.local/", kFilms = "https://films.x4kit.local/";
const kMaxLent = 800_000_000;  // of answers the page has not fetched yet; the largest one is 160 MB
const kTypes = { ".html": "text/html; charset=utf-8", ".js": "text/javascript; charset=utf-8", ".mjs": "text/javascript; charset=utf-8", ".css": "text/css; charset=utf-8", ".json": "application/json; charset=utf-8",
                 ".wasm": "application/wasm", ".svg": "image/svg+xml", ".png": "image/png", ".webp": "image/webp", ".jpg": "image/jpeg", ".ttf": "font/ttf", ".woff2": "font/woff2" };

const argv = process.argv.slice(app.isPackaged ? 1 : 2);
const valueOf = (name) => { const at = argv.indexOf(name); return at >= 0 ? argv[at + 1] : undefined; };
const port = Number(valueOf("--automation") ?? 0), offscreen = argv.includes("--offscreen"), quiet = port > 0 || offscreen;
const bin = process.env.X4KIT_BIN ?? path.join(app.isPackaged ? path.dirname(process.execPath) : path.join(__dirname, ".."), app.isPackaged ? "bin" : "build/linux/bin");
const data = path.resolve(valueOf("--data") ?? path.join(process.env.XDG_CONFIG_HOME || path.join(os.homedir(), ".config"), "x4kit"));

mkdirSync(data, { recursive: true });
app.setPath("userData", path.join(data, "Electron"));
app.commandLine.appendSwitch("enable-unsafe-swiftshader");  // the 3D views also where no driver does WebGL; the page is only ever X4Kit's own
const graphics = new Graphics({ file: path.join(data, "graphics.json"), engine: process.versions.electron, forced: valueOf("--graphics") });
for (const [name, value] of graphics.switches()) value ? app.commandLine.appendSwitch(name, value) : app.commandLine.appendSwitch(name);
if (port > 0 && port < 65536) {
  app.commandLine.appendSwitch("remote-debugging-port", String(port));
  app.commandLine.appendSwitch("remote-debugging-address", "127.0.0.1");
  app.commandLine.appendSwitch("disable-renderer-backgrounding");
  app.commandLine.appendSwitch("disable-backgrounding-occluded-windows");  // (--offscreen: beside the screen is not hidden)
  app.commandLine.appendSwitch("use-fake-device-for-media-stream");
  const clip = valueOf("--fake-camera");
  if (clip) app.commandLine.appendSwitch("use-file-for-fake-video-capture", path.resolve(clip));
}

let win = null, host = null, updates = null;
let closing = false, asked = false;  // the page has agreed to close; it was asked and has not answered
let cameraUntil = 0, microphoneUntil = 0;
let exitCode = 0, restart = false;
const picks = [], films = new Map(), lent = new Map();

const toPage = (message) => { if (win && !win.isDestroyed()) win.webContents.send("message", typeof message === "string" ? message : JSON.stringify(message)); };
const toHost = (message) => { if (host?.stdin.writable) host.stdin.write((typeof message === "string" ? message : JSON.stringify(message)) + "\n"); };

// a sentence of the window itself in the system's language, from the page's catalogs
function said(english) {
  try {
    const [base, land = ""] = app.getLocale().split("-");  // (as nearestLanguage in frontend/src/i18n.ts)
    const language = base === "pt" ? "pt-BR" : base === "zh" ? (/hant|tw|hk|mo/i.test(land) ? "zh-TW" : "zh-CN") : base;
    return JSON.parse(readFileSync(path.join(bin, "web", "locales", `${language}.json`), "utf8"))[english] || english;
  } catch {
    return english;
  }
}

function giveUp(sentence, detail) {
  console.error(sentence, detail ?? "");
  if (!quiet) dialog.showErrorBox("X4Kit", said(sentence) + (detail ? `\n\n${detail}` : ""));
  exitCode = 1;
  closing = true;
  app.quit();
}

function startHost() {
  const args = [];
  for (const name of ["--game", "--project", "--data", "--test-bench", "--automation"])
    argv.forEach((a, i) => { if (a === name && argv[i + 1] !== undefined) args.push(name, argv[i + 1]); });
  host = spawn(path.join(bin, "x4kit-host"), args, { stdio: ["pipe", "pipe", "inherit"] });
  host.on("error", (e) => giveUp(L("X4Kit's program part could not be started."), e.message));
  host.on("exit", (code, signal) => { if (!closing) giveUp(L("X4Kit's program part has stopped. What was saved is safe."), signal ?? `${code}`); });
  host.stdin.on("error", () => {});
  const frames = new FrameReader((text) => {
    if (!text.startsWith('{"') || !text.includes('"type":"host"')) return toPage(text);
    const message = JSON.parse(text);
    if (message.type !== "host") return toPage(text);  // (those words in a mod's text)
    if (message.name === "film") films.set(String(message.number), message.path);
    if (message.name === "screenshot") void screenshot(message.token);
  }, (number, bytes) => {
    // what a page that was loaded anew never fetched must not stay for good
    let kept = bytes.length;
    for (const b of lent.values()) kept += b.length;
    for (const [n, b] of lent) {
      if (kept <= kMaxLent && lent.size < 64) break;
      kept -= b.length;
      lent.delete(n);
    }
    lent.set(number, bytes);
  });
  host.stdout.on("data", (chunk) => {
    try {
      frames.add(chunk);
    } catch (e) {
      giveUp(L("X4Kit's program part has stopped. What was saved is safe."), e.message);
    }
  });
}

async function screenshot(token) {
  const reply = { type: "hostReply", token };
  try {
    if (win.isMinimized()) reply.message = "The X4Kit window is minimized";
    else reply.result = { png: (await win.webContents.capturePage()).toPNG().toString("base64") };
  } catch {
    reply.message = "no picture of the window";
  }
  toHost(reply);
}

// everything the page loads: its own files, films and lent bytes. Nothing comes from the network
async function serve(request) {
  const gone = (status = 404) => new Response(null, { status, headers: { "Access-Control-Allow-Origin": kPage.slice(0, -1) } });
  const url = new URL(request.url);
  if (request.url.startsWith(kPage)) {
    const web = path.join(bin, "web"), file = path.join(web, decodeURIComponent(url.pathname));
    if (!file.startsWith(web + path.sep)) return gone();
    try {
      return new Response(await fs.readFile(file), { headers: { "Content-Type": kTypes[path.extname(file)] ?? "application/octet-stream", "Cache-Control": "no-cache" } });
    } catch {
      return gone();
    }
  }
  if (!request.url.startsWith(kFilms)) return gone(403);
  if (url.pathname.startsWith("/bytes/")) {
    const number = url.pathname.slice(7), bytes = lent.get(number);
    lent.delete(number);
    return bytes ? new Response(bytes, { headers: { "Content-Type": "application/octet-stream", "Cache-Control": "no-store", "Content-Length": String(bytes.length), "Access-Control-Allow-Origin": kPage.slice(0, -1) } }) : gone();
  }
  // a film as the player asks for it: from a byte on, read from the file as it plays
  const film = films.get(/^\/(\d+)\.mkv$/.exec(url.pathname)?.[1] ?? "");
  try {
    const { size } = await fs.stat(film), range = /^bytes=(\d+)-(\d*)$/.exec(request.headers.get("Range") ?? "");
    const from = range ? Number(range[1]) : 0, to = range?.[2] ? Math.min(Number(range[2]), size - 1) : size - 1;
    if (from > to) return gone();
    const headers = { "Content-Type": "video/x-matroska", "Accept-Ranges": "bytes", "Content-Length": String(to - from + 1) };
    if (range) headers["Content-Range"] = `bytes ${from}-${to}/${size}`;
    return new Response(Readable.toWeb(createReadStream(film, { start: from, end: to })), { status: range ? 206 : 200, headers });
  } catch {
    return gone();
  }
}

async function pick(message) {
  const { title, kind, patterns } = message.params ?? {};
  let result = null;
  if (quiet) result = picks.shift() ?? null;
  else {
    const file = message.method === "dialog.pickFile", extensions = String(patterns ?? "").split(";").map((p) => p.replace(/^\*\./, "")).filter(Boolean);
    const answer = await dialog.showOpenDialog(win, { title: title || undefined, properties: [file ? "openFile" : "openDirectory"],
      // (Linux tells .GLB from .glb)
      filters: file && extensions.length ? [{ name: String(kind ?? ""), extensions: extensions.flatMap((e) => [e, e.toUpperCase()]) }] : undefined });
    result = answer.canceled ? null : (answer.filePaths[0] ?? null);
  }
  toPage({ type: "response", id: message.id, result });
}

// the desktop's icon for a name: RGBA as host/icons.cpp gives it. Electron knows file types only; a folder and a name
// without a type come from the desktop's icon theme (icons.cjs) and are drawn by the page's engine, which reads SVG as well
async function icon({ name = "", directory = false }) {
  const base = path.basename(String(name));
  let picture = null;
  if (!directory && path.extname(base)) picture = await app.getFileIcon("/" + base, { size: "small" }).then((i) => (i.isEmpty() ? null : i.toDataURL()), () => null);
  if (!picture) {
    const file = await themeIcon(directory ? ["folder", "inode-directory"] : ["text-x-generic", "unknown"], directory ? "places" : "mimetypes");
    if (!file) return null;
    picture = `data:image/${file.endsWith(".svg") ? "svg+xml" : "png"};base64,${(await fs.readFile(file)).toString("base64")}`;
  }
  const rgba = await win.webContents.executeJavaScriptInIsolatedWorld(999, [{ code: `(async () => {
    const image = new Image(16, 16);
    image.src = ${JSON.stringify(picture)};
    await image.decode();
    const context = Object.assign(document.createElement("canvas"), { width: 16, height: 16 }).getContext("2d");
    context.imageSmoothingQuality = "high";
    context.drawImage(image, 0, 0, 16, 16);
    return btoa(String.fromCharCode(...context.getImageData(0, 0, 16, 16).data));
  })()` }]);
  return { width: 16, height: 16, rgba };
}

async function answer(message, work) {
  try {
    toPage({ type: "response", id: message.id, result: (await work()) ?? null });
  } catch (e) {
    toPage({ type: "error", id: message.id, message: e.message });
  }
}

function onMessage(text) {
  const message = JSON.parse(text), { type, method = "", name } = message;
  if (type === "request") {
    if (method === "dialog.pickFolder" || method === "dialog.pickFile") void pick(message);
    else if (method === "capture.allow") void answer(message, () => { if (message.params?.microphone) microphoneUntil = Date.now() + 5000; else cameraUntil = Date.now() + 5000; return true; });
    else if (method === "files.icon") void answer(message, () => icon(message.params ?? {}).catch(() => null));
    else if (method.startsWith("update.")) void answer(message, () => updates.request(method, message.params ?? {}));
    else toHost(text);
  } else if (type === "mcpReply") toHost(text);
  else if (type === "theme") nativeTheme.themeSource = message.dark === false ? "light" : "dark";
  else if (type === "command" && name === "closeAsked") asked = false;
  else if (type === "command" && name === "close") { closing = true; win.close(); }
  else if (type === "command" && name === "devtools" && !quiet) win.webContents.openDevTools();
  else if (type === "automationPick" && quiet) picks.push(message.path ?? null);
}

function guard(ses) {
  const ours = (url) => String(url ?? "").startsWith(kPage);
  ses.protocol.handle("https", serve);
  // (whatever is not https has no business here: the network stays out)
  ses.webRequest.onBeforeRequest((d, done) => done({ cancel: !/^(https|blob|data|devtools|chrome-extension):/.test(d.url) }));
  // the camera only for a moment after its button was pressed, the microphone never; nothing is remembered
  // each only for a moment after its own button was pressed
  const given = (kind) => Date.now() < (kind === "video" ? cameraUntil : kind === "audio" ? microphoneUntil : 0) && !(port > 0 && !valueOf("--fake-camera"));
  ses.setPermissionRequestHandler((_, what, done, d) =>
    done(ours(d.requestingUrl) && (what === "media" ? d.mediaTypes?.length === 1 && given(d.mediaTypes[0]) : what === "fullscreen" || what === "clipboard-sanitized-write" || what === "pointerLock")));
  ses.setPermissionCheckHandler((_, what, origin, d) => ours(origin.endsWith("/") ? origin : origin + "/") && (what === "media" ? d.mediaType === "video" || d.mediaType === "audio" : what === "fullscreen" || what === "clipboard-sanitized-write" || what === "pointerLock"));
}

// right after the start, before anything could be edited
async function lookAtGraphics(page) {
  const works = await page.executeJavaScriptInIsolatedWorld(998, [{ code: `(() => {
    const context = document.createElement("canvas").getContext("webgl2");
    context?.getExtension("WEBGL_lose_context")?.loseContext();
    return !!context;
  })()` }]).catch(() => true);  // (the window went meanwhile)
  // X4KIT_TEST_NO_3D: ways that are to count as failed, for trying this out
  const failed = !works || (process.env.X4KIT_TEST_NO_3D ?? "").split(",").includes(graphics.way);
  if (failed) console.error("no WebGL 2, graphics:", graphics.way, JSON.stringify(app.getGPUFeatureStatus()));
  if (closing || !graphics.looked(!failed)) return;
  console.error("starting again with graphics:", graphics.way);
  restart = closing = true;
  win.close();
}

function createWindow() {
  win = new BrowserWindow({
    width: 1500, height: 950, show: false, backgroundColor: "#01060f", title: "X4Kit", icon: path.join(__dirname, "icon.png"), skipTaskbar: offscreen,
    ...(offscreen ? { x: -4000, y: 0 } : {}),
    webPreferences: { preload: path.join(__dirname, "preload.cjs"), sandbox: true, contextIsolation: true, nodeIntegration: false, spellcheck: false, backgroundThrottling: !quiet },
  });
  if (offscreen || argv.includes("--no-activate")) win.showInactive();
  else if (argv.includes("--minimized")) win.minimize();
  else win.show();
  const page = win.webContents;
  let loaded = false;
  page.on("did-finish-load", () => {
    loaded = true;
    void lookAtGraphics(page);
  });
  page.on("will-navigate", (e, url) => { if (!url.startsWith(kPage)) e.preventDefault(); });  // (a file dropped on the window, too)
  page.setWindowOpenHandler(() => ({ action: "deny" }));
  page.on("before-input-event", (e, key) => {
    if (key.type !== "keyDown" || !key.control || key.alt) return;
    const zoom = page.getZoomFactor(), next = key.key === "+" || key.key === "=" ? Math.min(zoom * 1.1, 3) : key.key === "-" ? Math.max(zoom / 1.1, 0.5) : key.key === "0" ? 1 : 0;
    if (!next) return;
    page.setZoomFactor(next);
    e.preventDefault();
  });
  page.on("render-process-gone", (_, d) => { if (!closing) giveUp(L("X4Kit's window has stopped. What was saved is safe."), d.reason); });
  win.on("close", (e) => {
    // the page asks first, it knows what is not saved. One that never came up or does not answer must not keep the
    // window open: the second try closes
    if (closing || !loaded || asked) return void (closing = true);
    e.preventDefault();
    asked = true;
    toPage({ type: "event", name: "window.close", data: null });
  });
  void win.loadURL(kPage + "index.html");
}

ipcMain.on("message", (e, text) => {
  if (e.senderFrame?.url.startsWith(kPage) && typeof text === "string")
    try {
      onMessage(text);
    } catch (error) {  // (a message that is not as the page writes them)
      console.error(error);
    }
});

if (!app.requestSingleInstanceLock()) app.exit(0);  // (two windows cannot share one profile: the one that is open comes to the front)
else {
  app.on("second-instance", () => {
    if (!win || quiet) return;
    if (win.isMinimized()) win.restore();
    win.focus();
  });
  app.on("window-all-closed", () => {
    closing = true;
    // what is being written is finished first: the host ends when its input does
    const end = () => { updates?.install(argv); if (restart) again(process.env.APPIMAGE || process.execPath, app.isPackaged ? argv : [process.argv[1], ...argv]); app.exit(exitCode); };
    if (!host || host.exitCode !== null || host.signalCode !== null || !host.pid) return end();
    host.once("exit", end);
    host.stdin.end();
  });
  app.whenReady().then(() => {
    if (!existsSync(path.join(bin, "web", "index.html"))) return giveUp(L("X4Kit is not complete: its page is missing."), bin);
    Menu.setApplicationMenu(null);  // (with it its shortcuts: a reload would lose every unsaved edit)
    guard(session.defaultSession);
    updates = new Updates({ data, changed: (state) => toPage({ type: "event", name: "update", data: state }) });
    startHost();
    createWindow();
  });
}
