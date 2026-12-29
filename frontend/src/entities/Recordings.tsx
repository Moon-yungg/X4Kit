// What the game says aloud of a name: beside the field, a small window with a line for each language the game speaks. A
// recording is part of the draft (Value.voice): it is undone, discarded and saved with the name it belongs to.
import { useCallback, useEffect, useRef, useState } from "react";
import { createPortal } from "react-dom";
import { request } from "../bridge";
import { useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { fail } from "../shell/documents";
import { useWorkbench } from "../shell/workbench";
import { Button, cx, IconButton, Popover, SelectField, Skeleton } from "../ui";
import { playSound, stopMusic, usePlaying } from "./MusicPlayer";
import { readSound, record, type Take } from "./recording";
import type { Value } from "./model";
import { languageName } from "./Translations";

interface Spoken { lang: number; path: string | null; mine: boolean }
export const isTextRef = (text: string) => /^\{\d+,\d+\}$/.test(text.replace(/\s/g, ""));

export function RecordingsButton({ value, onChange }: { value: Value; onChange: (v: Value) => void }) {
  const [anchor, setAnchor] = useState<DOMRect | null>(null);
  const close = useCallback(() => setAnchor(null), []);
  const { active } = useWorkbench();
  useEffect(close, [active, close]);  // (another page in front: this one stays mounted)
  const drafted = Object.keys(value.voice ?? {}).length > 0;
  return (
    <>
      <IconButton icon={Glyph.Speaker} aria-expanded={!!anchor} className={cx(drafted && "recordings-new")} data-recordings
        label={value.text.trim() ? t("Announcement: what the ship's computer says") : t("Announcement: give it a name first")} disabled={!value.text.trim()}
        onClick={(e) => setAnchor(e.currentTarget.getBoundingClientRect())} />
      {anchor && createPortal(
        <Popover anchor={anchor} onClose={close} title={t("Announcement")} className="recordings"><Recordings value={value} onChange={onChange} /></Popover>, document.body)}
    </>
  );
}

function Recordings({ value, onChange }: { value: Value; onChange: (v: Value) => void }) {
  const generation = useGeneration();
  // a name typed anew keeps the mod's own recordings, not those of the game's name it had
  const stored = isTextRef(value.text) ? value.text : value.from ?? "", typed = !isTextRef(value.text);
  const [spoken, setSpoken] = useState<Spoken[] | null>(null);
  useEffect(() => {
    let live = true;
    request<Spoken[]>("voice.spoken", { text: stored }).then((l) => live && setSpoken(l), (e: Error) => live && (fail(e), setSpoken([])));
    return () => {
      live = false;
    };
  }, [stored, generation]);
  const [into, setInto] = useState("");  // the languages a new one is for; "": all
  const [busy, setBusy] = useState(false);
  const [take, setTake] = useState<Take | null>(null);
  const [seconds, setSeconds] = useState(0);
  const running = useRef<Take | null>(null), gone = useRef(false), file = useRef<HTMLInputElement>(null);
  const now = useRef(value);
  now.current = value;
  useEffect(() => {
    gone.current = false;
    return () => {
      gone.current = true;  // closed: the microphone goes off, and what it heard is dropped
      running.current?.stop();
      stopMusic();
    };
  }, []);
  useEffect(() => {
    if (!take) return;
    const began = Date.now(), timer = window.setInterval(() => setSeconds(Math.floor((Date.now() - began) / 1000)), 200);
    return () => {
      window.clearInterval(timer);
      setSeconds(0);
    };
  }, [take]);
  const playing = usePlaying();
  if (!spoken) return <Skeleton rows={3} />;

  const set = (voice: Record<string, string>) => {
    const { voice: _, ...rest } = now.current;
    onChange(Object.keys(voice).length ? { ...rest, voice } : rest);
  };
  const bring = async (sound: Blob) => {
    setBusy(true);
    try {
      const wav = await readSound(sound);
      const langs = into ? [into] : spoken.map((x) => String(x.lang));
      if (!gone.current) set({ ...now.current.voice, ...Object.fromEntries(langs.map((l) => [l, wav])) });
    } catch (e) {
      if (!gone.current) fail(e as Error);
    }
    if (!gone.current) setBusy(false);
  };
  const listen = async () => {
    stopMusic();
    setBusy(true);
    try {
      const mine = await record();
      running.current = mine;
      if (gone.current) return mine.stop();
      setTake(mine);
      const sound = await mine.done;
      running.current = null;
      if (gone.current) return;
      setTake(null);
      if (sound) await bring(sound);
    } catch (e) {
      if (!gone.current) fail(e as Error);
    }
    if (!gone.current) setBusy(false);
  };
  return (
    <>
      {spoken.map((x) => {
        const lang = String(x.lang), drafted = value.voice?.[lang];
        const there = x.path && (x.mine || !typed) ? x.path : null;
        const key = drafted ? `draft:${lang}` : there ?? "", on = !!key && playing?.path === key;
        const state = drafted ? t("New recording") : drafted === "" ? t("Is taken out") : there ? (x.mine ? t("Your recording") : t("The game's recording")) : t("No recording");
        return (
          <div key={lang} className="recordings-row" data-lang={lang}>
            <span className="recordings-lang">{languageName(x.lang)}</span>
            <span className={cx("recordings-state", drafted !== undefined && "recordings-new")}>{state}</span>
            <IconButton icon={on ? Glyph.Stop : Glyph.Play} label={on ? t("Stop") : t("Listen")} disabled={!key || drafted === "" || !!take}
              onClick={() => (on ? stopMusic() : void playSound(key, drafted ? { type: "audio/wav", sound: drafted } : undefined))} />
            {drafted !== undefined
              ? <IconButton icon={Glyph.Reset} label={t("Leave it as it was")} onClick={() => { const { [lang]: _, ...rest } = value.voice ?? {}; set(rest); }} />
              : <IconButton icon={Glyph.Delete} label={t("Take your recording out")} disabled={!x.mine} onClick={() => set({ ...value.voice, [lang]: "" })} />}
          </div>
        );
      })}
      <div className="recordings-new-row">
        <SelectField ariaLabel={t("For which language")} value={into} disabled={busy} onChange={setInto}
          options={[{ value: "", label: t("For all languages") }, ...spoken.map((x) => ({ value: String(x.lang), label: languageName(x.lang) }))]} />
        <Button icon={Glyph.Folder} disabled={busy} onClick={() => file.current?.click()}>{t("Choose a file")}</Button>
        {take
          ? <Button icon={Glyph.Stop} variant="primary" onClick={take.stop}>{t("Stop (%1 s)", seconds)}</Button>
          : <Button icon={Glyph.Mic} disabled={busy} title={t("The microphone is on only while you record.")} onClick={() => void listen()}>{t("Record")}</Button>}
        <input ref={file} type="file" hidden accept="audio/*,.wav,.ogg,.mp3,.m4a,.flac" onChange={(e) => {
          const f = e.target.files?.[0];
          e.target.value = "";
          if (f) void bring(f);
        }} />
      </div>
      <p className="form-note">{t("The radio versions are made for you. In languages the game does not speak, it says the English one.")}</p>
    </>
  );
}
