"use strict";
const { spawn } = require("node:child_process");

// starts X4Kit again (once this X4Kit is gone: until then the new one would find it open)
function again(file, args) {
  spawn("/bin/sh", ["-c", 'while kill -0 "$1" 2>/dev/null; do sleep 0.1; done; shift; exec "$@"', "sh", String(process.pid), file, ...args], { detached: true, stdio: "ignore", cwd: "/" }).unref();
}

module.exports = { again };
