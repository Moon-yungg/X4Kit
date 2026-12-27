// The page's side of the host messages (host/backend.h): JSON objects over the window's message channel.
//   page -> host: {type:"request", id, method, params} | {type:"command", name}
//   host -> page: {type:"response", id, result} | {type:"error", id, message, text?, args?, about?} | {type:"event", name, data}
// An answer whose request made the host read the game again carries that load's number, `generation`
import { t } from "./i18n";

type Pending = { resolve: (v: unknown) => void; reject: (e: Error) => void };

interface WebView {
  postMessage(message: unknown): void;
  addEventListener(type: "message", listener: (e: { data: unknown }) => void): void;
}

// WebView2's channel; on Linux the one of linux/preload.cjs, which carries text
const linux = (window as unknown as { x4kitWindow?: { send(text: string): void; listen(fn: (text: string) => void): void } }).x4kitWindow;
const webview: WebView | undefined = linux
  ? { postMessage: (m) => linux.send(JSON.stringify(m)), addEventListener: (_, fn) => linux.listen((text) => fn({ data: JSON.parse(text) })) }
  : (window as unknown as { chrome?: { webview?: WebView } }).chrome?.webview;
const pending = new Map<number, Pending>();
const listeners = new Map<string, Set<(data: unknown) => void>>();
let nextId = 1;

interface HostMessage {
  type: string;
  id?: number;
  result?: unknown;
  message?: string;
  text?: string;  // the message as a key of the catalogs, with `args` in it
  args?: string[];
  about?: string;  // the field it is about, or "name: field" when several things were saved at once
  generation?: number;
  name?: string;
  data?: unknown;
}

// a refusal of the host, in the page's language
export class HostError extends Error {
  about: string;
  constructor(m: Pick<HostMessage, "message" | "text" | "args" | "about">) {
    const words = m.text ? t(m.text, ...(m.args ?? [])) : "", whose = m.about?.includes(": ") ? m.about.slice(0, m.about.lastIndexOf(": ")) : "";
    super(words ? (whose ? whose + ": " : "") + words : (m.message ?? "error"));
    this.about = m.about ?? "";
  }
}

// the newest load a request of this page has begun (shell/reload.ts waits for it)
let begun = 0;
export const begunLoad = () => begun;

webview?.addEventListener("message", (e) => {
  const m = e.data as HostMessage;
  if (m.generation) begun = Math.max(begun, m.generation);
  if ((m.type === "response" || m.type === "error") && m.id !== undefined) {
    const p = pending.get(m.id);
    if (!p) return;
    pending.delete(m.id);
    if (m.type === "response") p.resolve(m.result);
    else p.reject(new HostError(m));
  } else if (m.type === "event" && m.name) {
    listeners.get(m.name)?.forEach((fn) => fn(m.data));
  }
});

export const inHost = webview !== undefined;

// The folder of the mod the page shows. It goes along with every request: one that writes is refused when the host has another
// mod open by then (opening one takes seconds, and the page can still be saved from)
let mod = "";
export const setRequestMod = (folder: string) => void (mod = folder);

export function request<T>(method: string, params: Record<string, unknown> = {}): Promise<T> {
  if (!webview) return Promise.reject(new Error("not running in X4Kit.exe"));
  const id = nextId++;
  return new Promise<T>((resolve, reject) => {
    pending.set(id, { resolve: resolve as (v: unknown) => void, reject });
    webview.postMessage({ type: "request", id, method, params, ...(mod ? { mod } : {}) });
  });
}

// a one-way message (the theme's colours for the title bar)
export function post(message: Record<string, unknown>): void {
  webview?.postMessage(message);
}

export function command(name: string): void {
  webview?.postMessage({ type: "command", name });
}

export function on<T>(name: string, fn: (data: T) => void): () => void {
  let set = listeners.get(name);
  if (!set) listeners.set(name, (set = new Set()));
  const f = fn as (data: unknown) => void;
  set.add(f);
  return () => set!.delete(f);
}
