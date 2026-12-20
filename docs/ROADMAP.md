# Roadmap

## Done (0.1)

- Catalog reader, extension scan and load order, virtual file system with deletions, subst and loose files.
- XML patch engine in X4's dialect (`if`, `silent`, multi-node replace, comment markers, lenient XPath).
- Patch generator with key-based selectors, self-check, `verify --roundtrip` over all DLC data.
- CLI: `info`, `ext`, `ls`, `cat`, `extract`, `patch`, `diff`, `verify`.

## Next: projects and packaging

1. **Project format**: a folder with `content.xml` (id, version, dependencies), `patches/` (one `<diff>` per game path),
   `files/` (new files), project settings (game folder, which extensions are the "base" while authoring).
2. **Catalog writer**: build `ext_01.cat/.dat` (and `subst_01`) from a project; `x4kit-cli pack`.
3. **Install / uninstall** into the user's extension folder (`Documents\Egosoft\X4\<id>\extensions` or the game's
   `extensions\` - only when the user asks, with a listing of what is written).
4. **Mod check**: run a project's patches against the current game + chosen mods, report conflicts (two mods patching
   the same node), stale selectors and `if` outcomes; compare with the game's debug log (`-debug all -logfile`).
5. Resolve the open questions in KNOWLEDGE.md with targeted in-game tests (when the user asks for them): non-diff merge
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

- Characters: integrate the X4 Character Converter pipeline (Blender add-on: XAC import/export, body and material
  rebuild) - reading XAC in core for preview, handing models to Blender for edits.
- Ships/stations: component and macro XML generation from templates, XMF mesh import.
- Textures (`.gz`-wrapped DDS), sounds, voice.
