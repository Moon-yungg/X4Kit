# x4kit-cli

```
x4kit-cli [global options] <command> [arguments]
```

## Global options

| Option | Meaning |
| --- | --- |
| `--game <folder>` | X4 folder; else `X4KIT_GAME`, else Steam (app 392160) |
| `--ext-dir <folder>` | another folder holding extensions (repeatable), e.g. a mods folder or a project's output |
| `--all-extensions` / `--no-extensions` / `--ext id,id` | which extensions are active; default: `enabled` in content.xml |
| `--nondiff append\|ignore` | an extension's whole (non-`<diff>`) XML file at a base path: append its root's children (default) or leave it out; see formats/extensions.md |

## Game files

| Command | |
| --- | --- |
| `info` | game folder, version, catalog and file counts, active extensions |
| `ext` | load order with dependencies, inactive extensions |
| `ls [text] [-l] [--patched]` | virtual paths containing text; `-l`: base size, source, `+ext` for each patch |
| `cat <path> [--raw] [--steps] [-o file]` | merged XML; `--raw` the base file only; `--steps` what each extension did (always shown on errors) |
| `extract <text> <out> [--merged]` | write matching files; `--merged` writes patched XML merged |
| `verify [--roundtrip]` | merge every patched XML file and report per extension; `--roundtrip` regenerates and re-applies each patch; exit code 1 on problems |

## XML patches

| Command | |
| --- | --- |
| `patch <base> <diff> [-o file]` | apply a patch, report per op on stderr |
| `diff <original> <modified> [-o file] [--short] [--replace-threshold N]` | generate the patch |

`<base>` and `<original>` may be `game:<path>`: the merged game file with the active extensions (use `--ext` to leave
your own mod out while authoring it).

Exit codes: 0 ok, 1 errors in the data (patch errors, verify problems), 2 bad command line.
