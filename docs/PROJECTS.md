# Projects

## Status

- Layout, `new`, `author`, `check`, `pack`, `install`, `uninstall`: **offline** (a packed demo extension is read back by `verify --ext-dir`
  and its patch applies). Not yet loaded by the game.
- Loose `ui.xml` / `ui/`: **research** (the Star Wars mod ships its UI Lua and `ui.xml` loose beside its catalogs).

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
  .git/, .anything            ignored
```

Packing (`x4kit-cli pack my_mod out`) writes `out/my_mod/`: `content.xml`, `ext_01.cat/.dat` (everything else),
`subst_01.cat/.dat` (from `subst/`, without that prefix), the loose UI files, and a `.x4kit-build` marker. A later pack
replaces only a folder with that marker. Every XML file must parse, or nothing is built.

`x4kit-cli new` makes the project depend on the installed game version and on every installed DLC as optional, so it
loads after them (their content is what most patches change).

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
