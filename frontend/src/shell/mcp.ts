// What an AI program (x4kit-cli mcp, docs/MCP.md) asks of the page itself: open a page, say what is open. Its other
// requests go to the backend; the page only hears of them, for the note in the status bar
import { useSyncExternalStore } from "react";
import { on, post } from "../bridge";
import { dirtyDocs, unfinishedDocs } from "../entities/drafts";
import { areas, openDocument, setWorkbench, workbench } from "./workbench";

interface Asked {
  token?: number;
  method: string;
  writes?: boolean;
  params?: { page?: string };
}

const kShown = 15000;  // ms the status bar shows it after the last request
let working = false;
let timer = 0;
const listeners = new Set<() => void>();
function show(next: boolean) {
  if (working === next) return;
  working = next;
  listeners.forEach((l) => l());
}
export const useAiWorking = () =>
  useSyncExternalStore((l) => {
    listeners.add(l);
    return () => void listeners.delete(l);
  }, () => working);

// a page an AI program names; the message says what is wrong with the name
export function openPage(page: string, kinds: string[]): string {
  const [kind] = page.split(":");
  if (kind === "area") {
    const area = page.slice(5);
    if (!areas.some((a) => a.id === area)) return `no area ${area}: ${areas.map((a) => a.id).join(", ")}`;
    setWorkbench({ area, navigator: true });
    return "";
  }
  if (!kinds.includes(kind)) return `no page ${page}`;
  openDocument(page);
  return "";
}

export function answerAi(kinds: string[]) {
  return on<Asked>("mcp", (asked) => {
    show(true);
    clearTimeout(timer);
    timer = window.setTimeout(() => show(false), kShown);
    if (asked.token === undefined) return;
    const reply = (answer: Record<string, unknown>) => post({ type: "mcpReply", token: asked.token, ...answer });
    // (`unsaved` also holds Windows back when it signs out, host/host_window.cpp)
    const state = () => ({ area: workbench().area, page: workbench().active, open: workbench().open, unsaved: [...new Set([...dirtyDocs(), ...unfinishedDocs()])] });
    if (asked.method === "editor.state") reply({ result: state() });
    else if (asked.method === "editor.open") {
      const wrong = openPage(asked.params?.page ?? "", kinds);
      if (wrong) reply({ message: wrong });
      else setTimeout(() => reply({ result: state() }), 300);  // (dockview has fronted it by then)
    } else reply({ message: `unknown request ${asked.method}` });
  });
}
