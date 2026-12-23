# The game's interface (libraries/colors.xml, icons.xml, ui.xml, ui/*.lua)

## Status

Game 8.00 (version.dat 800), Windows, 2026-12-22. Nothing here was tried in the running game yet.

| Part | Can a mod change it | How sure |
| --- | --- | --- |
| Colours of menus, HUD and map | yes, by a patch | **offline**: read from X4.exe (the loader) and from every shipped script that uses a colour |
| Pictures and symbols | yes, by a patch and an own file | **offline**: the DLCs add theirs the same way |
| Own menus (Lua) and what their buttons do (MD) | yes | loader **offline** (X4.exe); X4Kit's menus run against the game's `helper.lua` outside the game; **research** for how they look and feel in the game |
| Layout, sizes, order of the game's own menus | no (it is Lua code) | **offline**; see "What does not work" |
| HUD meshes, mouse cursors | no | **offline** |

Code: `core/src/entities/interface.cpp` (the palette and the places as entities), `core/src/ui_look.cpp` (an own colour
for one place, pictures), `core/src/ui_menu.cpp` and `ui_menu_lua.h` (own menus); tests `tests/test_ui.cpp`, fuzz target
`menu`; research `scripts/re/ui/`.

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
  no other libraries. Every function X4Kit's menus call is on that list.
- The game lists extensions that replace one of its own interface files (`GetModifiedBasegameUIFilesExtensions`) and warns
  that they may not work. X4Kit never does that.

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

## What does not work

- **Moving or resizing the game's menus and HUD**: positions, widths and order are numbers inside the game's Lua files
  (`helper.lua`, `menu_*.lua`, `widget_fullscreen.lua`). There is no data for it. Replacing those files is possible for a
  mod, but copies the game's code, breaks with every update and with every other mod that does it, and triggers the
  warning above. The size of the whole interface is the player's option (`GetUIScale`).
- **HUD shapes** (`.bgp`, `.bgf`, `.bsg`, `.amw`, an Anark presentation format): no writer, format unknown.
- **Mouse cursors**: loose, signed `.cur` files in the game folder, outside the extensions.
- **Fonts**: `libraries/fonts.xml` can be patched, but needs the game's own font texture format; not offered.

## Open

- Try it in the game: a changed colour in a menu, on the HUD and on the map; an own picture; an own menu from the bar
  with each kind of button, before and after loading a savegame.
- Whether a changed colour needs a restart of the game.
