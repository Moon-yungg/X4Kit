// X4Kit updating itself on Linux, as host/updater.cpp does on Windows and with the same states for the page: look at the
// release's latest.json -> download the AppImage it names under "linux" beside the one that runs (size and SHA-256 as the
// feed says) -> when the window has closed, put it in that one's place and start it. Only looking happens by itself, and
// only with the setting "updates". Anything but an AppImage of a release (build 0) only shows what there is.
"use strict";
const { createHash } = require("node:crypto");
const { createWriteStream, existsSync, readFileSync, rmSync, writeFileSync, renameSync, chmodSync, accessSync, constants } = require("node:fs");
const { once } = require("node:events");
const { spawn } = require("node:child_process");
const path = require("node:path");

const kReleases = "https://github.com/Moon-yungg/X4Kit-Releases/releases/";
const kEvery = 6 * 3600 * 1000;  // between two looks of its own

// for trying it on this computer: a feed of its own (docs/RELEASING.md), which a build of one's own takes as well
const kTest = /^http:\/\/127\.0\.0\.1:\d+\//.exec(process.env.X4KIT_UPDATE_FEED ?? "")?.[0];
const isRelease = (url) => typeof url === "string" && url.startsWith(kTest ?? kReleases) && url.length < 1024 && !url.includes("..") && !/[\s\\\x00-\x20]/.test(url);
const L = (sentence) => sentence;  // marks a sentence of the catalogs (i18n/locales)
const text = (v) => (typeof v === "string" ? v : "");

function compareVersions(a, b) {
  const parts = (v) => v.split(/[-+]/)[0].split(".").map((p) => Math.min(Number(p.replace(/\D/g, "") || 0), 1e9));
  const x = parts(a), y = parts(b);
  for (let i = 0; i < Math.max(x.length, y.length); ++i) if ((x[i] ?? 0) !== (y[i] ?? 0)) return (x[i] ?? 0) < (y[i] ?? 0) ? -1 : 1;
  return 0;
}

const isUpdate = (mine, offered) => {
  if (!mine.build || !offered.build) return false;
  const version = compareVersions(offered.version, mine.version);
  return version > 0 || (version === 0 && offered.build > mine.build);
};

// the rules of host/update_feed.cpp; the file is the one under "linux" (null: this release has none)
function parseFeed(body) {
  if (body.length > 256 * 1024) throw new Error("update feed: too large");
  const feed = JSON.parse(body), linux = feed?.linux;
  const offer = { version: text(feed?.version), build: feed?.build, published: text(feed?.published).slice(0, 40), notes: text(feed?.notes), page: isRelease(feed?.page) ? feed.page : "" };
  if (!offer.version || offer.version.length > 32 || !Number.isSafeInteger(offer.build) || offer.build < 1) throw new Error("update feed: no version");
  if (offer.notes.length > 16 * 1024) throw new Error("update feed: the notes are too long");
  if (!linux) return null;
  if (!isRelease(linux.url)) throw new Error("update feed: the download is not one of X4Kit's releases");
  if (!/^[0-9a-f]{64}$/i.test(text(linux.sha256))) throw new Error("update feed: bad sha256");
  if (!Number.isSafeInteger(linux.size) || linux.size < 1 || linux.size > 2 ** 30) throw new Error("update feed: bad size");
  return { ...offer, url: linux.url, sha256: linux.sha256.toLowerCase(), size: linux.size };
}

class Updates {
  // `fetcher`, `image`, `me`: for the tests
  constructor({ data, changed, fetcher = fetch, image = process.env.APPIMAGE, me }) {
    this.changed = changed;
    this.fetch = fetcher;
    this.note = path.join(data, "updates.json");
    try {
      this.me = me ?? JSON.parse(readFileSync(path.join(__dirname, "version.json"), "utf8"));
    } catch {
      this.me = { version: "0", build: 0 };
    }
    this.image = image && existsSync(image) ? image : "";
    if (!this.image) this.me = { ...this.me, build: 0 };
    if (kTest && this.image) this.me = { ...this.me, build: this.me.build || 1 };
    this.fresh = this.image + ".x4kit-new";
    this.state = "idle";
    this.offer = null;
    this.error = this.detail = "";
    this.received = 0;
    this.stop = null;
    this.prepared = false;
    if (this.image) rmSync(this.fresh, { force: true });  // (of a download that was cut short)
    if (this.read().failed) {
      this.state = "failed";
      this.error = L("The last update could not be installed. X4Kit kept the version you had.");
      this.detail = text(this.read().failed).slice(0, 500);
      this.keep({ failed: undefined });
    }
  }
  read() {
    try {
      return JSON.parse(readFileSync(this.note, "utf8")) ?? {};
    } catch {
      return {};
    }
  }
  keep(values) {
    try {
      writeFileSync(this.note, JSON.stringify({ ...this.read(), ...values }));
    } catch {  // (a full disk: it looks again sooner)
    }
  }
  describe() {
    const { url, sha256, ...offer } = this.offer ?? { version: "", build: 0, published: "", size: 0, notes: "", page: "" };
    return { state: this.me.updates === false ? "none" : this.state, version: this.me.version, build: this.me.build, error: this.error, detail: this.detail, received: this.received, offer };
  }
  set(state, error = "", detail = "") {
    Object.assign(this, { state, error, detail });
    this.changed(this.describe());
  }
  request(method, params) {
    if (this.me.updates === false && method !== "update.state" && method !== "update.check") throw new Error("this X4Kit does not update itself");
    if (method === "update.check") {
      if (this.me.updates !== false && !["checking", "downloading", "ready"].includes(this.state)) void this.check(params.quiet === true);
    } else if (method === "update.download") {
      if (this.state === "available") void this.download(this.offer);
    } else if (method === "update.cancel") this.stop?.abort();
    else if (method === "update.prepare") {
      if (this.state !== "ready") throw new Error("there is no update to install");
      this.prepared = true;  // the page closes the window next
    } else if (method !== "update.state") throw new Error("unknown method " + method);
    return this.describe();
  }
  async check(quiet) {
    if (quiet && (!this.me.build || Date.now() - (Number(this.read().looked) || 0) < kEvery)) return;
    // of its own accord: no answer is no news
    const fail = (error, detail) => { if (!quiet) this.set("failed", error, detail); };
    if (!quiet) this.set("checking");
    let response, body;
    try {
      response = await this.fetch(kTest ? process.env.X4KIT_UPDATE_FEED : kReleases + "latest/download/latest.json", { signal: AbortSignal.timeout(30000), headers: { "User-Agent": "X4Kit" } });
      if (response.status === 404) return fail(L("There is no release of X4Kit yet."), "");
      if (response.status !== 200) return fail(L("GitHub could not be reached."), `HTTP ${response.status}`);
      body = await response.text();
    } catch (e) {
      return fail(L("GitHub could not be reached."), e.cause?.code ?? e.message);
    }
    let offer;
    try {
      offer = parseFeed(body);
    } catch (e) {
      return fail(L("GitHub's answer could not be read."), e.message);
    }
    this.keep({ looked: Date.now() });
    if (offer) this.offer = offer;
    this.set(!offer ? "upToDate" : !this.me.build ? "ownBuild" : isUpdate(this.me, offer) ? "available" : "upToDate");
  }
  async download(offer) {
    try {
      accessSync(path.dirname(this.image), constants.W_OK);
    } catch {
      return this.set("failed", L("X4Kit may not write to its own folder. Download the release yourself and put it there."));
    }
    this.stop = new AbortController();
    this.received = 0;
    this.set("downloading");
    const fail = (error, detail = "") => {
      rmSync(this.fresh, { force: true });
      if (this.stop.signal.aborted) this.set("available");
      else this.set("failed", error, detail);
    };
    const hash = createHash("sha256");
    let out, saving = false;
    try {
      const response = await this.fetch(offer.url, { signal: this.stop.signal, headers: { "User-Agent": "X4Kit" } });
      if (response.status !== 200) return fail(L("The download broke off."), `HTTP ${response.status}`);
      out = createWriteStream(this.fresh, { mode: 0o600 });
      const broken = once(out, "error").then(([e]) => { throw Object.assign(e, { saving: true }); });
      broken.catch(() => {});
      let shown = 0;
      for await (const chunk of response.body) {
        this.received += chunk.length;
        if (this.received > offer.size) break;  // (more than announced: not the file described)
        hash.update(chunk);
        if (!out.write(chunk)) await Promise.race([once(out, "drain"), broken]);
        if (this.received - shown > offer.size / 100) shown = this.received, this.changed(this.describe());
      }
      saving = true;
      await Promise.race([new Promise((done) => out.end(done)), broken]);
    } catch (e) {
      out?.destroy();
      return saving || e.saving ? fail(L("The update could not be saved. Is the disk full?"), e.message) : fail(L("The download broke off."), e.message);
    }
    if (this.stop.signal.aborted || this.received !== offer.size) return fail(L("The download broke off."));
    if (hash.digest("hex") !== offer.sha256) return fail(L("The downloaded file is not the one announced. It was deleted."));
    this.set("ready");
  }
  // after the window: the new file in the place of the one that runs (which stays mounted until it ends), and started
  install(args, start = again) {
    if (!this.prepared) return;
    try {
      chmodSync(this.fresh, 0o755);
      renameSync(this.fresh, this.image);
    } catch (e) {
      this.keep({ failed: e.message });
    }
    start(this.image, args);
  }
}

// (once this X4Kit is gone: until then the new one would find it open)
function again(file, args) {
  spawn("/bin/sh", ["-c", 'while kill -0 "$1" 2>/dev/null; do sleep 0.1; done; shift; exec "$@"', "sh", String(process.pid), file, ...args], { detached: true, stdio: "ignore", cwd: "/" }).unref();
}

module.exports = { Updates, parseFeed, compareVersions, isUpdate };
