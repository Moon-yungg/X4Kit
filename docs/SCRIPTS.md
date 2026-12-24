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
`aiscripts/*.xml` are listed and linked but not changed: their changes were not looked into.

A script has two views of one unsaved text:

- **Steps**: the cues as a tree, beside each what sets it going; for one cue its lines (conditions, actions, nested
  blocks). A line opens into a form of its attributes, made from the schema: names, help, choices. The help is Egosoft's
  own and English; the most used elements have a name in the editor's language. "Add" offers what the schema allows at that
  place, the most used first. What the schema refuses is not done.
- **Source**: the text in the code editor; suggestions from the schema, problems underlined, names marked. `Ctrl`+click on a
  name opens it. A text with new problems is saved only after a question; a broken one never.

`do_if`, `do_elseif` and `do_else` move and are copied together. A copied step gets new names, inside itself as well, and
what it says about itself follows. A renamed step takes every mention in the same script along; mentions in **other**
scripts are not changed, so only steps of one's own scripts can be renamed in the editor.

An event about an object needs `object` or `group`. The schema says so only in its help; the editor asks for it.

## New scripts

Written as `md/<file>.xml` of the mod; the script's name is `X4K_<mod>_<file>`, so that two mods do not collide.

| Start | What is written |
| --- | --- |
| Empty | one cue without anything |
| When the game starts | a cue on `md.Setup.Start`, which `md/setup.xml` signals in a new game and when a save is loaded; the cue runs once, so an old save gets it once |
| When something happens | a cue with the chosen event and `instantiate="true"`, so that it happens every time |
| Again and again | a cue with `instantiate="true" checkinterval="<n>s"`, as `md/boarding.xml` does it |
| A value that changes regularly | `$Value` set in the first cue, a repeating cue below that adds to `Start.$Value` |

All but the empty one write a line into the game's log (`debug_text`, filter `scripts`), to see them at work.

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
