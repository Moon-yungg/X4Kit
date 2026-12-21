# Roadmap

## Done (0.1)

- Catalog reader, extension scan and load order, virtual file system with deletions, subst and loose files.
- XML patch engine in X4's dialect (`if`, `silent`, multi-node replace, comment markers, lenient XPath).
- Patch generator with key-based selectors, self-check, `verify --roundtrip` over all DLC data.
- CLI: `info`, `ext`, `ls`, `cat`, `extract`, `patch`, `diff`, `verify`.

## Done (0.2)

- Projects (docs/PROJECTS.md): `new`, `author`, `check`, `pack`; catalog writer with md5; `--project` for every command.

## Done (0.3)

- Overlaps: which extensions change the same attributes and nodes (`check`, `verify --overlaps`).
- `install` / `uninstall` with an explicit target, touching only folders X4Kit put there.

## Done (0.4)

- `log`: the game's debuglog.txt with error groups, missing-model check, stale warning; the player's extension
  choices (user content.xml) and user extensions folder.

## Done (0.5)

- Editor skeleton (docs/EDITOR.md): file tree over the virtual file system, merged / base / patch view, per-extension
  steps, overlaps, patch preview from an edited merged file.

## Done (0.6)

- Editor projects: new, open, write a file's patch into the project, check, pack, close (docs/EDITOR.md).
- Background UI automation: `X4Kit.exe --automation <port> --offscreen` + `scripts/ui/drive.mjs`; no screen control.
- Patch generator anchors: attribute combinations, neighbour steps, `before` anchors; positional steps 434 -> 1 on the
  DLC roundtrip (`verify --roundtrip` prints the count); `--append-new` for order-free lists (formats/xml_diff.md).
- Language texts: `x4::TextDb`, `{page,id}` resolution, `x4kit-cli text` (formats/text.md).

## Done (0.7)

- Editor: Monaco in all file tabs plus a Changes diff tab; file search over all virtual paths (virtual scrolling);
  a Texts view (search resolved texts in every language, `{page,id}` lookup); recent projects; Install from the editor.
- Macro/component index and `x4kit-cli macro` (formats/index.md).
- Steam Workshop items scanned as extensions `ws_<n>` (formats/extensions.md); waits for a real item to confirm.

## Done (0.8)

- Hover names in the code editor: `{page,id}` texts and macro/component names (class, file, source).
- Wares table editor: filter, sort, inline edit, write as patch into the project (docs/EDITOR.md, "Tables").
- Mutation fuzzer over every parser (`x4kit-fuzz`, real game files as seeds): about 8 million runs clean.
- Models: XMF and XAC readers, `x4kit-cli mesh` / `model` (OBJ + MTL), sweep over all game meshes (formats/xmf.md,
  formats/xac.md).

## Done (0.9)

- The editor is a workbench like CDKit's: areas, navigator, tabs, command palette (Ctrl+P); raw files are one expert area.
- Entities as forms: wares, items, ware groups, ships, weapons, shields, engines, factions, races (ENTITIES.md), with the
  game's icons and the ship's 3D model; "My mod" lists every change in plain words and takes it back.
- Jobs, station modules, station planning and ware lists as forms.
- The galaxy map (MAP.md): owners, conditions and resources by colour, sector forms, clusters moved by dragging.
- Missions as a course of steps: texts, spoken lines, conditions, rewards, times; steps added and moved, missions of one's
  own from building blocks (checked against the game's schema, not played yet), what offers pay (MISSIONS.md).
- Duplicated ships and modules have values of their own; stations at the start as forms and on the map.
- Game starts as forms (ENTITIES.md, "Game starts"): character, money, place, ship with equipment in 3D, blueprints,
  relations, further ships and stations; a duplicate brings its original's stations and scripts along. Named loadouts as forms.
- Jobs: task settings with the game's own names, civilian traffic, changing a faction everywhere at once.
- `x4kit-cli entity`; icons and textures decoded (formats/texture.md).

## Next

1. **Editor**: forms for the galaxy map; missions tried in the game (MISSIONS.md); the About page with licence notices
   (Monaco, three.js, dockview, WebView2, Fluent icons).
2. **Models**: follow connected macros (engines, weapons, turrets); a vetted inflate (zlib/miniz) instead of the own
   decoder.
2. **Diff errors in the log**: match them to patch ops once a real one is seen (formats/gamelog.md).
3. Resolve the open questions in KNOWLEDGE.md with targeted in-game tests (when the user asks for them): non-diff merge
   depth, `add type=@x` on an existing attribute, multi-match `sel`.

## Editor (X4Kit.exe)

CDKit's stack: Win32 host + WebView2 + React/TypeScript + dockview; later D3D views.

- File browser over the virtual file system (source and patch markers per file, OS file icons).
- XML editor on the merged document with provenance (which extension added or changed each node), live patch preview,
  and "save as patch".
- Table editors for the big libraries: wares, ships/loadouts, jobs, factions/diplomacy, modules, races, characters.
- Text (t/ language pages) editor with `{page,id}` references resolved everywhere.
- Mission Director / AI script editing with cue/library outline and patch-friendly anchors.
- Galaxy map (maps/*: galaxy, clusters, sectors, zones, highways) as a 2D editor.
- 3D views: models (XMF/XAC meshes, materials from `material_library.xml`), later stations and sectors.

## Assets

- Characters: `x4kit-cli character export` / `import` (CHARACTERS.md) replace the plan to use the X4 Character Converter
  add-on. The editor has the "NPCs"
  area for it: import with face shapes and levels of detail, exchanged parts, variants. Next: try one in the game;
  `<facemods>` as sliders.
- Animations (ANIMATIONS.md): the game's `.xsm` / `.xpm` read and written, out to glTF and back, another rig moved over,
  replacements and names for scripts in a mod; the NPCs area's "Animations" tab. Next: try the test mod in the game; FBX
  input through the import layer of ship models.
- Ships (SHIPS.md): own models from `.glb`, `.gltf`, `.fbx`, `.obj` as new ships on a template ship, with LODs, collision
  shapes, textures, points to place, picture; CLI and editor. Next: try the test mod in the game; station modules and
  weapons the same way; FBX shape keys; hulls of several parts with wrecks.
- Textures (`.gz`-wrapped DDS), sounds, voice.
