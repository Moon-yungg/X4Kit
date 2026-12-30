# Editor (X4Kit.exe)

## Status

- Workbench: **working** (2026-12-21, background driver): areas (economy, ships, stations, NPC ships, factions, NPCs, missions, game starts, my mod, game files),
  navigator, tabs, entity forms, save into the mod, "My mod" with the changes in plain words ("Workbench" below).
- Skeleton: **working** (2026-12-21, checked by hand on the installed game): the window opens, the game loads in the
  background, the file tree browses the virtual file system with the system's file icons and patch counts, an XML file
  shows merged / base / patch tabs, what each extension did and the overlaps, and an edit of the merged text gives the
  patch preview.
- Projects: **working** (2026-12-21, by hand with a demo project): open (`--project` or the folder dialog), new
  (in-page dialog), write the patch of an edited file into the project (the view reloads with it applied, and a
  second edit of the same file rewrites the whole patch: both changes in one `<diff>`), check, pack, close.
- Code editor: **working** (2026-12-21, background driver on `libraries/wares.xml`, 1.2 MB merged): Monaco (offline,
  loaded on first use) in the merged (editable), base and patch tabs, and a fourth tab with Monaco's diff editor between
  the merged and the edited text. Typing in wares.xml costs about 8 ms a key. Monaco's own strings follow the page
  language at its first load only.
- 3D models: **working** (2026-12-21, background driver): macros, components, `.xmf` and `.xac` in a three.js view;
  triangle counts equal `x4kit-cli model --no-connected -o` ("Models" below).
- Settings and the file tree's virtual scrolling: **working** (2026-12-21, background driver; "Settings" below).

## Structure

As CDKit: `host/` is the native side, `frontend/` the page (React + TypeScript, Vite), built by CMake through npm into
`bin/web` and served under `https://x4kit.local/` by WebView2's virtual host mapping (never from the network).

| File | What |
| --- | --- |
| `host/main.cpp` | `wWinMain`: COM, options (`--game`, `--project`, the player's folder as the CLI finds it) |
| `host/host_window.*` | the Win32 window, WebView2 setup, message pump; parses page messages and hands requests on |
| `host/backend.*` | requests on worker threads: one for all that writes (the mod, settings, what is open), in order, two for what only reads; the game opens on a loader thread (`game` event when done). Two views: the game with the open project, and without it (what the project's patches are written against; reopened only when the project changes) |
| (backend) | the resolved texts of a language are built once per game view (all ~71 000, English as fallback) and kept for search and name display |
| `host/mcp.*`, `mcp_methods.cpp`, `editor_pipe.*`, `frontend/src/shell/mcp.ts` | AI programs working in this window ([MCP.md](MCP.md)); with the backend in the library `x4_backend`, which `x4kit-cli mcp` shares |
| `host/models.*` | `model.*`: meshes and facts for the 3D view |
| `host/x4kit.rc`, `x4kit.ico` | the program's icon (id 1: window, taskbar, Explorer); `frontend/public/icon.png` and `splash.webp` are the page's |
| `host/icons.cpp` | `files.icon`: the shell icon of a name's extension as RGBA |
| `frontend/src/bridge.ts` | `request(method, params)` promises, `on(event)`, `command(name)` |
| `frontend/src/i18n.ts` | UI text from `i18n/locales/<language>.json`, one for each language X4 has texts in (`languageList`; Turkish, Bulgarian and Ukrainian too, which its own menu leaves out); which language the page and the game's names are in |
| `frontend/src/FileTree.tsx`, `FileView.tsx` | the tree (only the rows in sight exist: a folder of 4408 files opens in 0.1 s with 50 rows in the page; arrows move, Enter or a click shows) and the file view |
| `frontend/src/CodeEditor.tsx` | Monaco: `CodeEditor` (XML, editable or read-only) and `DiffView`; the theme from `styles.css` tokens; `window.__x4kitEditor` for UI automation |
| `frontend/src/project.ts`, `shell/ModDialogs.tsx`, `shell/CheckPage.tsx` | project requests, the new-mod dialog, the check of the open mod ("Check" in "My mod") |
| `frontend/src/reports/`, `host/reports.cpp` | the area "Reports": tables, the balance chart, game versions, clusters of two mods in one place ([REPORTS.md](REPORTS.md)) |
| `host/settings.*`, `frontend/src/settings.ts`, `shell/SettingsPage.tsx` | the settings |

## Workbench

XML stays in the background: a modder picks a ware, ship or faction, edits a form and saves. The first save without an
open mod asks for one. Raw files are the "Game files" area.

| File | What |
| --- | --- |
| `frontend/src/shell/` | areas and tabs (`workbench.ts`, `documents.tsx`), commands and shortcuts (`commands.ts`), palette, start page, "My mod" |
| `frontend/src/entities/` | navigator, form (`EntityDocument.tsx`), field and section editors (`fields.tsx`, `widgets.tsx`), unsaved edits (`drafts.ts`) |
| `frontend/src/stations/` | building a station plan in 3D: docking rules (`plan.ts`), 3D view (`StationView.tsx`), the page's section (`StationDesigner.tsx`), turrets and shields (`equip.ts`), costs and production (`StationFigures.tsx`, host `station.check`), plans of the game's planner (`ImportPlan.tsx`) |
| `frontend/src/ui/`, `theme.ts` | the design system, taken over from CDKit |
| `frontend/src/GameIcon.tsx`, `host/gameicons.*` | the game's own pictures by icon name |
| `host/entities.*` | the entity requests over `x4::EntityStore` (ENTITIES.md) |
| `frontend/src/characters/`, `host/characters.*` | the NPCs area: list, pages, parts, import with preview, over `x4/character.h` (CHARACTERS.md) |
| `frontend/src/capture/`, `host/capture.*` | the face recorder: webcam, video and recordings of other programs onto an NPC's face, for spoken lines and animations ([ANIMATIONS.md](ANIMATIONS.md) "Webcam"); `window.__x4kitRecorder` for UI automation |
| `frontend/src/scripts/`, `host/scripts.*` | the scripts area: list, steps, source, own texts, the scripts in "Used by", over `x4::ScriptStore` (SCRIPTS.md) |
| `frontend/src/missions/`, `host/missions.*` | the missions area: list, page and requests over `x4::MissionStore` (MISSIONS.md) |

`i18n.ts` knows two kinds of keys: dotted ids with `{name}` placeholders, in every catalog, and English sentences with
`%1`, which every language but English translates. `python scripts/add_translations.py de <file>` adds several at once. A new text
goes into all twelve; use the game's own word for a thing of the game (its `t/0001-lNNN.xml`), and word counts so that any
number fits ("Files: %1"), since Polish, Czech and Russian have more than two plural forms.

Two languages are chosen apart (Settings): the page's (default: the system's, `nearestLanguage`) and that of the game's texts
(`gameLanguage()`, default: the page's), the `lang` of every request. A name or description is written in the latter. A
language the installed game lacks reads as English.

## Licences

Status: **working** (2026-12-21, background driver, dark and light).

"About X4Kit" (status bar, command palette; `frontend/src/shell/AboutPage.tsx`) shows the version, that X4Kit is
unofficial, and every third-party component with its full licence text, offline. The list is `bin/web/licenses.json`,
written by the UI build (`frontend/licenses.ts`, a Vite plugin) from what it really ships:

- npm: the packages whose modules are in the bundle or in a worker's bundle, plus the dependencies of those (Monaco
  carries copies of `dompurify` and `marked` in its own files), with the licence and notice files of the installed package.
- native: the sources `scripts/setup_deps.py` pins, the WebView2 SDK (its folder comes from CMake as `X4KIT_WEBVIEW2`; a
  bare `npm run build` therefore stops with that message), the Fluent icon font.
- X4Kit itself: GPL-3.0-only (`LICENSE`), with a permission for mods made with it (`LICENSE-MODS.md`). `frontend/src/ui/` was
  taken over from CDKit, whose authors put it under the same licence here.

The build fails when a licence file is missing or empty, or when `setup_deps.py` names a source `licenses.ts` does not
know.

## Settings

A tab: the gear, Ctrl+comma, the palette. Every change applies at once.

| Setting | Kept in |
| --- | --- |
| the two languages, colours, accent, density | the page's storage (`services/viewState.ts`, `theme.ts`), in the WebView2 profile |
| `gameFolder`, `userFolder`, `workshop`, `author`, `modFolder`, `mcp`, `updates` (RELEASING.md), `recentProjects`, `openProject` and `openTries` | `%LOCALAPPDATA%\X4Kit\settings.json` |

Without a setting the game is looked for in Steam's libraries, GOG's registry keys and the usual folders of the built-in
drives (`find_game_folder`); a chosen folder that is gone falls back to that. Nothing found: the start page asks, and takes
any folder in or just above the game's (`game_folder_near`).

`--game` wins over `gameFolder` for that run (the page says so and locks the field), `gameFolder` over `X4KIT_GAME` and
Steam. A folder without `01.cat` and `version.dat` is refused, and so is a player's folder without `config.xml`,
`content.xml` or `uidata.xml`; the folder above "X4 Foundations" is taken as meant. Another folder or the Workshop switch
opens the game again; the open mod stays open. A new language of either kind counts as a new load of the game (`game.ts`), so every
view asks for its names again; Monaco's own menus follow at the next start. "System" is Windows' accent colour.

## Messages

```
page -> host  {type:"request", id, method, params} | {type:"command", name:"devtools"} | {type:"theme", dark, caption} (the title bar's colours)
host -> page  {type:"response", id, result, generation?} | {type:"error", id, message, text?, args?, about?} | {type:"event", name:"game", data}
```

- `generation`: the request made the host read the game again; its change is there from the `game` event with that number on
  (`shell/reload.ts` waits for it).
- `text` and `args`: the message as a key of the catalogs. `about`: the field it is about, or "name: field".

**Large answers.** `model.mesh` and `model.textures` with `binary: true` name each buffer by its place, `{at, size}`, and
give the address of all of them in `buffers` (`https://films.x4kit.local/bytes/<number>`): the page fetches it once
(`frontend/src/buffers.ts`), the window forgets it then. Without `binary` (AI programs) the buffers are base64. A carrier's
geometry is 106 MB; as text in a message it took about 1.3 s longer to show (23 Dec 2026, the game's files cached).

| Method | Params | Result |
| --- | --- | --- |
| `app.info` | | `{version}` |
| `game.state` | | `{state: loading|ready|error, folder, version, extensions[], warnings[], error}` |
| `files.list` | `{path, mine?}` (`mine`: only what the open mod adds or changes; `files.search` too) | `{dirs:[{name,path}], files:[{name,path,size,source,owner,patches[]}]}` (one folder level) |
| `files.raw` | `{path}` | `{text, source}` (the base file; up to 16 MiB) |
| `files.merged` | `{path, overlaps?}` | `{text, steps:[{owner,origin,kind,applied,skipped,errors,messages[]}], overlaps[]}` |
| `patch.preview` | `{path, text}` | `{ops, diff, taken?}` (`taken`: operations of the mod's own patch it takes out or rewrites): the patch from the game **without** the open project to `text` |
| `dialog.pickFolder` | `{title}` | the folder path or null (a native dialog, run by the window outside WebView2's handlers) |
| `dialog.pickFile` | `{title, kind, patterns}` | a file's path or null; `patterns` as `*.glb;*.gltf` |
| `project.open` | `{path}` | `{id, name, folder}`; the game reloads with it (`game` event) |
| `project.new` | `{path, id, name, author}` | as `project.open`, after writing content.xml (game version and DLCs as dependencies) |
| `project.close` | | `true`; the game reloads without it |
| `project.author` | `{path, text, was}` | `{ops, file, written, taken, removed?, created?}` (`removed`: back at the game's own, the earlier patch is gone): the mod's patch for `path` so that it gives `text`; operations of the author's that still fit stay as written, comments and `if` too. `was`: the merged text the edit was made from. A stale one, or a patch file that came or went on disk since, is refused; without `was` an edit that takes out the author's operations is, too. A path nobody has becomes a new file; the game view reloads |
| `project.check` | | `{loadPosition, loadCount, applied, errors, ownFiles, files[], overlaps[], problems[]}` (as `x4kit-cli check`; a problem `contradiction` names an entity's field and carries `message: {text, args}`) |
| `project.shapes` | | `{count, other, game, packed}`: collision shapes of the mod, `other` those this game cannot read |
| `project.convertShapes` | | `{written}`: those written anew for the installed game |
| `project.pack` | `{out, zip?, version?}` | `{folder, ext, subst, loose}` (as `x4kit-cli pack`); with `zip` `{file, files, bytes}` |
| `files.icon` | `{name, directory}` | `{width,height,rgba}` (base64) or null |
| `files.search` | `{query, limit?, mine?}` | `{total, results[]}`: virtual paths containing the text, name hits and short paths first; at most 10 000 (the page scrolls them virtually) |
| `hover.info` | `{word, lang}` | the code editor's hover: `{kind:"text", ref, text}` for `{page,id}`, `{kind:"macro", name, path, exists, owner, class, component, display}` or `{kind:"component", ...}` via the merged macro/component index (built once per game view), or null |
| `text.languages` | | the language ids the game has texts for |
| `text.resolve` | `{values[], lang}` | each `{page,id}` value as the player reads it (English fallback), null for non-references |
| `text.search` | `{query, lang, limit?}` | `{total, results:[{page,id,text}]}`: resolved texts containing the query, or the exact `{page,id}` |
| `settings.get` | | the settings (`recentProjects`: newest first, at most 10) plus the folders in use: `game`, `user` `{folder, by: commandLine|setting|found|""}` |
| `blender.open`, `blender.look` | `{path}` / `{files[]}` | `{file, stamp}`, what Blender will write, or `{missing: true}`; per file its size and time, empty when it is not there (MODELS.md, "Live with Blender") |
| `settings.set` | `{values}`, null: back to the default | as `settings.get`, after the game was read again if that was needed; or `{refused: game|user|blender|folder}`, nothing changed |
| `settings.systemAccent` | | `"#rrggbb"` or null (event `systemAccent` when Windows changes it) |
| `project.install` | `{to}` | `{folder, files}`: packs into `%LOCALAPPDATA%\X4Kit\builds`, then installs into the picked extensions folder (replacing only a folder X4Kit installed) |
| `entity.kinds` | | the kinds with their sections and fields |
| `entity.removed` | `{kind, lang}` | `[{id, name, icon}]`: the game's that the mod took out; `entity.revert` puts one back |
| `entity.list` | `{kind, lang}` | `[{id, name, group, groupName, icon, modified, added}]` |
| `entity.get` | `{kind, id, lang}` | `{summary, description, macro, macroPath, path, values, game}` or null |
| `entity.save`, `entity.preview` | `{kind, id, changes, lang}` | written patches `[{path, ops}]`; the patches as text, unwritten |
| `entity.saveMany` | `{items:[{kind, id, changes}], lang}` | as `entity.save`, each file once; an error names the entity and nothing is written |
| `entity.table` | `{kind, fields[], lang}` | `{fields, rows:[{summary, values[], game?}]}`: a cell is null, the text, or `{text, display}`; `game` holds what differs, by column number |
| `entity.research` | `{lang}` | `[{summary, time, place, mission, hidden, needs, cost:[{id, name, amount}], unlocks:[{kind, id, name}]}]`: the research tree |
| `entity.motions` | `{kind: "ship", id, motions}` | `{parts:{name: motions}, slots:{connection: motions}}`: how the parts go with rows that are not saved yet |
| `entity.factionTemplates`, `entity.addFaction` | `{lang}`; `{newId, name, prefix, like, sectors, colour?, strength?, stations?: [{kind, sector}], description?, lang}` | the templates; written patches and what it begins with |
| `entity.duplicate`, `entity.remove`, `entity.revert` | `{kind, id, newId?, name?, without?, field?, lang}` | written patches |
| `entity.orders` | `{lang}` | the tasks ships can have, by id: `{name, settings:[{name, type, text, comment, fallback, min, max}]}` |
| `project.changes` | `{lang}` | every change of the project in entity terms, with `inSave: {reach, why}` (ENTITIES.md, "What reaches a savegame"); a mission's as kind `mission` with `where` (the step) |
| `script.list` | `{lang}` | `[{id, name, file, group, groupName?, own?, modified?, mission?, ai?}]`: every script, `id` the path (SCRIPTS.md) |
| `script.get` | `{id, lang}` | `{summary, text, version}`: the merged script as text; `version` goes back with a save |
| `script.analyze` | `{id, text, lang}` | `{readable, problems:[{line, column, length, element, message, args[], known}], marks:[[line, column, length, key, cue]], things:{key: {kind, id, name}}}`; any text, however broken; columns in UTF-16 units |
| `script.outline` | `{id, text, lang}` | the elements in document order: `[{depth, line, at?, name?, attributes?:[{name, value, pieces?}], words?, comment?}]` |
| `script.apply` | `{text, op}` | one change of a text: `{text, at, refused?}`; `op`: `{kind: set\|insert\|remove\|move\|duplicate\|rename, at, into?, name?, values?, by?}` |
| `script.describe`, `script.counts` | `{path[], ai?}`; none | what the schema offers in an element: attributes and children with their help; how often the scripts use each element |
| `script.uses` | `{kind, id, lang}` | `{scripts:[{script, cues, keys, count}], class, byClass[], seconds}`, or `{pending}` while another worker reads the scripts: ask again |
| `script.save`, `script.preview` | `{id, changes: {source: {text, was}}, force?}` | as `entity.save`; refused with new problems unless `force`, always when the text is broken or another version than `was` stands there |
| `script.create` | `{file, start, event?, values}` | `{id}`; `script.remove {id}` takes an own one away, `script.revert {id}` a patch |
| `script.texts` | | the mod's own texts: `[{key, wording: {lang: text}, used}]`; `script.addText {text, lang}`, `script.setText {key, text, lang}`, `script.removeText {key}` |
| `mission.list` | `{lang}` | `[{id, name, script, group, missions[], source?, modified?, own?}]`: scripts with missions, `id` the path (MISSIONS.md) |
| `mission.get` | `{id, lang, changes?}` | `{summary, variants:[{name, values[]}], cues:[{name, title, depth, conditions:[{kind, depth, words[], values[]}], triggers[], can?, step?, frame?, steps:[{kind, label, caption?, condition?, words?, technical?, place?, can?, values[]}]}]}` or null; a value is `{key, label, type, text, display?, unit?, via?, ref?, spoken?, min?, max?, game?}`; `words`: texts, and `{key}` to translate. With `changes` the script as they leave it |
| `mission.blocks` | | `{blocks:[{id, label, help?, where, fields[]}], mission: fields[]}` (MISSIONS.md, "Steps") |
| `mission.create` | `{file, values, steps:[{block, values}], lang}` | `{id}` of the new script in the mod; `mission.remove {id}` takes it away |
| `mission.rewards` | `{lang}` | `{values:[{group, level, value}], shares:[{mission, value, refunded}]}`; saved, previewed and reverted under the id `md/lib_reward_balancing.xml` |
| `mission.save`, `mission.preview` | `{id, changes: {key: {text, was?}}, lang}` | as `entity.save`; refused when another value than `was` stands there. `"~ops"` in `changes` holds changes of steps as JSON text: `[{kind: "values"\|"insert"\|"remove"\|"duplicate"\|"move", at, block?, values?, by?, changes?}]`, carried out one after the other before the other changes |
| `mission.revert` | `{id, key?, lang}` | written patches: one value, or the whole script and its variants' texts |
| `character.list` | `{lang}` | `{characters[], mine[], groups[]}`: the game's people (`id` the macro, `words` its name's parts, race, gender), the imported ones with their choices and whether the model file is the same, the groups the game picks from |
| `character.get` | `{id}` | `{id, base, slots:[{slot, models:[{path, words, exists}]}], look:[{slot, parts:[{ref, weight}]}]}` |
| `character.offers` | `{id, look, lang}` | `[{ref, slot, kind, proof: together\|alike\|other, words, like, race, used}]`: parts that fit the look on the page (`x4::part_offers`) |
| `character.part` | `{ref}` | `{glb}`: one model with small pictures, for a look that is not written yet |
| `character.setLook` | `{id, look?}` | parts of an NPC of the game; without `look` its own again |
| `character.duplicate` | `{id, like, title, look?, groups?, lang}` | `{id}`: a variant of one's own |
| `character.export` | `{id, slot?, folder}` | `{file, notes[]}`: a new `.glb` |
| `character.preview` | `{character}` | `{gameBones[], bones[], notes[], materials[], fitted, triangles, levels[], headClose, shapes?: {all, made:[{name, from[], same}], unused[]}, glb}`, nothing written; `error` (and `needsBone`) for what the user can put right. A note is `{text, args}`: catalog key and what goes into it |
| `character.import`, `character.reimport` | `{character, again?, lang}` / `{id, lang}` | `{id, notes[], lost}`; events `character` `{step: read|fit|pictures|write, done, all}` meanwhile |
| `character.update` | `{id, changes: {title?, randomName?, replace?, groups?, look?}, lang}` | the same without reading the model |
| `character.remove`, `character.setGroups` | `{id}` / `{id, groups[]}` | an imported one out of the mod; the groups of a character of the game |
| `map.get` | `{lang}` | the galaxy ([MAP.md](MAP.md)) |
| `icon.get`, `icon.many` | `{name}` / `{names}`, `size?` | PNGs as base64, null where the game has none; a name `texture:<path>` is a texture itself |
| `model.patterns` | | `{patterns: [{value, file}]}`: the pictures for a paint |
| `entity.worldPlaces`, `entity.addWorld` | `{lang}`; `{newId, name, description?, cluster, part, like, goal, people?, reward?, lang}` | the planets a world to terraform can stand on; written patches |
| `model.mesh` | `{name | path | plan | effect, lod?}` | `{positions, normals, indices, vertices, triangles, bounds, parts[], unit, lod, reduced}` ("Models" below) |
| `model.info` | `{name | path, lang}` | `{kind: macro|component|file, name, display, class, component, names[], files:[{role,path,source}], parts:[{name,parent,ref}]}`; `names`: every macro or component the XML file at `path` defines |
| `capture.allow` | `{microphone?}` | `true`: the camera, or the microphone, is given to this page for 5 s (its button was pressed; answered by the window, host/capture.h) |
| `capture.faces` | `{prefer?[], heads?[], check?}` | the first character macro (of `prefer`, then those the character groups pick, then all; first with a head of `heads`) whose face can be seen as the game builds it with the active mods: a head whose skin the sounds of speech move, nothing standing more than 0.5 cm in front of it (1.5 cm for the head model's own meshes: lashes); `check: id` gives why not |
| `capture.shapes` | `{head, arkit[]}` | `[{name, sound, from: [[index, amount]]}]`: a head's face shapes made of the named ones (`x4::match_shapes`) |
| `capture.export` | `{folder, name, data}` | `{file}`: a new file (base64 `data`), never over another (" 2" is added) |
| `voice.languages` | | the language ids with spoken lines (`voice-lNNN`) |
| `voice.search` | `{query, lang, page?, mine?}` | `{total, rows:[{key, page, id, text, mine?}] (at most 2000), voices:[{page, title, lines}]}`: every word in the text, the voice's title or the number |
| `voice.spoken` | `{text}` | the recordings of a name by its reference `{page,id}`: `[{lang, path (null: none), mine}]`, a line for each spoken language; played with `sound.file` |
| `voice.dropRecording` | `{id}` | takes the mod's recordings of a text (`"990123/1"`) out in every language |
| `voice.line` | `{key}` | `{key, page, id, text, title, sound (the .ogg as base64, or null), game, mine}`: curves `[{sound, shape, times, weights}]` of the game without the mod, and of the mod |
| `sound.tracks` | `{id, kind?, lang?}` | the recordings of a sound of `sound_library.xml`: `[{path ("": missing), title, weight}]`; with kind `voicesequence` the lines it speaks, one after the other (English where the language has no recording) |
| `film.open` | `{id}` | `{url}`: a film of the New Game menu for `<video>`. The window streams the file by byte range from `https://films.x4kit.local/<number>.mkv`, only files opened this way |
| `sound.file` | `{path}` | `{type, sound (base64)}`: one .ogg or .wav of the game (at most 64 MB) |
| `voice.save`, `voice.remove` | `{key, curves}` / `{key}` | the mod's lip sync for the line (`subst/voice-lNNN/<page>/lipsync/<id>.xpm`); the game is read again |
| `model.search` | `{query}` | `{total, results:[{kind,name,path,owner}]}`: macros, then components, whose name contains the text and whose file exists; at most 1 000 |

## Compare

`entities/CompareView.tsx` ("Compare" beside "only mine" in a navigator; tab `table:<kind>`) shows all entities of a kind
as a table. Its columns are the plain fields of the form (`columns.ts`; no lists), beginning with the kind's `compare`
(ENTITIES.md); the user's choice is remembered per kind. A click on a heading sorts, the search looks through every cell
shown, a click on the name opens the form. Keys: arrows, Page Up / Down, Home, End; Enter, F2 or a click edits, Enter
goes one row on, Escape drops.

An edit in a cell is the entity's own draft (`drafts.ts`): the form shows it, undo takes it back in either, and "Save
all" of the table, like the shell's, sends every edited entity in one `entity.saveMany`: each file is written once and
the game read once. Rows stay where they are while they are edited; they sort anew after saving. Fields of the special
editors (a job's place, who the player is) are shown but changed in the form, as they belong together there, and a
property that a macro does not have cannot be added here.

Measured (2026-12-21, background driver, from the page): 262 ships in 12 ms, 1025 jobs in 35-50 ms, 62 wares in 5 ms once
the navigator has listed the kind (the first list of ships reads their macros: 0.4 s; the store keeps them until the game
is read again). Six entities of four kinds of file saved: one request of 0.15 s, one reload.
## Models

Status: **working** (2026-12-21, background driver, offscreen; WebGL renders and screenshots work there).

| Opened (LOD 0) | Vertices | Triangles | Against `x4kit-cli model ... -o` |
| --- | --- | --- | --- |
| `ship_arg_s_fighter_01_a_macro`, with equipment (0.6 s) | 194 838 | 113 808 | equal |
| the same, "Show equipment" off | 119 010 | 70 866 | equal (`--no-connected`) |
| `ship_arg_l_destroyer_02_a_macro`, with equipment (1.4 s) | 1 090 007 | 663 904 | equal |
| the same, off | 170 260 | 127 687 | equal (`--no-connected`) |
| `ship_arg_xl_carrier_02_a_macro`, LOD 1 (3.2 s) | 2 891 529 | 1 650 393 | equal (`--lod 1`) |
| `landmarks_gen_piratestation_02_ring_01` (ego_dlc_pirate), 5 s to show | 2 643 694 | 1 473 946 | equal |

Every 3D view moves the same way (`frontend/src/freeFlight.ts`, as in Unreal Engine and Unity): left button turns, middle button shifts,
wheel zooms; while the **right** button is held the mouse looks around, W A S D fly, Q E go down and up, Shift is four times as fast and
the wheel sets the speed. Keys count by their place, and only while that button is held, so they do not clash with "Try out".

**How it flies** (`ships/FlightCard.tsx`, sums in `ships/flightGoals.ts` and `play.ts`): a ship's figures on a line with all ships of its size, all
with the same engine and thrusters, so that the hulls are compared. A figure dragged or typed is solved for the value behind it by halving
(speed: `drag_forward`; run-up: `acc_forward`; stopping: `acc_reverse`; turning: `drag_yaw` and `inertia_yaw` by one factor; nose: the same
for pitch; rolling: `drag_roll`). While one drags only the card moves; letting go is one step to undo.

**The cards that say what numbers come to** share `figures/` (`scale.ts`: the line and the way back to a value; `FigureRow.tsx`; `Border.tsx`: a
handle in a bar). Each stands above the card with the values, which stay as they are:

| Page | Card | Sums | Dragging writes |
| --- | --- | --- | --- |
| weapon | How it fires, `combat/GunCard.tsx` | `gunGoals.ts`, `play.ts` `fireOf` | all damage fields by one factor; `coolrate`; `shot_heat`; range or lifetime; speed (the lifetime shrinks along, the range stays) |
| ship | How much it takes, `combat/EnduranceCard.tsx` | `endurance.ts` | `hull` |
| shield | the same | the same | `capacity`, `rate` |
| ware | What it brings, `economy/ProfitCard.tsx` | `profit.ts`, the others from the report "economy" | `price_min`, `price_average` |
| loot list | What comes out, `economy/LootCard.tsx` | `loot.ts` | `chance` of a row |
| loot contents | the same | `outcomes.ts` `dragged` | the weights |
| job | So many fly, `economy/JobCard.tsx` | `jobCounts.ts` | `quota_galaxy`, `quota_maxgalaxy` |

Guns of a size are read in one request (`model.guns`), ships by `model.flights`. A line whose best is over 30 times its worst has even steps in
times, not in units. The dice of a loot list keep falling the same while one drags. Launchers without a projectile of their own have no card.
What the sums rest on in the game's code: `docs/formats/flight.md`.
(On foot the mouse is held by the view and Esc gives it back; where that is refused, dragging looks around.) The "?"
beside "Large view" lists them (`LargeView.tsx`) and stays open in every view until it is shut; a line at the bottom always has the most important ones.

`frontend/src/ModelView.tsx`: turn, shift, zoom and fly, "From inside", "Walk around" (docs/MODELS.md), fit, grid, wireframe, LOD 0-3, a tick per part, and the side panel.
It opens from the file tree (`.xmf` / `.xac` directly, macro and component XML files in their "3D" tab, with a picker
when a file defines several) and `ModelBrowser` (search by macro or component name) is there for the shell to place. It shows what the
game loads with the open project, not unwritten edits of the XML text. three.js is loaded on first use and draws only
on a change (no animation loop). The scene itself is `modelScene.ts`.

What is attached to a macro comes along (`x4::ModelOptions::connected`: bridge, docks, launch tubes, and the loadout's
engines, weapons, turrets and shields; docs/formats/xmf.md, "Connected macros"); "Show equipment" turns it off. In the
part list such a part stands behind its slot (`con_engine_01 > part_main`, the last step of a nested one; the tooltip
has the whole path). A ship the game equips only at run time says so in one line and keeps its slots empty.

"Choose equipment" opens a column (`EquipmentPanel.tsx`, logic in `equipment.ts`) that puts other equipment into the
slots, for the view only: nothing reaches the mod. Slots of one kind and size that take the same things are set together
and can be opened to set one alone; "Fill empty slots" takes the ship's own maker first; "As in the game" goes back.
Offered is what a ware sells (all that fits where nothing sold does). Only the changed slots are read again, the camera
stays: fighter 60-115 ms, destroyer 75-250 ms, against 1.6 s for the whole destroyer.

What the game does not show as a solid is left out at first (docs/formats/xmf.md, "Parts the game does not show as
solids"): material groups it draws as light (exhaust plumes, light cones, holograms), also where they share a part with
the hull, parts it never draws (collision, trigger volumes) and the camera targets `*lookat_target*`. None of it decides
the camera fit, the floor or the size in the side panel (the Argon fighter: 15.1 m long, 25.4 m with its plumes); the
counts include it. "Light effects" shows the light (additive with textures, else as grey surfaces): it switches the groups inside other parts and
ticks the parts that are nothing else, which can also be ticked one by one.

**Materials.** "Textures" (on by default) draws the model with the game's own materials (docs/formats/xmf.md,
"Materials"); off, everything is grey, which shows shapes better. Shapes come first, grey; a material appears once its
textures are there. `gameMaterials.ts` holds the shaders and the textures; `host/models.cpp` answers `model.textures`.

- **Owner** (`model.owners`): whose paint and logo a ship wears; at first the race that makes it (`makerrace`), as a macro
  does not know its owner. Where the game picks among several paints (camouflage), a second list offers them. View only.
  The ship's code reads KIT-001: in the game every ship has its own.
- **Lighting**: "neutral" is a room with a lamp at the camera; "as in space" a sun that stands still ahead of the ship, a
  dark sky and bloom around what glows by itself (lit hull is kept below white, so glints do not bloom).
- **Movement**: plumes, holograms and screens run at 30 frames a second while "Light effects" is on, the view is on the
  screen and textures are shown; otherwise nothing is drawn that nothing asked for (`stats().moving`, `.frames`).
- Textures travel block-compressed with the file's own mip levels and stay so on the graphics card, a quarter to an
  eighth of the pixels. First all at up to 1024 pixels a side; at up to 2048 when the view is wider than 1100 device
  pixels and the total stays under 200 MB. The page keeps up to 128 MB of textures no view shows, for the next ship.
  The host keeps none: unpacking one takes milliseconds.
- Compared with the game's own pictures (`ship_*`, `module_*` icons, renders of the same models, all in one white paint):
  with that paint eight ships of seven makers, and two modules as they are, agree in panels, trims, glass and glow. The
  darker fins in the picture of `ship_tel_l_destroyer_01_a` are a matter of light: their panels stand edge-on to the ship's
  axis (mean |n.z| 0.03), and the picture's lamp stands ahead. With the sun there they are as dark here.
- Only approximated: multimat surfaces by the average of their pattern; how much larger a paint's pattern is on bigger
  ships (x 2, 5, 10 for M, L, XL, chosen by eye: the engine sets it); movement between bezier keys in straight lines. Left out: relief
  by parallax, distortion, the third pictures and alpha maps of some effects, soft edges where effects meet a hull.

| Large view, first in the session (median of 3) | Sent: shapes + textures (at 1024) | Shapes shown | All textures | On the card: shapes + textures |
| --- | --- | --- | --- | --- |
| `ship_arg_s_fighter_01_a_macro` | 11 + 54 MB (base64; the finer ones follow) | 0.7 s | 2.4 s | 8 + 108 MB (at 2048) |
| `ship_arg_l_destroyer_02_a_macro` | 63 + 65 MB | 1.9 s | 3.7 s | 47 + 131 MB (at 2048) |
| `ship_arg_xl_carrier_02_a_macro`, LOD 1 (once) | 165 + 68 MB | 5.1 s | 6.9 s | 124 + 51 MB (at 1024: 2048 would pass the 200 MB) |

With the carrier open, in space light, moving, the processes hold 630 MB (host), 250 MB (page) and 720 MB (graphics process).

**Characters.** `name` also takes a character macro (`libraries/character_macros.xml`): of each slot (head, torso, hands,
props) the first model the game may pick; `path` takes a single `.xac`. Both stand as `x4kit-cli mesh <file.xac> -o`
exports them: right-handed, meshes without weights placed by their node (eyes, jetpacks). They face the camera.

When the box changes its shape (the equipment column, "Large view" over the whole window, a dragged pane) the camera
keeps direction and target and moves along its axis so that what was in the frame still is; going back gives the same
picture. In the ship form the box grows from 340 to at most 600 px while the equipment column is open
(`.entity-model:has(.equipment)`). Escape leaves the large view, after any dialog above it.

`ModelView` stands alone, for other views to embed: `<ModelView name="ship_arg_s_fighter_01_a_macro" />`. Props:
`name` (macro, component or character macro) or `path` (`.xmf`, `.xac`, macro or component XML), `generation?` (a new value reads the
model again, after a game reload), `panel?` (default true: facts and part list), `equip?` (slot -> macro from the page
around it, which then replaces "Choose equipment": the ship of a game start). It fills its container, which needs a
height. Import it with `lazy(() => import("./ModelView"))` inside a `<Suspense>`, so three.js stays out of the shell.

`model.mesh` gives one set of buffers ("Large answers" above), little-endian, per vertex: `positions` Float32 x 3, `normals` Int8 x 4
(normalized, the fourth unused; null when a mesh has none: the page computes them), `uvs` Float32 x 2 (v down, as the
files have it), `uvs2` Float16 x 2 (the third set, for dirt laid over a hull; for light the second; -30000 where there is
none, null without any), `colors` and `masks` Uint8 x 4 (the tint, and paint / dirt / finish; null when no mesh has any); and
`indices` Uint32 x 3 per triangle. They are the OBJ
export's geometry (docs/formats/xmf.md, "To OBJ"): parts placed, z negated for XMF, degenerate triangles left out.
Each of `parts` is `{name, first, count, vertices, triangles, groups:[{material, first, count}], bounds, parent, ref,
file, error, slot, light, hidden, solid}` with ranges into `indices`; a part that could not be read has `error` and no range. `slot`
says where it is attached (empty: the model's own), `hidden` that the game never draws it. A
group with `effect` is light; `light`: every group is; `solid`: the bounds without them (null when nothing is left).
Params for a macro: `connected` (default false), `equip` `{slot: macro}` (empty macro: an empty slot; one that does not
fit is an error), `only` `[slots]` (just what hangs there, for exchanging a slot). The answer's `left` says what was too
large to attach (below), `limit` how many vertices or triangles one answer may hold (3 million), `drawnLimit` how many triangles
may be drawn (8 million).
A mesh file that comes again (docking bays, turrets, a station's modules) is sent once: the later part has the first one's
`first`, `count` and `groups`, `like` (that part's index) and `place` `{at, turn}`, which moves the first one to where this
one is (rigid, game space); `bounds` and `solid` are its own. Compared with sending each (2026-12-24): all 104 L and XL
ships with a model, no part further off than 1 mm; a carrier holds a third, and big stations that were refused now show.
`model.slots {name, lang}` gives `{macro, loadout, slots:[{name, kind, size, group, macro, fits}], fits:[[item]],
items:[{macro, name, icon, sold}]}`: `fits` indexes the lists of `items`, `macro` is what the game's data puts in the
slot, `loadout` where that comes from (empty: nowhere). The first call per game view reads every piece of equipment
(some tenths of a second, asked after the ship is shown).
`materials` describes each material used, by name: `{kind, shader, maps, values, colors}` with textures as virtual files;
`kind` is `solid`, `cutout`, `decal`, `glass`, `multimat`, `unlit`, `light`, `distortion`, `cornea`, `logo` or `code` (the last two
are filled in by the game). A part's `moves` are its loop's `[{set, start, end, u, v, turn, tileU, tileV}]` with keys `[frame,
value]`. `maker` is the race that makes it, `patternScale` how much larger a paint's pattern is on its class.
`model.play {name, macros, lang}` gives what flight and fire are worked out from: `{macro, class, ship, steering, engines, items,
thrusters}`. `ship` and each item's `values` are numbers under the keys of the entity form, so that the page lays unsaved
changes over them; `items` holds the asked macros (`{macro, class, values, braking?, shot?}`, at most 200), `engines` the ship's
places for one, `thrusters` those of its size. The play button beside the large view's runs it (`PlayPanel.tsx`): the ship
stays where it is and dust and shots pass it (`playStage.ts`); the sums are in `play.ts` (docs/formats/flight.md). A ship whose
places the game leaves empty is filled for it, in the view only.
`model.owners {lang}` gives `{owners: [{id, name, race, logo, paints: [{id, hue, brightness, saturation, metal, smooth, dirt,
extradirt, pattern, scale, strength, sharpness, invert, color}]}]}`, the default paint first; `logo` and `pattern` are textures.
`model.textures {files, size}` gives `{textures: [{format, levels: [[width, height, bytes]], data} | null]}` in the order
asked, at most 64: `format` BC1 to BC7 or `RGBA`, `size` the largest side; `layers:<file>` a texture array's averages.
`unit` is `m`, or `cm` for characters; `front` the side it faces along z (-1, characters 1).

Limits:

- 3 000 000 vertices and as many triangles per answer (144 MB of buffers, 192 MB as base64). Above that a macro or
  component comes at the next coarser LOD that fits (`lod` is the one sent, `reduced` true, the page says so); a macro
  too large at every LOD with all attached comes without what hangs on attached parts (`left: "nested"`: the docking
  bays of `ship_bor_xl_carrier_01_a_macro`), else alone (`left: "all"`), the page says so; a single
  file, or a component still too large at LOD 3, is refused with an error. The heaviest components measured
  (the ring above; `startmenu_timelines`, 2.5 M vertices, 15 s to show) fit at LOD 0.
- Thrusters cannot be chosen: they have no slot and no model of their own; the equipment column says so.
- Characters: collision meshes are left out; no skeleton, morphs or face variations.

`window.__x4kitModel.stats()` gives UI automation `{meshes, visible, total, triangles, drawn, vertices, light, canvas, camera, size, materials, textures,
geometry, calls, frames, moving}`: `total` the
model's triangles, `triangles` those of the ticked parts, `drawn` what the last frame gave the GPU (0 in wireframe,
which draws lines). `look(x, y, z)` turns the camera to look from that direction, `paint(values)` changes the paint, `sun(x, y, z)` moves
the sun, `at(seconds)` holds everything that moves at a moment (null: runs again).

Licence: three.js is MIT; its notice is in the About page ("Licences" below).

## Ships of one's own

"Import a ship" in the ships area (button above the list, Start page "Your own ship", command): file (`.glb`, `.gltf`,
`.fbx`, `.obj`, or a model of X4: `.xmf`, a component's `.xml`), name, description, the template chosen by its picture (picker of all 257), front and top, as long as the
template or as the file says, a slider; a 3D view with the model's own pictures beside the template (or over it,
see-through), every point as a dot coloured by kind (`--ship-point-*` tokens), a click chooses one, a gizmo (three.js
TransformControls) drags it, both sides together; the points listed by kind with "back to where the template has it";
checks and notes in words; "Add to my mod" renders the menu picture from the view and imports in a worker with progress
(`ship` events), then opens the ship's page. Above the ships list: the mod's imported ships, "Read again" when the file
changed, "Open in Blender", a pen to change the import. Requests `ship.templates`, `ship.template`, `ship.preview`, `ship.import`,
`ship.reimport`, `ship.list`, `ship.remove`, `ship.export` (host/ships.cpp); removing the ship from its page or from
My mod takes all its files out (backend). SHIPS.md.

**Station modules and weapons** use the same page (`ShipImport` with `kind`, documents `newmodule:` and `newweapon:`, the
requests with `kind`): "Import a station module" in the stations area, "Import a weapon" in the ships area, both on the
Start page and as commands. A module adds the tick for the factions that build it, an arrow at each connection point and,
for the chosen one, the way the next module joins; a weapon adds the shots of another weapon and "Moving parts", a part
for each piece of the model. "Change the import" imports them again with what the page shows, and a piece moved in the
3D program is followed on reading again. MODELS.md.

**Landing pads** (`ships/LandingPads.tsx`): a tab of the ships area with the pads of the ships and the mod's own, a page for each (`landingpad:<macro>`) in 3D with a
ship of one's choice on it, and the import page as `newpad:` (kind `pad`). MODELS.md.
A pad of the game or of another mod is edited there, too: a click on a ring in the view (`spotsIn`) or the list beside it (`WayFields`, shared with the ship's page) takes a landing
place in hand, then its points and those of its flight path; the draft is the document's, saved with `pad.save` for all ships. Own pads have their points on the import page.

**Docks, shipyards, bridges, cockpits and rooms**: docks and yards are templates of the module page; "Import a cockpit, bridge
or room" (ships area, Start page, command, document `newcockpit:`) is the same page with kind `cockpit`, which is no entity
kind: its row in My mod opens the import. For these templates `ship.template` also answers `around`, `shell` (parts with what
they are and their fate, how many always work, zones) and, for a small ship, `ships` (who may get the cockpit); its `glb` is
then the template with nodes `part:<name>` and `kept`. `seat: true` asks for what a small ship keeps with its cockpit. The
view shows what stays together with the model, and the zones as boxes (`--ship-zone-*` tokens). "Save as a 3D model" writes
the template (`ship.export`).

A field with `Field::if_there` (JSON `ifThere`) is left out for an entity whose file has no place for it: a small ship has no
Bridge. `Field::with_value` sets what belongs to a value beside it, here the bridge's own connection.

## Interface area

`frontend/src/interface/`, `host/interface.*` over `x4/ui.h`; what can be changed at all: [formats/ui.md](formats/ui.md).

- **Colours** (`uicolours`): three samples (menu, cockpit, map) in the game's colours; a click on a part, or on one of the
  741 places in the list, opens its colour: picker, numbers, opacity, glow, another palette colour, "A colour of its own".
  The edits are drafts of the entities `colour` and `uiplace` with a table's undo.
- **Pictures** (`uipictures`): a virtual grid of all pictures; one's own in the place of one, a new one, back to the
  game's. Saved at once, taken back here or in "My mod".
- **Own menus** (`uimenu:<id>`): rows added, moved and edited beside a preview in the game's colours. The whole menu is
  one draft value; `registerSaver` in `drafts.ts` is how such a document brings its own way to save.
- **Own panels** (`uipanel:<id>`): parts placed on a whole game screen (`ScreenStage.tsx`) with the mouse (snapping to the
  others; Alt: without), handles, arrow keys and Delete, beside the form of the chosen part; the screen's shape can be
  switched. One draft value like a menu (`noteState.ts`).
- **HUD in flight** (`uihud`): the game's radar, messages and target information on the same screen. Warns when the game was
  updated since, or another mod replaces the same script.

Requests: `ui.panels` `{lang}` (panels, what they can show, the HUD), `ui.savePanel` `{panel, lang}`, `ui.removePanel`
`{id}`, `ui.saveHud` `{parts}`; `ui.pictures`, `ui.menus` `{lang}`; with an open project `ui.placeColour` `{place, r, g, b, a, glow}`,
`ui.setPicture` `{name, path | data, like?}`, `ui.addMusic` `{id, name, path}`, `ui.removeMusic` `{id}`, `ui.resetPicture` `{name}`, `ui.saveMenu` `{menu, lang}`, `ui.removeMenu` `{id}`. A refusal
the user can act on comes as `{error: {text, args}}` and is translated by the page (`uiRequest`).

## Animations

Status: **working** (2026-12-21, background driver, offscreen): the player with the game's motions on the game's NPCs,
live face shape values (`setMorphs` read back through `__x4kitPlayers`), the "Animations" tab of the NPCs area, an
animation of the game, an own one, the import page with the new animation beside the game's. Formats:
[formats/xsm.md](formats/xsm.md), the way into a mod and what each page does: [ANIMATIONS.md](ANIMATIONS.md).

`frontend/src/animation/AnimationPlayer.tsx` shows a character and moves it. Import it with `lazy(() =>
import("../animation/AnimationPlayer"))` inside a `<Suspense>` (three.js stays out of the shell); it fills its container,
which needs a height.

```tsx
const player = useRef<AnimationPlayerHandle>(null);
<AnimationPlayer ref={player} character="character_argon_female_pilot_01_macro" motion={null} view="face"
  onReady={(info) => ...info.morphs, info.bones, info.duration} />
player.current?.setMorphs({ "arf.arf_emote_blink": 0.8 });      // live, 60 a second: no React rendering
player.current?.setTurns({ "Bip01 Head": [x, y, z, w] });       // on top of the motion, in the picture's axes
```

| Prop | What |
| --- | --- |
| `character` | a character macro (the first model of each slot) or the virtual path of an `.xac` |
| `motion` | null, a virtual path (`.xsm`, `.xpm`), a `MotionClip`, or a list of them laid over each other (body, then face); keep the array's identity (`useMemo`), a new one loads anew |
| `morphs` | a resting face (React prop); the handle's `setMorphs` wins over it and over the motion |
| `view` | `body` or `face` (head and shoulders) |
| `loop`, `autoPlay`, `speed`, `trim` `[from, to]`, `controls`, `label` | default true, true, 1, all of it, true, none |
| `follow` | default true: the camera goes along with the hips over the floor (a step with 0.12 s of lag, a loop's jump back at once; the grid stays, so the ground moves under the feet, and goes along by whole cells) |
| `onReady(info)`, `onTime(s)`, `onError(text)` | `info` `{morphs[], bones[], duration}`: what this character has |

Handle: `setMorphs(values | null)`, `setTurns(turns | null)`, `play()`, `pause()`, `seek(s)`, `time()`, `info()`. A shape's
weight is 0 at rest and 1 at the whole shape; names are the game's (they differ from head to head: take them from
`info.morphs` or `x4::character_face`), case does not count, unknown names are passed over.

`MotionClip` (`animation/clip.ts`): `{name, duration, fps, bones: [{bone, rotation?: {times, values xyzw}, position?: {times,
values xyz}}], morphs: [{morph, times, weights}]}`: seconds, metres, glTF's space, a bone relative to its parent. Whoever makes
a clip in the page (the webcam recorder) hands it on with `startAnimation({ clip, like })` from `animation/importState.ts`,
which opens the page where it is trimmed, given its place in the game and saved into the mod.

Pages: `animation/AnimationNavigator.tsx` (the area's tabs NPCs / Animations), `animation/AnimationPages.tsx` (documents
`animation:<path>`, `myanimation:<id>`, `newanimation:new|<id>`), `animation/stage.ts` (the scene, on `GlbView`'s view),
`animation/model.ts` (readable names). `window.__x4kitPlayers` gives UI automation each player's `{time(), seek(s), info(),
morph(name), bone(name), setMorphs(v)}`.

| Method | Params | Result |
| --- | --- | --- |
| `animation.list` | | `{animations:[{path, face, group, mix, emotion, names[], asked[], components[]}], mine:[notes + state, script, path]}` |
| `animation.clip` | `{path, character?}` | a packed `MotionClip` (numbers as Float32 in base64); `character` names the head a lip sync file's sounds move |
| `animation.preview` | `{animation}` (the notes' JSON) | `{clip, clips[], face, whole, fitted, scale, slide, travel, gameTravel, gameDuration, hasFace, hasBody, lost[], bones[], unusedShapes[], notes[], script}` or `{error}`; nothing written |
| `animation.save` | `{animation, again?}` | `{id, notes[], script}` |
| `animation.remove` | `{id}` | `true` |
| `animation.export` | `{character, paths[], folder}` | `{file}`: the NPC with the motions as `.glb` |

## Rules

The window thread only dispatches and paints; every game read, merge and diff runs in the backend's workers (CDKit's
rule). File and folder entities show the system's icons. All UI text comes from the catalogs in every language
(`npm run test` checks completeness, placeholders and that every literal key exists). No bold text. F12 opens the
developer tools; the browser's other keys (reload, find, print) are off. The window stays on its own page: no link, dropped
file or new window leads away.

**The mod open last** opens at the start. `openTries` counts starts that did not end in order; after two with the same mod
X4Kit starts without it and says so.

## Hover names

Moving the mouse over `{page,id}` in any code tab shows the text as the player reads it (page language, English
fallback); over a macro or component name it shows the readable name, class, file and the extension the index entry
comes from (`frontend/src/CodeEditor.tsx`, `wordAt` + host `hover.info`). Checked 2026-12-21 in the background:
`{20201,701}` -> "Energiezellen", `ship_arg_s_fighter_01_a_macro` -> "Nova Angreifer", class ship_s.

## Test in the game

The button beside the search, "Test in the game" (`frontend/src/shell/GameTestPage.tsx`, `host/gametest.cpp`):

| Request | Params | Answer |
| --- | --- | --- |
| `test.status` | | `{running, to, inPlace, installed, off, started}` |
| `test.start` | | packs the project, installs it into the game's `extensions`, notes the time in `<data>/gametest.json`, starts X4; refused while X4 runs |
| `test.result` | `{lang}` | `{since, running, source: "" | "log" | "list", file, written, cut, findings[]}` |

A finding is `{kind, mine, owner, text, count, line, path, selector, script, cue, ...}` with `about` `[{kind, id, name}]`, the entities
its text names (docs/formats/gamelog.md). An automated run never starts the game: without `--test-bench <folder>` the start is
refused, with it `extensions/` and `user/` of that folder stand in and nothing is started.

## Automation

`X4Kit.exe --automation <port>` opens WebView2's DevTools protocol on 127.0.0.1 only (off by default; set through
`WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS` before the environment exists, with occlusion throttling off so a hidden window
keeps painting). `--offscreen` places the window outside every monitor without a taskbar button and never activates
it; `--no-activate` shows it without taking the focus; `--minimized` works too but does not paint (no screenshots).

`--fake-camera <clip.y4m>` (only with `--automation`) puts a clip in the camera's place; without it an automated run gets no
camera at all, so no test switches the user's on (ANIMATIONS.md "Webcam").

`node scripts/ui/drive.mjs [--args "--project <dir>"] [--visible] <steps.json>` starts the editor that way, runs the
steps and closes it: `wait`, `click`, `drag`, `fill`, `press`, `focus`, `type`, `text`, `eval`, `pick`, `screenshot`, `sleep`; selectors are CSS or
`text=<exact text>`. `focus` lets the page believe it has the focus, which popups such as the suggestions of the code
editor need; `type` then presses keys in it. In a page with the code editor, `["eval", "window.__x4kitEditor.hoverAt('text')"]` puts the
cursor into the first occurrence of the text and opens its hover; read it with `["text", ".monaco-hover-content"]`. Example (2026-12-21, offscreen, the user's screen untouched): open `libraries/baskets.xml`, read
the steps, capture the page.

An automated run opens no native window on the user's screen: `["pick", path]` before the click is what the next folder or
file dialog answers, without one it counts as cancelled; message boxes stay away.

Two editors share one WebView2 profile, and the second one's DevTools port then never answers. To run beside another
editor, give yours its own `--port` and `--args "--data <scratch folder>"`: profile, settings.json and builds then stay
apart from the user's (`WEBVIEW2_USER_DATA_FOLDER` moves the profile alone).

## Research tree

`research/ResearchTree.tsx` (tab `researchtree`, opened from the research list) draws what must be researched before what:
`research/tree.ts` places the cards in columns, blocks in the order of the game's menu. A line pulled from one card to another
or a requirement picked in the side bar edits the `needs` of the research's own form, so both share drafts, undo and saving.
A connection that would make two researches wait for each other is refused.

## Open tabs

The menu of a tab (`ui/ContextMenu.tsx`) and the keys of a browser (`App.tsx`; `also` holds a command's further keys): `requestCloseAll`
in `shell/documents.tsx` closes what has nothing to lose and asks once for the rest. `workbench.ts` keeps what the user closed with its
place (`closeByUser`, `reopenDocument`); Ctrl+1 to 9 stay with the areas.

`shell/session.ts` keeps the open tabs, their arrangement and the active one in the page's local storage (`x4kit.tabs`) and
brings them back once at the first start, when the same mod is open. Forms for something new and the camera pages are left
out, since what was typed there is not kept.

The mouse's side buttons go back and forward through the tabs in the order they were in front (`shell/tabHistory.ts`). A tab the user
closed is left out; a preview that made way for the next one opens again.

## Building and running

`build.bat` builds it with everything else when npm is on the PATH (`npm ci` runs only when `package-lock.json`
changes). `build\release\bin\X4Kit.exe [--game <folder>] [--project <dir>] [--data <folder>]`. UI work alone: `cd frontend && npm run
typecheck && npm run test`.

## Closing

The window's X does not close at once: the host sends the event `window.close`, the page answers with the command
`closeAsked`, shows its question (`shell/QuitDialog.tsx`: save, discard or cancel; without unsaved changes only whether to
close) and sends the command `close`. A page that is not up, or did not answer the first time, is closed without a
question, so a hanging page never keeps the window open.

When Windows signs out or shuts down, unsaved changes hold it up with the reason on Windows' own page, and the same question
waits in the window.
