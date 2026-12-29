# Language texts (t/0001-lNNN.xml)

## Status

- Files, ids, language set: **offline** (game 8.00, version.dat 800, 2026-12-21): 16 languages, each 71 096 texts in
  470 pages with the same `{page,id}` set; `x4kit-cli text --languages`.
- Reference syntax `{page,id}` / `{,id}`: **offline**. Resolving all 71 096 English texts leaves 30 references that
  point nowhere (Egosoft's own, e.g. `{20118,61}`), none unresolved by depth, and real ware names
  (`libraries/wares.xml` `name="{20201,701}"`) read "Energy Cells" / "Energiezellen" / "Энергоэлементы".
- Comments `(...)`, escapes, unmatched brackets: **code** (`XLib::TextDB::ConvertTextDBString` in X4.exe 9.00,
  `scripts/re/exe/`), and the patterns below hold across all files. Not watched in the running game.
- Missing text shown as `=ReadText<page>-<id>=`: **code**; not seen on screen.
- How DLC and mod texts combine: **code** (`125bd50`, `125bb70`, `125b680`, `125b060`, see below); no repeated page in the installed game's data.
- Fallback language: the game has **none** (**code**): it reads the file of the language set, for each extension
  `t/0001-lNNN.xml`, else `t/0001.xml`, never both (`14ce190`). The numbers are fixed (`1223e50`, `125bd50`): `t/0002` before the extensions, `t/0001`,
  then `t/0000` if there; a file with another number is never read, and another `<language id>` inside is only logged. A mod with only `t/0001-l044.xml` shows `=ReadText...=` to everybody who does not play in
  English; its texts belong in a `t/0001.xml` beside it. `pack` makes that file from the pages the mod adds, and
  puts what another language file of the mod lacks into it in English (`fill_languages`, core/src/project.cpp). Egosoft's files miss no id in any language, but where Egosoft has no translation it writes the English text into the file: Bulgarian (359) differs from English in
  only 1 366 of 71 096 texts, Ukrainian (380) in 8 200 (`text 20201 701 --lang 359` reads "Energy Cells"). X4Kit
  still shows English (44) for ids a language lacks: better to read than the marker, but not what the player sees.

## Files

`t/0001-lNNN.xml`, NNN the language id with three digits; all 16 live in the base `09.cat`:

| id | language | id | language |
| --- | --- | --- | --- |
| 7 | Russian | 55 | Portuguese (Brazil) |
| 33 | French | 81 | Japanese |
| 34 | Spanish | 82 | Korean |
| 39 | Italian | 86 | Chinese (simplified) |
| 42 | Czech | 88 | Chinese (traditional) |
| 44 | English | 90 | Turkish |
| 48 | Polish | 359 | Bulgarian (mostly English text) |
| 49 | German | 380 | Ukrainian (mostly English text) |

(language names from the telephone country codes the ids follow; the files themselves carry only `<language id>`.)
The game offers 13 of them: `libraries/languages.xml` has Turkish (90) and Ukrainian (380) commented out and no Bulgarian (359);
these three are unfinished, parts of them still English.
No `t/0001.xml` without a language suffix exists in the base game or the DLCs. Mods have one: the X4 Sector Creator writes all its names there, as a whole
`<language>` file. X4Kit reads it as the game does, for every language the mod has no file for (`GameFs::any_language`), and saves into it: a
`t/0001-l044.xml` beside it would hide every text it lacks. Where X4Kit 0.9.24 or older made such a file, the next saved text puts the hidden ones into it, and so does `pack`.

```xml
<language id="44">
  <page id="20201" title="Wares" descr="..." voice="no">
    <t id="701">Energy Cells</t>
```

Ids are plain decimals; X4Kit takes 0 .. 2^32-1 (the largest seen is `302930504`) and skips others. `<t>` holds text
only (entities as usual in XML).

## DLC and mod texts

The texts of boron, split, terran, pirate, timelines and mini_01 are already in the base files (pages like 20101 hold
every ship). Only `ego_dlc_ventures` ships `t/0001-lNNN.xml` for all 16 languages in its `ext_02.cat`: whole
`<language>` files (no `<diff>`) with 23 new pages (50101, 52001 ... 55102, 934 texts in English), none of them in
the base. `GameFs::merge_xml` appends their pages (non-diff files at base paths, formats/extensions.md), and
`TextDb::add` reads pages in document order, so a page or text an extension repeats would replace the base's. A mod
can add texts the same way, or with a `<diff>` (`<add sel="/language">`, `<replace sel="//page[@id='S']/t[@id='S']">`);
both go through the merge.

A page id that comes twice (**code**, 9.00): language files take the way of every other XML file (`125bd50` calls `123b6e0`), so patches see the pages
of two mods side by side. A selector for that page is ambiguous, the op is skipped with "Multiple matching nodes", or without a word when it is
`silent`. Only when the finished file is read (`125bb70`, page by page) do pages with one id become one: `125b060` adds the texts that are new and
gives a known id the later content. So a mod that wants to add to a page others may add, too, brings its own `<page>` instead of patching theirs.

## Resolving a text

What `x4::resolve_text` does, in one left-to-right pass over the raw text:

| Written | Becomes | Evidence (English file unless noted) |
| --- | --- | --- |
| `{page,id}`, also `{page, id}` | the referenced text, itself resolved (in its own page context) | 10 375 texts; 166 with a space |
| `{,id}` | in spoken lines (`<page voice="yes">`) a text on the same page; anywhere else it stays as written, and the game's log warns that it is "only supported for voice" (`1263450`, `125da80`; **code**) | 568 texts, all on pages with `voice="yes"`, e.g. `{10099,2001}` |
| `{1}`, `{8}` ... (no comma) | unchanged: placeholders the game fills | 34 texts on page 10099 |
| `(...)` unescaped | dropped: a note for translators; runs to the matching `)`, nested pairs allowed | 32 345 texts; 58 nested, e.g. `{1004,97}` |
| `\(` `\)` | `(` `)` literally | `{1001,509}` `$KEY$ \(Left\)(for left Shift or Ctrl key)` -> `$KEY$ (Left)` |
| `\n` | line break | 2 655 |
| `\NNN` (octal, every octal digit that follows, the low byte counts) | that character: `\033` ESC (markup lead: `\033[icon]`, `\033#colour#`, `\033X`), `\053` `+`, `\061` `1` | 78 `\033`; `\053` stands where a leading `+` would otherwise be read as a sign |
| `\-` | U+00AD soft hyphen | German only, 3 098 (`Kamera\-ansicht`) |
| `\t` `\r` `\b` | tab, carriage return, backspace | code |
| a line break in the file | a space (and a warning in the log) | code |
| `(` without its `)` | takes the rest of the text with it (4 Chinese texts, closed by a full-width `）`) | code |
| `)` without its `(` | dropped | code |
| `\'` `\"` `\x` | the character itself | 2 019 `\'`, 414 `\"`, a few stray ones in translations |

| `[mp:he\|fp:she]` | one of the forms, by gender: `m` or `f` of the player (`p`), speaker (`s`), recipient (`r`) or somebody spoken of (`t`) | see below |

**Forms by gender** (research, strong): X4.exe has the eight conditions `fr: mr: ft: mt: fp: mp: fs: ms:` in
`XLib::TextDB::ConvertTextDBString`. English uses them 11 times, German 384, French about 640, Russian 210. The order is free
(`[fp:assistante\|mp:assistant]`), conditions combine (`[mp:ms:tous\|...\|fp:fs:toutes]`, French only), a form may hold
escapes. Other brackets (`[WIP]`, `[NT-65421]`) are text. X4Kit does not know who is meant, so it shows the form for a man
(`ResolveOptions::female` for a woman); forms edit as written (`gender_forms = false`: `EntityValue::source`, mission texts),
so that a changed name keeps both.

Format strings (`%s`, `%d`, `%%`) and `$NAME$` variables stay as written: the game substitutes them later. A comment
holding such a variable (`%s($OBJECT_NAME$)`) labels the argument and goes too.

Safety: references nest at most 16 deep, as in the game (**code**, `125da80`: deeper, that is a loop, stays as written, with "Aborting recursive text lookup" in the log), at most 100 000 references are expanded
per call, and the result is cut at 1 MiB on a UTF-8 boundary. A missing reference becomes `=ReadText<page>-<id>=`.
With a fallback database (English) a missing id is looked up there; references inside the fallback text still prefer
the chosen language.

## Open

- Mods' own text patches on real data.
- The 30 dangling references of Egosoft's data, e.g. `{1026,3906}` -> `{1002,21008}`, come out as `=ReadText...=` by the code
  (`125e4a0`); not looked at in the game.

## Spoken names

What the ship's computer says when an object is chosen is no speech made while the game runs but recordings, one per text:
`voice-l<language>/<page>/{normal,comm,comm_npc,comm_broadcast}/<id>.ogg` (Vorbis, mono, 44.1 kHz; Nova = `20101/10301`, 0.82 s, **offline**).

- Which text (**code**, X4.exe 9.00, `U::Object::GetSpokenName` `6d5630`, `U::Station::GetSpokenName` `7fc060`): that of the object's own name,
  when the name is a reference `{page,id}` and the page has `voice="yes"`; else that of its type. A name typed as plain words has none.
- Which exist (9.00, German, **offline**): 426 texts of page 20101 (ships), 147 of 20102 (stations), 331 of 20201 (wares), letters, numbers.
  A put-together name (`{20101,10301} {20111,1101}`) has no recording of its own but its pieces do.
- How the page's recordings are found: by the sounds `<page>_normal` and `<page>_comm` of `libraries/sound_library.xml`. Those of the
  pages of names both start at `voice\<page>\normal` (with a reverb), so the three other kinds of file are there but no sound names
  them (**offline**). A page without these sounds stays silent, with a line in the log (`14e9030`, **code**; ANIMATIONS.md).
- A mod's own (`x4::EntityStore::set_spoken`, `core/src/sound_file.cpp`): the text on a page of its own with `voice="yes"` ("<mod> (spoken)", id from 990000),
  apart from the mod's other texts: on a voiced page a name without a recording is silent instead of falling back to its type's. The two
  sounds of the page, copied from 20101's, and four `.ogg` a language in `subst/`. A name of the game keeps its text; its recording is replaced
  in place. **Not tried in the game.**
- The radio kinds are made to measure (28 English names of page 20101, **offline**): `comm` = 420 to 7800 Hz; `comm_npc` = rising from
  450 Hz to 3 kHz, cut at 4.3 kHz; `comm_broadcast` = as `comm`, 6 dB more above 3.4 kHz; loudness (RMS) 0.13 / 0.125 / 0.102 / 0.122.
