# Knowledge index

One line per topic: where the details are, how sure, what is open. Levels: **game** (seen working in the game, dated),
**offline** (checked by x4kit-cli against the installed game's data, game version 800, not tried in game),
**research** (hypothesis from data).

| Topic | Doc | Level | Open |
| --- | --- | --- | --- |
| Catalogs (.cat/.dat) | [formats/catalog.md](formats/catalog.md) | offline: all 30 catalogs of game + DLCs parse | md5 not checked; `_sig` files not read |
| 0-byte entries delete earlier files | [formats/catalog.md](formats/catalog.md) | research: 5443 in 07.cat, the moved files reappear in DLCs | game behaviour unconfirmed |
| Extensions, content.xml, load order | [formats/extensions.md](formats/extensions.md) | offline: DLC order matches dependencies | tie-break rule; player's enable state (user content.xml) not read |
| Virtual paths, ext_/subst_/loose | [formats/extensions.md](formats/extensions.md) | research | non-XML overrides in ext_; precedence of loose vs catalog |
| Non-diff XML at base paths | [formats/extensions.md](formats/extensions.md) | research, strong: appending turns a 2667-op mod from 1585 errors to 0 and 4 silent DLC misses into hits | exact merge rule per file type |
| XML diff patches (apply) | [formats/xml_diff.md](formats/xml_diff.md) | offline: all DLC ops apply, 0 errors; SW mod 5105 ops | `add type=@x` on an existing attribute; multi-match behaviour |
| XML diff generation | [formats/xml_diff.md](formats/xml_diff.md) | offline: roundtrip of all 576 merged files (DLCs + SW mod) | order-insensitive keyed lists; MD/AI-script-aware anchors |
