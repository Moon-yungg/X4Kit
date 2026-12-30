// "New…" beside a list to choose from: the same dialogs the navigator opens (loaded with the first use, as they lead back to
// the forms the lists stand in)
import type { OwnKind } from "../ships/ShipImport";
import { openDocument } from "../shell/workbench";
import { NewEntityDialog } from "./EntityDocument";
import { NewJobDialog } from "./FactionJobs";
import { makeAt } from "./making";
import { NewFactionDialog } from "./NewFaction";

const models = new Set<string>(["ship", "module", "weapon"] satisfies OwnKind[]);

export default function NewThing({ kind, like, onClose }: { kind: string; like?: { id: string; name: string }; onClose: () => void }) {
  if (kind === "faction") return <NewFactionDialog onClose={onClose} />;
  if (kind === "job") return <NewJobDialog onClose={onClose} />;
  const model = () => {
    makeAt(`new${kind}:new`);
    onClose();
    openDocument(`new${kind}:new`);
  };
  return <NewEntityDialog kind={kind} start={like} onModel={models.has(kind) ? model : undefined} onClose={onClose} />;
}
