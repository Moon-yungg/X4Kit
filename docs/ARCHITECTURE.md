# Architecture

## Layers

```
AI programs --stdio--> x4kit-cli mcp --named pipe--> X4Kit.exe (host/, Win32 + WebView2) + frontend/ (React)
                            |                            |
apps/x4kit (CLI)            +------ x4_backend ----------+     host/: every request of the page (docs/EDITOR.md, MCP.md)
        |                              |
        +------------- core (x4_core) -+
                 gamefs      virtual file system: base catalogs, extensions in load order, merge_xml
                 extension   content.xml, load order
                 catalog     .cat/.dat
                 xml_patch   apply <diff> (X4 dialect)
                 xml_diff    generate <diff>, self-checked with xml_patch
                 xml         parse/print/compare helpers (pugixml)
```

- **Read path**: `GameFs::open` scans catalogs and extensions once and builds an index of virtual paths
  (`VirtualFile`: one base, a list of patches in load order). `merge_xml(path)` parses the base and applies each patch:
  the document the game sees. A merge of the biggest library takes
  milliseconds. The view with the open mod is laid over the one without it (`FileTable`: one shared list of the game's
  510 000 files, and the few that differ), so reading a mod again takes milliseconds and no second list in memory. An
  extension that cannot be read is left out with a warning; only the open mod itself is an error. XML deeper than 256 levels is
  refused.
- **Write path** (authoring): the modder edits a merged document; `make_diff(merged_without_own_mod, edited)` gives the
  patch the project stores. Projects keep patches, never whole game files, so they survive game and DLC updates.
- The patch engine follows the game where it differs from RFC 5261 (`docs/formats/xml_diff.md`), and `verify
  --roundtrip` proves engine and generator against all DLC data on every run.

## Decisions

- C++23 / MSVC and CLI-first, as CDKit: one core, every feature reachable from the command line (scripts, MCP, tests)
  before the editor exposes it.
- pugixml: small, fast, XPath 1.0, keeps comments (needed: the DLCs patch comment markers), offsets for error lines.
- Patches are evaluated on a DOM in document order exactly like the game: no batching or reordering of ops, since
  `if` conditions and later selectors see earlier results.
- Generated selectors prefer key attributes over positions so a mod's patch keeps working when other mods insert
  siblings.

## Planned (see ROADMAP.md)

- Project model: an extension folder under the project (content.xml, patches, own files) built into `ext_01.cat/.dat`;
  installing it into the user's extensions folder only on request.
- Editor: CDKit's host/frontend split (WebView2 UI, request router, background workers for indexes and merges).
