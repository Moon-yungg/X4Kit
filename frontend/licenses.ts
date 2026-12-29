// Writes bin/web/licenses.json for the About page: X4Kit itself and every third-party component X4Kit ships, with the full licence
// texts of the installed packages and sources. What is listed comes from the build itself: the npm packages whose
// modules Vite put into the bundle, and the native sources scripts/setup_deps.py pins. A component without a licence
// file, or a new one nobody described here, fails the build.
import { existsSync, readdirSync, readFileSync } from "node:fs";
import { join, resolve } from "node:path";
import type { Plugin } from "vite";

export interface Component {
  id: string;       // the page adds a translated remark to some ("x4kit")
  name: string;
  version?: string;
  license: string;  // SPDX
  url?: string;
  within?: string;  // the bundled package that carries a copy of its own of this one
  text: string;
}

const frontend = import.meta.dirname;
const root = resolve(frontend, "..");

const read = (path: string) => {
  const text = readFileSync(path, "utf8").replace(/^\uFEFF/, "").replace(/\r\n/g, "\n").trim();
  if (!text) throw new Error(`licenses: ${path} is empty`);
  return text;
};
const fail = (what: string): never => {
  throw new Error(`licenses: ${what}`);
};

// licence and notice files at the top of a package, the licence first
export function licenseFiles(folder: string): string[] {
  const names = existsSync(folder)
    ? readdirSync(folder, { withFileTypes: true }).filter((e) => e.isFile() && /^(licen[cs]e|copying|notice|third-?party-?notice)[\w.-]*$/i.test(e.name)).map((e) => e.name)
    : [];
  if (!names.some((n) => /^(licen[cs]e|copying)/i.test(n))) fail(`no licence file in ${folder}`);
  return names.sort((a, b) => Number(/notice/i.test(a)) - Number(/notice/i.test(b)) || a.localeCompare(b)).map((n) => join(folder, n));
}
const joined = (files: string[]) => files.map(read).join(`\n\n${"-".repeat(80)}\n\n`);

// the native sources: the pinned list is the truth, this only adds what a source folder does not say in one word
const native: Record<string, { name: string; license: string }> = {
  pugixml: { name: "pugixml", license: "MIT" },
  zlib: { name: "zlib", license: "Zlib" },
  bcdec: { name: "bcdec", license: "MIT OR Unlicense" },
  json: { name: "JSON for Modern C++", license: "MIT" },
  meshoptimizer: { name: "meshoptimizer", license: "MIT" },
  stb: { name: "stb (stb_image, stb_dxt)", license: "MIT OR Unlicense" },
  ufbx: { name: "ufbx", license: "MIT OR Unlicense" },
  libogg: { name: "libogg", license: "BSD-3-Clause" },
  libvorbis: { name: "libvorbis", license: "BSD-3-Clause" },
  jolt: { name: "Jolt Physics", license: "MIT" },
};
export function nativeComponents(webview2: string | undefined, electron?: string): Component[] {
  const pinned = [...read(join(root, "scripts", "setup_deps.py")).matchAll(/^ {4}\("(\w+)", "([^"]+?)(?:\.git)?", (?:"([^"]+)"|None), "([0-9a-f]{40})"\)/gm)];
  if (pinned.length < Object.keys(native).length) fail("scripts/setup_deps.py is not written as expected");
  const out: Component[] = pinned.map(([, folder, url, tag, commit]) => {
    const about = native[folder] ?? fail(`third_party/${folder} is new: name it in frontend/licenses.ts`);
    let text = joined(licenseFiles(join(root, "third_party", folder)));
    if (folder === "json") {
      // the single header holds code of others, named only in its comments
      const authors = [...read(join(root, "third_party/json/single_include/nlohmann/json.hpp")).matchAll(/SPDX-FileCopyrightText: (.+)/g)];
      text = [...new Set(authors.map((m) => `Copyright (c) ${m[1].trim()}`))].join("\n") + "\n\n" + text;
    }
    return { id: folder, ...about, version: (tag ?? commit.slice(0, 7)).replace(/^v/, ""), url, text };
  });
  if (electron) {
    // (Chromium's and the others' inside it: LICENSES.chromium.html, beside the program)
    out.push({ id: "electron", name: "Electron", license: "MIT", url: "https://github.com/electron/electron", version: manifest(electron).version, text: joined(licenseFiles(electron)) });
  } else {
    if (!webview2) fail("X4KIT_WEBVIEW2 names the WebView2 SDK's folder (Linux: X4KIT_ELECTRON the one of the package electron); the CMake build sets it (target x4kit_editor_ui)");
    const spec = read(join(webview2!, "Microsoft.Web.WebView2.nuspec"));
    out.push({
      id: "webview2", name: "Microsoft Edge WebView2 SDK", license: "BSD-3-Clause", url: "https://aka.ms/webview",
      version: /<version>([^<]+)/.exec(spec)?.[1], text: joined(licenseFiles(webview2!)),
    });
  }
  out.push({
    id: "fluent", name: "Fluent System Icons", license: "MIT", url: "https://github.com/microsoft/fluentui-system-icons",
    text: read(join(root, "resources", "fluent", "LICENSE")),
  });
  // the face recorder's tracker (frontend/src/capture): WebAssembly and model fetched by scripts/setup_deps.py. Its NOTICE
  // (licences of what the WebAssembly holds) comes from a later package and opens with that package's note on usage
  // reports, which 0.10.35 does not send: the note is left out, the licences stay whole
  const mediapipe = join(root, "third_party", "mediapipe");
  const notice = read(join(mediapipe, "NOTICE"));
  out.push({
    id: "mediapipe", name: "MediaPipe Tasks Vision, Face Landmarker", license: "Apache-2.0", url: "https://github.com/google-ai-edge/mediapipe",
    version: read(join(mediapipe, "VERSION")).split("\n")[0],
    text: read(join(mediapipe, "LICENSE")) + "\n\n" + "-".repeat(80) + "\n\n" + notice.slice(Math.max(0, notice.search(/^Abseil$/m))),
  });
  // X4Kit itself first, with what its licence adds for mods
  out.unshift({ id: "x4kit", name: "X4Kit", license: "GPL-3.0-only", url: "https://github.com/Moon-yungg/X4Kit", text: joined([join(root, "LICENSE-MODS.md"), join(root, "LICENSE")]) });
  return out;
}

// the package folder a module id belongs to; Vite's and Rolldown's own helpers in the bundle are virtual modules
export function packageFolder(id: string): string | null {
  const own = /^\0(vite|rolldown)\//.exec(id);
  if (own) return join(frontend, "node_modules", own[1]);
  const m = /^(?:\0)?(.*\/node_modules\/(?:@[^/]+\/)?[^/?]+)\//.exec(id.replace(/\\/g, "/"));
  return m && m[1].replace(/^\0/, "");
}

interface PackageJson { name: string; version: string; license?: string; homepage?: string; repository?: string | { url: string }; dependencies?: Record<string, string> }
const manifest = (folder: string) => JSON.parse(read(join(folder, "package.json"))) as PackageJson;

export function npmComponents(folders: Iterable<string>): Component[] {
  const out = new Map<string, Component>();
  const add = (folder: string, within?: string) => {
    const p = manifest(folder);
    let text = joined(licenseFiles(folder));
    // only Vite's own small loader reaches the bundle, none of what its package lists after its licence
    if (p.name === "vite") text = text.split("# Licenses of bundled dependencies")[0].trim();
    const repository = typeof p.repository === "string" ? p.repository : p.repository?.url;
    const url = repository?.replace(/^git\+/, "").replace(/\.git$/, "").replace(/^(?:github:)?([\w.-]+\/[\w.-]+)$/, "https://github.com/$1");
    out.set(p.name, {
      id: p.name, name: p.name, license: p.license ?? fail(`${p.name} names no licence`), text,
      ...(within ? { within } : { version: p.version }),  // (a carried copy may be another version than the installed one)
      ...(url?.startsWith("https://") ? { url } : p.homepage ? { url: p.homepage } : {}),
    });
  };
  const bundled = [...new Set(folders)];
  for (const f of bundled) add(f);
  // Monaco carries copies of its dependencies inside its own files, where no module id names them
  for (const f of bundled)
    for (const dep of Object.keys(manifest(f).dependencies ?? {})) {
      if (out.has(dep) || /[\\/](vite|rolldown)$/.test(f)) continue;
      const folder = [join(f, "node_modules", dep), join(frontend, "node_modules", dep)].find(existsSync);
      add(folder ?? fail(`${dep} (of ${f}) is not installed`), manifest(f).name);
    }
  return [...out.values()].sort((a, b) => a.name.localeCompare(b.name));
}

// `worker()` goes into worker.plugins: Monaco's workers are bundles of their own
export function licenses(): { main: () => Plugin; worker: () => Plugin } {
  const folders = new Set<string>();
  const collect = (bundle: Parameters<Extract<Plugin["generateBundle"], (...a: never[]) => unknown>>[1]) => {
    for (const file of Object.values(bundle))
      for (const id of file.type === "chunk" ? Object.keys(file.modules) : file.originalFileNames) {
        const folder = packageFolder(resolveId(id));
        if (folder) folders.add(folder);
      }
  };
  // an asset's original name is relative to the frontend folder (Monaco's icon font)
  const resolveId = (id: string) => (/^(\0|[A-Za-z]:|\/)/.test(id) ? id : join(frontend, id));
  return {
    worker: () => ({ name: "x4kit-licenses-worker", apply: "build", generateBundle: (_, bundle) => collect(bundle) }),
    main: () => ({
      name: "x4kit-licenses",
      apply: "build",
      generateBundle(_, bundle) {
        collect(bundle);
        const npm = npmComponents(folders);
        // the icon font in the code editor is CC BY 4.0, which only Monaco's notices hold in full
        const font = Object.keys(bundle).some((f) => /codicon.*\.ttf$/.test(f));
        if (font && !/Attribution 4\.0 International/.test(npm.find((c) => c.id === "monaco-editor")?.text ?? "")) fail("the text of CC BY 4.0 (Monaco's codicon.ttf) is missing");
        const source = JSON.stringify([...nativeComponents(process.env.X4KIT_WEBVIEW2, process.env.X4KIT_ELECTRON), ...npm]);
        this.emitFile({ type: "asset", fileName: "licenses.json", source });
      },
    }),
  };
}
