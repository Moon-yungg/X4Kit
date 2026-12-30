// "Media": every picture, recording and film of the open mod in one place, seen and heard here, with what uses each
import { useVirtualizer } from "@tanstack/react-virtual";
import { useEffect, useMemo, useRef, useState } from "react";
import { request } from "../bridge";
import { Film } from "../entities/FilmPlayer";
import { showNumber } from "../entities/fields";
import { playSound, stopMusic, usePlaying } from "../entities/MusicPlayer";
import { FileIcon } from "../FileIcon";
import { useGame, useGeneration } from "../game";
import { GameIcon } from "../GameIcon";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { Button, Dialog, EmptyState, EntityLink, IconButton, SearchField, SelectField, Skeleton } from "../ui";
import { fail } from "./documents";
import { isIdle, mediaFolder, mediaName, shownMedia, type MediaFile } from "./media";
import { askRemoval } from "./questions";
import { untilReloaded } from "./reload";
import { openDocument } from "./workbench";
import "./media.css";

const kRow = 56, kPicture = 512;
const size = (n: number) => (n < 1e6 ? t("%1 KB", showNumber(Math.max(1, Math.round(n / 1000)))) : t("%1 MB", showNumber(Math.round(n / 1e5) / 10)));

function Where({ file }: { file: MediaFile }) {
  if (file.voice) return <span>{t("Spoken text")}</span>;
  if (file.usedBy.length) return (
    <span className="media-uses">
      <EntityLink title={file.usedBy.join("\n")} onClick={() => openDocument("file:" + file.usedBy[0])}>{mediaName(file.usedBy[0])}</EntityLink>
      {file.usedBy.length > 1 && ` ${t("and %1 more", showNumber(file.usedBy.length - 1))}`}
    </span>
  );
  if (file.replaces) return <span>{t("Replaces the game's")}</span>;
  return <span className="media-idle" title={t("No file of your mod names it. A script may still put its name together while the game runs.")}>{t("Used nowhere")}</span>;
}

export function MediaPage() {
  const generation = useGeneration(), { project } = useGame(), playing = usePlaying();
  const [all, setAll] = useState<MediaFile[] | null>(null);
  const [query, setQuery] = useState(""), [kind, setKind] = useState("");
  const [seen, setSeen] = useState<MediaFile | null>(null);
  const box = useRef<HTMLDivElement>(null);
  useEffect(() => {
    let live = true;
    request<MediaFile[]>("media.list").then((m) => live && setAll(m), (e: Error) => live && (setAll([]), fail(e)));
    return () => void (live = false);
  }, [generation, project?.folder]);
  useEffect(() => stopMusic, []);
  const rows = useMemo(() => shownMedia(all ?? [], query, kind), [all, query, kind]);
  const virtual = useVirtualizer({ count: rows.length, getScrollElement: () => box.current, estimateSize: () => kRow, overscan: 8 });
  if (!project) return <EmptyState icon={Glyph.Image} title={t("No mod is open")} text={t("Your changes are kept in a mod.")} />;
  if (!all) return <Skeleton />;
  if (!all.length) return <EmptyState icon={Glyph.Image} title={t("No media yet")} text={t("Pictures, sounds and films you add to your mod show up here.")} />;
  const count = (k: string) => shownMedia(all, "", k).length;
  const remove = async (m: MediaFile) => {
    if (await askRemoval(mediaName(m.path), undefined, m.usedBy.length ? t("%1 files of your mod name it.", showNumber(m.usedBy.length)) : "")) await untilReloaded("media", () => request("media.remove", { path: m.path })).catch(fail);
  };
  return (
    <div className="entity-page">
      <div className="picture-tools">
        <SearchField value={query} onChange={setQuery} placeholder={t("Search by name")} />
        <SelectField value={kind} ariaLabel={t("Kind")} onChange={setKind} options={[
          ["", t("All"), all.length], ["picture", t("Pictures"), count("picture")], ["sound", t("Sounds"), count("sound")], ["film", t("Films"), count("film")], ["idle", t("Used nowhere"), all.filter(isIdle).length],
        ].map(([value, label, n]) => ({ value: String(value), label: `${label} (${showNumber(Number(n))})` }))} />
      </div>
      <div ref={box} className="media-list" role="table" aria-rowcount={rows.length} tabIndex={0}>
        <div style={{ height: virtual.getTotalSize(), position: "relative" }}>
          {virtual.getVirtualItems().map((v) => {
            const m = rows[v.index], name = mediaName(m.path), sounds = playing?.path === m.path;
            return (
              <div key={m.path} role="row" aria-rowindex={v.index + 1} data-media-file={m.path} className="media-row" style={{ height: v.size, transform: `translateY(${v.start}px)` }}>
                <span role="cell" className="media-look">
                  {m.kind === "picture" ? <button type="button" className="media-thumb" aria-label={t("Look at %1", name)} onClick={() => setSeen(m)}><GameIcon name={`texture:${m.path}`} size={48} /></button>
                    : m.kind === "film" ? <IconButton icon={Glyph.Play} label={t("Watch")} onClick={() => setSeen(m)} />
                    : <IconButton icon={sounds ? Glyph.Stop : Glyph.Play} label={sounds ? t("Stop") : t("Listen")} onClick={() => (sounds ? stopMusic() : void playSound(m.path))} />}
                </span>
                <span role="cell" className="media-name"><span className="media-file"><FileIcon name={name} directory={false} /><span title={m.path}>{name}</span></span><span className="media-folder">{mediaFolder(m.path)}</span></span>
                <span role="cell" className="media-where"><Where file={m} /></span>
                <span role="cell" className="media-size">{size(m.size)}</span>
                <IconButton icon={Glyph.Delete} label={t("Remove %1", name)} onClick={() => void remove(m)} />
              </div>
            );
          })}
        </div>
      </div>
      {seen && (
        <Dialog title={mediaName(seen.path)} className="film-dialog" onClose={() => setSeen(null)} footer={<Button onClick={() => setSeen(null)}>{t("Close")}</Button>}>
          {seen.kind === "film" ? <Film id={seen.path} byFile autoPlay /> : <div className="media-large"><GameIcon name={`texture:${seen.path}`} size={kPicture} /></div>}
        </Dialog>
      )}
    </div>
  );
}
