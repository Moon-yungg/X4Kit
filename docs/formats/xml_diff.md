# XML diff patches

## Status

- Applying (`core/src/xml_patch.cpp`): **offline**. Every op of the 7 DLCs applies against game version 800 with 0
  errors (1653 applied, 19 skipped by `if`, 5 silent misses); the Star Wars mod (SW Interworlds 0.9.1 HF) applies
  5105 ops with 8 errors that look like its own stale selectors; the local `stormtrooper_npcs` mod 2667 with 0.
- Generating (`core/src/xml_diff.cpp`): **offline**. `verify --roundtrip` regenerates the patch base -> merged for all
  576 merged files (DLCs + Star Wars mod, 9592 ops) and every one reproduces its target through the patch engine, also
  with `append_new` on. Positional selector steps in those patches: 705 -> 5 (plus 43 counted from a neighbour); for
  the 106 files of the active DLC set 434 -> 1 (+4), against 9 in the DLCs' own hand-written 1680 ops
  (`scripts/re/diff/`).
- Overlaps between extensions: **offline** (below); positional paths make them approximate.
- What the game does with odd forms: **code** (X4.exe 9.00), "Read in the game's code" below. Compared by running: the
  calls of the game's patch function made on a real libxml2 (2.9.14) and X4Kit's engine give the same document for all
  717 patches of the DLCs and the Star Wars mod on their base file (6161 ops applied), and for 6000 random patches but 8,
  those looked at from the layout text named under "What stays different". The patches `make_diff` writes were applied there, too.

## The format

A patch is an XML file at the same virtual path as the file it changes, with root `<diff>` (optionally
`xmlns:xsi` / `xsi:noNamespaceSchemaLocation="diff.xsd"`; the game ships `libraries/diff.xsd`). Its children are ops,
applied in document order, each on the result of the previous ones. It follows RFC 5261 (XML Patch) with XPath 1.0
selectors, plus X4's own extensions:

| Op | Selects | Effect |
| --- | --- | --- |
| `<add sel="E">payload</add>` | element | payload nodes appended to E |
| `<add sel="E" pos="prepend\|before\|after">` | element (`before`/`after`: also a comment) | inserted as first children / siblings |
| `<add sel="E" type="@name">value</add>` | element | attribute set, also when it is there |
| `<add sel="X">text</add>` | element, text, comment, attribute | text appended to what X holds, whatever `pos` says |
| `<replace sel="E">nodes</replace>` | element or comment | E replaced by the payload nodes (**one or more**) |
| `<replace sel=".../@a">value</replace>` | attribute | value replaced |
| `<replace sel=".../text()">value</replace>` | text | the element's whole content becomes the text |
| `<remove sel="X"/>` | element, attribute, text | X removed; text: the element's whole content |

Attributes on every op:

- `sel` - XPath that must select exactly one node.
- `if="xpath"` - X4: the op runs only when the expression is true on the current document. The DLCs guard against each
  other with it: `<add sel="/factions/faction[@id='alliance']/relations" if="not(//faction[@id='terran'])">`
  (timelines: 19 ops skipped by it with all DLCs on).
- `silent="true"` - X4: no log error when `sel` finds nothing (also `1` / `yes`).
- `ws` (RFC whitespace handling on remove) is accepted and has no effect: whitespace-only text is not data.

## Where X4 differs from RFC 5261 (evidence)

- **Replace with several nodes.** `ego_dlc_split` and `ego_dlc_terran` `md/scenario_advanced.xml` replace one
  `set_value` / `add_tradeware` / `add_cargo` element with two. RFC 5261 allows exactly one.
- **Comments as patch markers.** Base MD scripts hold comments like `<!-- DLC_Split_GM_Assassinate__Trigger_patchmarker -->`;
  `ego_dlc_split` / `ego_dlc_pirate` `md/signal_leaks.xml` replace them by content with
  `sel="//comment()[. = ' DLC_Split_GM_Assassinate__Trigger_patchmarker ']"`. So comments must be kept when parsing
  game files, and replace/add-before/after must accept comment nodes.
- **Lenient XPath.** `ego_dlc_boron` `md/scenario_combat.xml` has `... or.='scenario_combat_bor_destroyer'` (no space
  after `or`), which XPath 1.0 reads as a name `or.` and rejects; the game accepts it. X4Kit retries a failing
  expression once with a space after `or` / `and` before `.` and notes that in the op's message.
- **Text beside elements is not data.** A DLC `character_macros.xml` carries a broken comment that leaves ` -->` as
  text in a container; comparison and patch generation ignore text in elements that also have child elements.
- **Namespace declarations** (`xmlns:xsi`) are not attributes to XPath; they are neither compared nor patched.

## Read in the game's code

X4.exe 9.00, the function with the messages "Invalid pos attribute", "Multiple matching nodes". The engine does the same; where the
game does nothing the op is reported as invalid, so that its author hears of it.

- Names of ops and attributes, `pos` and the booleans ignore case. `silent`: `1` / `true` / `yes`; it only mutes the message.
- `sel` with several matches: skipped. `if` that cannot be evaluated: "Assuming condition true". One op that fails does not
  stop the rest; a file that does not load is skipped as a whole.
- `pos="append"` is refused, though it reads naturally: the end is where an `add` without `pos` goes.
- The children of an op are applied one by one: what does not fit is skipped, the others count.

| Case | Game (function) | X4Kit |
| --- | --- | --- |
| `add type="@x"`, x is there | overwritten (`12e1d60`) | same |
| value of an attribute empty | nothing: there is no text to loop over | invalid; `make_diff` replaces the whole element, refuses it on the root |
| value of spaces or a line break only | set as it is: a leaf's blanks are kept (`12ee6a0`) | same |
| value in CDATA | nothing (only node type 3 is read) | invalid |
| value split by a comment | each part is set, the last one stays | same |
| `add type` without `@`, or empty | as if it were not there | same |
| `add` of text | joins the text at the end of the element, one node (`12e06e0`, `12ddc60`); `pos`, even a wrong one, is not looked at | same |
| `add` of text to `text()`, `comment()`, `@a` | appended to its value | same |
| replace `text()` by text | the whole content of the element goes, children too; the value is read **again** as XML text (`12e0630`, `12db5b0`): "A &amp;amp; B" becomes "A  B", "&amp;amp;lt;" becomes "<" | same; `make_diff` replaces the whole element when the new text holds "&" |
| replace `text()` or `@a` by an element, an element by text | "Cannot replace a node ..." | invalid |
| replace or remove a CDATA text | message, or nothing: its node type is another | invalid |
| replace an element by text and elements | the elements go in, the text is left out | same, with a message |
| comment: replace, anchor of `add` | works | same |
| comment: remove | nothing; the Star Wars mod tries it once (`md/diplomacy.xml`) | invalid |
| root: replace by one element | works | same |
| root: remove, add beside it, replace by several | goes through, the file is broken after it | refused |
| `sel`, `pos` ... twice in two spellings | the last one | same |

Selectors are libxml2's XPath 1.0, without a context node and without namespaces (`13579c0`, `1365610`):

- A path that does not begin with `/` finds nothing: `sel="wares/ware"`, also in `if` (`not(wares)` is true). `(//a)[1]` is fine.
- A prefix (`@xsi:type`) is unknown and the expression fails. `*[name()='x:a']` and, to remove an attribute, `@*[name()='x:a']` work; `make_diff` writes those.
- `or`, `and`, `div`, `mod` end by themselves: `or.='x'`, `2=2and@a`, `mod2` (`1360060`).
- `silent` mutes every message about `sel` and `if`. X4Kit still counts an ambiguous or unreadable silent op as an error:
  the op does nothing, and its author did not mean that.

## What the game does not load

The files are read by `xmlReadFile` with `XML_PARSE_NOBLANKS | XML_PARSE_PEDANTIC` (`1302f00`) and no recovery: anything not well-formed
costs the whole file. pugixml is more lenient, so `x4::xml_fault(text)` names what the game stumbles over: a bare `&` or
an entity nobody declared, `--` in a comment, an attribute written twice, `<` in a value, no space between attributes,
`]]>` in a text, control characters and bytes that are no UTF-8, a second root, anything before `<?xml`. Compared with libxml2 on 20,000
mutated files: no false alarm, and all it lets through are encodings that do not exist. All files of the game and its
DLCs pass; `make_diff` checks what it writes with it.

## What stays different

- A line break alone in an element (`<a>\n</a>`: 589 in the game's files) and between text and elements is a text to the game.
  X4Kit drops it when reading, except as the value of an op. So `text()` over several elements can match more in the game. A text added to such an element stands after the line break there.
- The game gives each element an op inserts an attribute `xxi` (which extension it is from); `@*` and `count(@*)` see it.
- Kept when a file is written: comments, CDATA, `<?...?>` and DOCTYPE beside the root, spaces as the only text, attribute order.
  Not kept: `<?...?>` below the root, blank lines and indents, the kind of line break; the encoding is always UTF-8.

The Star Wars mod relies on the overwriting: 4 of its ops that X4Kit called errors apply.

## Generating patches

`x4::make_diff(original, modified)` writes the patch that turns one document into the other; the CLI's
`diff game:<path> <file>` uses the merged game file as original, which is how a modder authors a patch: edit the file
as the game sees it, let X4Kit write the `<diff>`.

- Siblings are matched by identity: an element that is the only one of its name on both sides is the same element
  (a changed key becomes an attribute replace: renaming `<identification name=...>`); otherwise the first key attribute (`id`, `name`, `macro`, `ware`, `ref`, `method`, ...)
  present and unique on both sides; else the element name if it is single on both sides; else a content hash. The
  sequences are aligned by LCS (exact table up to 4 M cells, else an exact keyed fast path).
- Selectors are absolute paths with key predicates (`/wares/ware[@id='energycells']/price/@min`), which other mods'
  insertions cannot break. Where no key attribute is unique among the same-named siblings (MD/AI action lists), a step
  uses what X4 modders write by hand (`x4::anchor_step`): the first attribute whose value is unique there
  (`do_elseif[@value='$Page == 30215']`, `model[@type='props']`), else a unique pair
  (`set_value[@name='$a'][@exact='2']`), else the direct neighbour that has one
  (`set_value[@name='$debugchance']/following-sibling::do_if[1]`; an insertion between the two shifts it, one
  elsewhere does not). A plain position (`item[3]`) only for identical siblings without such a neighbour. Values over
  100 characters, multi-line or holding both quote kinds are not used. `--short` starts at the nearest keyed element
  unique in the whole document (`//ware[@id='energycells']/...`, `//cue[@name='X']/...`), the style many modders use.
- Insertions: a run of new siblings is one `add`; at the end of a list it appends to the parent, else it anchors
  `pos="after"` its preceding sibling, or `pos="before"` the following one when that selector has fewer positions
  (`pos="prepend"` when first). A changed key attribute is a new entity (remove + add), not an attribute replace.
  Unkeyed elements are matched by content, so a changed `set_value` is a remove + add as well.
- `DiffOptions::front_first` (on for `libraries/icons.xml`, with `append_new`): new entries before every other entry of an
  unordered list are one `add pos="prepend"`; there the first entry of a name counts, so a picture has to stand before
  the pattern (`ship_*`) that covers its name.
- `DiffOptions::pair_in_place` (default off; on for `md/` files the editor and the entity/mission commands write):
  unkeyed elements that differ in values only stay the same element. A list whose elements kept number, order and shape
  pairs by position, else each run between two matched neighbours does; a key that turns up elsewhere on the other side
  is a move, not a change. One value inside one of several `<do_if>` is then one `replace` of that attribute instead of
  the block removed and added; an element with the same attributes stays the same when something went in or out of it. Checked on 921 single changes in the game's 157 mission scripts: one op each.
- `--append-new` (`DiffOptions::append_new`, default off): entries of lists whose order the game ignores
  (`unordered_lists`, default `/wares/ware`, `/jobs/job`, `/factions/faction`) are paired by key wherever they stand
  (a moved entry is no op), and new ones go in by one plain `<add sel="/wares">`. The parent's other children
  (`/wares/production`) keep their order and anchors. The self-check then sorts those entries by content on both sides
  before comparing; every other element stays order-sensitive.
  Saving a mod (`project_diff_options`) always does this, for every list the game looks up by id or name: the rows of the
  entity kinds, `/index/entry`, `/icons/icon`, text pages and texts, macros, components and their connections. An entry
  anchored beside one of a DLC or another mod would miss for a player without that one. A patch that X4Kit wrote itself
  with such anchors is written anew at the next save; an author's own stays, and `report gaps` names what hangs.
- `DiffResult::positional_steps` / `relative_steps` count the positions left; `diff` and `author` print them.
- `--replace-threshold N` replaces an element whole when patching it needs more than N ops (default never, the most
  compatible with other mods).
- Every generated patch is re-applied to a copy of the original with the real engine and compared semantically
  (attribute order, comments, whitespace ignored); a mismatch throws instead of writing a wrong patch. What an op cannot
  carry (the table above: an empty value, "&" in a replaced text, CDATA, a name with a prefix, a carriage return) goes in
  by replacing the element. `tests/test_xml.cpp` does this for random trees on every run (`X4KIT_LONG=1`: ten minutes).

Open: whether the game really ignores the order of more lists (`/gamestarts/gamestart`, `/groups/group`, ...) before
adding them to `unordered_lists`; the remaining positions are duplicate siblings that only content (`[. = ...]`) or a
child (`[select/@macro='x']`) could tell apart.

## Overlaps

`merge_xml(..., overlaps=true)` (CLI: `verify --overlaps [--list]`, always in `check`) records for every applied op
the path of what it changed (`node_path`: key-attribute steps, taken before the change) and compares it with what
other extensions changed earlier in the same file:

| Kind | Later extension ... |
| --- | --- |
| same attribute | changed an attribute an earlier one changed: the later value is what the game sees |
| same node | replaced or removed an element/text an earlier one replaced or removed |
| overrides | replaced or removed an element an earlier one changed inside or added into: those changes are gone |
| builds on | changed inside an element an earlier one replaced: it depends on that extension's version |

Inserting children into the same parent is not an overlap. Paths with positions (`scene[1]`) can name different nodes
after earlier ops, so a position-based overlap is a hint, not proof.

Findings with all DLCs (game 8.00): the DLCs overwrite each other's attributes in a few libraries (e.g. each sets the
tutorial gamestart's `@name`; split, terran and boron change the same `sound_library` and job attributes) and every DLC
replaces the start menu's background `scene`, so the last loaded (timelines) wins. With the Star Wars mod on top it
overrides about 870 DLC changes, as a total conversion would.

## Doubled keys in a list

Elements pair by a key attribute only if its values are unique. A list with a few doubled values keeps its key for the
rest: elements that share a value (or lack the attribute) pair by content, the others by key, as long as these are more
than half of the list on both sides. `libraries/mapdefaults.xml` needs it: its demo entries stand four times, and
changing one sector's sunlight used to remove and re-add the whole `<dataset>` instead of replacing one attribute.

In an unordered list, entries under one name are changed where they stand as long as none of them came or went: the game's
libraries take the first of a name (`effects.xml`: X4.exe 9.00 `f4e3b0`, **code**; the game's file has six Kha'ak effects twice).
Taken out and added at the end, the changed entry would lose to its unchanged twin.
