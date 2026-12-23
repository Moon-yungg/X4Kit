// an icon by name in the desktop's icon theme, as a file (PNG or SVG), after freedesktop's icon theme rules as far as a
// small icon needs them: the theme, those it inherits from, then the common ones
"use strict";
const { execFile } = require("node:child_process");
const { promises: fs } = require("node:fs");
const os = require("node:os");
const path = require("node:path");

const kSizes = [16, 22, 24, 32, 48, 64];

async function chosenTheme() {
  const config = process.env.XDG_CONFIG_HOME || path.join(os.homedir(), ".config");
  const found = async (file, line) => line.exec(await fs.readFile(path.join(config, file), "utf8").catch(() => ""))?.[1].trim();
  if (/KDE/i.test(process.env.XDG_CURRENT_DESKTOP ?? "")) return (await found("kdeglobals", /^\[Icons\][^[]*?^Theme=(.+)$/ms)) ?? "breeze";
  const said = await new Promise((done) => execFile("gsettings", ["get", "org.gnome.desktop.interface", "icon-theme"], { timeout: 2000 }, (e, out) => done(e ? "" : out.trim().replace(/^'|'$/g, ""))));
  return said || (await found("gtk-3.0/settings.ini", /^gtk-icon-theme-name\s*=\s*(.+)$/m)) || "";
}

// `roots`, `theme`: for the tests
async function themeIcon(names, kind, { roots, theme } = {}) {
  const common = roots ? [] : ["Adwaita", "breeze", "Yaru", "Humanity", "gnome", "hicolor"];
  roots ??= [path.join(os.homedir(), ".local/share/icons"), path.join(os.homedir(), ".icons"), ...(process.env.XDG_DATA_DIRS || "/usr/local/share:/usr/share").split(":").filter(path.isAbsolute).map((d) => path.join(d, "icons")), "/usr/share/icons"];
  const themes = [theme ?? (await chosenTheme()), ...common], seen = new Set();
  while (themes.length) {
    const t = themes.shift();
    if (!t || seen.has(t) || t.startsWith(".") || t.includes("/") || seen.size > 30) continue;
    seen.add(t);
    const inherits = [];
    for (const root of roots) {
      inherits.push(...(/^Inherits\s*=\s*(.+)$/m.exec(await fs.readFile(path.join(root, t, "index.theme"), "utf8").catch(() => ""))?.[1].split(",").map((s) => s.trim()) ?? []));
      for (const name of names)
        for (const folder of [...kSizes.flatMap((s) => [`${s}x${s}/${kind}`, `${kind}/${s}`]), `scalable/${kind}`, `${kind}/scalable`])
          for (const end of [".png", ".svg"]) {
            const file = path.join(root, t, folder, name + end);
            if (await fs.access(file).then(() => true, () => false)) return file;
          }
    }
    themes.unshift(...inherits);
  }
  return null;
}

module.exports = { themeIcon };
