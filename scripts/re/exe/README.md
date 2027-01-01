# Reading X4.exe

How the rules marked **code** in docs/formats/ were found (X4.exe 9.00, read only, never run or changed). Needs `pip install
pefile capstone numpy` and `X4EXE=<a copy of X4.exe>`; addresses are RVAs of that build and move with every update.

- `python xe.py s '<regex>'`: strings and the functions that use them. Start here: the log messages name what happens.
- `python xe.py n <rva>`: a function's calls and strings in order; `d <rva>`: its disassembly; `x <rva>`: who refers to it.
- `python ids.py name|read|field ...`: readers compare numbers instead of XML names; this finds the functions that read an attribute and
  writes the names into a disassembly. Its names are right for **macros** only: the ware library and the library of equipment
  and paint mods (`equipmentmod`, `paintmod`) have name tables of their own, so a name it shows in their readers is wrong.
- `DecompileAll.java`: all of it as C, with Ghidra 12 (JDK 21): `analyzeHeadless <folder> x4 -import <copy of X4.exe> -scriptPath scripts/re/exe
  -postScript DecompileAll.java <out>`; one file per 64 KB of code. 67,896 functions of 9.00, 11 failed; half an hour on 16 cores.
  What comes out is Egosoft's: it stays on your disk, never in the repo.
- `list_order.py`: the order FindFirstFile gives on this disk (NTFS: upper-case names, `_` after the letters).

| What (9.00) | Function | Found by |
| --- | --- | --- |
| extensions: list, phases, passes, errors | `1243c10` | "extensions\" |
| catalogs of the extensions | `1246400`, import `14d4a00` | "subst_", "[CatalogList::ImportCatalogs]" |
| opening a file | `14ce190` | "prefersinglefiles" |
| merging a file with its patches | `123b6e0` | "Root node name", "Invalid pos attribute" |
| the files of the extensions for a path | `1247b90` | called by the loaders |
| id and folder of an extension | `1245020` | "Invalid extension ID" |
| texts: a page, an entry, comments and escapes | `125b680`, `125ac90`, `1263450` | "ConvertTextDBString" |
| projectile: reader, damage a second, time to overheat | `d4a470`, `81f910`, `81f610` | `ids.py name chargetime` |
| speeds of a ship | `6dcf30`, `6db080` | "GetDefensibleSpeeds" |
| curve: a value, the largest over a range | `14e02f0`, `14e03b0` | called with `steeringcurve` |
| `decelerationcurve`, `strafecurve`: a value, in steps | `6a0470`, `6a0510` | lists at `+0x928`, `+0x958` |
| ship macro: jerk, curve, limits | `6e7ae0` | `ids.py name jerk` |
| a speed's place on the curves, stopping distance | `6daeb0`, `6de790` | use the curves |
| what a ship can do now (engines, mods, curves) | `6dc730`, `6db320`, `6dbb60` | callers of the ship macro |
| model file: reader, what is drawn from it | `fa5bb0`, `1033cb0` | the magic `XUMF` |
| part animations: file, keys, a value at a time, the three angles | `1161ef0`, `11616f0`, `115fee0`, `1160da0` | "AnimationFile::Init()" |
| macro by name, its file | `a2f1f0` | "Cannot find XML file component macro" |
| text with its references | `125e840`, `125da80` | "Aborting recursive text lookup" |
| catalog and its signature | `14d3fe0` | "without a corresponding signature catalog" |
| jerk set in use, its sum | `e960d0`, `1192460` | fields of the flight controller at `+0x340` |
| collision shapes of a part | `f51480` | "Missing collision hull shape file" |
| index: import, lookup; macros of a file | `92ad40`, `92a7b0`, `a2f1f0` | "Index::Import()", "Cannot find XML file component macro" |
| component by name, its file | `88d590` | the same way as macros |
| extensions by folder name: catalogs, patches | `1246400`, `1247b90`, `14ce90` | "extensions\" |
| Workshop: worker, unpacking and renaming | `14ab40`, `14ce90`, `1246b70` | "WorkshopSync Worker", "ws_%llu" |
| savegame: extensions it needs, components it reads | `9ee8c0`, `8e2fe0` | "Savegame requires extension", "Skipping component(s)" |
| loadout: generator, its callers | `5060d0`; `501cb0`, `5019c0`, `50aa80` | |
| loadout: levels of a ship, defaults | `4c5c80`, `62fe90` | `<loadout>` of `parameters.xml` |
| loadout: is it equipment, may the faction, can the yard, does it fit | `8ee6d0`, `9dd3e0`, `435600`, `11fb30` | called by the generator |
| loadout: `<use>` rows, choice, mirrored slots | `8f9490`, `500e70`, `501410`, `59bc40` | called by the generator |
| LOD: rules, rule of an object, size of a part | `f8bec0`, `750090`, `fb3960`, `f8bb70`, `faa5c0` | `<lodrules>` |
| geometry of a part: another LOD in place of one | `f52160` | table at `2c57a40` |
| mesh without a file | `1032f10`, `104c420` | "could not find a valid meshsource for mesh" |
| material: textures and twins, unknown name, unknown shader | `f57db0`, `f57b00`, `f57c10` | "using dummy for this layer", "-small" |
| material: are its textures loaded, binding | `101a4b0`, `f5b110`, `faca40` | |
| texture: file types, mip left out by quality, streaming | `10059b0`, `1030c90`, `104ead0`, `104d580` | "Texture load error" |
| icon: is it valid, its material | `1b2ea0`, `f56bf0`; `f56b50`, `f5a230`, `f5a770` | "IsIconValid" |
| part animations: kind 7; key and connection's offset | `11603a0`, `115eef0`; `74c890`, `746910` | called with `1160da0` |
| part animations: state it begins in; triggers and what follows | `1169300`; `1169de0`, `1169ef0`, `880e00` | `animation_sequences.xml` |
| `trigger_animation`; `activate_landinggears` of a script | `bcff20`; `bcf810` | |
| landing gear: out, in; on entering a volume, while docked | `7dd930`, `7dd9c0`; `7ce5b0`, `7dc300`, `7dd870` | "uselandinggear" |
| thrust as the time of an animation | `6d8040` | `scaling_range` |
| crew experience: one person, everyone aboard | `5644c0`, `45a470` | chance = base * falloff^points * the script's factor; only below min(limit, 15); below 0 a point is lost |
| manoeuvre in combat: draw, caller; combined skill | `10bda00`, `10abac0`; `55c260` | among those with minskill <= skill (0-100) by weight `chance`; none: a built-in one |
| key bindings | `12508e0`, `14ca90` | the player's saved file first, `inputmap.xml` when there is none or for what is newer |
| scenes: loader of the folder | `10f0f40` | every file of `cutscenes`, kept by its `director/@key`; without a key it is dropped |
| films: file name, open | `1213180`, `1213c60` | name + `.mkv`; `avformat_open_input` without a format: the content says which |
| `<offset>`: reader, quaternion, position | `4846b0`, `49db30`, `49d880` | |
| `<part>`: own offset and pivot, rest matrix | `8806d0`, `889dd0` | |
| engine macro: boost and travel | `54ffd0` | `startthrust` |
| travel drive: start, factor; boost: start, factor | `54da10`, `54e230`; `54cfb0`, `54e450` | engine `+0x330`, `+0x2f8` |
| travel acceleration of the encyclopedia | `50c390` | |
| Protected UI Mode: `require`, script state; replaced files | `af73c0`, `af7e90`; `af6880` | `uisafemode` |
| Protected UI Mode switched; extensions the warning names | `2d5c00`; `23d340` | "GetModifiedBasegameUIFilesExtensions" |
| colours at the start; `reloadui` | `1223e50`, `12361a0`; `ab1d60` | `libraries/colors` |
| script state of a scene, of `menus` | `b1cb30`, `b14cd0` | "GetPlayerSpeed" |
| game start: new game, `player/property` read and made, bay for the ship | `abbab0`, `a06280`, `ab9930`, `4141c0` | "Unable to find dockingbay" |
| mission script: script, cue, its actions and delays | `11200c0`, `1110290`, `1115eb0` | "Duplicate actions node without preceding delay" |
| posts of a ship: made from its connections, script of the defence officer | `464780`, `448a60`; `11a54e0`, `7cf0d0` | "fight.attack.object.medium" |
| character: attributes of `<animation>` | `3758d0` | |
| character: sequence, tentacles, lip sync | `37b7d0`, `380ef0`, `37c760` | |
| character: made, skin, models attached | `12a1190`, `12a41e0`, `12a07d0` | |
| character: bones of attached models | `1594fb0`, `15c17a0`, `15c19c0` | |
| character: `<bonemods>`, bone position, `<facemods>` | `12a4790`, `12a4870`, `12a4960` | "SetBonePos" |
| character: drawing, pose by distance, walking | `382b90`, `129fae0`, `6c2cf0` | "U::BodyClass::QueueRenderObjects" |
| EMotionFX: start of a motion, layers | `12a4c20`, `15c0d70`, `15c0ec0`, `15c0f90` | |
| EMotionFX: a bone with retargeting, without a track | `15b9040`, `15c1270` | |
| EMotionFX: root motion, its root | `15cc8a0`, `15c5230`; `12a0c40`, `159a670` | `reposition` |
| EMotionFX: face shapes, reader of `.xpm` | `15cc190`, `1590010` | |
| AI script: files, reading, orders, reactions | `1068030`, `12483a0`; `10689d0`, `1071e00`; `1070fe0`; `1070c70`, `1071700`, `106d370` | "Skipping AI script" |
| AI script: which actions stand where, attention | `1074710`, `b61ec0`; `1074970`, `b5a050` | "non-existing label" |
| AI script in a saved game: written, read, patches | `b5a8b0`, `b5a180`; `1066cc0`, `1069120`, `106b0d0` | "Invalid blocking action index" |
| AI script: what `refreshai` compares | `1074050`, `106c790` | "aicompat" |
| travel and boost: speed limit, acceleration, taken by the motion | `6d9b90`, `6d9b40`, `6d9be0`, `6d9c80`; `6d8bc0`, `6d8c20`; `7d5e10` | called from `6dc730` |
| throttle as a mode | `ea77f0`, `d8c770` | |
| loadout: drones, deployables, countermeasures, missiles | `503570`, `503000`; `5045a0`; `5060d0`; `504a90` | `loadoutrules.xml` |
| HUD scenes: `.bgf`, `.bsg` | `13a5070`; `13a9a40`, `13bb7c0`, `13bba60` | "AnarkBGF" |
| sound of a spoken line | `561450`, `14e9030`, `128c9c0`, `14ee710` | "voice-l" |
| character: blending; walking speed; agent of the crowd | `15c54d0`, `15c5660`; `6be560`; `55e1c0`, `1086af0` | |
| crew in a saved game | `448be0`, `6c8ff0`, `7b7dc0`; written `6c9230` | |
| EMotionFX: nodes of an actor, a new actor instance | `15a9470`, `1593ab0` | level masks |
| lip sync: name of a line's file | `14ee710`, `125cc70` | "lipsync" |
| movements of a ship: event names, constructor, posting, received by parts | `22b8620`; `9a1950`, `99a510`, `116a4a0` | "activate_landinggears" |
| cockpit open, closed; landing gear out, in | `540650`, `7dd550`, `7d0fe0`; `7dd930`, `7dd9c0`, `5424e0` | |
| docking hatch open, closed; turret hatch | `53d0d0`, `53d160`, `53d650`, `53dbb0`, `53e410`; `4cfa70`, `4cfbf0` | |
| combat out of sight: `<lowattentioncombat>` read, defaults, damage (`capshipfactor` multiplies, L and XL only) | `625210`, `6357f0`, `4f44f0` | table of attribute names |
| effect by name | `f4e3b0` | "EffectLibrary::GetDefinition()" |
| substitutes of an extension; length of an animation | `1246400`; `1161a20` | "subst_" |
