// "Open in Blender": the host starts Blender with the model, every save there writes a .glb beside it, and what stands here
// follows it: an import page tries the new one on, an imported ship or NPC is read again in the mod. docs/MODELS.md
import { useEffect, useRef } from "react";
import { request } from "./bridge";
import { entityDoc, isDirty } from "./entities/drafts";
import { gameLanguage, gameState } from "./game";
import { t } from "./i18n";
import { pickFolder } from "./project";
import { changeSettings } from "./settings";
import { fail } from "./shell/documents";
import { toast } from "./ui";

const sameFile = (a: string, b: string) => a.replaceAll("\\", "/").toLowerCase() === b.replaceAll("\\", "/").toLowerCase();

// what Blender works on: `file` is what it writes, `from` the model it began with, `stamp` the state last seen here
interface Work { file: string; from: string; stamp: string }
const works: Work[] = [];
// open import pages: they take a new model themselves
const pages = new Set<{ takes: (work: Work) => boolean; run: (file: string) => void }>();
let looking = false;

interface OwnModel { id: string; ware: string; source: string; edited: boolean; options: { name: string } }
interface OwnCharacter { id: string; title: string; source: string }

export async function readModelAgain(kind: string, id: string, name: string, path?: string) {
  await request("ship.reimport", { kind, id, path });
  toast(t("%1 was read again", name), { severity: "success" });
}

async function follow(work: Work) {
  const page = [...pages].find((p) => p.takes(work));
  if (page) return page.run(work.file);
  if (!gameState().project) return;
  const mine = (source: string) => sameFile(source, work.file) || sameFile(source, work.from);
  for (const kind of ["ship", "module", "weapon", "cockpit", "pad", "gatemodel"] as const)
    for (const m of (await request<OwnModel[]>("ship.list", { kind })).filter((m) => mine(m.source))) {
      const name = m.options.name || m.id;
      const read = () => readModelAgain(kind, m.id, name, work.file);
      // (its places are made anew from the model and the template: what was moved by hand must not vanish with a save elsewhere)
      if (m.edited || (kind !== "cockpit" && kind !== "pad" && kind !== "gatemodel" && isDirty(entityDoc(kind, m.ware))))
        toast(t("Blender saved %1. Reading it again replaces what you changed by hand at its places for weapons, engines and docks.", name), { severity: "warning", duration: 0, action: { label: t("Read again"), run: () => void read().catch(fail) } });
      else await read();
    }
  for (const c of (await request<{ mine: OwnCharacter[] }>("character.list", { lang: gameLanguage() })).mine.filter((c) => c.source && mine(c.source))) {
    await request("character.reimport", { id: c.id, path: work.file, lang: gameLanguage() });
    toast(t("%1 was read again", c.title || c.id), { severity: "success" });
  }
}

// one look a second while Blender has something open; the next look waits for what the last one started
async function look() {
  if (looking) return;
  looking = true;
  for (;;) {
    await new Promise((done) => setTimeout(done, 1000));
    try {
      const stamps = await request<string[]>("blender.look", { files: works.map((w) => w.file) });
      for (const [i, w] of works.slice(0, stamps.length).entries()) {
        if (!stamps[i] || stamps[i] === w.stamp) continue;
        w.stamp = stamps[i];
        await follow(w);
      }
    } catch (e) {
      fail(e as Error);
    }
  }
}

export async function openInBlender(source: string): Promise<void> {
  let r = await request<{ missing?: boolean; file: string; stamp: string }>("blender.open", { path: source });
  if (r.missing) {
    toast(t("Blender was not found. Choose the folder it is in; blender.org has it for free."), { severity: "warning", duration: 0, action: { label: t("Choose\u2026"), run: () => void chooseBlender().then((ok) => (ok ? openInBlender(source) : undefined)).catch(fail) } });
    return;
  }
  const known = works.find((w) => sameFile(w.file, r.file));
  if (known) known.stamp = r.stamp;
  else works.push({ file: r.file, from: source, stamp: r.stamp });
  toast(t("Blender is starting. Save there with Ctrl+S, and X4Kit shows the result at once. Your own file stays as it is; Blender's lies beside it."), { duration: 12000 });
  void look();
}

async function chooseBlender(): Promise<boolean> {
  const folder = await pickFolder(t("Choose the folder of Blender"));
  if (!folder) return false;
  if (!(await changeSettings({ blenderFolder: folder }))) return true;
  toast(t("There is no Blender in this folder."), { severity: "warning" });
  return false;
}

// for an import page: `run` gets the .glb Blender wrote for the page's model
export function useBlender(source: string, run: (file: string) => void) {
  const now = useRef({ source, run });
  now.current = { source, run };
  useEffect(() => {
    const page = { takes: (w: Work) => sameFile(now.current.source, w.file) || sameFile(now.current.source, w.from), run: (file: string) => now.current.run(file) };
    pages.add(page);
    return () => void pages.delete(page);
  }, []);
}
