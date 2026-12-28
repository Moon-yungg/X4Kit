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
export const copyProject = (to: string) => request<ProjectInfo>("project.copy", { to });
export const openProject = (path: string) => request<ProjectInfo>("project.open", { path });
export const newProject = (p: { path: string; id: string; name: string; author: string }) =>
  request<ProjectInfo>("project.new", p);
export const closeProject = () => request<boolean>("project.close");
export const checkProject = (lang: number) => request<CheckResult>("project.check", { lang });
// collision shapes the mod brings; `other`: those the installed game cannot read, and crashes on
export interface Shapes { count: number; other: number; game: number; packed: boolean }
export const projectShapes = () => request<Shapes>("project.shapes");
export const convertShapes = () => request<{ written: number }>("project.convertShapes");
// `version`: the X4 the build is for, 800 or 900; without it the installed one
export const packProject = (out: string, version?: number) =>
  request<{ folder: string; ext: number; subst: number; loose: number }>("project.pack", { out, ...(version ? { version } : {}) });
export const zipProject = (out: string, version?: number) => request<{ file: string; files: number; bytes: number }>("project.pack", { out, zip: true, ...(version ? { version } : {}) });
export const installProject = (to: string) => request<{ folder: string; files: number }>("project.install", { to });
export const authorPatch = (path: string, text: string, was: string) =>  // `was`: the merged text the edit came from
  request<{ ops: number; file: string; written: boolean; removed?: boolean; taken?: string[] }>("project.author", { path, text, was });
