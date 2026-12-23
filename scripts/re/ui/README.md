# Interface research scripts

What a mod can change in the game's interface and why: [docs/formats/ui.md](../../../docs/formats/ui.md).

| Script | What |
| --- | --- |
| `run_menus.py <x4kit-cli> <project> [<project> ...]` | opens every menu X4Kit made for the projects and presses every button, on the installed game's own `helper.lua` (read through x4kit-cli, never stored) with stand-ins for the engine; needs `pip install lupa` |
| `run_panels.py <x4kit-cli> <project> [--game <folder>] [--picture <out.png>]` | runs the panels and the moved HUD X4Kit made for a project on the game's own widget and monitor scripts and scene trees; needs `lupa`, for the picture `pillow` |
| `free_layout/scene.py`, `dae.py`, `engine.lua` | the stand-in for the scene engine that `run_panels.py` uses |
| `free_layout/make_mods.py <x4kit-cli> <out>` | makes the two test mods for a freely placed panel (`panel.lua`) and a moved radar (`radar.lua`) from the installed game; the output holds Egosoft's code, keep it out of the repository |

Rerun after a game update and after every change to `core/src/ui_menu_lua.h` or `ui_panel_lua.h`: each must end with "all good". A missing
stand-in shows as "attempt to call global '...' (a nil value)": add it to `STUBS` when it is a function of the engine.
