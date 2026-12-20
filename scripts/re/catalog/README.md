# Catalog research scripts

- `catx.py` - a minimal .cat/.dat reader for quick looks without building X4Kit.
  - `python -I catx.py ls <file.cat> [regex]` lists size and path of matching entries.
  - `python -I catx.py x <file.cat> <regex> <outdir>` extracts matching entries from the .dat beside it.
