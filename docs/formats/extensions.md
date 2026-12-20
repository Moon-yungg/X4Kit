# Extensions

## Status

- content.xml parsing: **offline** (7 DLCs, the Star Wars mod, a local mod).
- Load order from dependencies: **offline** (the DLCs come out as split, terran, pirate, boron, timelines, mini_01,
  ventures, which is what their optional dependencies demand). Tie-break by id is a guess: **research**.
- Virtual paths and layering: **research**.
- Non-diff XML at base paths: **research**, strong evidence for "append" (below).
- Not read: the player's enabled/disabled choice (stored in the user folder, `Documents\Egosoft\X4\<id>\content.xml`),
  user-folder extensions (`Documents\Egosoft\X4\<id>\extensions`); pass that folder with `--ext-dir`.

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
   - any other path is a **new file of the extension**, addressed as `extensions/<id>/<path>` - the way the game's
     own index files refer to DLC assets (`extensions\ego_dlc_boron\assets\...`).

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
