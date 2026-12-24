// Deleting a cluster that is not one's own: what hangs on it, said loudly, and nothing happens before that is ticked off
import { useEffect, useState } from "react";
import { request } from "../bridge";
import { showNumber } from "../entities/fields";
import { gameLanguage, gameState } from "../game";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { fail } from "../shell/documents";
import { askForMod } from "../shell/ModDialogs";
import { untilReloaded } from "../shell/reload";
import { Button, Checkbox, Dialog, plainText, Skeleton, toast } from "../ui";
import "./map.css";

interface Named { id: string; name: string; nameKey?: boolean }
interface Uses {
  pending?: boolean;  // the scripts are still being read
  connection: string; name: string; gates: number; own: number;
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
  const groups: [string, Named[] | number][] = uses ? [
    [t("Game starts that begin here"), uses.begin],
    [t("Missions and scripts that name it"), uses.scripts],
    [t("Clusters that lose their only connection"), uses.cutOff],
    [t("Things of your own mod, deleted for good"), uses.own],
    [t("Stations that go with it"), uses.stations],
    [t("Gates that go with it"), uses.gates],
    [t("Jobs whose ships belong here"), uses.jobs],
    [t("Game starts that name it"), uses.starts],
  ] : [];
  return (
    <Dialog title={t("Delete the cluster %1?", name)} role="alertdialog" onClose={busy ? null : onClose}
      footer={<>
        <Button autoFocus onClick={onClose} disabled={busy}>{t("Cancel")}</Button>
        <Button variant="danger" icon={Glyph.Delete} data-delete-cluster disabled={!sure || busy || !uses || uses.pending} onClick={() => void remove()}>{t("Delete cluster")}</Button>
      </>}>
      <div className="cluster-danger" role="alert">
        <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Warning)}</span>
        <div>
          <div className="cluster-danger-title">{t("This can break the game")}</div>
          <p>{t("Without this cluster, missions can get stuck, game starts can fail and ships can be missing. Try it with a new game, not with a saved game you want to keep.")}</p>
        </div>
      </div>
      {error ? <p className="form-note">{t(error)}</p> : !uses ? <Skeleton /> : (
        <div className="cluster-uses">
          {groups.map(([label, all]) => {
            const count = typeof all === "number" ? all : all.length;
            if (label === groups[1][0] && uses.pending) return <div key={label} className="cluster-use"><span>{label}</span><span className="map-count">{"\u2026"}</span></div>;
            if (!count) return null;
            if (typeof all === "number") return <div key={label} className="cluster-use"><span>{label}</span><span className="map-count">{showNumber(count)}</span></div>;
            return (
              <details key={label}>
                <summary className="cluster-use"><span><span className="ui-glyph" aria-hidden="true">{glyph(Glyph.ChevronRight)}</span>{label}</span><span className="map-count">{showNumber(count)}</span></summary>
                <ul>{all.map((x) => <li key={x.id} title={x.id}>{x.nameKey ? t(x.name) : plainText(x.name)}</li>)}</ul>
              </details>
            );
          })}
        </div>
      )}
      {!error && <Checkbox checked={sure} onChange={setSure} disabled={busy} label={t("I understand that this can break missions, game starts and saved games")} />}
    </Dialog>
  );
}
