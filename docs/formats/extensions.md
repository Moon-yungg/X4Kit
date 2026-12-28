# Extensions

## Status

- content.xml parsing: **offline** (7 DLCs, the Star Wars mod, a local mod).
- **code** below: read in X4.exe 9.00 (`scripts/re/exe/`), not watched in the running game.
- Load order: **code**, and it agrees with a player's log of 89 mods.
- Virtual paths, layering, whole XML files at base paths: **code**.
- The player's enabled/disabled choice (`Documents\Egosoft\X4\<id>\content.xml`) and the user extensions folder are
  read: [gamelog.md](gamelog.md).
- Steam Workshop items: **game** (2026-12-21, two real items). The game syncs them into `<game>\extensions\<author's
  folder>` with content.xml id `ws_<item>`, and X4Kit loads and applies them from there. Updates, dependencies between
  items and same-folder-name conflicts are **code** (below).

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
- **Savegames** (**code**, `9ee8c0`, `8e2fe0`): with `save="1"` a savegame names the mod and is not loaded ("Savegame requires
  extension ...") when the mod is missing, off, faulty or older. With `save="0"` (what X4Kit writes) it loads without the mod,
  and a component whose macro is gone is left out **with everything below it** ("Macro '%s' in savegame does not exist. Skipping
  component(s)"): a mod's ship or station is gone with all that is on it.
- `dependency` with `id`: loaded before this one. `optional="true"`: no error when missing, "only used to define the
  loading order" (comment in Egosoft's own content.xml). A missing required dependency disables the extension.
- **Load order** (**code**):
  - The game takes the folders of `<game>\extensions\` in the order Windows gives them, then those of the user's extensions
    folder. It does not sort. On NTFS that is by upper-case name: digits, letters, `_` last (`A1 ab a_x`; measured). Folders
    without a content.xml or starting with `.` are left out. (X4Kit sorts all of them in one list, and names folders whose
    content.xml is broken or lies one folder too deep: `BadFolder`.)
  - Three phases: `ego_dlc_ventures`; the other `ego_` folders; everything else. An `ego_` folder must be named like its id, and
    another folder's id must not start with `ego_`, else it is not loaded (X4Kit does the same, except for the open project).
  - Within a phase the game goes over the list again and again and loads each extension whose dependencies, the optional ones that
    are there included, are loaded, also when that happened earlier in the same pass. What is left when a pass loads nothing (a
    ring, or waiting for one) is **not loaded**.
  - The id plays no part. A player with 232 extensions (Dec 2026, 9.00) compared the order in which the debug log shows 89 mods'
    `libraries/wares.xml` being read: of 3916 pairs none was the wrong way round, by id 1159 were.
- **Reasons not to load** (**code**; the numbers are the game's): 1 dependency missing, 2 disabled, 3 faulty or a ring, 4 dependency
  too old, 5 game too old (`<dependency version>` without id), 8 / 9 dependency / game newer than `maxversion`, 7 Workshop error. An
  optional dependency may be missing, off or faulty, but a wrong version of it still counts. X4Kit leaves out 1-3 and
  only warns of the versions (4, 5, 8, 9): somebody may want to bring just that mod up to date. The mod that is open stays in
  whatever the reason, and the page says that the game leaves it out.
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
3. Every active extension in load order, its own view (later `ext_` catalog wins, a 0-byte entry takes a file away; a loose file
   counts only where no catalog has the path, except in the open project, whose loose files are the work):
   - a path the base has (e.g. `libraries/wares.xml`) is a **patch** of that file;
   - a path starting with `extensions/<other>/` patches another extension's own file (the Star Wars mod patches
     `extensions/ego_dlc_terran/md/*.xml`);
   - any other path is a **new file of the extension**, addressed as `extensions/<folder>/<path>` - the way the game's
     own index files refer to DLC assets (`extensions\ego_dlc_boron\assets\...`).
4. An extension's index may name a file of its own that lies at one of the first two kinds of path by that long name, too:
   XUP's new models are `extensions/xup_dlc_mini_01/extensions/ego_dlc_mini_01/assets/...`. `GameFs::find` finds models,
   textures and other binary files that way (`second_`), `read_index_file` whole XML files with the patches other mods have for that
   long name (`GameFs::merge_own`). `verify` and `check` tell such new files from patches for nothing (`GameFs::lost_patches`): a `<diff>` is
   lost when no file is there, and also at `extensions/<dlc>/libraries/...` whose file is merged into the game's, unless an index names the
   long path. **Seen in the game** by a user (debug.txt, 225 mods): 158 such files opened; a patch for `extensions/ego_dlc_.../libraries/jobs.xml` never,
   nor whole files at `extensions/ego_dlc_.../libraries/rooms.xml` and `roomgroups.xml` (6 of one mod): whatever lies at `extensions/<other>/<a path of the game>` is lost.

A **non-XML** file in `ext_` at a base path does not replace the game's (**code**): it lies under `extensions/<folder>/<path>`, where
nobody looks for it unless told to. Replacing is what `subst_` catalogs do, and a **new** file that the game asks for by a plain
base path belongs there, too: the lip sync of a new spoken line is one (`37c760`; **code**). The recordings (`.ogg`) are opened
by the same function (`128c9c0`, `14ee710`, `14ce190`; **code**), so the same holds (no DLC ships voice: data).

`<folder>` is the name of the extension's folder, **never its id** (**code**, `1246400`, `1247b90`, `14ce90`): catalogs are mounted and
patches looked up under it. When a folder is renamed, the mod's own `extensions/<name>/...` paths lead nowhere. A Workshop item
keeps its author's folder, so its paths work although its id is `ws_<item>`.

An open project is not in the game's folder, so its name there has to be known otherwise (`parse_extension`): a packed one has its folder's name, an unpacked one what `.x4kit-folder` says, else the folder
its own `index/*.xml` names for files that lie in it (more of them than under the id; whatever the project's folder is called), else its id. X4Kit builds and installs it under that name as well.

## Non-diff XML at base paths

Every DLC ships whole XML files (root not `<diff>`) at paths the base game has: 121 in `libraries/`
(`camerasettings.xml`, `character_macros.xml`, `chapters.xml` ...), 14 in `index/`, 16 `t/` language files, a few
`assets/.../macros`. Example: base `libraries/camerasettings.xml` has `<camerasettings><follow><default/><classes/>`;
`ego_dlc_split`'s file at the same path has `<camerasettings><follow><templates>` for its ships. Ignoring such files
would lose DLC content, so the game must merge them.

The game (**code**; X4Kit's default, `--nondiff append`): when both roots have the same name (case ignored), the file's root
attributes and root children, without comments, are appended to the merged document's root. An attribute that is there keeps its
value. Nothing below the root is merged, so camerasettings then has two `<follow>` and a text page two mods add stands there twice (formats/text.md). With another root name the file is skipped
("Root node name ..."). This fits what was seen before:

- DLCs: with "ignore", 4 of their `silent="true"` ops find nothing (1 in boron, 3 in terran); with "append" they apply.
- The local `stormtrooper_npcs` mod: 1585 of 2667 ops failed with "ignore" (its selectors name character macros that
  only the DLCs' whole `character_macros.xml` files define), 0 failed with "append".

`--nondiff ignore` leaves such files out.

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

### Read in X4.exe (9.00; **code**, `14ab40`, `14ce90`, `1246b70`)

- **Download and update.** Only subscribed items. A new one is fetched and switched on. An installed one is fetched again when
  its `sync` is on and `lastupdate` **differs** from Steam's time, older or newer. With `sync` off nothing is touched: local
  changes stay. An update that asks for a newer game than the running one does not take the place of the installed item.
- After fetching, content.xml gets `id="ws_<item>"`, `lastupdate`, and the item's name and description where it has none.
- **No longer subscribed**, `sync` on: the item is switched off in the player's content.xml; its files stay.
- **Dependencies.** The game does not subscribe to a missing `<dependency id="ws_M">`. It makes a folder `extensions\ws_M` whose
  content.xml holds only id, name and `error="6"`, so that the menu can show what is missing. Not for one marked `personal`;
  `optional` does not matter: only id, name, `personal` and version are read there (`14ab40`).
- **Folder names.** An item is unpacked to `extensions\ws_<item>` (`ws_<item>_1` ... when that is taken) and then renamed to the
  author's folder. A name that starts with `ego_` is refused. When the folder is taken by something local, by an item with
  `sync` off or by another subscribed item, that one is left alone, and the new one stays in `ws_<item>` with `error="7"` and
  `errorparam` = the folder it wanted; it is not loaded. When it is taken by an item no longer subscribed, that one is moved
  to a `ws_...` folder of its own with error 7, and the new one gets the name.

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

- Dependencies, equal folder names, updates and `sync` are read from the exe (above); none of it was watched in the game.
- **Order:** items sort by their folder's name like the rest. One read from Steam's own download folder has only its number
  there, so its place may differ from the game's: the author's folder name is in the item's file, not in Steam's folder.
