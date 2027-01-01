# x4kit-cli

```
x4kit-cli [global options] <command> [arguments]
```

## Global options

| Option | Meaning |
| --- | --- |
| `--project <dir>` | a project folder, always active (wins over an installed copy); see PROJECTS.md |
| `--user <folder>` / `--no-user` | the player's folder (found by default): its content.xml decides which extensions are on, `Documents\Egosoft\X4\extensions` is scanned |
| `--no-workshop` | do not scan Steam's workshop download folder (`<library>\steamapps\workshop\content\392160\<item>`, scanned by default). Items the game synced into `extensions\` (how X4 installs them) still load; every `ws_<item>` extension is marked `[workshop]` in `info` / `ext` |
| `--game <folder>` | X4 folder; else `X4KIT_GAME`, else Steam (app 392160) |
| `--ext-dir <folder>` | another folder holding extensions (repeatable), e.g. a mods folder or a project's output |
| `--all-extensions` / `--no-extensions` / `--ext id,id` | which extensions are active; default: `enabled` in content.xml |
| `--nondiff append\|ignore` | an extension's whole (non-`<diff>`) XML file at a base path: append its root's children (default) or leave it out; see formats/extensions.md |

## Game files

| Command | |
| --- | --- |
| `info` | game folder, version, catalog and file counts, active extensions |
| `ext` | load order with dependencies, inactive extensions |
| `ls [text] [-l] [--patched]` | virtual paths containing text; `-l`: base size, source, `+ext` for each patch |
| `cat <path> [--raw] [--steps] [-o file]` | merged XML; `--raw` the base file only; `--steps` what each extension did (always shown on errors) |
| `extract <text> <out> [--merged]` | write matching files; `--merged` writes patched XML merged |
| `verify [--roundtrip] [--overlaps [--list]]` | merge every patched XML file and report per extension; `--roundtrip` regenerates and re-applies each patch; `--overlaps` counts where extensions change the same nodes (formats/xml_diff.md), `--list` prints each; exit code 1 on problems |

## Game log

| Command | |
| --- | --- |
| `log [file] [--all] [--top N]` | read debuglog.txt (default: the player's folder): error groups with counts and first line, missing models checked against the game and extension files, patch-related messages, extensions changed after the log (STALE) |
| `log [file] --mod <mod folder> [--all]` | what the game reported about one mod: changes without a place, script and model errors, by file, script and line (default: the newer of the test log and the list in uidata.xml) |
| `blender <model> [--blender <folder>]` | open a `.glb`, `.gltf`, `.fbx` or `.obj` in Blender; every save there writes `<name>_x4kit.glb` beside it ([MODELS.md](MODELS.md), "Live with Blender"). `--background "<python>"`: without a window, the Python run after the model is open (tests) |
| `start` | start X4 as "Test in the game" does: script errors on, log into `x4kit_test.txt` |

## Texts

Language files `t/0001-lNNN.xml` merged as the game sees them (formats/text.md). `--lang N`: language id (44 English,
the default; 49 German; 7 Russian ...); ids missing in it fall back to English. Control characters print as `\NNN`
(`\033` is the game's markup lead).

| Command | |
| --- | --- |
| `text <page> <id> [--lang N] [--raw]` | the text as the player reads it: `{page,id}` / `{,id}` resolved recursively, `(comments)` dropped, escapes decoded; `--raw` as written; a missing id prints `=ReadText<page>-<id>=` |
| `text --resolve <text> [--lang N]` | resolve a value from game data, e.g. `"{20101,10101}"` from a `name=` attribute |
| `text --find <substring> [--lang N] [--raw]` | every text containing `<substring>` (ASCII case-insensitive, soft hyphens ignored), one per line as `{page,id}: text` |
| `text --languages` | the language ids the game has text files for |

## Entities

Wares, ships, factions ... as forms ([ENTITIES.md](ENTITIES.md)). `--lang N` names them (default English 44).

| Command | |
| --- | --- |
| `entity --kinds` | the kinds and their fields: key, label, type (with its limits, `percent`: 1 in the file is 100 %, `bar`: with a slider), path and what the game does with it; a list's columns as `list/column` |
| `entity --coverage [<kind>] [--all]` | which attributes of the game's rows and macros, and of its schemas (0 rows: used nowhere), no form field reaches |
| `entity --audit [<kind>] [--sample <n>] [--all]` | (a line names six examples; `--all` names every one, uncut) does each field fit what the game, its DLCs and the mods have in it: values outside its limits or its list, names that lead nowhere, text in a number field, and pages that would change something although nobody edited them. `--sample` looks at that many of each kind |
| `entity <kind> [--find <text>]` | every entity: id, name, group; `*` changed, `+` added by the project |
| `entity <kind> --table [<field>,...] [--sort [-]<field>]` | all of a kind side by side, tab-separated: names for references, `""` for the usual fields, `-` sorts down; what has no value stands last |
| `entity <kind> <id>` | its values, with the game's own where the project differs |
| `entity <kind> <id> <field>=<value> ...` | change them and write the patches of the one `--project`; lists (recipes, relations) only in the editor |
| `entity <kind> <id> --uses` | what names it: `breaks` or `stays`, kind, id, name; the scripts, too |
| `entity gamestart --new <id> --name <name>` | a plain new game start: one ship with its equipment, a pilot, money, a sector |
| `entity <kind> <id> --duplicate <new id> [--name N]`, `--remove` | a copy with values of its own (ships and modules bring their own macro file); take an entity out |
| `entity ship <id> --buildable` | can players have it built in a new game: recipe, sellers, their wharfs or shipyards, price, licence, blueprint, engine |
| `entity --changes` | what the one `--project` changes, in plain words |
| `job new <id> --name N --faction F --task T --size S [--ship <id>] [--sector <macro>] [--count N]` | ships a faction sends out: Patrol, TradeRoutine, MiningRoutine, Recon or Plunder; with `--ship` always that one. `entity job <id> --remove` takes all of it back |
| `media [remove <path>]` | the pictures, sounds and films of the one `--project`, what names them, and take one out |
| `media film <id> <file.mp4>` | a film of the mod's own (`.mp4` or `.mkv`, H.264, sound AAC or none), to be named by game starts |

## Missions

Mission Director scripts as a course of steps ([MISSIONS.md](MISSIONS.md)). `--lang N` as for entities. `<script>`: a
virtual path, or a file name such as `gm_escort`.

| Command | |
| --- | --- |
| `script [--find <text>] [--mine]` | every script, whatever it is about (SCRIPTS.md): path, name, group; AI scripts too |
| `script <script> [--source]` | its cues (of an AI script: parameters, reactions, actions), each with its place; `--source`: as XML |
| `script <script> --check [--from <file>]` | what the game's schema says and how many names it holds; `--from`: of a file with an edited text of it |
| `script <script> --from <file> [--force]` | save an edited text: a patch of the one `--project`, or its own file; new problems refuse it unless `--force` |
| `script <script> set <place> <attribute>=<value> ...` | change attributes; an empty value takes the attribute away |
| `script <script> insert <place> [conditions/\|actions/\|cues/]<element> <attribute>=<value> ...` | put an element into the one at `<place>`; the part of a cue is made when it is not there |
| `script <script> remove\|duplicate\|up\|down\|rename <place> [<name>]` | the same for what is there |
| `script new <file> empty\|start\|repeat\|count\|event_... <name>=<value> ...` | a script of the project's own (`interval=`, `begin=`, `step=`; else the event's attributes) |
| `script new <file> order\|aiscript [--title <text>]` | an AI script of the project's own: an order with a name in the ship's menu, or a plain one |
| `script --references <kind>:<id>` | the scripts that name a ware, faction, ship, sector ..., with the cues and how often |
| `script --describe mdscript/cues/cue/actions/set_value` | what the schema offers there; for an AI script it begins with `aiscript` |
| `script --texts`, `script text <words>` | the project's own texts for scripts; add one |
| `script --check` | read-only sweep over every script (under a minute): read, checked, copied and renamed in memory |
| `mission [--find <text>]` | every script that offers or starts a mission: path, name, group, the missions in it; `*` changed, `+` brought by the project |
| `mission <script> [--all]` | its text variants, then each step with its values and their keys; `--all`: the inner workings too |
| `mission <script> <key>=<value> ...` | change them and write the patches of the one `--project`; a number without its unit, a text as readable text or as a `{page,id}` reference |
| `mission <script> insert <place> <block> <field>=<value> ...` | put a building block behind a step (`<place>` as `--all` prints it) or at the end of a cue (`<cue>:`); refused when the game's schema does not allow the result |
| `mission <script> remove\|duplicate\|up\|down <place>` | the same for a step that is there |
| `mission new <file> <field>=<value> ... step:<block> <field>=<value> ...` | a mission of the project's own, `md/<file>.xml`; `mission <script> delete` takes it away |
| `mission rewards [<key>=<value> ...]` | what mission offers pay: factors, base sums, each kind's share (`share:<script>` in percent); `--revert` |
| `mission --blocks` | the building blocks with their fields and the passage of the game each follows; what a new mission asks for |
| `mission --schema [--all]` | every script of the game against the schema files it ships |
| `mission <script> --revert` | the script (whole) and its variants' texts back to the game's |
| `mission --changes` | what the one `--project` changes in missions |
| `mission --check` | read-only sweep over every script (a minute or two): saving each value as it is changes nothing, changing them all changes those attributes and nothing else, a sample changed alone gives one op each, and steps put in, removed and moved leave what the schema allows; exit code 1 on a problem |

## Spoken lines

Each spoken line has, per language, its voice in four kinds (`voice-lNNN/<page>/{normal,comm,comm_npc,comm_broadcast}/<id>.ogg`)
and its lip sync (`.../lipsync/<id>.xpm`); the page is the voice (ANIMATIONS.md, "Webcam").

| Command | |
| --- | --- |
| `music [<id>]` | the sound library's pieces of music: number of recordings, how many are missing, description; `<id>`: weight, title and file of each recording |
| `voice [--lang N] [--find <text>]` | the voices: page, number of lines, whose (the page's title); `--find`: the lines that contain the text, as `l049/10201/1000001` |
| `voice <line> [--remove]` | the text, where its lip sync comes from and each curve; `--remove`: the one `--project`'s own lip sync for it, and the folders it leaves empty |
| `entity <kind> <id> --say <field>=<file> [--say-in 44,49]` | a recording (`.wav`, `.ogg`, up to a minute) for a name the ship's computer says (ships: `basename`; game starts: `ship_name`), for every spoken language or the named ones; `<field>=` without a file takes the mod's out (formats/text.md, "Spoken names") |
| `voice --check` | every lip sync file of the game made anew of its curves (`x4::lip_motion`) must move the face the same way, with the same tracks (about 13 s) |

## Map

| Command | |
| --- | --- |
| `map [--lang N]` | clusters with their grid position and their sectors: owner at the start, stations, sunlight, economy, security, resources ([MAP.md](MAP.md)) |
| `map --links` | gates, accelerators and superhighways: connection and sector names |
| `faction --templates` | factions a new one can be made after: sorts of factories, jobs, kinds of start stations |
| `event` | the diplomatic events and the relation each comes up in |
| `event new <id> --name N --like <event> [--description T]` | a diplomatic event of the `--project`'s own: comes up where the other does, with answers like its |
| `event answer <event> --name N [--description T]` | another answer to an event, three at most; prints its id |
| `world` | the planets that can be terraformed, and whether their looks change |
| `world new <id> --name N --cluster <macro> --part <part> --like <world> --goal <project> [--description T] [--people N] [--reward Cr]` | a world to terraform of the `--project`'s own |
| `faction new <id> --name N --prefix ABC --like <faction> --sectors <macro>,<macro> [--colour r,g,b] [--strength 0.25] [--stations <kind>@<macro>,...] [--description D]` | a faction of the `--project`'s own with ships, stations in these sectors (the first is its capital; `--stations`: which kind stands where, `defence` or a kind of the template), jobs and its own logic ([ENTITIES.md](ENTITIES.md), "A new faction") |
| `map new-cluster <name> <column> <row> <like>` | a cluster of the `--project`'s own on a free cell, with one sector and the sky of the cluster `<like>`; `map new-sector <cluster> <name>` adds a sector |
| `map sky <cluster> [<like>]` | the cluster whose sky it shows; with `<like>`: gives it the sky that one has in the game, or an own sky (`sky_own_...`); with itself a cluster of the game gets its own back |
| `map --systems` | the star systems: name, number, clusters |
| `map system <cluster> <with>` | the cluster joins the star system `<with>` is in, or starts one with it; `none`: it leaves its system; `original`: as it is without the mod ([MAP.md](MAP.md)) |
| `map gate <sector> <sector>`, `map no-gate <connection>` | join two sectors, take a connection out |
| `map way <sector> <sector>`, `map no-way <cluster> <id>` | a superhighway between two sectors of a cluster, both directions; or takes it out |
| `map ways <cluster>` | its superhighways with their ids and courses; `map ways-original <cluster>`: as they are without the mod |
| `map bend-way <cluster> <id> <"x,z[,y] x,z ..." or straight>` | its course through these points (km from the cluster's middle) |
| `map lead <sector> <gate:.. or highway:..> <sector>` | leads a gate, accelerator or superhighway to another sector; the own end stays |
| `map model <sector> gate:<zone/gate> <macro or auto>` | what this end looks like; `auto`: gate or accelerator as the star systems ask for |
| `map gates`, `map gate-look <id or all> <macro or auto>` | every gate of the map with its model; gives one or all of them another |
| `map turn <sector> gate:<zone/gate> <degrees, middle or original>` | where its front looks from above: 0 north, 90 east |
| `map highways [<sector or cluster>]` | highways with their signs, entrance and exit, and how many signs the game would put up |
| `map highway-look <highway or all> <sign, entry or exit> <macro or original>`, `... original` | other models for them |
| `map gate-original <connection> [to or model]` | a gate of the game as it is without the mod |
| `map region <sector> <region>`, `map own-region` / `no-region <cluster> <connection>` | resource regions: place one, give one place its own definition, take one out |
| `map template <cluster or sector>` | what would come along if it were used as a template |
| `map copy <cluster or sector> <name> <column> <row> [--like <cluster>] [--no-conditions] [--no-resources] [--stations] [--jobs]` | a new cluster after an existing one (docs/MAP.md) |
| `map fields [<sector>]` | the project's sectors whose resources have no asteroid or gas field (nothing can be mined there since 9.00); then what could not be read or checked and "6 sectors checked, 0 without a field"; exit code 1 when one has none, or none could be checked. With a sector: places what is missing |
| `map plan <sector>` | its fields, gates and stations from above, in km from the middle; `*`: the project's, `~`: moved by it, `-`: taken out by it |
| `map place <sector> <field or region> <east> <north> [<height>]` | moves a field, the game's too, or places one more of a kind (km); one taken out comes back to its old place |
| `map place <sector> gate:<zone/gate> or station:<id> <east> <north> [<height>]` | moves a gate or station as `map plan` names it; `gate:<sector>` builds a gate there, `station:+<id>` adds a station like that one |
| `map fill <sector> <field> <ware,ware,..> [km across]` | what a field holds, and nothing else, and its size |
| `map bend <sector> <field> <"x,z[,y] x,z ..." or round> [km thick]` | makes the field a belt along these points (km from the field's place), smooth between them; `round`: a round field again |
| `map unplace <sector> <field, gate:.. or station:..>`, `map place-anew <sector>` | takes it out; lets X4Kit place all fields again |
| `map remove <cluster or sector>` | take out what the project added, with its gates |
| `map uses <cluster>` | what hangs on a cluster: game starts, scripts, stations, jobs, gates |
| `map take-out <connection> [n]` | take a cluster of the game or of another mod off the map, by a patch of the project; `n`: which of that name, from 0 ([MAP.md](MAP.md)) |
| `map put-back <connection>` | the cluster again, with its gates and stations |

## Skies

What is seen around a cluster ([SKIES.md](SKIES.md)). All but `list` and `show` need `--project`.

| Command | |
| --- | --- |
| `sky list` | every sky and the clusters that show it, the project's own first |
| `sky show <sky or cluster>` | its parts and lights as JSON: the names the next commands use |
| `sky copy <sky or cluster> <id> [<title>]` | a sky of the project's own: `sky_own_<id>` |
| `sky edit <sky> <changes.json> [--dry-run]` | (`--dry-run`: shows what it would write) `{"title", "places": {part: {"at", "turn", "scale"}}, "removed": [part], "looks": {part: {"hue", "saturation", "brightness", "color"}}, "pictures": {part: file}, "lights": {name: {"color", "intensity", "at"}}, "no_stars"}`, each only if it changes; metres, turns as x y z w. A sky of the game is changed by patches, for all clusters that show it |
| `sky add <sky> <addition.json>` | `{"kind": "parts", "from": sky, "parts": [...]}`, or `"planet"`, `"picture"`, `"backdrop"`, `"model"` with `name`, `at`, `turn`, `radius` and the files `picture`, `glow`, `relief`, `model`; `atmosphere`: a colour |
| `sky remove <sky>` | delete an own one that no cluster shows; takes back what the project changed of one of the game |

## Reports

[REPORTS.md](REPORTS.md) says what the numbers mean.

| Command | What |
| --- | --- |
| `report` | the names of the reports |
| `report <name> [--mine] [--galaxy <macro>] [--lang N]` | `balance:ship`, `balance:weapon`, `balance:shield`, `balance:engine`, `economy`, `factions`, `universe`; `--mine`: only what the project adds or changes |
| `report gaps` | what the project's own things lack: texts, sellers, recipes, prices, pictures; what it removed and other things still name; entries written beside one of a DLC or mod it does not require |
| `report clashes` | clusters of mods that lie on top of another |
| `report snapshot -o <file>` | the values of this version of the game, without mods |
| `report versions <file> [<file>]` | what changed since that snapshot, and whether it touches the project |

## Macros

`index/macros.xml` and `index/components.xml` merged as the game sees them: macro/component name -> file
(formats/index.md). Each entry knows the extension that added it (`base` for the game itself).

| Command | |
| --- | --- |
| `macro <name> [--lang N]` | the index entry (pattern or exact, and its extension), the macro file and where it was read from, class, component and its file, readable name (`identification name`, else `basename`, in language N, default English 44), and the connections with the macro each holds; a macro the game finds beside other macros in another file says so |
| `macro --find <text>` | macro names (exact entries) containing `<text>`, case-insensitive: name, file, extension |
| `macro --check [--deep]` | per index: entries and patterns, entries whose file is missing (dangling), names given more than once and which one wins, counts per extension; `--deep` also parses each entry's file and lists those that lack the named macro/component (about 3 s) |

## Models

Geometry (`*.xmf`, formats/xmf.md) and character actors (`*.xac`, formats/xac.md). A `<path>` is a file on disk when
one exists there, else a virtual path (an extension's whole file at that path wins over the base). OBJ output is
right-handed, y up, counter-clockwise front faces: z is negated (the game and its actors are left-handed); texture v is flipped (`1 - v`). Beside `out.obj` goes
`out.mtl` with one `newmtl` per game material name with its textures. Without `--textures` they are comments with the game's
paths; `--textures <dir>` (for `mesh` and `model`) writes them there as PNG, names them by the usual keys (`map_Kd`, `norm`,
`map_Pr`, `map_Pm`, `map_Ke`) and puts the vertex tint into the OBJ (`v x y z r g b`), which carries most of a hull's colour.
Smoothness is written as roughness, normal maps with green upwards. A macro's tint wears the paint of the race that makes it
(its brightness and hue; not its pattern); dirt and detail textures are not baked in. OBJ cannot say that a colour is tint
times picture, that roughness is a number, or that a plume is light: `out.blender.py` beside it imports the OBJ into Blender
and sets that up (tried with Blender 5.3).
Exported files belong in a scratch folder, never in the game folder.

| Command | |
| --- | --- |
| `mesh <path> [--info] [-o out.obj] [--collision]` | one file. XMF: header, each buffer (index/vertex, zlib or plain, items x size, offset) with its vertex elements (D3D9 type, usage, offset), material index ranges, triangles and bounds (game space). XAC: metadata, chunk counts, materials with texture layers, meshes with their node, attribute layers and submeshes, bounds per mesh. `-o` writes OBJ + MTL (XAC: every mesh not marked collision; `--collision` adds those) |
| `mesh --check [text]` | every `.xmf` and `.xac` the game has (path containing `text`): parse, decompress and triangulate; counts, layouts seen (vertex elements + index width), header fields that are set, how material ranges cover the indices, notes and errors grouped, time. 0-byte entries (files deleted by a later catalog) are counted apart. Exit code 1 when a file fails. All 63 146 XMF + 602 XAC files: about 80 s |
| `model <macro\|component> [-o out.obj] [--lod N] [--collision] [--no-connected] [--loadout <id>\|none] [--equip <slot>=<macro>]... [--doors]` | a component (named, or through its macro) with every `<part>` of its `<connections>`: placed by the connection's `<offset>` and its `parent` chain, read from `<source geometry>/<part>-lod<N>.xmf` (the nearest lower LOD when N is missing; `<part ref="comp.part">` from that component's geometry). Lists each part (vertices, triangles, position, size, parent, ref, why it is left out); `-o` writes all parts into one OBJ + MTL, one OBJ object per part. `--collision`: the `-collision.xmf` meshes instead. For a macro, what is attached to it comes along: the macros in its `<connections>` (bridge, docks, launch tubes, recursively) and its equipment (engines, weapons, turrets, shields) from a loadout: the macro's own default, else its first in `libraries/loadouts.xml`; most ships have neither, as the game picks their equipment at run time, and then keep empty slots (formats/xmf.md, "Connected macros"). One line per attachment; OBJ objects are named `<slot>.<part>`. `--loadout <id>` picks another, `none` leaves equipment out; `--no-connected` exports the component alone. `--equip con_turret_l_01=turret_par_l_plasma_01_mk1_macro` (repeatable) puts that equipment into that slot over the loadout, `con_engine_01=` leaves it empty; an unknown name or a piece that does not fit is an error. Parts the game does not show as solids are marked `effect` (plumes, light cones; `n effect groups` when they share the part with hull) or `never drawn` (collision, triggers). `--doors`: what opens, by itself or by hand, how long it takes and its parts (MODELS.md) |
| `model --effect <name>` | the models an effect of `libraries/effects.xml` shows (muzzle flash, hit): from when, how long, how large |
| `model <macro> --folded` | turrets as they stand at rest, not as they fire |
| `model <ship> --moves` | what its parts do in the game: movement, seconds, way and turn at the end |
| `pad <macro> [line=..] [leave=..] [path=..] \| --reset` | where ships come to a landing pad, leave it and fly along, for all ships that have it: shown, or written to `--project`. `line` and `leave` have an entry "x y z" (metres, seen from the landing place) for each place with ";" between them, `path` one "x y z, x y z, ..." (seen from the pad) for each path; an empty entry is as the pad has it. One ship alone: its field `pads` (ENTITIES.md, "Landing pads") |
| `model --pads [--lang N]` | the landing pads ships have: macro, bays by size, how many ships have it, one of them, and whether there is nothing to see of it (ENTITIES.md, "Landing pads") |
| `model <station module> --snaps` | the points where other modules dock at it: name, place, turn, tags (MODELS.md, "Station plans") |
| `station <plan>` | what a station plan costs, makes, uses, houses and stores, and which of its modules run into each other |
| `station --overlaps [--share N]` | that last for all plans, from N percent of the smaller module on |
| `station --saved [<file>]` | the plans you drew in the game's own planner, or those in another file |
| `station --import <plan> --id <new id> --name <name> [<file>]` | one of them as a station plan of the open mod |
| `model <ship> --slots [--loadout <id>\|none] [--lang N]` | the ship's equipment slots (connection, size, kind, group, what the loadout puts there), those that take the same together, each with every engine, weapon, turret or shield macro that fits and its name; `*`: no ware sells it (formats/xmf.md, "Equipment slots") |

## Ships

Own models as ships (SHIPS.md), station modules, weapons, bridges, cockpits and rooms (MODELS.md); any model file through the scene layer (formats/models_in.md).

| Command | |
| --- | --- |
| `scene <model> [--allow-outside] [--clips] [--no-game]` | what X4Kit reads from a `.glb`, `.gltf`, `.fbx`, `.obj`, `.xmf` or a component's `.xml` (`--no-game`: without the game's materials): nodes, meshes, triangles, size in metres, materials with their pictures (found beside the model or missing), skins, animations (`--clips`), notes |
| `ship templates [--kind ship\|module\|weapon\|cockpit\|pad\|gatemodel]` | the game's ships (modules, weapons, turrets, gates and accelerators) an import can build on: size, ware, name; the latter two with their class first, a weapon with its projectile |
| `ship points <ware\|macro>` | its points: kind, connection, place in the component, its mirrored partner; a weapon's moving parts; of a dock, yard or interior each part with its fate and the room that has to stay free |
| `ship walk <ware\|macro> [--point x,y,z]...` | where people can walk on a dock or yard, as the game reckons it: areas that hang together, their size and what they lie on; `--point`: which area a place belongs to (MODELS.md, "Own floors") |
| `ship export <ware\|macro> -o out.glb` | its hull (visible own parts, LOD 0, base colour pictures) and an empty node per point named like the connection: a start for modellers; importing such empties places the points exactly. What stays of a dock, yard or interior lies below `x4kit_reference`, which an import leaves out |
| `ship import <model> --project <mod> --as <id> --like <ship, module or weapon ware, bridge, room or gate macro> [--kind cockpit\|pad\|gatemodel] [--bare\|--invisible [--size s\|m]] [--name N] [--description D] [--picture p.png] [--forward +z] [--up +y] [--scale F] [--no-fit] [--no-centre] [--point <connection>=x,y,z[,axis]]... [--piece <object>=<part>]... [--move-clip "<animation>=<when>[,reverse]"]... [--move "<object>=<when>[,turn=x/y/z][,shift=x/y/z][,seconds=n]"]... [--bullet <weapon\|projectile>] [--no-factions] [--part <name>=keep\|solid\|drop]... [--keep-cockpit] [--for <ship macro>]... [--max-texture N] [--allow-outside] [--reset-places] [--dry-run]` | the model as the hull of a copy of the template: ware `ship_own_<size>_<id>`, its own macro, component, meshes (4 LODs), collision, materials, textures and picture. `--dry-run` shows the fit, the points and the checks without writing. Again with the same id: replaced. What it becomes follows from `--like` (ware `module_own_...`, `weapon_own_...`, `turret_own_...`). `axis` (`+x` ... `-z`): the way a module's connection point looks; `--piece`: which moving part of a weapon or ship an object of the model is, for a dock or yard `floor` (to walk on) or `hull`; `--move-clip`, `--move`: a ship's own moving parts, by an animation of the file or by degrees and metres about the object's origin, when: `landing`, `always`, `travel`, `boost`, `script` (SHIPS.md); `--bullet`: another weapon's shots; `--no-factions`: only the player builds the module (MODELS.md); `--reset-places`: importing a ship again, its places for equipment are the template's once more, without those added on its page |
| `ship list` / `ship remove <id> [--kind module]` | the mod's imported ships, modules, weapons, cockpits, landing pads and gates; take one out with everything it brought (`--kind` when two kinds share the id) |
| `mesh --rewrite [text]` | every `.xmf` read and written again on all cores: byte for byte (formats/xmf.md, "Writing") |
| `mesh --rewrite-ani [text]` | the same for every `.ani` (formats/ani.md) |
| `mesh --check-shapes [text]` | each part's `.jcs` shapes built anew from its collision meshes and set against the game's (formats/jcs.md) |
| `mesh --check-frames [text]` | how the meshes' tangent frames lie against their texture coordinates (formats/xmf.md) |

## Characters

Actors out to glTF (`.glb`, read by Blender and other 3D programs) and your own models back in ([CHARACTERS.md](CHARACTERS.md)).

| Command | |
| --- | --- |
| `character <macro>` / `character --find <text>` | a character macro's class, component, race and the models of each slot (following its `ref`); macro names containing `<text>` |
| `character export <macro\|actor.xac> -o out.glb [--slot head] [--no-textures] [--lod N]` | one model with its whole skeleton, weights, materials and textures, in metres, facing +z; a macro's torso (else head) unless `--slot` names another |
| `character import <model.glb> --project <dir> --as <id> [options]` | the model on a game skeleton, written into the project: `assets/characters/<id>/<id>.xac`, textures as `.gz`, a material collection `<id>`, the macro `character_<id>_macro`; importing again under the same id replaces it. Lists which bone became which. Exit code 1 when bones matched nothing |
| `... --like <macro>` | whose skeleton, animations, race and gender the character gets (default `character_argon_male_cau_base_01_macro`) |
| `... --replace <macro>` (repeatable) | these characters look like it (their face and bone changes are taken out) |
| `... --group <name>` (repeatable) | the game may pick the new macro where it picks from this group of `libraries/charactergroups.xml`, e.g. `argon.marine.male` |
| `... --body-only` | the model is a torso: head, hair and props stay the game's |
| `... --bone <theirs>=<game's>` (repeatable), `--rigid <game bone>` | match a bone by hand; which bone carries a mesh without weights |
| `... --skeleton <macro\|actor.xac>`, `--no-fit`, `--two-sided`, `--max-texture N`, `--dry-run` | another actor's skeleton; do not move the model into the game's pose; keep materials two-sided; largest texture side (default 2048); only report |
| `... --title <name>`, `--named` | how you call it; `--named`: players see that name, else everyone gets a random one |
| `... --game-head` / `--no-lods` | leave out the model's head, the game's takes its place (with `--body-only`) / one level of detail |
| `character <macro> --parts` | what it wears, and every part that fits by the evidence of the game's own NPCs |
| `character set <macro> <slot>=<model>[,<model>...] ... --project <dir>` / `character reset <macro>` | other parts for an NPC of the game (several: the game picks one; `<slot>=`: nothing) / its own again |
| `character duplicate <macro> --as <id> [<slot>=<model>...] [--group <name>] --project <dir>` | a variant beside it |
| `character remove <id> --project <dir>` | take an imported character out again: files, patches, its name's text |
| `character --check [text]` | read and write every actor of the game: must come out byte for byte; counts of what they contain |
| `character --roundtrip [text]` | every actor to glTF and back onto its skeleton, compared triangle by triangle (about 40 s) |
| `character <a> <b> --compare` | are two actors the same model, whatever the order of vertices and triangles |

## Animations

Motions of the game's characters (`.xsm` bones, `.xpm` faces and lip sync) and one's own ([ANIMATIONS.md](ANIMATIONS.md),
[formats/xsm.md](formats/xsm.md)). An `<animation>` is a file on disk, a virtual path, a file name
(`anim_a_walking_ar_01`) or a name a component gives it (`walking01`, for the kind of character of `--like`).

| Command | |
| --- | --- |
| `motion <ship>`, `motion <ship> <movement>[/<part>] there= back= [x= y= z= turn="x y z"]` | the movements of a ship's parts: seconds there and back, way and turn; change them in the one `--project` (SHIPS.md) |
| `motion --check` | every model's movements read and written: unchanged rows leave the file byte for byte, changed ones come back as typed |
| `motion list [--find <text>] [--like <macro>]` | every animation some character uses, tab-separated: what for (walk, stand, sit, change, talk, gesture, work, face, other), file, names, sequences that ask for it (`type/behavior`), how many kinds of character have it |
| `motion show <animation> [--like <macro>]` | length, frame rate, which bones and face shapes move, travel over the floor, who uses it under which name |
| `motion export <animation>... -o out.glb [--like <macro>] [--slot <slot>] [--no-textures]` | the NPC (each slot's first model, one skeleton) with the motions laid over each other, as a glTF animation with face shape weights |
| `motion import <file.glb> --project <dir> --as <id> [--like <macro>] [--replace <animation>]... [--name <for scripts> [--gesture]] [--clip N] [--face] [--from S] [--to S] [--speed 1.0] [--loop S] [--way keep\|stay\|game] [--bone <theirs>=<game's>]... [--title T]` | an animation of any rig onto the skeleton of `--like` (default a male Argon) and into the mod; prints which bone is which, size, how far planted feet slide, travel, notes. `--dry-run` writes nothing, `-o look.glb` writes the NPC with the result. `--way` defaults to `game` when replacing a whole-body animation |
| `motion remove <id> --project <dir>` | take it out: file, patch, notes |
| `motion check [text]` | read and write every motion (all versions of a path): byte for byte, facts about chunk versions, lengths, keys; exit code 1 on a difference |
| `motion check --roundtrip [text]` | every used motion out to glTF and back onto a skeleton of its kind of character: largest differences |

## Interface

The game's colours, pictures and the project's own menus ([formats/ui.md](formats/ui.md)). The palette and its places are
the entity kinds `colour` and `uiplace`.

| Command | What |
| --- | --- |
| `ui colour <place> #rrggbb[aa] [--glow G]` | a colour of its own for one place, e.g. `crosshair_crosshair` |
| `ui pictures [--find <text>]` | the interface's pictures: name, size, file; `*` replaced, `+` added by the project |
| `ui picture <name> <file> [--like <picture>]` / `--reset` | an own picture there (a new name adds one, in the size of `--like`), or the game's again |
| `ui music <music_id> <file.ogg\|wav> [--name <text>]` / `--reset` | own music for clusters and sectors, or it goes again |
| `ui menus`, `ui menu <id> [--from <file.json> \| --remove]` | the project's own menus; one as JSON, written from JSON, or removed |
| `ui panels`, `ui panel <id> [--from <file.json> \| --remove]` | the project's own panels on the screen; one as JSON, written from JSON, or removed |
| `ui values` | what a panel's texts and bars can show |
| `ui hud [--from <file.json>]` | the HUD's displays with their places, and how far the project moved them; `--from`: `{"parts": [{"id": "radar", "x": 100, "y": 0, "scale": 1}]}`, an empty list puts them back |
| `ui pages` | the pages of the game a button can open |

## Pictures

Textures are DDS files, mostly gzipped (`.gz`); icon names go through `libraries/icons.xml` (formats/texture.md). PNGs
belong in a scratch folder, never in the game folder or the repo.

| Command | |
| --- | --- |
| `icon <name> [-o out.png] [--size N]` | an icon name as game data writes it (`ware_hullparts`, `ship_s_fighter_01`, `faction_argon`, `ship_<macro>`): its texture file and the icons.xml entry; `-o` writes a PNG, `--size` scales it down to at most N pixels a side. A name without a picture prints what the game's menus show instead; exit code 1 |
| `icon --check` | every icon name (patterns as the files they cover): how many have a file and decode; lists the others. Exit code 1 when a file fails to decode |
| `texture <path> [-o out.png] [--mip N] [--layer N]` | one texture: a file on disk, or a virtual path with any extension (`.tga` as materials write it finds the `.gz`): size, format, mip levels, cube/volume/array; `-o` writes one picture (`--layer`: cube face, array element or volume slice) |
| `texture --patterns` | the pictures a paint can lay over a hull, as `paintmods.xml` names them |
| `texture --check [text]` | every `.gz` and `.dds` whose path contains `text`: unpack it whole (checksum), decode the mip nearest 256 pixels and the last picture in the file; formats counted, failures listed |

## AI programs

`mcp [--alone] [--data <folder>]` speaks the Model Context Protocol over stdin and stdout; `mcp --tools` lists its tools.
Everything about it: [MCP.md](MCP.md).

## XML patches

| Command | |
| --- | --- |
| `patch <base> <diff> [-o file]` | apply a patch, report per op on stderr |
| `diff <original> <modified> [-o file] [--short] [--replace-threshold N]` | generate the patch |

`<base>` and `<original>` may be `game:<path>`: the merged game file with the active extensions (use `--ext` to leave
your own mod out while authoring it).

## Projects

| Command | |
| --- | --- |
| `new <dir> --id <id> [--name N] [--author A] [--description D]` | write a project's content.xml |
| `author <dir> <path> <edited.xml> [--short]` | write the project's patch for `<path>` against the game without the project |
| `check <dir>` | apply the project on top of the game and the active extensions, report per file and every overlap with another extension |
| `unpack <packed> <dir>` | the source form of a packed extension: every file of its `ext_` catalogs at its path, `subst_` files under `subst/`, loose files as they are; a later catalog wins as in the game. `pack` builds it again |
| `pack <dir> <out> [--zip] [--for 8.00\|9.00]` | build `<out>/<id>/`: content.xml, ext_01 and subst_01 catalogs, loose UI files; `--zip`: one ZIP file of it to hand on; `--for`: collision shapes as that X4 reads them (formats/jcs.md) |
| `shapes <dir> [--for 8.00\|9.00]` | for which X4 the collision shapes of a mod are, a project or an installed mod with catalogs, and the names of those for 8.00; for a folder of mods (the game's `extensions`) of each. One that no part of the mod's components that can be hit asks for is marked: the game never opens it (parts tagged `nocollision` or with a `ref` ask for none, a part's `wreck` does). `--for` writes a project's anew for that one; a packed mod is unpacked first |
| `copy <dir> --to <folder>` | the whole mod into `<folder>/<its folder's name>`, to work on there while the first stays as it is |
| `install <built> --to <folder>` | copy a pack output into an extensions folder; replaces only a folder X4Kit installed |
| `uninstall <id> --from <folder>` | remove an extension X4Kit installed there (pack's marker), nothing else |

Exit codes: 0 ok, 1 errors in the data (patch errors, verify problems), 2 bad command line.
