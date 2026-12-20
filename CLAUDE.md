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
| `tests/` | unit tests, no framework (`CHECK` macro in `tests/check.h`) |
| `docs/` | **`KNOWLEDGE.md` first** (short index: what is known where, how sure), `ARCHITECTURE.md`, `ROADMAP.md`, `CLI.md`, `formats/*.md` (each opens with `## Status`) |
| `scripts/` | `setup_deps.py`; research scripts in `scripts/re/<topic>/` with a README |

## Build and verify

```
python scripts\setup_deps.py          # once: third_party/pugixml
build.bat                             # vcvars64 (BuildTools 18) -> cmake --preset release -> build -> ctest
build\release\bin\x4kit-cli verify --roundtrip   # read-only check against the installed game; must stay "all good"
```

## Rules

These rules apply to every AI agent: `AGENTS.md` points here. Change a rule here and keep AGENTS.md in line.

- The game folder (`D:\SteamLibrary\steamapps\common\X4 Foundations`) is the user's install: read freely, **never write
  there without asking** (that includes `extensions\`). Steam verify deletes unknown files there, so no sources or
  backups in it either. Extensions found there that are not Egosoft's (e.g. `stormtrooper_npcs`) are the user's.
- No game assets in the repo (`.gitignore` blocks `.cat`/`.dat`); extracted samples go to a scratch folder.
- Every parser treats input as hostile: counts and sizes checked against what is there, `x4::Error` on failure, never
  crash or over-allocate. `verify` must stay fast (a few seconds).
- The patch engine follows the game, not the RFC, where they differ: every difference is a finding with evidence in
  `docs/formats/xml_diff.md`. A patch the DLCs use that fails in `verify` is a bug in X4Kit until shown otherwise.
- `make_diff` checks itself with the patch engine; never weaken that check. Changes to `xml_patch` or `xml_diff` keep
  `x4kit-cli verify --roundtrip` at "all good" for the DLCs and get a unit test.
- Comments explain why, English, dense one-liners. All documents are English.
- Git Bash heredocs eat backslashes: write C++ and Windows paths with the Write/Edit tools. A C++ raw string whose text
  holds `)"` (XPath like `not(...)"`) needs a delimiter: `R"~( ... )~"`.
- In-game tests only when the user asks for one.
- Later, for the editor: the rules of CDKit's CLAUDE.md about the UI thread, search providers, icons, translations and
  dialogs apply here too; copy them in when the editor starts.
