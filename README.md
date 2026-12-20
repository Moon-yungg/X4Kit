# X4Kit

Standalone modkit for **X4: Foundations**: browse the game's files, see every XML file as the game sees it (base game
plus all DLCs and mods merged in load order), edit it, and get the minimal `<diff>` patch for your extension written
for you. Sister project of [CDKit](../CDKit) (the Crimson Desert modkit): same stack and working rules, new code.

The hard part of X4 modding is its XML patching: an extension never ships whole game files, it ships `<diff>`
documents that add, replace or remove single attributes, elements, text or comment markers by XPath, guarded by
`if` conditions, stacked by every DLC and mod in dependency order. X4Kit implements that engine (apply) and its
inverse (generate), and proves both against the installed game on every `verify`.

What is known about the game's formats: [docs/KNOWLEDGE.md](docs/KNOWLEDGE.md). Plan: [docs/ROADMAP.md](docs/ROADMAP.md).

## Layout

- `core/` - C++23 library `x4_core`: catalogs (.cat/.dat), extensions and load order, the virtual file system,
  XML patch engine (`xml_patch`), patch generator (`xml_diff`)
- `apps/x4kit/` - `x4kit-cli.exe`, the command line; every core feature is reachable here before the editor gets it
- `tests/` - unit tests, no framework (`CHECK` macro)
- `docs/` - knowledge index, architecture, roadmap, CLI, `formats/*.md`
- `scripts/` - `setup_deps.py` (third-party sources), research scripts under `scripts/re/<topic>/`

The editor (`X4Kit.exe`: native Win32 host, WebView2 UI in React + TypeScript, 3D views later) follows CDKit's design
and is on the roadmap; it is not started yet.

## Building

Requirements: Visual Studio Build Tools 18 (MSVC, CMake and Ninja are included) and Python 3 (for the setup script).

```
python scripts\setup_deps.py   # once: pugixml into third_party\
build.bat                       # release build + tests, output build\release\bin\
build.bat debug
```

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
```

Full synopsis: [docs/CLI.md](docs/CLI.md). Nothing here writes into the game folder.

## Licence

Not decided yet. Third-party code keeps its own licence (pugixml: MIT).
