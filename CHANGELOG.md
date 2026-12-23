# Changelog

What changed for people who make mods with X4Kit. `scripts/deploy.py` takes the section of the version it releases as
the release notes, and X4Kit shows it next to the update.

## [0.9.0]

The first release.

- Wares, ships, stations, research, jobs, factions, NPCs, game starts and more as forms instead of XML. X4Kit writes the
  smallest patch that does it and checks it against your game.
- Ships and stations in 3D, with engines, weapons, turrets and shields to choose.
- Your own ships, station modules, docks, shipyards, bridges, cockpits, rooms, weapons and NPCs from GLB, glTF, FBX or
  OBJ.
- The galaxy as a map; missions as a course of steps; scripts as readable steps or as source.
- Every text in every language of the game, translated where it is used.
- An MCP server, so that Claude, Cursor and others can work in your mod.
- Works with X4 8.00 and 9.00: the forms follow the version of your game, such as the resources, which belong to the sector
  since 9.00.
- The tabs you had open come back at the next start.
- The research as a tree: what must be researched before what, with requirements set by drawing a line.
- Whatever your mod does not want can go from the game, and come back: "Remove from the game", "Restore".
- "My mod" sorts its changes into changed, new and removed; "Game files" shows the whole game or only your mod.
- X4Kit looks for its own new versions unless you switch that off. Nothing is installed without your click.
