# Interface research scripts

What a mod can change in the game's interface and why: [docs/formats/ui.md](../../../docs/formats/ui.md).

| Script | What |
| --- | --- |
| `run_menus.py <x4kit-cli> <project> [<project> ...]` | opens every menu X4Kit made for the projects and presses every button, on the installed game's own `helper.lua` (read through x4kit-cli, never stored) with stand-ins for the engine; needs `pip install lupa` |

Rerun after a game update and after every change to `core/src/ui_menu_lua.h`: it must end with "all good". A missing
stand-in shows as "attempt to call global '...' (a nil value)": add it to `STUBS` when it is a function of the engine.
