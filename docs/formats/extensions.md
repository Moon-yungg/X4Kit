# Extensions

## Status

- content.xml parsing: **offline** (7 DLCs, the Star Wars mod, a local mod).
- Load order from dependencies: **offline** (the DLCs come out as split, terran, pirate, boron, timelines, mini_01,
  ventures, which is what their optional dependencies demand). Order of mods among each other: **game**, by a player's log
  (below).
- Virtual paths and layering: **research**.
- Non-diff XML at base paths: **research**, strong evidence for "append" (below).
- The player's enabled/disabled choice (`Documents\Egosoft\X4\<id>\content.xml`) and the user extensions folder are
  read: [gamelog.md](gamelog.md).
- Steam Workshop items: **game** (2026-12-21, two real items). The game syncs them into `<game>\extensions\<author's
  folder>` with content.xml id `ws_<item>`, and X4Kit loads and applies them from there. Dependencies between items
  and same-folder-name conflicts are **research** (below).

## content.xml

```xml
<content id="ego_dlc_boron" version="800" name="Kingdom End" author="Egosoft GmbH" date="2023-04-12" enabled="1" save="1">
  <text language="49" name="..." description="..."/>        <!-- per-language name/description -->
  <dependency version="600"/>                                <!-- no id: minimum game version -->
  <dependency id="ego_dlc_split" version="100" optional="true"/>
</content>
```

- `id` (the folder name when missing), `version` (integer, 800 = 8.00), `enabled` (default when the player never chose;
  the Star Wars mod ships `enabled="0"`), `save` (savegames need it).
- `dependency` with `id`: loaded before this one. `optional="true"`: no error when missing, "only used to define the
  loading order" (comment in Egosoft's own content.xml). A missing required dependency disables the extension.
- **Load order**: Egosoft's DLCs, then round by round the mods whose dependencies are loaded, each round sorted by *folder
  name*; the id plays no part. Source: a player with 232 extensions (Dec 2026, game 9.00) took the order in which the debug
  log ("Failed to verify the file signature") shows 89 mods' `libraries/wares.xml` being read: of the 3916 pairs none was the
  wrong way round, by id 1159 were. Not checked here with a log of our own. Open: whether `_` sorts before letters (X4Kit:
  names in lower case, so it does) or after them, and what the game does with a ring of dependencies.
- Language ids are telephone country codes (44 English, 49 German, 7 Russian, 33 French, 34 Spanish, 39 Italian, 42
  Czech, 48 Polish, 55 Portuguese, 81 Japanese, 82 Korean, 86 / 88 Chinese simplified / traditional).

## Files of an extension

- `ext_NN.cat/.dat`: the extension's own files and its patches.
- `subst_NN.cat/.dat`: files that replace base files outright (the Star Wars mod substitutes loading screens and
  `ui/addons/ego_detailmonitor` files).
- Loose files beside content.xml (folders like `libraries/`, `md/`, `ui/`, `ui.xml`): the local `stormtrooper_npcs`
  extension is loose only.

## Virtual paths (how X4Kit lays the layers)

1. Base: `01.cat` ... `09.cat`, later wins, 0-byte entries delete ([catalog.md](catalog.md)).
2. Every active extension's `subst_` files replace the base file at that path.
3. Every active extension in load order, its own view (later `ext_` catalog wins, loose files win over catalogs):
   - a path the base has (e.g. `libraries/wares.xml`) is a **patch** of that file;
   - a path starting with `extensions/<other>/` patches another extension's own file (the Star Wars mod patches
     `extensions/ego_dlc_terran/md/*.xml`);
   - any other path is a **new file of the extension**, addressed as `extensions/<folder>/<path>` - the way the game's
     own index files refer to DLC assets (`extensions\ego_dlc_boron\assets\...`).
4. An extension's index may name a file of its own that lies at one of the first two kinds of path by that long name, too:
   XUP's new models are `extensions/xup_dlc_mini_01/extensions/ego_dlc_mini_01/assets/...`. `GameFs::find` finds models,
   textures and other binary files that way (`second_`), `read_index_file` whole XML files.

Open: whether a non-XML file in `ext_` at a base path replaces the base file (X4Kit: it is listed as a patch and has no
effect on non-XML reads), and loose-vs-catalog precedence inside one extension.

## Non-diff XML at base paths

Every DLC ships whole XML files (root not `<diff>`) at paths the base game has: 121 in `libraries/`
(`camerasettings.xml`, `character_macros.xml`, `chapters.xml` ...), 14 in `index/`, 16 `t/` language files, a few
`assets/.../macros`. Example: base `libraries/camerasettings.xml` has `<camerasettings><follow><default/><classes/>`;
`ego_dlc_split`'s file at the same path has `<camerasettings><follow><templates>` for its ships. Ignoring such files
would lose DLC content, so the game must merge them.

Hypothesis (X4Kit default, `--nondiff append`): the file's root children are appended to the merged document's root
when the root names match. Evidence:

- DLCs: with "ignore", 4 of their `silent="true"` ops find nothing (1 in boron, 3 in terran); with "append" they apply.
  No DLC op errs either way.
- The local `stormtrooper_npcs` mod: 1585 of 2667 ops failed with "ignore" (its selectors name character macros that
  only the DLCs' whole `character_macros.xml` files define), 0 failed with "append".

Open: whether the game merges deeper than the root (two `<follow>` elements after appending camerasettings), and
whether some files (t/, index/) are loaded as separate files rather than merged. `--nondiff ignore` shows the other
reading.

## Steam Workshop

### Seen in the game (8.00, 2026-12-21, two subscribed items)

- **The game downloads items itself, not Steam.** After subscribing, Steam logged only `[AppID 392160] Subscribed to
  item <n>` (`Steam\logs\workshop_log.txt`). It wrote nothing to `steamapps\workshop\content\392160` and no
  `appworkshop_392160.acf`, in any library, even while the game ran.
- **The game puts them in its own `extensions\` folder, under the author's folder name.** With "Steam Workshop
  Downloads" on, starting X4 wrote `<game>\extensions\fbl\` (item 1683358279, "Fly-by Looting") and
  `<game>\extensions\fs_exp\` (item 2074838459, "Sector Explorer") within 2 s of starting. Each folder holds
  `content.xml`, `ext_01.cat` and `ext_01.dat`, all at the folder's root.
- **content.xml carries the workshop id.** `id="ws_<item>"`, plus a `lastupdate` attribute holding a Unix time
  (1586440720 = 2020-04-09, which matches `date`). The folder name is not the id.
- **The player's state uses that id.** In `Documents\Egosoft\X4\<id>\content.xml` the game added `<extension
  id="ws_1683358279" enabled="true"></extension>` and the same for 2074838459. New items start enabled.
- **The download switch is the root `sync` attribute of that file.** It was `sync="false"`, and starting X4 then
  downloaded nothing, although the game asked Steam for its subscriptions (`Requesting updated subscription list ...
  Number of items: 1`). This attribute is the extension menu's global "Steam Workshop Downloads" option ({1001,4830}).
  `ui/addons/ego_gameoptions/gameoptions.lua` writes it with `SetExtensionSettings("", false, "sync", ...)`, where id
  "" is the root. Each workshop item also has its own `sync` setting in the menu (shown only when `isworkshop`).
- X4.exe strings fit this: `ws_%llu`, `workshop://extensions/ws_%llu/content.xml`, `WorkshopSync Worker`, `Failed to
  remove old extension folder '%s' after creating new folder '%s'`, `Invalid characters in file name '%s'`,
  `lastupdate`, a `noworkshopsync` option, `STEAMUGC_INTERFACE_VERSION018`.
- Egosoft's [Workshop page](https://wiki.egosoft.com/X%20Rebirth%20Wiki/Modding%20support/Steam%20Workshop%20for%20X%20Rebirth%20and%20X4/)
  agrees:
  - items are placed under `extensions` in the game folder;
  - the folder name is lower case, uses a-z 0-9 . _ - and space, and is at most 32 characters;
  - the upload tool writes the `ws_` id back into content.xml;
  - dependencies are written `<dependency id="ws_12345" version="100"/>`;
  - a non-Workshop extension with the same folder name is left alone.

### What X4Kit does

- **The normal scan finds them.** Synced items sit in the game's `extensions\`, so the usual scan already finds them.
  `parse_extension` sets `Extension::workshop` to the item number for any extension whose id is `ws_<digits>`.
  `info` and `ext` mark those `[workshop]`. Checked with both real items: they load and are active per the player's
  state. In `verify`, Sector Explorer applies 3 ops with 0 errors and its 4 non-diff files are appended; Fly-by
  Looting only adds files of its own.
- **The Steam download folder is scanned as well.** `x4::find_workshop_folders` and `x4::scan_workshop`
  (`GameFsOptions::workshop`; on in the CLI and the editor, `--no-workshop` turns it off) also read
  `steamapps\workshop\content\392160\<n>\` in every Steam library. Each numeric item folder with a root content.xml
  becomes `ws_<n>`. These come after every other source, so the synced copy in `extensions\` wins on the same id
  (with a "duplicate extension id" warning). The game was not seen to use this folder; it is a fallback in case a
  setup has Steam's own download.

### Still guesses

- **Dependencies** between workshop items go by the `ws_` id like any other. Taken from Egosoft's page; neither item seen
  here has a dependency.
- **Two subscribed items with the same folder name.** The game "can handle" them (Egosoft's page) but reports errors.
  What it does on disk, and a local folder with an item's folder name, were not tried.
- **What the game does with `lastupdate` and the per-item `sync`** (re-download when the item is newer, keep local
  changes when `sync` is off) is read from strings and the menu script, not observed.
- **Order:** items sort by their folder's name like the rest. One read from Steam's own download folder has only its number
  there, so its place may differ from the game's.
