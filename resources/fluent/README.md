# Fluent System Icons

The regular icon font, complete name/codepoint catalog and MIT license are vendored from
[Microsoft Fluent System Icons](https://github.com/microsoft/fluentui-system-icons).

The editor's build copies the font beside the UI as `bin/web/fluent.ttf` (`host/CMakeLists.txt`; the dev server serves
it from here, `frontend/vite.config.ts`), so it never depends on a Windows font version or falls back to a text/emoji
font. `frontend/src/icons.ts` names the glyphs the UI uses; their code points come from
`FluentSystemIcons-Regular.json` (`ic_fluent_<name>_20_regular`). Newer icons occupy the supplementary private-use
area, so code points are 32-bit. Keep the font and catalog from the same upstream revision when updating.

`glyphs.json` is the Qt editor's selection of action names (it generated that editor's glyph header, see
`legacy/README.md`); it is kept as a reference for the names the actions had there.

The font is for actions and controls only. File and folder entities keep their operating-system icons
(`frontend/src/fileIcons.tsx`); Fluent folder/document designs represent actions such as opening, creating and
restoring resources.
