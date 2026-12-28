# The game's interface (libraries/colors.xml, icons.xml, ui.xml, ui/*.lua)

## Status

Game 8.00 (version.dat 800), Windows, 2026-12-22. Tried in the running game: only what says so.

| Part | Can a mod change it | How sure |
| --- | --- | --- |
| Colours of menus, HUD and map | yes, by a patch | **offline**: read from X4.exe (the loader) and from every shipped script that uses a colour |
| Pictures and symbols | yes, by a patch and an own file | **offline**: the DLCs add theirs the same way |
| Own menus (Lua) and what their buttons do (MD) | yes | loader **offline** (X4.exe); X4Kit's menus run against the game's `helper.lua` outside the game; **research** for how they look and feel in the game |
| Own panels, free in place, size, turn | yes, by an addon | texts, areas, bars, hull, money, sector: **in game** (9.00, Protected UI Mode off) with a hand-made test mod. What X4Kit writes: **offline** (8.00 and 9.00, `run_panels.py`); pictures, speed, target, on foot and over menus: not tried in game. See "Free layout" |
| Places and angles of the HUD's parts | yes, by a patch of `assets/ui/ui_screen_positions.xml` | **code**, not tried in game; X4Kit does not write it yet. See "What the program says" |
| Place and size of the radar | yes, by replacing one script | **in game** (9.00, cockpit, Protected UI Mode off); see "Free layout". The other HUD monitors go through the same function: expected |
| Layout, sizes, order of the game's own menus | not as data (it is Lua code) | **offline**; see "What does not work" |
| HUD meshes, mouse cursors | no | **offline** |

Code: `core/src/entities/interface.cpp` (the palette and the places as entities), `core/src/ui_look.cpp` (an own colour
for one place, pictures), `core/src/ui_menu.cpp` and `ui_menu_lua.h` (own menus), `core/src/ui_panel.cpp` and `ui_panel_lua.h`
(own panels, the HUD), `core/src/ui_files.cpp` (what they share); tests `tests/test_ui.cpp`, fuzz targets `menu`, `panel`, `hud`; research `scripts/re/ui/`.

## Colours: libraries/colors.xml

`<colormap>` (schema `libraries/colors.xsd`):

- `<colors>`: 217 `<color id r g b a glow>`: r, g, b, a 0 to 255 (a is optional: solid), glow 0 to 1.
- `<mappings>`: 741 `<mapping id ref>`: one place of the interface and the colour it shows. Several places share one
  colour, so changing a colour changes them all.
- `<daltonization>`: how the colour-blind modes shift colours. Not offered by X4Kit.

Evidence that a mod's patch counts: `ColorMap::Import` (RVA 0x1177e60) loads the file through the general XML loader
(0x11bfb90), which merges the extensions (0x117cee0, the function that also reports "Root node name ... is not 'diff'").
`libraries/fonts.xml` takes the same way. No DLC patches the file, so there is no example from Egosoft. The menus, the
HUD (`targetsystem`, crosshair, compass, target monitor, message ticker) and the map all ask for their colours by the
place's id (`GetAllColorMapEntries`, `GetColorMapEntry`, Lua's `Color["..."]`); factions name places too.

What goes on top of a mod's colours: the player's own colour editor (options; a personal `colors.xml` and `colorprofile\`
in the player's folder) and the colour-blind mode. A place whose colour is missing is skipped ("Could not resolve
colorid '%s', skipping!"), so X4Kit refuses to remove a palette colour of the game, or one that a place still shows.

"A colour of its own" for a place adds `<color id="<place>_own">` and points the place to it: two operations.

### The preview

The editor's samples (menu, cockpit, map) are X4Kit's own drawing in the game's colours: which place stands where follows
from the names the scripts use. Shapes, glow and spacing are only close.

## Pictures: libraries/icons.xml

The names and patterns: [texture.md](texture.md). X4Kit writes the picture as a gzipped, uncompressed BGRA DDS to
`assets/textures/ui/x4kit/<name>.gz` and points the entry's `texture` to `extensions\<folder>\...\<name>.tga`; it is
fitted into the old picture's size, the rest stays clear. A name covered by a pattern only gets an entry of its own: exact
entries go before patterns. The game tints many symbols, so white pictures behave like its own.

## Own Lua: ui.xml

An extension's `ui.xml` (`<addon name>`, schema `ui/core/addon.xsd`) names Lua files per environment. From
`AddonManager::LoadAddonInfos` (0xa9bba0) and `Addon::LoadLuaFile` (0xa99e60):

- The addon's name must be unique and must not begin with `ego_`. Only the environment `menus` is open to mods.
  `<dependency name>` loads another addon first (X4Kit: `ego_detailmonitorHelper`, the owner of `Helper`).
- Only plain Lua is read. Compiled files (first byte 0x1b) are refused: "Bytecode is not allowed for this addon". So a
  mod ships readable `.lua`; the claim on some web pages that `.xpl` is needed is wrong.
- **Protected UI Mode** (option `uisafemode`, on by default) limits it: `require` gives `ffi` and `utf8` only (hook
  0xabf970), and `ffi.C` only the 2297 interface functions of X4.exe out of its 3742 exports (hook 0xabf820): no files,
  no other libraries. Every function X4Kit's menus call is on that list. In 9.00 (**code**, `af73c0`, `af7e90`) `package` is gone,
  too, and libraries must be signed; with the mode off, `require` may load DLLs. `debug` is gone in both. The mode does **not**
  look at replaced interface files: those load either way (`af6880`). Switching it reloads the interface by itself, without a
  restart (`2d5c00`).
- The game lists every extension that has a file under the base path `ui\` (`GetModifiedBasegameUIFilesExtensions`; `23d340`,
  **code**) and warns that it may not work. Of what X4Kit makes, that is a mod with a moved radar (it replaces `monitors.xpl`);
  menus and panels are addons of their own and are not in the list.

## Own menus

`.x4kit/menus/<id>.json` in the project is what one edits. Every save makes from all of them:

- `ui/x4kit_menus.lua`: the menus as a table, then one fixed runtime (`ui_menu_lua.h`) on the game's `Helper`.
- `md/x4kit_menus.xml`: one cue per button that makes something happen, waiting for `event_ui_triggered` with the menu's
  name `X4Kit_<mod>_<menu>` and the row's id. It is checked against the game's `md.xsd` before it is written. A mission
  script of one's own can wait for the same event.
- the file and the dependency in `ui.xml`; what the author has in it stays.
- the texts, on the mod's own text page.

The first line of the two generated files holds an md5 of the rest; a file changed by hand is not overwritten.
Neither are menus whose notes are missing, as in a mod unpacked from its build (the notes are not shipped): such a mod
plays, but its menus are edited in the original project. Removing
the last menu removes everything again. The files are not packed into the catalog (`ui/` stays loose, PROJECTS.md).

Rows: text (in a place's colour), subheading, value (money, name, sector, relation), picture, space, button. A button
closes the menu, opens a page of the game or another menu of the mod, or changes something: credits, inventory items,
relations, a message; with a price and "only once in a game" (kept in the savegame, on the player's blackboard). Price and
"only once" are checked in the script again, not only by the button.

**The bar at the top**: `Helper.topLevelMenus` has 11 entries, the table of the bar at most 13 columns, so one more fits.
All mods made with X4Kit share it: one menu opens at once, several open a list. When another mod has filled the bar, the
entry is left out with a line in the game's log.

`scripts/re/ui/run_menus.py` runs the generated Lua against the installed game's real `helper.lua` (LuaJIT 2.1, the
engine's functions as stand-ins): menus open, lay out and update, every button is pressed. It found no error with one mod
and with two; it cannot show how the game draws them.

Left out: switches and sliders. They would store a value that nothing reads, unless one writes scripts.

## Free layout

Two test mods (`scripts/re/ui/free_layout/`), checked outside the game with 8.00 and 9.00. In the running game (9.00, 2026-12-23,
Protected UI Mode off) the radar moved as computed; the panel stands where the design says, turned the right way, with live values
(sector, money, hull, shield), in flight and over menus. Not tried: Protected UI Mode on, other screen shapes, external view.

- **Protected UI Mode on**: panel and radar need only `require("ffi")`, and replaced files load in both modes, so both should
  work (**code**, "Own Lua").
- **Other screen shapes** (data): `monitors.lua` scales by 1080 / height x 0.907 and shifts by up to 112.5 on screens narrower than
  3:2, no further below 4:3; X4Kit's block wraps `initScale` and keeps that. The widget scene is scaled by 4/3 / ratio below 4:3
  (`widget_fullscreen.lua`), and the panel hangs under it. Wider than 16:9 has no special case. So both should hold.
- **External view**: nothing decidable was found.

- **A panel of its own** (`panel.lua`): an addon reaches the widget script's functions with `getfenv(GetWidgetSystemSize)`
  and clones `table_cell`, which holds a text and a coloured box. No game file is replaced. In flight the game shows only
  its small scene (`miniwidgetsystem`, the arrow at the top), with a menu open the full one (`widgetsystem`), so the panel
  needs clones in both; with no window at all the scene is switched off and the panel switches it on. A smaller
  `position.z` is nearer. The clones outlive a reload of the interface and are found again.
  **In game**: `goToSlide` is dropped for an element whose scene is off, or that was cloned in the same frame ("A slidechange
  command was queued ... for the inactive element ... will be skipped"), so the elements are shown a moment after their
  scene came on. The game keeps such errors in the player's `uidata.xml`, also without `-logfile`.
  With clones in the full scene the panel also lies over the map and other menus, so version 3 shows it only while the
  player flies and no menu is open.
- **The radar moved** (`radar.lua`): the installed game's `ui/core/lua/monitors.lua` with a block appended that wraps
  `initScale`, shipped as `monitors.xpl` in a `subst_` catalog. The file holds Egosoft's code (whether it may be passed on
  is not settled) and has to be made anew after a game update; two mods that replace it exclude each other.

### In X4Kit

- A panel is a note, `.x4kit/panels/<id>.json`: parts (`box`, `text`, `bar`, `picture`) in pixels of a screen 1920 x 1080,
  back to front, `flight` / `foot` / `menus` for when it shows, `side` for the edge it keeps its distance to on other
  screen shapes. All panels go into one addon script, `ui/x4kit_panels.lua`; its texts into the mod's own page of `t/`.
- What a part can show (`ui values`): hull and shield of the ship or the target, speed, names, money, sector, relation to a
  faction, time played. A value the game does not give hides its part. `GetPlayerSpeed` is there for an addon: it is put into
  the script state of every scene, and the environment `menus` is the state of the widget scene (`b1cb30`, `b14cd0`; **code**).
  Its third value is the speed in m/s (data, `crosshair handling.lua`).
- The HUD is `.x4kit/hud.json` (radar, messages, target information: moved by x, y pixels, scaled around its middle). It
  becomes `subst/ui/core/lua/monitors.xpl` and `.lua`: the game's own script plus a block. The note keeps the md5 of the
  script it was made from; another one in the game means "make it again". Two mods that replace this script exclude each
  other, and X4Kit names the other one.
- The copy holds Egosoft's code. Whether a mod with it may be published is not settled; the editor says so.
- Check after a game update and after a change to `ui_panel_lua.h`: `scripts/re/ui/run_panels.py` must end with "all good".

## What does not work

- **Moving or resizing the game's menus as data** (for the HUD see "Free layout"): positions, widths and order are numbers inside the game's Lua files
  (`helper.lua`, `menu_*.lua`, `widget_fullscreen.lua`). There is no data for it. Replacing those files is possible for a
  mod, but copies the game's code, breaks with every update and with every other mod that does it, and triggers the
  warning above. The size of the whole interface is the player's option (`GetUIScale`).
- **HUD shapes** (an Anark presentation format): no writer. Known in outline: `.bsg` (reader `13a9a40`) is a header of 32 bytes, counts, nodes of
  96 and assets of 5 bytes, which adds up in all 19 files; `.bgp` lists (kind, name, `.bgf` path) and then states; `.bgf` (`13a5070`) has a
  stage of 1280 x 720, texts and animations, its body was not taken apart. The shapes themselves are ordinary `ak<N>-lod0.xmf` meshes
  in the same folder, so another look for a part needs no writer, a new part does. `.amw` is not named in the program (**guess**: Egosoft's
  source).
- **Mouse cursors**: loose, signed `.cur` files in the game folder, outside the extensions.
- **Fonts**: not offered yet. `libraries/fonts.xml` can be patched, and the format is readable: an 8-bit alpha `.dds` and an `.abc` with
  the line height, a table from character to glyph, and 24 bytes a glyph (all 16 files add up). The Lua files name "Zekton" directly, so
  that entry has to point to the new files. Chinese, Japanese and Korean use fonts of their own.

## What the program says about more

Read in X4.exe 9.00 and the game's Lua files; run against stand-ins, **not tried in the game**:

- **HUD**: place and angle of the cockpit's displays are data (`ui_screen_positions.xml`), for all cockpits together; a patch would replace the
  copied `monitors` script, and with it the clash between two such mods and probably the notice of Protected UI Mode. Size only
  by the distance there.
- **Style of all menus** (fonts, sizes, row heights, spacing, borders): an addon that is loaded before the menus and depends on
  `ego_detailmonitorhelper` can change the values of `Helper` they all read.
- **Place, size, extra rows of one menu**: by wrapping `Helper.createFrameHandle` and the menu's own functions, menu by menu.
- **A new structure of map, ship or station menu**: only by replacing files of 5,000 to 31,000 lines. Not practical.

## Open

- Try the two mods of "Free layout" in the game, with Protected UI Mode off and on.
- Try it in the game: a changed colour in a menu, on the HUD and on the map; an own picture; an own menu from the bar
  with each kind of button, before and after loading a savegame.

A changed colour needs a **restart** of the game (**code**): `libraries/colors.xml` is read at the start (`1223e50`, `12361a0`) and again
when the player changes the colour-blind mode, its strength or a colour profile, but not by `reloadui` (`ab1d60`). Whether that second
reading sees a file changed meanwhile depends on its being loose: catalogs are read once at the start (**code**, `12361a0`, `14d4a00`).
