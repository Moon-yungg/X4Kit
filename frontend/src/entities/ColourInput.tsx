import { useEffect, useRef } from "react";

// the system's colour dialog reports every move of the mouse; what counts is the colour it is closed with
export function ColourInput({ value, label, onCommit }: { value: string; label: string; onCommit: (hex: string) => void }) {
  const input = useRef<HTMLInputElement>(null), commit = useRef(onCommit);
  commit.current = onCommit;
  useEffect(() => {
    const el = input.current!, done = () => commit.current(el.value);
    el.addEventListener("change", done);
    return () => el.removeEventListener("change", done);
  }, []);
  useEffect(() => void (input.current!.value = value), [value]);
  return <input ref={input} type="color" className="ui-color" defaultValue={value} aria-label={label} title={label} />;
}
