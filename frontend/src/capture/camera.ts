// The camera: only after the button was pressed (the host gives it for a moment then, host/capture.h), never the
// microphone, and off again as soon as it is not needed. What goes wrong is said in words
import { request } from "../bridge";
import { t } from "../i18n";

export interface Camera {
  stream: MediaStream;
  label: string;
  id: string;
}
export async function openCamera(deviceId?: string): Promise<Camera> {
  if (!navigator.mediaDevices?.getUserMedia) throw new Error(t("This window cannot use a camera."));
  await request("capture.allow");
  const want = (id?: string): MediaStreamConstraints => ({ audio: false, video: { ...(id ? { deviceId: { exact: id } } : {}), width: { ideal: 640 }, height: { ideal: 480 }, frameRate: { ideal: 30 } } });
  let stream: MediaStream;
  try {
    stream = await navigator.mediaDevices.getUserMedia(want(deviceId));
  } catch (e) {
    const name = (e as DOMException).name;
    if (deviceId && (name === "OverconstrainedError" || name === "NotFoundError")) return openCamera();
    throw new Error(cameraTrouble(name, (e as Error).message));
  }
  const track = stream.getVideoTracks()[0];
  return { stream, label: track?.label ?? "", id: track?.getSettings().deviceId ?? "" };
}
export function cameraTrouble(name: string, message = ""): string {
  if (name === "NotFoundError" || name === "DevicesNotFoundError") return t("No camera was found. Plug one in, or bring in a video file instead.");
  if (name === "NotReadableError" || name === "TrackStartError" || name === "AbortError") return t("The camera is in use by another program, or the system could not start it. Close the other program and try again.");
  if (name === "NotAllowedError" || name === "SecurityError")
    return /system/i.test(message)
      ? t("The system does not let programs use the camera. In Windows, turn it on under Settings, Privacy and security, Camera, for desktop apps.")
      : t("The camera was not allowed. Press the button again.");
  return t("The camera could not be started: %1", message || name);
}
export async function cameras(): Promise<{ id: string; label: string }[]> {
  const all = await navigator.mediaDevices.enumerateDevices();
  return all.filter((d) => d.kind === "videoinput").map((d, i) => ({ id: d.deviceId, label: d.label || t("Camera %1", i + 1) }));
}
export function closeCamera(c: Camera | null) {
  c?.stream.getTracks().forEach((track) => track.stop());
}
