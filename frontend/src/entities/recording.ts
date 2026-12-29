// A recording for a name: any sound file the browser reads, or the microphone, made into what the host takes: one channel,
// 44.1 kHz, 16 bit WAV as base64. The game's own format and the radio kinds are made on saving (core: sound_file.h).
import { request } from "../bridge";
import { t } from "../i18n";

const kRate = 44100, kLongest = 60;

export function wavOf(samples: Float32Array, rate = kRate): Uint8Array {
  const out = new DataView(new ArrayBuffer(44 + samples.length * 2));
  const word = (at: number, s: string) => [...s].forEach((c, i) => out.setUint8(at + i, c.charCodeAt(0)));
  word(0, "RIFF"), out.setUint32(4, 36 + samples.length * 2, true), word(8, "WAVEfmt "), out.setUint32(16, 16, true);
  out.setUint16(20, 1, true), out.setUint16(22, 1, true), out.setUint32(24, rate, true), out.setUint32(28, rate * 2, true);
  out.setUint16(32, 2, true), out.setUint16(34, 16, true), word(36, "data"), out.setUint32(40, samples.length * 2, true);
  samples.forEach((v, i) => out.setInt16(44 + i * 2, Math.round(Math.max(-1, Math.min(1, v)) * 32767), true));
  return new Uint8Array(out.buffer);
}
export function base64Of(bytes: Uint8Array): string {
  let s = "";
  for (let i = 0; i < bytes.length; i += 0x8000) s += String.fromCharCode(...bytes.subarray(i, i + 0x8000));
  return btoa(s);
}

// the whole sound of a file, for a draft (Value.voice)
export async function readSound(file: Blob): Promise<string> {
  let sound: AudioBuffer;
  try {
    sound = await new OfflineAudioContext(1, 1, kRate).decodeAudioData(await file.arrayBuffer());  // (brings it to this rate, too)
  } catch {
    throw new Error(t("This file has no sound X4Kit can read."));
  }
  if (sound.duration > kLongest) throw new Error(t("The recording is longer than a minute."));
  const one = new Float32Array(sound.length);
  for (let c = 0; c < sound.numberOfChannels; c++) sound.getChannelData(c).forEach((v, i) => (one[i] += v / sound.numberOfChannels));
  if (!one.some((v) => Math.abs(v) > 0.003)) throw new Error(t("Nothing is to be heard in the recording."));
  return base64Of(wavOf(one));
}

function microphoneTrouble(name: string, message: string): string {
  if (name === "NotFoundError" || name === "DevicesNotFoundError") return t("No microphone was found. Plug one in, or choose a sound file instead.");
  if (name === "NotAllowedError" || name === "SecurityError") return t("The microphone was not allowed. Press the button again; in Windows it is turned on under Settings, Privacy and security, Microphone, for desktop apps.");
  return t("The microphone could not be started: %1", message || name);
}

export interface Take { stop: () => void; done: Promise<Blob | null> }  // null: stopped before anything was recorded
// The microphone is on from here until stop, or for a minute at most
export async function record(): Promise<Take> {
  if (!navigator.mediaDevices?.getUserMedia) throw new Error(t("The microphone could not be started: %1", ""));
  await request("capture.allow", { microphone: true });
  let stream: MediaStream;
  try {
    stream = await navigator.mediaDevices.getUserMedia({ video: false, audio: { echoCancellation: false, noiseSuppression: true, autoGainControl: true } });
  } catch (e) {
    throw new Error(microphoneTrouble((e as DOMException).name, (e as Error).message));
  }
  const parts: Blob[] = [];
  const recorder = new MediaRecorder(stream);
  const done = new Promise<Blob | null>((resolve) => {
    recorder.ondataavailable = (e) => void (e.data.size && parts.push(e.data));
    recorder.onstop = () => {
      window.clearTimeout(limit);
      stream.getTracks().forEach((track) => track.stop());
      resolve(parts.length ? new Blob(parts, { type: recorder.mimeType }) : null);
    };
  });
  const stop = () => void (recorder.state !== "inactive" && recorder.stop());
  const limit = window.setTimeout(stop, (kLongest - 1) * 1000);
  recorder.start();
  return { stop, done };
}
