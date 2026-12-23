# Changelog

What changed for people who make mods with X4Kit. `scripts/deploy.py` takes the section of the version it releases as
the release notes, and X4Kit shows it next to the update.

## [0.9.1]

- Ships: turn the places of turrets, weapons, engines and shields in degrees, one by one or both sides together.
- Weapons and turrets: set how far they turn sideways and tilt up and down.
- The 3D view shows where a gun can fire: a glass dome that ends at the ship, and a small map of all directions with the
  share that is free. Red is where its own ship is in the way. Point at the map to see a single shot.
- Importing ships, modules and weapons: points can be turned in degrees.
- Fixed: a point of an imported ship that was moved, by hand or by an empty in the model, lost its direction. Read the model
  again to put it right.
- Large ships appear faster, and X4Kit needs far less memory: about 450 MB on the start page. Saving, removing and
  duplicating take a fraction of the time.
- What an author wrote into a patch by hand stays when a form or the file view saves: comments and conditions, too.
- Files are written so that a full disk or a crash leaves the old ones whole. A mod that brings X4Kit down twice is not opened
  again by itself.
- Edits are no longer lost: when two things are saved at once, when the game is read again meanwhile, when Windows shuts
  down.
- "Check" also names values that contradict each other. Refusals say what is wrong in your language.
- Another broken extension no longer keeps your mod from opening.
- Fixed: setting one of several numbers in a condition of a mission could make it impossible to save.
- Fixed: the steering jets of ships showed as white squares.
- Bugs and wishes: the start page and the status bar name a contact on Discord.
- The window can be made smaller, and more of it can be used with the keyboard.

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
