// The way to 3D on this computer. Chromium's own choice fails on some desktops ("Error creating WebGL context", reported from
// Bazzite 45), and it can only be made before the window opens: X4Kit looks whether its page gets WebGL 2, starts itself
// again with the next way when it does not, and remembers the one that worked. --graphics <way> forces one.
"use strict";
const { readFileSync, writeFileSync } = require("node:fs");

const kWays = {
  default: [],
  x11: [["ozone-platform", "x11"]],                        // through XWayland, where Wayland and the driver disagree
  software: [["use-gl", "angle"], ["use-angle", "swiftshader"], ["ignore-gpu-blocklist"], ["disable-gpu-sandbox"]],  // drawn by the processor: slow, but there
};
const kOrder = Object.keys(kWays);

class Graphics {
  // `engine`: Electron's version; another one may get along with the driver, so the search starts anew
  constructor({ file, engine, forced, x11 = !!process.env.DISPLAY }) {
    this.file = file;
    this.engine = engine;
    this.x11 = x11;
    this.forced = kOrder.includes(forced) ? forced : "";
    let kept = {};
    try {
      kept = JSON.parse(readFileSync(file, "utf8")) ?? {};
    } catch { /* none yet */ }
    const known = kept.engine === engine && kOrder.includes(kept.way);
    this.way = this.forced || (known ? kept.way : "default");
    this.settled = !!this.forced || (known && kept.settled === true);
  }
  switches() { return kWays[this.way]; }
  // what the page said; true: start again, the next way is noted
  looked(works) {
    if (this.settled) return false;
    if (works) {
      if (this.way !== "default") this.keep(true);
      return false;
    }
    const next = kOrder.slice(kOrder.indexOf(this.way) + 1).find((w) => w !== "x11" || this.x11);
    this.way = next ?? "default";  // (none works: as it was, and no more starts for it)
    return this.keep(!next) && !!next;
  }
  // false when it could not be noted: starting again would then go round for ever
  keep(settled) {
    this.settled = settled;
    try {
      writeFileSync(this.file, JSON.stringify({ engine: this.engine, way: this.way, settled }));
      return true;
    } catch {
      return false;
    }
  }
}

module.exports = { Graphics };
