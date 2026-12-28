# Projects

## Status

- Layout, `new`, `author`, `check`, `pack`, `install`, `uninstall`: **offline** (a packed demo extension is read back by `verify --ext-dir`
  and its patch applies). Not yet loaded by the game.
- Loose `ui.xml` / `ui/`: **code** (`ad3850` asks every active extension for its `ui.xml`, in the catalogs first, then on the disk; Lua files likewise).

## Layout

A project is an extension in source form, the folder you keep in version control:

```
my_mod/
  content.xml                 id, version, name, dependencies (x4kit-cli new writes it)
  libraries/wares.xml         a <diff> patch of the game's file at that path
  md/my_mod_story.xml         a new file (no game file at that path): the extension's own
  extensions/ego_dlc_boron/md/story_boron.xml   a patch of a DLC's own file
  subst/assets/fx/x.dds       replaces the game file assets/fx/x.dds (subst_01.cat)
  ui.xml, ui/*.lua            UI add-on, stays loose
  .x4kit/menus/*.json         own menus as edited; X4Kit makes ui/x4kit_menus.lua and md/x4kit_menus.xml from them
  .x4kit/panels/*.json        own panels as edited; X4Kit makes ui/x4kit_panels.lua from them
  .x4kit/hud.json             the moved HUD; X4Kit makes subst/ui/core/lua/monitors.* from it and the game's own script
  .git/, .anything            ignored
```

Packing (`x4kit-cli pack my_mod out`) writes `out/my_mod/`: `content.xml`, `ext_01.cat/.dat` (everything else),
`subst_01.cat/.dat` (from `subst/`, without that prefix), the loose UI files, and a `.x4kit-build` marker. A later pack
replaces only a folder with that marker. The texts of a project's own `t/0001.xml` that a language file beside it lacks are put into that one. When the project has texts and no `t/0001.xml`, the build gets one with the English
texts: the game reads it for every language the mod has no file for, and knows no other fallback ([text.md](formats/text.md)). Every XML file must parse, or nothing is built.

`x4kit-cli pack my_mod out --zip` ("As ZIP" in My mod) writes the same build as `out/my_mod-1.05.zip` (`version="105"`) to hand on:
the folder `my_mod/` to unpack into `extensions`, without X4Kit's own dot files. An existing file stays, the new one becomes
`... (2).zip`; the folder must lie outside the mod (so must the one of `pack`, but for a dot folder). `core/src/zip.cpp` streams the files (deflate, UTF-8 names, no ZIP64: 4 GB at most).

`x4kit-cli new` makes the project depend on the installed game version and on every installed DLC as optional, so it
loads after them (their content is what most patches change).

## Packed mods

A mod as it is published keeps its files in catalogs (`ext_01.cat/.dat`, `subst_01.cat/.dat`). X4Kit opens one to read
it, but does not write into it: a single file cannot be replaced inside a catalog, and a catalog's patches are the
author's work. `x4kit-cli unpack <packed> <dir>` (in the editor: "Unpack to edit" in My mod) writes the source form:
every file of the `ext_` catalogs at its path, a later catalog winning as in the game, `subst_` files under `subst/`,
loose files as they are, each at its catalog time. `pack` builds the same catalogs again. A file that a later `ext_` catalog deletes (0 bytes) is left out; what a `subst_`
catalog deletes a project cannot say: it is left out and named. The command line refuses to write into a packed mod, too (`require_unpacked`).

Saving keeps the author's patches (`project_patch`): of a patch that is there, the operations this edit needs are added
at its end, the text before them untouched (comments, order, `if`); a `replace` of a value the patch already sets takes
the new value in place; an operation on the edited element that the edit takes back goes. The result is checked like
`make_diff`: applied to the game it must give exactly the edited file, with no more misses than the patch had (an
operation for a DLC this game lacks stays). Otherwise nothing is written and the save says so: the whole difference
over an author's patch would copy everything it changes into new operations.
A patch X4Kit wrote itself (byte for byte what it would write now) is written anew. A whole file at a game path (no
`<diff>`) is the author's own and is not touched.

## Authoring a patch

```
x4kit-cli --project my_mod cat libraries/wares.xml -o wares.xml   # the game's file with the project applied
  ... edit wares.xml ...
x4kit-cli author my_mod libraries/wares.xml wares.xml              # writes my_mod/libraries/wares.xml
x4kit-cli check my_mod
```

`author` diffs the edited file against the game merged **without** the project (an installed copy with the same id is
left out too) and replaces the project's patch for that path: the edited file is the whole desired state. Starting
from `--project my_mod cat` keeps the project's earlier changes in it.

`check` loads the project on top of the game and the active extensions (it wins over an installed copy) and reports
per patched file: ops applied, errors with line numbers, which other extensions patch the same file, whole files at
game paths (research: appended), patches of missing files and non-XML files at game paths (they belong in `subst/`).

## Installing

```
x4kit-cli install out/my_mod --to "<X4>/extensions"     # or Documents\Egosoft\X4\<id>\extensions
x4kit-cli uninstall my_mod --from "<X4>/extensions"
```

There is no default target: the folder is always named on the command line, because the game folder is the user's.
`install` takes only pack's output (it carries the `.x4kit-build` marker) and replaces only a folder with that marker;
`uninstall` removes only such a folder. Anything else at the target is refused, never overwritten.
