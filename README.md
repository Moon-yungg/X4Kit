# X4Kit

**[Website](https://moon-yungg.github.io/X4Kit-Releases/)** - **[Download](https://github.com/Moon-yungg/X4Kit-Releases/releases/latest)**

Standalone modkit for **X4: Foundations**: browse the game's files, see every XML file as the game sees it (base game
plus all DLCs and mods merged in load order), edit it, and get the minimal `<diff>` patch for your extension written
for you. Sister project of [CDKit](https://github.com/Moon-yungg/CDKit-Releases) (the Crimson Desert modkit): same stack and working rules, new code.

The hard part of X4 modding is its XML patching: an extension never ships whole game files, it ships `<diff>`
documents that add, replace or remove single attributes, elements, text or comment markers by XPath, guarded by
`if` conditions, stacked by every DLC and mod in dependency order. X4Kit implements that engine (apply) and its
inverse (generate), and proves both against the installed game on every `verify`.

What is known about the game's formats: [docs/KNOWLEDGE.md](docs/KNOWLEDGE.md). Plan: [docs/ROADMAP.md](docs/ROADMAP.md).

## Layout

- `core/` - C++23 library `x4_core`: catalogs (.cat/.dat), extensions and load order, the virtual file system,
  XML patch engine (`xml_patch`), patch generator (`xml_diff`), projects and catalog writer (`project`)
- `apps/x4kit/` - `x4kit-cli.exe`, the command line; every core feature is reachable here before the editor gets it
- `tests/` - unit tests, no framework (`CHECK` macro)
- `docs/` - knowledge index, architecture, roadmap, CLI, `formats/*.md`
- `scripts/` - `setup_deps.py` (third-party sources), research scripts under `scripts/re/<topic>/`

- `linux/` - the editor's window on Linux (Electron)
- `host/`, `frontend/` - the editor `X4Kit.exe`: native Win32 host with a WebView2 UI (React + TypeScript), as CDKit's;
  see [docs/EDITOR.md](docs/EDITOR.md)

## Building

Requirements: Visual Studio Build Tools 18 (MSVC, CMake and Ninja are included), Python 3 (for the setup script) and
Node.js with npm (the editor's UI).

```
python scripts\setup_deps.py   # once: pugixml and nlohmann/json into third_party\
build.bat                       # release build + tests, output build\release\bin\ (X4Kit.exe, x4kit-cli.exe)
build.bat debug
```

Linux: `scripts/build_linux.sh` (GCC 15 or Clang 19, CMake, Ninja, Python 3, Node.js) makes an AppImage; see
[docs/LINUX.md](docs/LINUX.md).

## x4kit-cli

The game is found via Steam, otherwise `--game <folder>` or the environment variable `X4KIT_GAME`.

```
x4kit-cli info                                   game folder, version, catalogs, active extensions
x4kit-cli ext                                    extensions and their load order
x4kit-cli ls libraries/ -l                       virtual files: size, source catalog, which extensions patch them
x4kit-cli cat libraries/wares.xml --steps        the merged file the game sees, and what each extension did
x4kit-cli extract md/ out\ --merged              unpack files (XML with all patches applied)
x4kit-cli diff game:libraries/wares.xml my.xml   the <diff> patch that turns the game's file into yours
x4kit-cli patch game:libraries/wares.xml d.xml   apply a patch
x4kit-cli verify --roundtrip                     apply every active extension's patches; regenerate and re-apply each
x4kit-cli --ext-dir <mods> --all-extensions verify   the same with your own mods folder
x4kit-cli new my_mod --id my_mod                 start a project (docs/PROJECTS.md)
x4kit-cli author my_mod libraries/wares.xml w.xml   write the project's patch from an edited file
x4kit-cli check my_mod                           apply it on top of the game, report errors and overlaps
x4kit-cli pack my_mod out\                       build out\my_mod\ (ext_01.cat/.dat ...)
x4kit-cli mcp                                    MCP server: Claude, Cursor ... work with X4Kit (docs/MCP.md)
```

Full synopsis: [docs/CLI.md](docs/CLI.md). Nothing here writes into the game folder.

## Licence

X4Kit is free software under the [GNU General Public License, version 3](LICENSE) (GPL-3.0-only).
Copyright (c) 2026 Daebak; parts of the interface (`frontend/src/ui/` and a few files beside it) come from CDKit,
copyright (c) 2026 Daebak and Dofo7777, and are under the same licence here.

What you make with X4Kit is yours: [LICENSE-MODS.md](LICENSE-MODS.md).

Third-party code keeps its own licence; the editor lists every component with its full text under "About X4Kit".

X4Kit is an unofficial tool, not made, supported or endorsed by Egosoft. X4: Foundations and its content belong to
Egosoft; this repository holds none of the game's files.
