// Hearing a cluster's music: a piece of music in the game is often a choice of many recordings, so the player names
// the one that sounds and goes on to the next. One recording sounds at a time, whoever started it.
import { useEffect, useState, useSyncExternalStore } from "react";
import { request } from "../bridge";
import { gameLanguage, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { fail } from "../shell/documents";
import { Button, cx, IconButton } from "../ui";

export interface Track { path: string; title: string; weight: number }
type Playing = { path: string; state: "loading" | "playing" } | null;

let playing: Playing = null;
let audio: HTMLAudioElement | null = null;
let address = "";
const listeners = new Set<() => void>();
const set = (next: Playing) => {
  playing = next;
  listeners.forEach((f) => f());
};
export const usePlaying = () => useSyncExternalStore((f) => (listeners.add(f), () => void listeners.delete(f)), () => playing);

export function stopMusic() {
  audio?.pause();
  audio = null;
  if (address) URL.revokeObjectURL(address);
  address = "";
  if (playing) set(null);
}
// a file of the game or the mod, or a sound at hand (then path is only the key of who plays)
export async function playSound(path: string, own?: { type: string; sound: string }) {
  stopMusic();
  const mine: Playing = { path, state: "loading" };
  set(mine);
  try {
    const { sound, type } = own ?? await request<{ sound: string; type: string }>("sound.file", { path });
    const blob = await (await fetch(`data:${type};base64,${sound}`)).blob();
    if (playing !== mine) return;  // stopped or another one chosen meanwhile
    address = URL.createObjectURL(blob);
    audio = new Audio(address);
    audio.onended = stopMusic;
    await audio.play();
    if (playing === mine) set({ path, state: "playing" });
  } catch (e) {
    if (playing !== mine) return;
    stopMusic();
    fail(e as Error);
  }
}

function useTracks(kind: string, id: string) {
  const generation = useGeneration();
  const [state, setState] = useState<{ id: string; tracks: Track[] }>({ id: "", tracks: [] });
  useEffect(() => {
    if (!id) return;
    let live = true;
    request<Track[]>("sound.tracks", { kind, id, lang: gameLanguage() }).then((tracks) => live && setState({ id, tracks }), () => live && setState({ id, tracks: [] }));
    return () => {
      live = false;
    };
  }, [kind, id, generation]);
  return state.id === id ? state.tracks : null;
}

// beside the field: play / stop, and while it plays a line with the recording's name
export function MusicButton({ kind, id }: { kind: string; id: string }) {
  const tracks = useTracks(kind, id)?.filter((x) => x.path) ?? [];
  const now = usePlaying();
  const at = tracks.findIndex((x) => x.path === now?.path);
  useEffect(() => stopMusic, [id]);  // the page closes, or other music is chosen
  if (!tracks.length) return null;
  return (
    <>
      <IconButton icon={at < 0 ? Glyph.Play : Glyph.Stop} label={at < 0 ? t("Listen") : t("Stop")} onClick={() => (at < 0 ? void playSound(tracks[0].path) : stopMusic())} />
      {at >= 0 && (
        <div className="music-now">
          <span title={tracks[at].title}>{now?.state === "loading" ? t("Loading") : tracks[at].title}</span>
          {tracks.length > 1 && <>
            <span className="music-count">{t("%1 of %2", at + 1, tracks.length)}</span>
            <IconButton icon={Glyph.ArrowNext} label={t("Next recording")} onClick={() => void playSound(tracks[(at + 1) % tracks.length].path)} />
          </>}
        </div>
      )}
    </>
  );
}

// beside the list to choose from: every recording of the highlighted music
export function MusicPreview({ kind, id }: { kind: string; id: string }) {
  const tracks = useTracks(kind, id), voice = kind === "voicesequence";
  const now = usePlaying();
  useEffect(() => stopMusic, [id]);
  if (!tracks) return null;
  const all = tracks.reduce((sum, x) => sum + x.weight, 0);
  return (
    <div className="music-tracks">
      <p className="music-note">{voice ? (tracks.length ? t("What is said:") : t("Nothing is said here.")) : tracks.length > 1 ? t("The game picks one of %1 recordings each time.", tracks.length) : tracks.length ? t("One recording") : t("This music has no recording.")}</p>
      {tracks.map((x, i) => {
        const on = !!x.path && now?.path === x.path;
        return (
          <Button key={i} variant="quiet" icon={on ? Glyph.Stop : Glyph.Play} disabled={!x.path} className={cx("music-track", voice && "music-spoken", on && "music-track-on")}
            title={x.path ? x.title : t("The recording is not in the game's files.")} onClick={() => (on ? stopMusic() : void playSound(x.path))}>
            <span className="music-title">{x.title}</span>
            {!voice && tracks.length > 1 && all > 0 && <span className="music-count">{Math.round((x.weight / all) * 100)} %</span>}
          </Button>
        );
      })}
    </div>
  );
}
