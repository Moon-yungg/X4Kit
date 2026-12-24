// frames of x4kit-host, icons of the desktop's theme and the updates of the AppImage: node --test linux/
import assert from "node:assert/strict";
import { createHash } from "node:crypto";
import { existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, statSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { test } from "node:test";
import icons from "./icons.cjs";
import frames from "./frames.cjs";
import graphics from "./graphics.cjs";
import updates from "./updates.cjs";

const { FrameReader } = frames, { Updates, parseFeed, compareVersions, isUpdate } = updates;
const kReleases = "https://github.com/Moon-yungg/X4Kit-Releases/releases/";

test("frames come in any pieces", () => {
  const big = Buffer.alloc(100_000, 7), said = '{"a":"\u00e4\\n"}';
  const all = Buffer.concat([Buffer.from(`J ${Buffer.byteLength(said)}\n${said}J 0\nB 12 ${big.length}\n`), big, Buffer.from("J 2\n{}")]);
  for (const step of [1, 7, 65536, all.length]) {
    const got = [];
    const reader = new FrameReader((t) => got.push(t), (n, b) => got.push([n, b.equals(big)]));
    for (let i = 0; i < all.length; i += step) reader.add(all.subarray(i, i + step));
    assert.deepEqual(got, [said, "", ["12", true], "{}"]);
  }
  assert.throws(() => new FrameReader(() => {}, () => {}).add(Buffer.from("hello\n")));
  assert.throws(() => new FrameReader(() => {}, () => {}).add(Buffer.alloc(100, 65)));
});

const file = Buffer.from("a new X4Kit"), sha256 = createHash("sha256").update(file).digest("hex");
const feed = (linux = {}, rest = {}) => JSON.stringify({ version: "1.2.0", build: 7, notes: "n", page: "https://example.com/", linux: { url: kReleases + "download/v1.2.0/X4Kit.AppImage", sha256, size: file.length, ...linux }, ...rest });

test("another way to 3D is looked for once", () => {
  const dir = mkdtempSync(join(tmpdir(), "x4kit-graphics-")), at = join(dir, "graphics.json");
  const start = (more = {}) => new graphics.Graphics({ file: at, engine: "1", x11: true, ...more });
  assert.equal(start().looked(true), false);
  assert.ok(!existsSync(at));  // (nothing to remember where all is well)
  assert.equal(start().looked(false), true);
  assert.equal(start().way, "x11");
  assert.equal(start().looked(false), true);
  assert.equal(start().looked(true), false);
  assert.equal(start().way, "software");
  assert.equal(start().looked(false), false);  // what once worked is not left for a bad moment
  assert.equal(start({ engine: "2" }).way, "default");
  assert.equal(start({ forced: "x11" }).way, "x11");
  assert.equal(start({ forced: "x11" }).looked(false), false);
  rmSync(at);
  assert.equal(start({ x11: false }).looked(false), true);
  assert.equal(start().way, "software");
  assert.equal(start().looked(false), false);  // none works: no more starts
  assert.equal(start().way, "default");
  assert.equal(start().looked(false), false);
  assert.equal(new graphics.Graphics({ file: join(dir, "no", "where"), engine: "1" }).looked(false), false);
  rmSync(dir, { recursive: true });
});

test("the feed is checked", () => {
  assert.equal(parseFeed(feed()).size, file.length);
  assert.equal(parseFeed(feed()).page, "");
  assert.equal(parseFeed(JSON.stringify({ version: "1.0", build: 1 })), null);
  for (const bad of [{ url: "https://example.com/x" }, { url: kReleases + "../../x" }, { sha256: "12" }, { size: 0 }, { size: 2 ** 31 }, { size: "10" }]) assert.throws(() => parseFeed(feed(bad)), JSON.stringify(bad));
  for (const bad of ["", "[]", "null", feed({}, { build: 0 }), feed({}, { version: "" })]) assert.throws(() => parseFeed(bad));
  assert.equal(compareVersions("0.10.0", "0.9.3"), 1);
  assert.ok(isUpdate({ version: "1.0", build: 1 }, { version: "1.0", build: 2 }) && !isUpdate({ version: "1.0", build: 0 }, { version: "2.0", build: 2 }) && !isUpdate({ version: "1.1", build: 3 }, { version: "1.0", build: 4 }));
});

function world(answers, me = { version: "1.1.0", build: 5 }) {
  const data = mkdtempSync(join(tmpdir(), "x4kit-updates-")), image = join(data, "X4Kit.AppImage"), seen = [];
  writeFileSync(image, "the old one", { mode: 0o755 });
  const u = new Updates({ data, image, me, changed: (s) => seen.push(s.state), fetcher: async (url) => { const a = answers[url.endsWith("latest.json") ? "feed" : "file"]; if (a instanceof Error) throw a; return new Response(a); } });
  const until = async (state) => { for (let i = 0; i < 200 && u.state !== state; ++i) await new Promise((r) => setTimeout(r, 5)); assert.equal(u.state, state); };
  return { u, data, image, seen, until, done: () => rmSync(data, { recursive: true }) };
}

test("an update is looked for, loaded and put in place", async () => {
  const w = world({ feed: feed(), file });
  w.u.request("update.check", { quiet: true });
  await w.until("available");
  assert.equal(w.u.describe().offer.version, "1.2.0");
  w.u.request("update.download", {});
  await w.until("ready");
  assert.equal(readFileSync(w.image, "utf8"), "the old one");
  w.u.install([], () => assert.fail("not asked for"));
  w.u.request("update.prepare", {});
  let started = null;
  w.u.install(["--game", "x"], (...a) => (started = a));
  assert.deepEqual(started, [w.image, ["--game", "x"]]);
  assert.equal(readFileSync(w.image, "utf8"), file.toString());
  assert.equal(statSync(w.image).mode & 0o777, 0o755);
  w.done();
});

test("what is not as announced is not kept", async () => {
  for (const [answers, sentence] of [[{ feed: feed({ sha256: "0".repeat(64) }), file }, /not the one announced/], [{ feed: feed({ size: 5 }), file }, /broke off/], [{ feed: feed(), file: new Error("x") }, /broke off/]]) {
    const w = world(answers);
    w.u.request("update.check", {});
    await w.until("available");
    w.u.request("update.download", {});
    await w.until("failed");
    assert.match(w.u.error, sentence);
    assert.ok(!existsSync(w.image + ".x4kit-new"));
    assert.throws(() => w.u.request("update.prepare", {}));
    w.done();
  }
});

test("a build of one's own and one for Nexus Mods stay as they are", async () => {
  const own = world({ feed: feed() }, { version: "1.1.0", build: 0 });
  own.u.request("update.check", {});
  await own.until("ownBuild");
  own.done();
  const nexus = world({ feed: new Error("must not look") }, { version: "1.1.0", build: 0, updates: false });
  assert.equal(nexus.u.request("update.check", {}).state, "none");
  assert.throws(() => nexus.u.request("update.download", {}));
  assert.deepEqual(nexus.seen, []);
  nexus.done();
});

test("a folder's icon comes from the theme or one it stands on", async () => {
  const root = mkdtempSync(join(tmpdir(), "x4kit-icons-")), put = (p, text = "x") => { mkdirSync(join(root, p, ".."), { recursive: true }); writeFileSync(join(root, p), text); };
  put("Mine/index.theme", "[Icon Theme]\nName=Mine\nInherits=Base,hicolor\n");
  put("Base/index.theme", "[Icon Theme]\nInherits=Mine\n");  // (round and round)
  put("Base/places/22/folder.svg");
  put("Base/32x32/places/folder.png");
  const find = (theme) => icons.themeIcon(["folder"], "places", { roots: [root], theme });
  assert.equal(await find("Mine"), join(root, "Base/places/22/folder.svg"));
  put("Mine/16x16/places/folder.png");
  assert.equal(await find("Mine"), join(root, "Mine/16x16/places/folder.png"));
  assert.equal(await find("../Mine"), null);
  assert.equal(await find("nowhere"), null);
  rmSync(root, { recursive: true });
});
