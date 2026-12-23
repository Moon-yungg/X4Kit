// Appearance (Settings > Appearance and the Preferences menu): dark, light or the system's choice, plus a Windows
// accent, one of the fixed palette colours, or a black/white accent that follows the current theme. Kept per viewer
// (localStorage) and applied before the first paint (main.tsx) as `data-theme` and the accent variables.
import { useSyncExternalStore } from 'react';
import { hasHost, on, request, send } from './services/bridge';

export type ThemeMode = 'system' | 'dark' | 'light';
export const kDefaultAccent = '#0078d4';  // fallback only when Windows has no accent colour
export const kAccentPalette = [
  '#f44336', '#e91e63', '#9c27b0', '#673ab7', '#3f51b5', '#2196f3', '#03a9f4', '#00bcd4',
  '#009688', '#4caf50', '#8bc34a', '#cddc39', '#ffeb3b', '#ffc107', '#ff9800', '#ff5722',
  '#795548', '#9e9e9e', '#607d8b',
] as const;
const kModeKey = 'x4kit.theme', kAccentKey = 'x4kit.accent';
const valid = (hex: string) => /^#[0-9a-f]{6}$/i.test(hex);

function read(key: string, fallback: string): string {
  try {
    return localStorage.getItem(key) ?? fallback;
  } catch {
    return fallback;
  }
}
function write(key: string, value: string | null) {
  try {
    if (value === null) localStorage.removeItem(key);
    else localStorage.setItem(key, value);
  } catch {
    /* (only this session) */
  }
}

let mode = read(kModeKey, 'system') as ThemeMode;
const savedAccent = read(kAccentKey, 'system').toLowerCase();
const isPaletteAccent = (value: string) => kAccentPalette.some((color) => color === value);
// Retain existing palette choices, and migrate old arbitrary colours to the new system default. The old black/white
// theme buttons stored a fixed hex value, so migrate those to the theme-following choice.
let accentChoice = savedAccent === 'theme' || savedAccent === '#000000' || savedAccent === '#ffffff'
  ? 'theme'
  : isPaletteAccent(savedAccent) ? savedAccent : 'system';
if (savedAccent !== accentChoice && savedAccent !== 'system') write(kAccentKey, accentChoice);
let systemAccent = '';
const listeners = new Set<() => void>();
const system: MediaQueryList = window.matchMedia?.('(prefers-color-scheme: dark)') ?? ({ matches: true, addEventListener() {} } as unknown as MediaQueryList);  // (none in the tests)

export function themeMode(): ThemeMode {
  return mode;
}
export function accentColor(): string {
  if (accentChoice === 'theme') return isDark() ? '#ffffff' : '#000000';
  return accentChoice === 'system' ? systemAccent || kDefaultAccent : accentChoice;
}
export function isDark(): boolean {
  return mode === 'dark' || (mode === 'system' && system.matches);
}

export function applyTheme() {
  const dark = isDark();
  const root = document.documentElement;
  root.dataset.theme = dark ? 'dark' : 'light';
  const hex = accentColor();
  const [r, g, b] = [1, 3, 5].map((i) => parseInt(hex.slice(i, i + 2), 16));
  const linear = [r, g, b].map((channel) => {
    const value = channel / 255;
    return value <= 0.04045 ? value / 12.92 : ((value + 0.055) / 1.055) ** 2.4;
  });
  const luminance = 0.2126 * linear[0] + 0.7152 * linear[1] + 0.0722 * linear[2];
  const whiteContrast = 1.05 / (luminance + 0.05);
  const blackContrast = (luminance + 0.05) / 0.05;
  root.style.setProperty('--accent', hex);
  root.style.setProperty('--accent-soft', `rgba(${r}, ${g}, ${b}, ${dark ? 0.25 : 0.2})`);
  root.style.setProperty('--text-on-accent', whiteContrast >= blackContrast ? '#ffffff' : '#000000');
  // the native title bar in the page's background grey
  send({ type: 'theme', dark, caption: getComputedStyle(root).getPropertyValue('--bg').trim() });
  for (const listener of listeners) listener();
}
system.addEventListener('change', () => mode === 'system' && applyTheme());

// The Windows accent is read from the host after "ready" and again when Windows changes it.
export function loadSystemAccent() {
  if (!hasHost) return;
  void request<string | null>('settings.systemAccent')
    .then((hex) => {
      systemAccent = hex && valid(hex) ? hex : '';
      if (accentChoice === 'system') applyTheme();
    })
    .catch(() => undefined);
}
on('systemAccent', loadSystemAccent);

// a mode for this session only, not stored (the command line's --theme: screenshots of both themes)
export function applySessionTheme(next: ThemeMode) {
  mode = next;
  applyTheme();
}
export function setThemeMode(next: ThemeMode) {
  mode = next;
  write(kModeKey, next);
  applyTheme();
}
export function setAccentColor(next: string) {
  const value = next.toLowerCase();
  if (value === 'system' || value === 'theme' || isPaletteAccent(value)) {
    accentChoice = value;
    write(kAccentKey, accentChoice);
    applyTheme();
  }
}

// Re-render on a theme change and when the Windows accent is updated by the host.
export function useTheme(): { mode: ThemeMode; accent: string; accentChoice: string; systemAccent: boolean; themeAccent: boolean; dark: boolean } {
  const key = useSyncExternalStore(
    (notify) => {
      listeners.add(notify);
      return () => listeners.delete(notify);
    },
    () => `${mode}|${accentColor()}|${accentChoice}|${isDark()}`,
  );
  return {
    mode,
    accent: accentColor(),
    accentChoice,
    systemAccent: accentChoice === 'system',
    themeAccent: accentChoice === 'theme',
    dark: key.endsWith('true'),
  };
}
