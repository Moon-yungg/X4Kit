# XML diff patches

## Status

- Applying (`core/src/xml_patch.cpp`): **offline**. Every op of the 7 DLCs applies against game version 800 with 0
  errors (1653 applied, 19 skipped by `if`, 5 silent misses); the Star Wars mod (SW Interworlds 0.9.1 HF) applies
  5105 ops with 8 errors that look like its own stale selectors; the local `stormtrooper_npcs` mod 2667 with 0.
- Generating (`core/src/xml_diff.cpp`): **offline**. `verify --roundtrip` regenerates the patch base -> merged for all
  576 merged files (DLCs + Star Wars mod, 9489 ops) and every one reproduces its target through the patch engine.
- Open: what the game does for `add type="@x"` when `x` exists (X4Kit: error, as RFC 5261), and when `sel` matches
  several nodes (X4Kit: error "ambiguous"; no DLC relies on it). Neither seen in the game log yet.

## The format

A patch is an XML file at the same virtual path as the file it changes, with root `<diff>` (optionally
`xmlns:xsi` / `xsi:noNamespaceSchemaLocation="diff.xsd"`; the game ships `libraries/diff.xsd`). Its children are ops,
applied in document order, each on the result of the previous ones. It follows RFC 5261 (XML Patch) with XPath 1.0
selectors, plus X4's own extensions:

| Op | Selects | Effect |
| --- | --- | --- |
| `<add sel="E">payload</add>` | element | payload nodes appended to E |
| `<add sel="E" pos="prepend\|before\|after">` | element (`before`/`after`: also a comment) | inserted as first children / siblings |
| `<add sel="E" type="@name">value</add>` | element | attribute added |
| `<replace sel="E">nodes</replace>` | element or comment | E replaced by the payload nodes (**one or more**) |
| `<replace sel=".../@a">value</replace>` | attribute | value replaced |
| `<replace sel=".../text()">value</replace>` | text | text replaced |
| `<remove sel="X"/>` | element, attribute, text, comment | X removed |

Attributes on every op:

- `sel` - XPath that must select exactly one node.
- `if="xpath"` - X4: the op runs only when the expression is true on the current document. The DLCs guard against each
  other with it: `<add sel="/factions/faction[@id='alliance']/relations" if="not(//faction[@id='terran'])">`
  (timelines: 19 ops skipped by it with all DLCs on).
- `silent="true"` - X4: no log error when `sel` finds nothing (`silent="1"` read the same way here).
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

## Generating patches

`x4::make_diff(original, modified)` writes the patch that turns one document into the other; the CLI's
`diff game:<path> <file>` uses the merged game file as original, which is how a modder authors a patch: edit the file
as the game sees it, let X4Kit write the `<diff>`.

- Siblings are matched by identity: the first key attribute (`id`, `name`, `macro`, `ware`, `ref`, `method`, ...)
  present and unique on both sides; else the element name if it is single on both sides; else a content hash. The
  sequences are aligned by LCS (exact table up to 4 M cells, else an exact keyed fast path).
- Selectors are absolute paths with key predicates (`/wares/ware[@id='energycells']/price/@min`), which other mods'
  insertions cannot break; a position (`set_value[3]`) only where nothing identifies the element. `--short` starts at
  the nearest keyed element unique in the whole document (`//ware[@id='energycells']/...`), the style many modders use.
- Insertions: a run of new siblings is one `add`; at the end of a list it appends to the parent, else it anchors
  `pos="after"` its preceding sibling (`pos="prepend"` when first). A changed key attribute is a new entity
  (remove + add), not an attribute replace.
- `--replace-threshold N` replaces an element whole when patching it needs more than N ops (default never, the most
  compatible with other mods).
- Every generated patch is re-applied to a copy of the original with the real engine and compared semantically
  (attribute order, comments, whitespace ignored); a mismatch throws instead of writing a wrong patch.

Open: lists whose order the game ignores (wares, jobs) could take new entries by append instead of an anchor;
MD/AI scripts would profit from anchors on named cues/labels instead of positions.
