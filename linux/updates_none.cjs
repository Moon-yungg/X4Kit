// in place of updates.cjs in a package that does not look for new versions (scripts/build_linux.sh --no-updates), as
// host/updater_none.cpp is on Windows
"use strict";
const { version } = require("./version.json");

class Updates {
  request(method) {
    if (method !== "update.state" && method !== "update.check") throw new Error("this X4Kit does not update itself");
    return { state: "none", version, build: 0, error: "", detail: "", received: 0, offer: { version: "", build: 0, published: "", size: 0, notes: "", page: "" } };
  }
  install() {}
}

module.exports = { Updates };
