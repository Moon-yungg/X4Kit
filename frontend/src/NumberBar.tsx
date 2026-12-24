// A number between a least and a most on a page that is no entity form: the slider with a box beside it for exact values
// (the forms have entities/fields.tsx "NumberInput")
import { useState } from "react";
import { NumberField, Slider } from "./ui";
import "./entities/entities.css";

export function NumberBar({ value, min, max, from = min, to = max, digits, step, unit, label, live, onCommit }: {
  value: number;
  min: number;  // what is taken
  max: number;
  from?: number;  // the slider's ends, where they are not the limits
  to?: number;
  digits?: number;
  step?: number;
  unit?: string;
  label: string;
  live?: boolean;  // every place under the mouse counts, not only the last (a picture that shows it at once)
  onCommit: (value: number) => void;
}) {
  const [sliding, setSliding] = useState<number | null>(null);
  const within = (n: number) => Math.min(max, Math.max(min, n));
  return (
    <span className="number-bar">
      {to > from && <Slider value={sliding ?? value} min={from} max={to} whole={digits === 0} label={label}
        onSlide={(n) => (live ? onCommit : setSliding)(within(n))}
        onCommit={(n) => {
          setSliding(null);
          if (!live && within(n) !== value) onCommit(within(n));
        }} />}
      <NumberField value={sliding ?? value} min={min} max={max} digits={digits} step={step} ariaLabel={label} onCommit={onCommit} />
      {unit && <span className="form-unit">{unit}</span>}
    </span>
  );
}
