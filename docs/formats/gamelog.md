# Game log and user folder

## Status

- Log format: **offline**, from one real log (game 8.00 build 590967, 2026-12-20, 28 828 lines, `-debug`-less default
  run as far as known).
- What diff-patch and script errors look like: **in game** (9.00, read from a real `uidata.xml`; "Errors about a mod" below).
- Starting the game for a test (`-debug scripts -logfile`): **open**, X4Kit's button has not started the real game yet.
- Player's enable state (user `content.xml`): **offline** (read; the game's use of it is the documented behaviour of
  the extension menu, not observed by X4Kit).

## User folder

`Documents\Egosoft\X4\<id>\` (Documents as Windows resolves it, OneDrive redirection included; `<id>` numeric, one per
account) holds `config.xml`, `uidata.xml`, `content.xml`, saves, and `debuglog.txt`. X4Kit picks the `<id>` folder
whose session files changed last (`x4::find_user_folder`, CLI `--user` / `--no-user`).

`content.xml` there is the player's choice in the extension menu:

```xml
<content sync="false">
  <extension id="ws_1700645587" enabled="false"></extension>      <!-- ws_<n>: Steam Workshop item -->
  <extension id="MeJ_Disable_Encounters" personal="true" enabled="false"></extension>
  <extension id="SW Interworlds" enabled="true"></extension>
</content>
```

An entry overrides the extension's own `enabled`; extensions without an entry keep it. X4Kit applies this under the
default selection. `Documents\Egosoft\X4\extensions\` (user extensions) is scanned when it exists. `ws_<n>` entries
are Steam Workshop items. The game syncs them into `<game>\extensions\<author's folder>` with content.xml id
`ws_<n>`, and adds an entry (`enabled="true"`) here for each new subscription; seen 2026-12-21. These entries switch
them like any other ([extensions.md](extensions.md), "Steam Workshop"). An entry for an item that is not installed
changes nothing (the six old ones on the dev machine). The root `sync` attribute is the extension menu's global
"Steam Workshop Downloads" option: with `sync="false"` the game downloads nothing.

## debuglog.txt

```
Logfile started, time Sun Dec 20 22:36:53 2026
[Network] 0.00 Connecting to auto patcher server...
[General] 0.00 ======================================
[=ERROR=] 0.00 LibraryLoadout():
Loadout 'player_1742159819' requires extension 'SW Interworlds' version 85 or greater in the game folder but no version is available.
[General] 0.00 ======================================
[Init   ] 0.00 Entering startmenu in 8.00 (590967)
[=ERROR=] 12.5 [SCharacterInstance::Init] Could not get Ptr to model `assets/characters/stormtrooper/bodies/stormtrooper_body`!
```

- One entry per `[Category] <game seconds> <text>`; the category is padded to 7 characters (`[Init   ]`). Seen:
  `General`, `=ERROR=`, `Economy_Verbose`, `Scripts`, `Network`, `Init`, `FileIO`.
- Multi-line messages: the lines after an entry that do not start with `[` continue it; errors are framed by
  `[General] ... ======` separator lines (not entries).
- Loose files of an unsigned extension log `Failed to verify the file signature ... (error: 14)` once per file and one
  `Could not find signature file` error; harmless for mods.
- Model errors name the model **without** its `extensions/<id>/` prefix although the macro references it with the
  prefix (the stormtrooper mod's `ref="extensions/stormtrooper_npcs/assets/.../stormtrooper_body"` logs as
  `assets/characters/stormtrooper/bodies/stormtrooper_body`); DLC macros use the same prefixed form
  (`extensions/ego_dlc_terran/assets/characters/...`), so the form is right.

## Errors about a mod

Without a log file 9.00 still keeps its last errors in the user folder's `uidata.xml`, table `__CORE_DEBUGLOG_LOG`: entries with
`["message"]="Error: ..."` and `["timestamp"]=<unix seconds>`. Seen there:

```
No matching node for path '<sel>' in patch file 'extensions\<folder>\libraries\wares'. Skipping node.
Multiple matching nodes for path '<sel>' in patch file '...'
Error in MD cue md.<Script>.<Cue><inst:5f>: <text>
Error in AI script <script> on entity 0x...: <text>
Could not get Ptr to model `<path>`!
```

Patch files are named with backslashes and without `.xml`. `x4::log_findings` (core/src/gametest.cpp) sorts these to a mod by its
folder, its scripts' names and its files, and groups those that repeat; missing-signature errors are left out.

## Testing a mod

"Test in the game" (host `test.*`, docs/EDITOR.md) and `x4kit-cli start`: X4 is started with
`-debug scripts -logfile x4kit_test.txt -skipintro`, Steam's copy through `steam.exe -applaunch 392160` (the exe alone would hand
over to Steam and lose the arguments). The result is read from that file in the user folder when it is newer than the start,
else from the list in `uidata.xml`.

## The stormtrooper case (2026-12-20)

The log has 9303 `Could not get Ptr to model` errors for the stormtrooper body and no diff error. But every file of
`stormtrooper_npcs` was rewritten at 22:51, after the log's last write (22:43): the log shows an earlier build of the
mod, and neither the model errors nor the absence of diff errors say anything about the current files. `x4kit-cli log`
flags such logs as STALE. The model file exists now with a valid XAC header (`XAC ` version 1, written by
X4CharacterConverter); whether the game loads it needs a new run.
