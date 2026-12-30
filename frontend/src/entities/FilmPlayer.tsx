// A film of the New Game menu, played where it is chosen. The host opens the game's film folder for the page.
import { useEffect, useState } from "react";
import { request } from "../bridge";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { Button, Dialog, IconButton, Spinner } from "../ui";
import { stopMusic } from "./MusicPlayer";

// `byFile`: `id` is the video file itself, else the film's id
export function Film({ id, byFile, autoPlay }: { id: string; byFile?: boolean; autoPlay?: boolean }) {
  const [film, setFilm] = useState<{ id: string; url: string; error: string }>({ id: "", url: "", error: "" });
  useEffect(() => {
    let live = true;
    stopMusic();
    // (moving through the list: only the film one stays on is opened)
    const wait = setTimeout(() => request<{ url: string }>("film.open", byFile ? { video: id } : { id }).then(
      ({ url }) => live && setFilm({ id, url, error: "" }),
      () => live && setFilm({ id, url: "", error: t("There is no video file for this film.") }),
    ), autoPlay ? 0 : 200);
    return () => {
      live = false;
      clearTimeout(wait);
    };
  }, [id, byFile]);
  if (film.id !== id) return <div className="film-box"><Spinner /></div>;
  if (film.error) return <p className="music-note">{film.error}</p>;
  return (
    <video key={film.url} className="film-box" src={film.url} controls autoPlay={autoPlay} preload="metadata" disablePictureInPicture
      onError={() => setFilm({ id, url: "", error: t("This film cannot be played here.") })} />
  );
}

export function FilmButton({ id, name }: { id: string; name: string }) {
  const [open, setOpen] = useState(false);
  return (
    <>
      <IconButton icon={Glyph.Play} label={t("Watch")} onClick={() => setOpen(true)} />
      {open && <Dialog title={name} className="film-dialog" onClose={() => setOpen(false)} footer={<Button onClick={() => setOpen(false)}>{t("Close")}</Button>}><Film id={id} autoPlay /></Dialog>}
    </>
  );
}
