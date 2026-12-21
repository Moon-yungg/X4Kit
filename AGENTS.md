# Instructions for AI coding agents

This file is for every AI agent working in this repo (Codex, Cursor, Copilot, Gemini, Claude, ...). The full project
rules are in [CLAUDE.md](CLAUDE.md); despite its name they apply to every agent, read it completely.

## Before you start

1. Read [docs/KNOWLEDGE.md](docs/KNOWLEDGE.md): what is known about the game, in which doc, how sure (**game** = seen
   working in the game, with a date; **offline** = checked against the installed game's data by x4kit-cli, not tried in
   the game; **research** = a hypothesis from data, nothing confirmed), and what is open.
2. Read the format doc of your topic in `docs/formats/` before decoding or writing anything.

## Keeping the knowledge (required)

Findings that only live in a chat, a commit message or a scratch folder are lost. In the same commit as the change:

- Put every finding into the format doc of its topic (`docs/formats/<topic>.md`, English), with evidence.
- Update that doc's `## Status` section and, when the level or open points change, its one line in `docs/KNOWLEDGE.md`
  (short: topic, doc link, level, open points; no details there).
- Research scripts go into `scripts/re/<topic>/` with a README; no hard-coded personal paths.
- A wrong statement is replaced (say what changed), not left next to the new one.

## Hard rules (details in CLAUDE.md)

- Never write into the game folder without the user asking; Steam verify deletes unknown files there. No game assets
  in the repo.
- Do not start the game or run in-game tests unless the user asks.
- Parsers treat input as hostile (`x4::Error` on failure).
- `build.bat` must pass and `build\release\bin\x4kit-cli verify --roundtrip` must stay "all good". UI changes also
  pass `npm run typecheck` and `npm run test` in `frontend/` and keep the editor rules in CLAUDE.md (UI thread, every
  string in every language, no bold, system file icons). Check the editor with `scripts/ui/drive.mjs`, in the
  background: never drive the user's screen, mouse or keyboard.
