// The rows of the file tree (FileTree.tsx) from the folder listings the host gave (files.list)
import { t } from "./i18n";
import type { TreeNode } from "./ui/Tree";

export interface FileEntry {
  name: string;
  path: string;
  size: number;
  source: string;
  owner: string;
  patches: string[];
}

export interface Listing {
  dirs: { name: string; path: string }[];
  files: FileEntry[];
}

// the nodes of the folders read so far; an open folder without a listing says that it is being read
export function treeNodes(listings: ReadonlyMap<string, Listing | string>, open: ReadonlySet<string>, path = ""): TreeNode[] {
  const l = listings.get(path);
  if (!l || typeof l === "string") return [{ id: `${path}//`, label: l || t("tree.loading"), dim: true }];  // (no path ends so)
  return [
    ...l.dirs.map((d): TreeNode => ({ id: d.path + "/", label: d.name, hasChildren: true, children: open.has(d.path + "/") ? treeNodes(listings, open, d.path) : undefined })),
    ...l.files.map((f): TreeNode => ({ id: f.path, label: f.name })),
  ];
}
