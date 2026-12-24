# X4Kit for AI programs (MCP)

## Status

Built and tried with `scripts/mcp_try.py`: every reading tool, and a mod made, changed, checked and taken back, both alone
and in an open X4Kit window. As everywhere: what a change does in the running game, no tool can tell.

## Setting it up

`x4kit-cli mcp` is a Model Context Protocol server over stdin and stdout (versions 2024-11-05 to 2025-11-25). X4Kit's
settings show the command with the right path ("AI programs"):

```
claude mcp add x4kit -- "C:\X4Kit\x4kit-cli.exe" mcp
```

```json
{ "mcpServers": { "x4kit": { "command": "C:\\X4Kit\\x4kit-cli.exe", "args": ["mcp"] } } }
```

| Option | |
| --- | --- |
| `--alone` | never works in an open window |
| `--project <dir>` | works alone with this mod open |
| `--data <folder>` | the settings folder, as `X4Kit.exe --data`: also which window it finds |
| `--tools` | lists the tools and ends |

## In the window or alone

The first call decides, and it stays so: with X4Kit open, everything happens in its window. The user sees each change at
once ("AI at work" in the status bar), it is the mod they have open, and `editor_open` / `editor_look` show pages and give
a picture. Otherwise the server reads the game itself; `mod_open` names the mod. `x4_connect` changes over. When the window
closes, the next call says so instead of silently going on elsewhere.

- The window can be closed to them: settings, "AI programs may work in this window".
- A mod is not opened, made or closed in the window while the user has unsaved changes there.
- Alone, X4Kit's own settings are not written.
- The way into the window is a named pipe of this Windows user and settings folder (`host/editor_pipe.*`): no network, no
  other user, no remote client.
- File and folder dialogs, the camera and the settings are not callable. Nothing writes into the game except
  `project.install` through `x4_call`, which the server's instructions reserve for the user's explicit wish.

## Tools

`x4kit-cli mcp --tools` prints them. By area: the mod (`mod_*`), entities (`find`, `entity_*`), missions (`mission_*`),
scripts (`script_*`, `used_in_scripts`), own 3D models (`model_*`), texts and files (`text_search`, `file_*`), pictures
(`game_picture`), the window (`editor_*`). For all else `x4_methods` lists every request of the editor (map, NPCs,
animations, voices, interface ...); `x4_query` runs the reading ones, `x4_call` any.

- **Values are short.** `{"price_average": 250}` stands for the page's `{"price_average": {"text": "250"}}`, a list is an
  array of `{column: value}` and replaces the whole list, `null` empties a field. A `{page,id}` name comes back with both the
  reference and its words.
- **Lists come in parts**: `find`, `from`, `limit` (100); `next` says where to go on. An answer ends at 80 000 characters,
  data such as base64 is left out; `x4_call` with `save_to` writes the whole into a new `.json` file.
- **`file_write` and `script_write` replace a passage** that must occur exactly once. X4Kit still writes the difference as a
  patch. `file_write` on a path nobody has makes a new file of the mod. A script with new problems is refused with the list of them;
  for an AI script `saved_games` says what an edit means for games that are running (SCRIPTS.md).
- **`preview`** on the saving tools shows the patch without writing it.

## Extending it

A new request of the backend goes into `host/mcp_methods.cpp`; `frontend/src/mcp.test.ts` fails until it stands there or in
the list of those left out. It then works through `x4_query` / `x4_call`. A tool of its own (`host/mcp.cpp`) is worth its
place only where the plain request is clumsy or used all the time: every client carries the whole list in its context.
