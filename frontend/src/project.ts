// project requests of the host (docs/EDITOR.md, "Projects")
import { request } from "./bridge";
import type { Clash } from "./reports/model";

export interface ProjectInfo {
  id: string;
  name: string;
  folder: string;
  packed?: boolean;  // its files are in catalogs: it is shown, but edited in its unpacked form
}

export interface CheckMessage {
  op: number;
  kind: string;
  sel: string;
  status: string;
  message: string;
}

export interface CheckResult {
  loadPosition: number;
  loadCount: number;
  applied: number;
  errors: number;
  ownFiles: number;
  files: { path: string; kind: string; applied: number; errors: number; messages: CheckMessage[]; others: string[] }[];
  overlaps: { kind: string; target: string; earlier: string; later: string; earlierSel: string; laterSel: string }[];
  findings: { serious: boolean; kind: string; id: string; name: string; label: string; uses?: number; message: { text: string; args: string[] } }[];
  clashes: Clash[];
  problems: (
    | { path: string; problem: "missingBase" | "notXml" | "oldResources" }
    | { problem: "contradiction"; kind: string; id: string; name: string; field: string; label: string; message: { text: string; args: string[] } }
  )[];
}

export const pickFolder = (title: string) => request<string | null>("dialog.pickFolder", { title });
export const unpackProject = (from: string, to: string) => request<ProjectInfo>("project.unpack", { from, to });
export const openProject = (path: string) => request<ProjectInfo>("project.open", { path });
export const newProject = (p: { path: string; id: string; name: string; author: string }) =>
  request<ProjectInfo>("project.new", p);
export const closeProject = () => request<boolean>("project.close");
export const checkProject = (lang: number) => request<CheckResult>("project.check", { lang });
export const packProject = (out: string) =>
  request<{ folder: string; ext: number; subst: number; loose: number }>("project.pack", { out });
export const zipProject = (out: string) => request<{ file: string; files: number; bytes: number }>("project.pack", { out, zip: true });
export const installProject = (to: string) => request<{ folder: string; files: number }>("project.install", { to });
export const authorPatch = (path: string, text: string, was: string) =>  // `was`: the merged text the edit came from
  request<{ ops: number; file: string; written: boolean; removed?: boolean; taken?: string[] }>("project.author", { path, text, was });
