# Textures (.gz, .dds) and icons (libraries/icons.xml)

## Status

Game 8.00 (version.dat 800), the 7 Egosoft DLCs active, 2026-12-21.

- Container and pixel formats: **offline**. `x4kit-cli texture --check` unpacks and decodes all 13 503 `.gz` / `.dds`
  files with no error (checksums included, first and last picture of each file; 6.9 GB, 14.6 GB unpacked, about 6 s).
- Icon names: **offline**. `x4kit-cli icon --check`: 3248 names, 3174 have a file and decode, 74 name a texture that does
  not exist (below). A ware, ship class, faction, race, ship and weapon icon were exported and looked at.
- Names ignore case, the first definition of a name wins, and a pattern (`ship_*`) takes the names of all files it covers at its place in the
  file, so an exact entry behind it loses: **code** (`f55820`, `f56080`; no live case in the data).
- Not checked against the game's own rendering (sRGB handling, BC4 channel use). Signed formats and BC6H are not
  decoded: the data has none.

Reader: `core/src/texture.cpp`, `core/src/icons.cpp`; tests `tests/test_texture.cpp`, fuzz targets `gzip` and `dds`.

## Container

- `.gz`: one gzip member (flags 0, no file name) around one DDS. A few textures are plain `.dds` (fonts, dynamic and
  system textures). There is no `.tga` or `.png` texture in the game, whatever names the XML uses; `.jpg` occurs only
  for 18 loading screens (not read by X4Kit).
- `<name>-small.gz` beside `<name>.gz` is a lower resolution twin (4577 of them), which the game looks for beside every
  material texture (`f57db0`; **code**). It keeps a handle on both, but in 9.00 nothing was found that draws the twin: every reader
  found takes the full one (`f5b110`, `104d580`, `faca40`; that nobody at all does rests on a search, not on a run). So who replaces
  a texture need not replace its twin; doing it does no harm. X4Kit always shows the full one.
- **Texture quality** (the player's option) leaves out the largest mip while loading, by the end of the name (`1030c90`; **code**):
  low `_normal`, `_bump`, `_metal`, `_smooth`, `_glow`; medium `_metal`, `_smooth`, `_glow`; high none. Never names with `gui`, never the
  only mip left. Colour textures always load in full.
- **Streaming** goes by whole textures: memory, frames since the last use, size on the screen (`104ead0`, `104d580`; **code**).
- An extension's file at a base path does not replace the texture (**code**, [extensions.md](extensions.md)); a `subst_` catalog does.

## DDS as the game uses it

| Format | Files | Used for |
| --- | --- | --- |
| DXT1 (BC1) | 5477 | colour, specular, most bump maps' `-small` twins |
| DXT5 (BC3) | 4227 | colour with alpha, bumps, fonts, nearly all ware icons |
| 32-bit B8G8R8A8 / B8G8R8X8, by channel masks | 1653 | most icons and UI pictures |
| ATI1 (BC4) | 1201 | smoothness, metalness, heights |
| DX10 header, DXGI 83 (BC5) | 878 | normal maps |
| DX10 header, DXGI 87 | 20 | texture arrays (volume fog) |
| D3DFMT 113 (RGBA16F) | 18 | environment maps |
| 8-bit alpha, 24-bit BGR, 32-bit R8G8B8A8 | 29 | fonts, old environment maps, volumes |

(`multimat_*` are BC1/BC3/BC4/BC5 arrays of 8 to 64 layers.) X4Kit also reads BC2, BC7 and the usual DXGI twins, which
the game has none of but mods may.

- A mip count of 0 means 1 (hundreds of files). Some files have a side that is no multiple of 4; block formats round up.
- An alpha mask without the alpha flag (`DDPF_ALPHAPIXELS`) means nothing: 351 pictures are opaque.
- Order in the file: per array element, per cube face, the whole mip chain; a volume has one chain whose levels lose
  depth, too.
- What X4Kit shows: BC4 as grey; BC5 with the third axis rebuilt from the unit length; half floats clamped to 0..1 and
  sRGB-encoded; alpha-only as white ink.

## Icons

Game data names a picture, not a file: `<icon active="ware_hullparts" video="..."/>` in wares.xml, `icon="ship_s_fighter_01"`
in a macro's `<identification>`, `<icon active="faction_argon" banner="..."/>` in factions.xml. (`video` is a macro
for the encyclopedia, not an icon.) The merged `libraries/icons.xml` maps the names; every DLC ships its own whole
`<icons>` file, which is appended.

```xml
<icon name="ware_hullparts" texture="assets\textures\ui\wares\ware_hullparts.tga" height="128" width="128"/>
<icon name="ship_*" texture="extensions\ego_dlc_split\assets\textures\ui\ships\*.tga" height="256" width="256"/>
<icon name="manager" active="manager_active" inactive="manager_inactive" selected="manager_select"/>
```

1. `texture` is a virtual path with backslashes, from the root also for DLC files (`extensions\<id>\...`). Its extension
   is that of the artist's source: 1393 `.tga` and all 119 `.png` entries that resolve are `.gz` on disk.
2. `*` in the name stands for what `*` in the texture stands for: `ship_` + macro name is the picture of that ship,
   `module_` + macro of a station module, `upgrade_` + macro of a weapon, engine, shield or turret; `*` alone covers the
   paint mods. The base and each DLC repeat the same patterns for their own folders, so a pattern applies only when its
   file exists. No name fits two patterns or both a pattern and an exact entry; X4Kit takes exact entries first, then
   the longest pattern.
3. An entry with `active` / `inactive` / `selected` names three other icons (41 entries); X4Kit shows `active`.
4. `width` / `height` are the size in the UI, not the texture's.
5. `customlogo_*` -> `logos\*.*` are the player's own files (`personal="true"`), not in the game's data; not resolved.

### What the game shows instead

- The UI's Lua asks `C.IsIconValid(name)` and falls back to `ship_notfound`, `module_notfound` or `upgrade_notfound` for
  the macro pictures (files `notfound.gz` in those folders) and to `solid` (a plain square) nearly everywhere else.
- A ware without its own `<icon>` has the one in wares.xml `<defaults>`: `ware_default`.
- `IsIconValid` only looks the name up (`1b2ea0`, `f56bf0`; **code**; names ignore case). A name whose file is missing counts as valid, so no
  stand-in is asked for, and **nothing** is drawn: an icon is a copy of an icon material with its texture swapped (`f56b50`, `f5a230`;
  **code**).

### Missing files of materials

**Code** (X4.exe 9.00):

- A texture is looked for as gz, dds, png, tga, jpg, gif, bmp (`10059b0`). When there is none the log says "Texture load error: missing or
  inaccessible file", and it is not tried again. A material draws only when all its textures are loaded (`101a4b0`, `f5b110`): **one
  missing texture makes every face of that material invisible**, without a stand-in. Whether passes with a material of their own
  (shadows) still draw it was not followed.
- An empty texture value leaves out that layer only ("using dummy for this layer", `f57db0`).
- An unknown material name becomes `dummy.dummy` (`f57b00`), an unknown shader a dummy shader (`f57c10`).

### Names without a file

74 in Egosoft's data, left over from older versions: the `waregroup_*_active/_inactive/_selected` set and its 13 state
entries (wares.xml groups use `be_upgrade_*` instead), 7 `licence_*`, 5 `enc_cluster*`, 4 `tradelocation_*`, `ware_money`
and 5 more. Three wares name icons that icons.xml does not have: `ware_nividiumgems`, `ware_workunit_busy`,
`ware_workunit_idle`.

### Look

Ware, ship class, faction and race icons are white shapes with a soft dark outline, made for a dark background; the
game tints them. On a light background only the outline carries them. The macro pictures (`ship_*_macro` ...) are
coloured renders with transparent backgrounds.

## In the editor

`host/gameicons.cpp` answers `icon.get {name, size}` with `{"png": base64}` or null and `icon.many {names, size}` with
`{"icons": [...]}` in the order asked; `size` (default 64) is the larger side at most. It starts from a mip at least
twice that size and averages down with premultiplied alpha, and keeps up to 32 MB of answers per game view. 1000 icons
take about 0.8 s the first time and 3 ms after. The page's side is `frontend/src/GameIcon.tsx`: names asked for in one
frame go out as one request, up to 64 each.
