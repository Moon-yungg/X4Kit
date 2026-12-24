# Scripts

## Status

**Working offline** (2026-12-22); **nothing of it was tried in the running game.**

| What | How it was checked |
| --- | --- |
| Reading every Mission Director script as steps, marking and naming what it refers to | `script --check`: 316 scripts, 322 313 elements, 45 841 names; `md/story_paranid.xml` (1165 steps) opens in 0.5 s in the editor |
| Changing elements (set, insert, remove, move, duplicate, rename) | unit tests; `script --check` copies and renames a step in 311 scripts, no new problem; in the editor |
| Saving: a patch for the game's scripts, a whole file for the mod's | unit tests, CLI, editor (closed and opened again) |
| New scripts from the starting points | **schema-checked only**: built like passages of the game's own scripts. Whether they run as meant is open until somebody plays one |
| Who names a thing | unit tests; all 492 scripts (176 of them AI scripts) in 0.17 to 0.28 s with the files in the disk cache |

The schema (`libraries/md.xsd`, `common.xsd`) knows form, not meaning: a script without problems can still do nothing. 30
problems stand in the game's own scripts and in installed mods; X4Kit shows them as known and never holds them against an
edit.

## The area

"Scripts" lists all `md/*.xml`, not only missions: one's own first, then by topic or by the extension that brings them.
AI scripts (`aiscripts/*.xml`) are in the same list and edited the same way; what is different about them stands under "AI scripts".

A script has two views of one unsaved text:

- **Steps**: the cues as a tree, beside each what sets it going; for one cue its lines (conditions, actions, nested
  blocks). A line opens into a form of its attributes, made from the schema: names, help, choices. The help is Egosoft's
  own and English; the most used elements have a name in the editor's language. "Add" offers what the schema allows at that
  place, the most used first. What the schema refuses is not done. An attribute the game computes takes any expression;
  what the schema or the game's own scripts say about it only adds a quicker way to write one
  (`frontend/src/scripts/inputs.ts`): yes or no, a list of choices with "Something else" for an expression, or a thing by its name.
  Where the schema has a list (`flags="ammo units drones"`: words with a space between them, no brackets), its words are checked
  one by one below the text; a word the schema does not know that a script
  has already stays when others change; a new one goes in as source only, like everything the schema refuses.
- **Source**: the text in the code editor; suggestions from the schema, problems underlined, names marked. `Ctrl`+click on a
  name opens it. A text with new problems is saved only after a question; a broken one never.

`do_if`, `do_elseif` and `do_else` move and are copied together. A copied step gets new names, inside itself as well, and
what it says about itself follows. A renamed step takes every mention in the same script along; mentions in **other**
scripts are not changed, so only steps of one's own scripts can be renamed in the editor.

An event about an object needs `object` or `group`. The schema says so only in its help; the editor asks for it.

## AI scripts

What a ship or a person does is an AI script: an **order** the player or a job gives, or a plain script that others call.
Its steps view has its own sections: what it is called with (parameters), what it reacts to (reactions), what it does at which
attention, what it shares with other scripts (library), and what runs once at the start or for old saved games. The schema is
`libraries/aiscripts.xsd`. Names of scripts, orders and shared reactions, conditions and actions are linked, checked, and offered as choices.

Read in X4.exe 9.00 (**code**, not watched running):

- Only the `name` in the file counts (`10689d0`). Of two scripts with one name the later is skipped, the game's own wins over a mod's; of
  two orders with one `id` the later is refused (`1070fe0`). So X4Kit names its own `x4k.<mod>.<file>` and `order.<mod>.<file>`.
- A broken action is left out with a line in the log; what stands around it runs (`b5b250`, `b61ec0`).
- `shoot_at` needs a block for the attention `visible` or higher; labels stand directly in `<actions>`, and every attention block needs the same ones,
  or a ship that comes into sight loses its place (`1074970`, `b5a050`).
- Of the reactions that apply, the script with the highest `priority` above the running one's wins; the default is 0, so one without it never
  runs (`106d370`). At most 32 reactions. One without conditions is logged.
- An order is seen by the player when its category is not `internal`; one used as a default behaviour needs `infinite="true"`.

### Saved games

A saved game keeps of a running script: name, version, the last label, and **how many actions that take time** it had behind it
(`b5a8b0`). When it is loaded, the count runs over those actions again (`b5a180`). So:

- X4Kit puts `sinceversion` on every new action that takes time and raises the script's `version` by one, once until the mod is saved.
- A new parameter of an order with a value gets a `<patch>` with that value for orders given before.
- Removing or moving such an action cannot be made safe: X4Kit does it, and a banner says that ships which are at it just then go on at
  another step. New reactions go to the end, as a save names the running one by its place (`1063870`).
- `<init>` runs only at a fresh start. What a running script needs from now on belongs into a `<patch>`.

`script --check` finds 28 problems in the game's own AI and mission scripts, which are shown as known.

## New scripts

A mission script is written as `md/<file>.xml` of the mod; the script's name is `X4K_<mod>_<file>`, so that two mods do not collide.

| Start | What is written |
| --- | --- |
| Empty | one cue without anything |
| When the game starts | a cue on `md.Setup.Start`, which `md/setup.xml` signals in a new game and when a save is loaded; the cue runs once, so an old save gets it once |
| When something happens | a cue with the chosen event and `instantiate="true"`, so that it happens every time |
| Again and again | a cue with `instantiate="true" checkinterval="<n>s"`, as `md/boarding.xml` does it |
| A value that changes regularly | `$Value` set in the first cue, a repeating cue below that adds to `Start.$Value` |

| An order for ships | `aiscripts/<file>.xml`: an order with a name of its own in the ship's order menu, one parameter (where to) and the flight there |
| An AI script | `aiscripts/<file>.xml` without an order: run by `run_script` or a job |

All mission scripts but the empty one write a line into the game's log (`debug_text`, filter `scripts`), to see them at work.

## What the game asks of a mission script

Read in X4.exe 9.00 (**code**: `11200c0`, `1110290`, `1115eb0`), not watched running:

- A script needs a name that is no keyword. Two files with the same script name: the later one is **skipped** whole. Without `<cues>` nothing happens, and
  nothing is said.
- A cue needs a name without `.` that is no keyword, once in a script: the second is refused. Case counts.
- `instantiate` without an event and without `checkinterval` is switched off. `checktime` beside an event does nothing. `<delay>` needs a value.
- Two `<actions>` or `<delay>` in one cue: only the first is read, so X4Kit joins neighbours when it takes a step out.
- `md.Setup.Start` is signalled at a new game and at every load: a new mission starts in an old savegame, too.

What X4Kit writes keeps to it: script names carry the project, cue names begin with a capital, `instantiate` comes with an event or an interval.

## Names and links

Recognised in every attribute that holds an expression: `ware.x`, `faction.x`, `race.x`, `macro.x`, `job.x`,
`{page,id}`, `readtext.{page}.{id}`, `md.Script.Cue`, and the names of cues in the same script. Quoted text and comments
are not names. A thing with a page in X4Kit opens; others only show their name.

The other way round every page of a thing shows "Used in scripts": script, cue and count, one's own first; a click opens the
script there. Scripts that name only its class (`class.satellite`) stand apart. A page has no such section when no script
names the thing.

**What cannot be linked**: what a script finds only while the game runs. `find_ship`, `player.ship`, `$Station`,
`faction.{$x}`, a macro picked by tags or put together from pieces: the script does not say which thing that will be.
"No script names it" therefore never means "no script touches it". Lua files and the interface are not read.

## Texts

A mod's own texts (`{page,id}`, page from the mod's id, the same as for missions) are made on the page "Texts of your mod for
scripts" or while choosing a text in a form; they are written at once. One that a script still names cannot be removed there.
Saving a script never takes a text away: one no script names any more stays until somebody removes it. (Saving on a mission or
entity page still tidies up the texts that edit let go of, if nothing else in the mod names them.)

## Code

`core/include/x4/script.h` (`ScriptStore`, over `MissionStore`), `core/src/script.cpp` (list, names, index, saving),
`script_text.cpp` (tags and names in a text however broken, outline), `script_edit.cpp` (changes, new scripts);
`x4::Schema::describe` for what may stand where. The index keeps each unchanged script's names between saves; it is built in a
worker of the host with up to four threads, and a second request meanwhile is told `pending`.
