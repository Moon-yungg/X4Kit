// What a running import is doing ("character" events of the host)
import { useEffect, useState } from "react";
import { on } from "../bridge";
import { t } from "../i18n";
import { Spinner } from "../ui";

interface Step {
  step: "read" | "fit" | "pictures" | "write";
  done: number;
  all: number;
}

export function ImportProgress() {
  const [at, setAt] = useState<Step>({ step: "read", done: 0, all: 0 });
  useEffect(() => on<Step>("character", setAt), []);
  const text = {
    read: t("Reading the model"),
    fit: t("Moving it onto the game's skeleton"),
    pictures: t("Converting the pictures"),
    write: t("Writing into your mod"),
  }[at.step];
  const part = at.step === "read" ? 0.05 : at.step === "fit" ? 0.15 : at.step === "pictures" ? 0.2 + (0.7 * at.done) / Math.max(1, at.all) : 0.95;
  return (
    <div className="character-progress" role="status">
      <Spinner />{text}
      <span className="character-progress-track"><span style={{ width: `${Math.round(part * 100)}%` }} /></span>
    </div>
  );
}
