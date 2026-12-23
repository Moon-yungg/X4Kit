// the page's channel to linux/main.cjs, taken up by frontend/src/bridge.ts; JSON text both ways
const { contextBridge, ipcRenderer } = require("electron");
contextBridge.exposeInMainWorld("x4kitWindow", {
  send: (text) => ipcRenderer.send("message", String(text)),
  listen: (fn) => void ipcRenderer.on("message", (_, text) => fn(text)),
});
