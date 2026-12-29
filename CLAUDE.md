# X4Kit

Standalone modkit for X4: Foundations that writes extensions (content.xml + catalogs or loose files, XML as `<diff>`
patches). Sister project of CDKit (`D:\Development\CDKit`, Crimson Desert): reuse its stack, structure and rules, and
read it to see how something was solved; do not copy its game-specific code.

Stack (as CDKit): C++23 core (MSVC `-std:c++latest`), CLI first; the editor `X4Kit.exe` will be a native Win32 host with
a WebView2 UI (React + TypeScript) like CDKit's. XML is pugixml (DOM + XPath 1.0).

## Layout

| Path | What |
| --- | --- |
| `core/` | `x4_core` static lib, public headers under `core/include/x4/` |
| `apps/x4kit/` | CLI (`x4kit-cli.exe`); every core feature is reachable here before the editor gets it |
| `host/` | the editor's native side (`X4Kit.exe`): window, WebView2, request backend (docs/EDITOR.md) |
| `linux/` | the editor's window on Linux (Electron) around `host/linux/`; packages with `scripts/build_linux.sh` (docs/LINUX.md) |
| `frontend/` | the editor's UI (React + TypeScript, npm; built into `bin/web`) |
| `i18n/locales/` | UI text per language: every language X4 has texts in (16) |
| `tests/` | unit tests, no framework (`CHECK` macro in `tests/check.h`) |
| `docs/` | **`KNOWLEDGE.md` first** (short index: what is known where, how sure), `ARCHITECTURE.md`, `ROADMAP.md`, `CLI.md`, `formats/*.md` (each opens with `## Status`) |
| `scripts/` | `setup_deps.py`; `deploy.py` makes a release (docs/RELEASING.md, `CHANGELOG.md`); research scripts in `scripts/re/<topic>/` with a README |

## Build and verify

```
python scripts\setup_deps.py          # once: third_party/pugixml, nlohmann/json, libogg, libvorbis ...
build.bat                             # vcvars64 (BuildTools 18) -> cmake --preset release -> build -> ctest
build\release\bin\x4kit-cli verify --roundtrip   # read-only check against the installed game; must stay "all good"
cd frontend && npm run typecheck && npm run test   # the UI alone (the CMake build runs npm ci / npm run build itself)
```

Linux, from Windows: `wsl -d Ubuntu-24.04 -u root -- bash scripts/linux_in_wsl.sh <folder>` builds, tests and packs.

## Rules

These rules apply to every AI agent: `AGENTS.md` points here. Change a rule here and keep AGENTS.md in line.

- The game folder (`D:\SteamLibrary\steamapps\common\X4 Foundations`) is the user's install: read freely, **never write
  there without asking** (that includes `extensions\`). Steam verify deletes unknown files there, so no sources or
  backups in it either. Extensions found there that are not Egosoft's (e.g. `stormtrooper_npcs`) are the user's.
- No game assets in the repo (`.gitignore` blocks `.cat`/`.dat`); extracted samples go to a scratch folder.
- Every parser treats input as hostile: counts and sizes checked against what is there, `x4::Error` on failure, never
  crash or over-allocate. `verify` must stay fast (a few seconds). A new parser gets a target in `tests/fuzz.cpp`:
  `x4kit-fuzz [--seconds N] [--seed S]` mutates real game files through every parser (ctest runs a 3 s synthetic
  smoke); a crash, a foreign exception, a run over 1 s or memory far past the input is a bug.
- The patch engine follows the game, not the RFC, where they differ: every difference is a finding with evidence in
  `docs/formats/xml_diff.md`. A patch the DLCs use that fails in `verify` is a bug in X4Kit until shown otherwise.
- `make_diff` checks itself with the patch engine; never weaken that check. Changes to `xml_patch` or `xml_diff` keep
  `x4kit-cli verify --roundtrip` at "all good" for the DLCs and get a unit test.
- Windows and Linux: system calls stay in the files that have both branches; paths from the game or a mod go through
  `x4::in_folder` (Linux minds upper and lower case).
- Comments explain why, English, dense one-liners. All documents are English.
- Git Bash heredocs eat backslashes: write C++ and Windows paths with the Write/Edit tools. A C++ raw string whose text
  holds `)"` (XPath like `not(...)"`) needs a delimiter: `R"~( ... )~"`.
- In-game tests only when the user asks for one.
- The editor follows CDKit's UI rules:
  - The WebView/UI thread and the window thread only dispatch requests, update small state and paint; they never read,
    merge or diff game data. Data work runs in `host/backend`'s bounded workers; never wait for it synchronously from a
    window callback (teardown joins the workers).
  - Every user-facing UI string goes into every catalog in `i18n/locales/` with its placeholders; no English fallback
    in other languages. `npm run test` checks it.
  - UI text uses normal font weight, headings included: no bold.
  - Every file or folder entity shows the operating system's icon (`frontend/src/FileIcon.tsx`, host `files.icon`).
  - No `window.confirm` / `alert` / `prompt` in the page; colours and sizes as CSS tokens in `styles.css`.
  - Large result views get virtual scrolling (`ui/Tree`, `useVirtualizer`).
- XML stays in the background of the editor: what a modder edits is an entity form (docs/ENTITIES.md). A new kind is data
  in `core/src/entities/`, its labels marked `L("...")`; raw files belong in the "Game files" area.
- UI checks run in the background, never by taking over the user's screen, mouse or keyboard: `node
  scripts/ui/drive.mjs <steps.json>` starts `X4Kit.exe --automation <port> --offscreen` (outside every monitor, no
  taskbar button, never activated) and clicks, fills, reads and screenshots the page through WebView2's DevTools
  protocol (docs/EDITOR.md, "Automation").
