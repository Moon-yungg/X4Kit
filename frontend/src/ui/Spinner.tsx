// The shared circular task indicator: no progress value spins; a determinate value draws that fraction of the ring.
import './Spinner.css';

export function Spinner({ progress, label }: { progress?: number; label?: string } = {}) {
  if (progress === undefined) return <span className="ui-spinner" aria-hidden="true" />;
  const fraction = Math.max(0, Math.min(1, progress));
  const circumference = 2 * Math.PI * 8;
  return (
    <span
      className="ui-spinner ui-spinner-progress"
      role="progressbar"
      aria-label={label}
      aria-valuemin={0}
      aria-valuemax={100}
      aria-valuenow={Math.round(fraction * 100)}
    >
      <svg viewBox="0 0 20 20" aria-hidden="true">
        <circle className="ui-spinner-track" cx="10" cy="10" r="8" />
        <circle className="ui-spinner-value" cx="10" cy="10" r="8" strokeDasharray={circumference} strokeDashoffset={circumference * (1 - fraction)} />
      </svg>
    </span>
  );
}
