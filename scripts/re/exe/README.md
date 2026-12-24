# Reading X4.exe

How the rules marked **code** in docs/formats/ were found (X4.exe 9.00, read only, never run or changed). Needs `pip install
pefile capstone numpy` and `X4EXE=<a copy of X4.exe>`; addresses are RVAs of that build and move with every update.

- `python xe.py s '<regex>'`: strings and the functions that use them. Start here: the log messages name what happens.
- `python xe.py n <rva>`: a function's calls and strings in order; `d <rva>`: its disassembly; `x <rva>`: who refers to it.
- `python ids.py name|read|field ...`: readers compare numbers instead of XML names; this finds the functions that read an attribute and
  writes the names into a disassembly.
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
| collision shapes of a part | `f51480` | "Missing collision hull shape file" |
| index: import, lookup; macros of a file | `92ad40`, `92a7b0`, `a2f1f0` | "Index::Import()", "Cannot find XML file component macro" |
