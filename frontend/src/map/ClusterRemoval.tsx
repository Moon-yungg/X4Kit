// Deleting a cluster that is not one's own: what hangs on it, said loudly, and nothing happens before that is ticked off
import { useEffect, useState } from "react";
import { request } from "../bridge";
import { countUses, entityItem, scriptItem, UseGroups, type UseGroup } from "../entities/uses";
import { gameLanguage, gameState } from "../game";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { fail } from "../shell/documents";
import { askForMod } from "../shell/ModDialogs";
import { DangerBox } from "../shell/questions";
import { untilReloaded } from "../shell/reload";
import { Button, Checkbox, Dialog, Skeleton, toast } from "../ui";

interface Named { id: string; name: string; kind: string; nameKey?: boolean }
interface Uses {
  pending?: boolean;  // the scripts are still being read
  connection: string; name: string; gates: number; neighbours: Named[]; own: Named[];
  cutOff: Named[]; begin: Named[]; starts: Named[]; scripts: Named[]; stations: Named[]; jobs: Named[];
}

// `doc`: the page that rests while the game is read again
export function ClusterRemoval({ cluster, name, doc, onDone, onClose }: { cluster: string; name: string; doc: string; onDone: () => void; onClose: () => void }) {
  const [uses, setUses] = useState<Uses | null>(null);
  const [error, setError] = useState("");
  const [sure, setSure] = useState(false);
  const [busy, setBusy] = useState(false);
  useEffect(() => {
    let live = true, timer = 0;
    const ask = () => void request<Uses>("map.clusterUses", { cluster, lang: gameLanguage() }).then((u) => {
      if (!live) return;
      setUses(u);
      if (u.pending) timer = window.setTimeout(ask, 400);
    }, (e: Error) => live && setError(e.message));
    ask();
    return () => {
      live = false;
      clearTimeout(timer);
    };
  }, [cluster]);
  const remove = async () => {
    if (!uses || (!gameState().project && !(await askForMod()))) return;
    setBusy(true);
    try {
      await untilReloaded(doc, () => request("map.takeOutCluster", { connection: uses.connection, lang: gameLanguage() }));
      onDone();
      toast(t("%1 is off the map. \u201cMy mod\u201d puts it back with its gates and stations.", name), { severity: "success" });
    } catch (e) {
      setBusy(false);
      fail(e as Error);
    }
  };
  const things = (label: string, all: Named[], count?: number): UseGroup => ({ label, count, items: all.map((x) => entityItem(x.kind, x)) });
  const groups: UseGroup[] = uses ? [
    things(t("Game starts that begin here"), uses.begin),
    { label: t("Missions and scripts that name it"), pending: uses.pending, items: uses.scripts.map(scriptItem) },
    things(t("Clusters that lose their only connection"), uses.cutOff),
    things(t("Things of your own mod, deleted for good"), uses.own),
    things(t("Stations that go with it"), uses.stations),
    things(t("Clusters the gates that go with it lead to"), uses.neighbours),
    things(t("Jobs whose ships belong here"), uses.jobs),
    things(t("Game starts that name it"), uses.starts),
  ].filter((g) => g.pending || countUses([g])) : [];
  return (
    <Dialog title={t("Delete the cluster %1?", name)} role="alertdialog" onClose={busy ? null : onClose}
      footer={<>
        <Button autoFocus onClick={onClose} disabled={busy}>{t("Cancel")}</Button>
        <Button variant="danger" icon={Glyph.Delete} data-delete-cluster disabled={!sure || busy || !uses || uses.pending} onClick={() => void remove()}>{t("Delete cluster")}</Button>
      </>}>
      <DangerBox text={t("Without this cluster, missions can get stuck, game starts can fail and ships can be missing. Try it with a new game, not with a saved game you want to keep.")} />
      {error ? <p className="form-note">{t(error)}</p> : !uses ? <Skeleton /> : <div className="use-scroll"><UseGroups groups={groups} onOpen={onClose} /></div>}
      {!error && <Checkbox checked={sure} onChange={setSure} disabled={busy} label={t("I understand that this can break missions, game starts and saved games")} />}
    </Dialog>
  );
}
