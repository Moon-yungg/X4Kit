# Changelog

What changed for people who make mods with X4Kit. `scripts/deploy.py` takes the section of the version it releases as
the release notes, and X4Kit shows it next to the update.

## [0.9.45]

- **The menus are in a new order:** 71 entries instead of 94, and nothing is missing. On the left what you change comes first, then below a line scripts, reports, your mod and the game files.
  Small lists that belong together are one entry with headings, e.g. "Resources", "Terraforming", "Loot", "Controls" and "Graphics".
  "Basic data" is gone: the rules of the game and statistics stand in "Game starts and rules", crew roles and posts among the NPCs, and how many missions are offered among the missions.
  "Interface" shows all its pages in one list. "Station planning" is called "Who uses which module" now. Ships, weapons and cockpits are imported with one button.
- **"How much it takes":** the value you change stands above the bars and can be typed there. Dragging no longer leaps where the guns pause to cool, and the bars keep their scale until
  one reaches the end.
- **Places for weapons of your own:** new ones take guns only, so each can get a weapon of its own in the game. Before, they took launchers, too, and the game gives all places that do the
  same weapon. For ships you already have, choose "all guns, no launchers" under "What fits here"; the place says so now.
- **Effects:** their page shows them in 3D as the form says, saved or not, as far as they consist of models; sparks cannot be shown yet. Sounds have a button to listen.
- **Where things stand:** the cameras behind ships are among the ships, "What a scan shows" among the rules of the game, and kinds of rooms and furnishings below the selection they are drawn from.
- **Advertising signs:** each stands singly below "Signs at stations" and "Signs at highways", with its 3D model, and all together in a table.
- **Furnishings and rooms:** their pages show in 3D what is drawn from a selection.
- **Station modules:** lockboxes and the points for scanning and docking are edited on the module's page, with numbers and letters on its 3D model. "Points on models" keeps only what is no module.
- **Sectors:** lockboxes can be put at a place of their own on the sector's page. The game's own sectors have none, but it reads them.

## [0.9.44]

- **Basic data, combat the player does not see:** "Turret damage to large ships" was described the wrong way round. The game multiplies the damage with it, so lower means that large ships last
  longer, and more than 100 % is possible.
- **Effects of shots:** the game's muzzle flashes of missile launchers can be picked, too, and any other effect a weapon has.
- **Places of jobs and stations in mods:** the sector of a zone is looked up on the map, no longer guessed from the zone's name.
- **Entries the game's files have twice** (some Kha'ak hits) are changed where they stand, so that the change counts.
- **Diplomatic events** that were taken out and put back stand in the game's script where they stood: nothing is left in the mod.
- **Ships of other mods that were made with X4Kit** show their places for equipment and their model's values while another mod is open, and their landing pads and movements can be changed.
- **New pages for what X4Kit could not change yet:** flight behaviour in combat, crew experience, assignments, lockboxes and other finds, what a scan shows, advertising signs, furnishing,
  limits of missions, statistics, news, notifications, story chapters, gestures, clothing colours, the start menu and its backgrounds.
- **Effects and sound**, a new area: effects and their parts, particles, engine trails, lens flares, fog, stardust, the sound of rooms and the camera behind ships.
- **Interface:** key bindings and steering for new players, graphics presets, fonts, mouse cursors and languages.
- **Skies** have "What gets written", too: the XML of your changes before you save. There and on every other page a click opens the file in "Game files", to edit it by hand.
- **Low windows:** arrows in the left bar show that there are more areas above or below, and nothing shows through below "Settings" any more.
- **Turrets folded in:** a box beside the 3D view shows turrets as they stand when there is nothing to shoot at, so that you can place them by that.
- **Jobs:** the help now says that a job fills up without a shipyard the first time.
- **Own films** for game starts: pick an .mp4 or .mkv (H.264) where the film is chosen.
- **Own diplomatic actions:** duplicate one of the game's; it does the same with costs, time, chance and texts of its own.

## [0.9.43]

- **Imported ships:** the places for weapons, turrets, shields and engines can be moved, added and taken out on the ship's page, as on every other ship. Reading the model again keeps them;
  "Reset the places for equipment" under "Change the import" puts them back to where the template has them on your model.
- **Equipment modifications of mods:** X4Kit offers them only for what `equipmentmods.xml` names them for: ships, engines, shields or weapons.
- **Effects of shots:** those that a weapon already uses come first in the list, then the game's others, and last what else mods bring.

## [0.9.42]

- **"How much it takes":** the card no longer loads forever on ships and shield generators of mods whose names do not follow the game's, nor on drones. The page now knows their
  size as the list does, so "How it flies" and "How it fires" compare them with others of their size, too.
- **Shields of a ship:** the card offers every generator that fits the ship, also when a mod gives its hulls and generators a size of their own.

## [0.9.41]

- **Things of mods whatever they are called:** bridges, rooms, software, equipment modifications, paint themes, music, effects of shots, containers, traffic groups, thrusters,
  and colours and symbols of factions of a mod are offered even when their names do not begin as the game's do. Ships, macros and pads are found in any folder of a mod.
- **Several macros or models in one file:** the size of a mod's equipment no longer comes from the first one in the file.
- **Cargo of ships:** when a mod's ship shares its hold with the one you change, X4Kit notices it wherever that mod keeps its ships, and gives yours a hold of its own.
- **Field of fire:** X4Kit looks for the ship in the way from the muzzles of the gun as it turns, as the game does, no longer from the point it turns about.
- **Try out:** shots leave the gun at its muzzles, one after the other, or from several at once when it has several barrels.

## [0.9.40]

- **Weapons, turrets, shields and engines of mods:** they are listed and can be edited whatever their ware is called. Before, only those whose
  id begins with `weapon_`, `turret_`, `shield_`, `engine_` or `thruster_` were.

## [0.9.39]

- **Missions:** a mission whose faction has no station in the chosen place no longer freezes the game while it loads. It looks again every
  10 seconds. For missions made earlier, add a delay of 10 s to the step "The offer".
- **Damage of guns:** when a mod gives a gun more barrels than its model has muzzles, only as many count as there are muzzles, as in the game.

## [0.9.38]

- **Does it reach my saved game?** Beside Save, X4Kit says whether a change works in a game you have already begun, only for what is new, or only in a new game. The tooltip says why. "My mod" has a sign at every change. Where nobody knows, it says so.
- **Your own worlds to terraform** (Universe): pick a planet, a world it begins like, the project it is complete with and the reward. X4Kit writes the mission.
- **Muzzle flashes and hits in 3D:** a weapon's effects can be watched, slowed down. Sparks, light and sound are missing.
- **Diplomacy:** how firepower, prestige and speed of a ship help an agent, and the experience levels.
- **Long pages** have a bar with the names of their cards: one click goes there, and it stays in sight while you scroll.
- **Make it where you choose it:** the lists for symbols, banners, start pictures, colours and music have a button for your own. It goes into your mod and is chosen at once.
- **Ships, stations and other large things** have "New…" in those lists. You make the thing on its own page, and X4Kit enters it in the form you came from.
- **Moons** (Universe, at a cluster): the moons of a planet stand below it and can be changed, added and removed.
- **Own music:** an .ogg or .wav file for a cluster or sector.
- Forms: shields and engines without a model of their own no longer show an empty 3D view, empty texts say "not set", numbers in tables are narrower.
- Diplomatic events show how they end: all answers side by side with their weights and the chance that makes, by
  itself and with the player's support, for every rank of the agent. The weights do not have to add up to 100. The page of one answer shows the chances, too.
- **How it flies** (ships): top speed, run-up, stopping distance, turning, nose up and rolling, each beside all ships of its
  size. Drag or type what you want, and X4Kit works out the value behind it. The exact values can still be set by hand.
- **How it fires** (weapons): damage per second with and without pauses for cooling, how long it fires before it overheats, range and speed of a
  shot, each beside all guns of its size. Drag or type what you want.
- **How much it takes** (ships and shield generators): the seconds shields and hull hold out against usual guns; size, number and shield can be chosen.
- **What it brings** (wares): the price as its ingredients and the profit, with handles for the minimum and the average price, and the profit per hour.
- **What comes out** (loot): the chance of each row as a bar to drag, ten rolled examples, and the shares of the contents.
- **So many fly** (jobs): number and limit as handles, beside what the other factions send out.
- **Models of X4 as a source:** "Import a ship" (and modules, weapons ...) also takes an .xmf file or the component's XML. The XML only says where the parts go, so its .xmf files have to
  lie beside it as in the mod. Paint, materials of the game and named points come along.
- Checking a station plan no longer crashes with very large modules (over 3 km), neither in the command line nor in the station designer.
- The figures of ships, weapons, shields, wares, loot and jobs were checked against the code of X4 9.00 and 8.00. Where 8.00 reckons differently
  (cooling of weapons, strafing, shields under fire), X4Kit follows the version of the game that is open. Corrected: beams, weapons without a stated rate of
  fire, beams that burn in pulses, damage that only counts without a shield, braking from boost and travel, several weapons cooling side by side.
- The bars of a diplomatic event can be dragged: "nobody steps in" sets the weights, "player supports" the extra weight of that answer.
- **New event** and **New answer** (Diplomatic events): your own event comes up between allies, friends, neutrals, enemies or at
  war; an event has room for three answers. Removing one of the game's events also takes it out of the game's draw.
- Diplomatic events and their answers are one list: the answers stand below their event. Likewise clusters and their sectors.
- **Tabs like in a browser:** a right click on a tab closes it, all others, those to the right or all, and opens closed
  ones again. Keys: Ctrl+W, Ctrl+Shift+T, Ctrl+Tab, Ctrl+T (start page), Ctrl+F (search in this view), Alt+arrows. All of them stand in the settings.
- **New cluster** and **New sector** stand above the list of clusters and sectors, too.
- The galaxy map moves and zooms smoothly in large windows, with all stations shown as well.
- Fixed: three diplomatic events of the game name their answers alike, and X4Kit always changed those of the first.
- Fixed: the first answer of a diplomatic event, removed and put back, came back in another event.
- Fixed: the balance of ships (Reports) stayed empty with an error as soon as a mod had an imported ship.
- Fixed: closing a tab that is not in front no longer flickers through it. X4Kit goes there only when it has unsaved changes to ask about.
- Fixed: the limit of the greenhouse effect of a world was changed in one of its two places only.
- None of this is tried in the running game yet.

## [0.9.37]

- **Jobs of a faction:** its page lists the ships it sends out and makes new ones: name, task, ship or size, where, how many.
- **New variant** of a ship: sturdier or faster, by the measure of the game's own variants.
- **Can it be built?** Every ship's page checks recipe, sellers, shipyards, price, licence and blueprint.
- **Media** (My mod): all pictures, sounds and films of your mod, what uses them, and which nothing uses.
- **Worlds to terraform** (Universe): the values each planet begins with and the projects it offers.
- **Weapons:** effects at the barrel and of a hit, disruption of the target, shots that burst in flight, speed after bouncing off.
- **Game starts:** the lines on the loading screen, known history, known wares. The events of the encyclopedia's timeline can be edited, too.
- **Search** finds things by the name of the mod they come from. When a mod is there twice, the message says which folder counts.
- None of this is tried in the running game yet.

## [0.9.36]

- **Terraforming** (Universe): all 107 projects with price, wares, drones, duration, conditions, effects and side effects, and the values of the worlds with their steps. A copy of a project is offered wherever the original is. A savegame takes a changed project only when its version is raised.
- **Diplomacy** (the area is now called "Factions and diplomacy"): actions, events and their answers, gifts, and the rules behind them: costs, duration, chance, risk, how much dearer it gets with influence.
- **Rules of the game** (Basic data): the values that hold everywhere and are asked for most, on one page: loot, mining, workforce, building, recycling, highways, scans, the equipment of other ships, and combat the player does not see.
- **Ships:** turning at speed, software, prestige.
- **Weapons and missiles:** shots that go through, bounce off, stick or repair, recoil; missiles that follow their target, fly as a swarm, spread over several targets or can be targeted.
- **Engines:** braking and strafing at speed.
- None of this is tried in the running game yet.

## [0.9.35]

- **Cargo capacity of ships:** a ship's page has it under "Hull and crew", with the kinds of wares it can load. If other ships have the same hold, the changed one gets its own; ships that already fly in a savegame then keep the old one. Not tried in the running game yet.
- **Storage modules:** their storage space takes whole numbers only. The game does not read "7000.5" and would make 10 of it.

## [0.9.34]

- **Your own announcements:** the speaker beside a ship's model name, or the name of a ship or station in a game start, is for what the ship's computer says. Choose a sound file or record it with the microphone, for all languages or each its own. X4Kit makes the game's files of it. Not tried in the running game yet.
- **Stations of your own:** Stations > Station plans builds one in 3D. Choose a module at the left, click a ring, and it docks there, or drag it into the picture. Turn it, dock it with another of its points or elsewhere, move it freely, remove it. "New station plan" starts empty; the plans of the game can be changed or duplicated. Your plan can then be chosen for a station of a game start.
- **Snap on and off** in the station designer, with the X key: modules dock by themselves near a free point and turn in steps of 15 degrees (or the number you enter), or stay exactly where you put them. R turns the chosen module, Del removes it.
- **Several modules at once:** Ctrl and a click, in 3D or in the list, chooses more of them; they are moved, turned, copied, mirrored and removed together. Ctrl+D puts the same once more beside them, ready to be dragged into place.
- **Copy and mirror:** a module with everything that hangs at it, once more at another ring or on the other side.
- **Imported ships with the template's cockpit:** there is room to stand up and to climb in; the hull was solid there. Import the ship again to get it.
- **Bent superhighways:** a hint says that the map in the game draws only a simple bow from entrance to exit; the bends show when you fly through.
- **Turrets and shields** of station modules are chosen by group and shown in 3D, for one module or all of its kind.
- **What a station comes to:** material, price and build time, what it makes and needs per hour, workers, places to live and storage. Modules that run into each other are framed in red.
- **Import from the game:** the plans you saved in the game's own station planner become plans of your mod.
- **Whole stations in 3D** show tilted modules the right way round.
- **Game starts:** cargo of the player's ship and of further ships shows in the form again and stays there when you add more. It was saved but not shown, and each new ware took the place of the one before.
- **Ships in 3D:** in the large view the places for equipment and the landing pads stand beside it, so turrets can be placed by numbers there, too.
- **3D views:** moving the view with the middle mouse button no longer scrolls the page as well.
- "Check" tells when a mod is used unpacked from the game's folder and lacks texts in other languages (the game shows `=ReadText...=` then).

## [0.9.33]

- **Game starts:** cargo for the player's ship, further ships and own stations; a manager and a heading for own stations; the factions the player knows from the start.
- **Wares:** recipes show the extra output with a full workforce, and their tags.
- **Loot lists:** a box can hold one ware directly, without a loot content of its own.
- **Systems and sectors:** sun, surroundings and what the encyclopedia says about each planet (kind, surface, atmosphere, settlements); the licence needed to enter a sector.
- **Mines** have their damage, trigger and pursuit distances, ships whether they can be boarded, licences up to which level scanning is allowed.
- Turrets and shields of a loadout without a number: one is shown per group, as the game does, not a full group.
- **Pictures of the interface:** a picture of your own for a ship, module or upgrade shows. Until now the entry stood behind the game's pattern for these pictures, so the game kept its own. Replace such a picture once more in an older mod.
- A damaged collision shape in a mod no longer ends X4Kit.
- `entity gamestart --new` of the command line works.

## [0.9.32]

- **Game starts:** further ships have a pilot now, with race, name and skills, as the first ship has.

## [0.9.31]

- **New factions:** "New faction" on the faction page makes one that lives. Give it a name, a ship prefix, a colour and its home sectors, and choose a faction of the game as the template. It gets ships, start stations, factories, jobs, crew, relations and a logic of its own, and all of it can be changed afterwards. Which station stands in which sector is suggested, and yours to change. Deleting it takes everything along. It appears in a new game; not tried in the running game yet.
- "Duplicate" on a faction still copies only the faction itself.

## [0.9.30]

- **Stations on the galaxy map:** "Stations at the start" shows shipyards, wharfs, equipment docks, trading and defence stations, pirate bases and others with the game's symbols, where they stand. Each kind can be switched off; faint ones get their place from the game.
- **The galaxy in 3D:** "3D view" on the galaxy map. The game's galaxy is flat, so the height tells something: resources, stations, sunlight, economy or security. A click chooses as on the map, a double-click opens the place in 3D.
- **A cluster in 3D:** its sectors where they lie, with gates, stations and superhighways, also with changes that are not saved yet.
- Equipment docks no longer count as factories in a sector's list.

## [0.9.29]

- **Fixed: "Wireframe" could freeze the whole computer with large ships.** Every part of a model got a copy of all lines, many gigabytes for a carrier. All parts share one now, and dense models show as faint lines instead of a solid blot.
- **Highways have a look to choose:** the signs along the road (ring or mast), entrance and exit, for each highway or all at once: on the pages of sectors and clusters, or on the model's page. The game puts up signs only near stations. Not tried in the running game yet.
- **Own models for highways:** import signs, entrances and exits like gates, in "Gates and highways" (before: "Gates and accelerators"). Each model's page lists where it stands and gives it to gates or highways, one or all.
- **Gates show where they look:** an arrow in the sector's view. Turn a gate by its handle, by a number or to the sector's middle.
- **A sector in 3D:** "3D view" on a sector's page shows its gates, stations, fields and highways to turn round, with changes that are not saved yet. The page's view from above shows the highways too.
- **Resources on the galaxy map:** numbers in every sector, one colour for each resource: how much there is, how fast it is mined, or after how many minutes it comes back. Single resources can be switched off, and pointing at a sector tells all of it.
- The lines on the galaxy map run from gate to gate, where the gates lie in their sectors.
- Fixed: "Whole sector" and "Whole cluster" on the views from above did nothing.
- The command line has all of it: `map highways`, `highway-look`, `gates`, `gate-look`, `turn`; `map` says how much a sector's resources hold.

## [0.9.28]

- **Star systems:** several clusters can be one system, like Second Contact. On the map, choose a sector and "Add a cluster to the system"; the cross beside a cluster takes it out again. The clusters share the name, the gates between them become accelerators, and the map draws a border around each system. Also `x4kit-cli map --systems` and `map system <cluster> <with>`. Not tried in the running game yet.
- **A sector from above tells gates, accelerators and superhighways apart** (dot, diamond, ring) and lists them as "Connections". A new gate offers only sectors it can lead to.
- **Superhighways:** join two sectors of a cluster, on the map, on a sector's page or with a new sector. Their ends can be moved in the sector, and the page of the cluster shows their course: straight by itself, or bent through points you drag. The game's own ones can be changed and taken out, too. Not tried in the running game yet.
- **Gates, accelerators and superhighways can lead elsewhere:** "Leads to" on a sector's page. Your end stays where it is.
- **Gates and accelerators have a model to choose,** each side its own. Without a choice it fits the star systems; a chosen one stays.
- **Own gates and accelerators:** "Gates and accelerators" in "Universe" shows the game's six models and imports yours (`.glb`, `.gltf`, `.fbx`, `.obj`). It takes the place of the frame; the opening ships fly through and its effects stay. Then choose it for a gate on a sector's page. Also `x4kit-cli ship import ... --kind gatemodel`. Not tried in the running game yet.
- A sector's page links to its cluster and to the map, the map's side panel tells what belongs to the sector and what to the cluster, skies stand below the clusters, and the galaxy map is the first entry of "Universe".
- The command line has all of it: `map way`, `ways`, `bend-way`, `lead`, `model`.
- **Everything can be edited without an open mod:** X4Kit asks for one when you save. The views of sectors and clusters, duplicating, removing and the choice of a sky were locked until then.
- Fixed: a gate into a sector without any connections yet (some mods have such) led nowhere.

## [0.9.27]

- Fixed: X4Kit could crash or read wrong data in a few places: when saving texts of a mod that has a `t/0001.xml` beside files per language, in the lists of voices and of characters, and with a mission's texts.
- Fixed: saving a sector's resources unchanged could add asteroid or gas fields to its cluster where the game has none.

## [0.9.26]

- `entity --audit` and the editor know the yields, sizes and mining speeds a mod adds to `regionyields.xml`: they can be chosen for a sector's resources and are no longer reported.
- `verify` tells what is wrong in a mod's `t/0001.xml` once, with the languages it stands in for, not once per language.
- `verify` says when an ambiguous patch is `silent`: the game skips it as well, but its log does not mention it.

## [0.9.25]

- **Mods made with the X4 Sector Creator can be edited:**
  - Fixed: after changing one name, all the others read `=ReadText...=`, in X4Kit and in the game. A mod this happened to heals with the next name you save, or when it is built.
  - Their clusters and sectors are in the lists and can be chosen, for a game start for example. They were missing, and an own sector in a cluster of the game counted as a cluster.
  - A mod with a whole `index/macros.xml` can be saved ("a whole file, not a patch"). Its entries stay as they are.
- **New game start:** a button above the list makes one, plain or from a template. Then choose its sector, also one of your own. Not tried in the running game yet.
- **Fixed: thrusters in a game start.** Another ship gets the ones of its size, also when it is your own or comes from a mod; the list to choose from was empty for those.
- **My mod shows the folder your changes are saved in.** "Work on a copy" copies the whole mod into another folder and goes on there, so the one you opened stays as it is. Also `x4kit-cli copy <dir> --to <folder>`.

## [0.9.24]

- **Weapon places, shields, engines and landing pads of the game's ships can be removed:** the bin beside each place takes it out, with its twin on the other side while "Mirror" is on, and it stays in the list to be put back.
  Places for equipment go for all variants of the hull, landing pads for this ship only. The last engine stays.
  Where a pad fills an opening of the hull (Behemoth), the opening shows once it is gone. Not tried in the running game yet.
- **Fixed: a mod's own ship that another active mod patches could not be opened** ("no such file (or only patches for it)"), neither its page nor with `entity ship <id>` or `entity --audit`.
- `entity --audit --all` names every example, not six a line.

## [0.9.23]

- **Every page checked against the game:** each field against all values the game, its DLCs and a large mod have in it, and one or two pages of every kind by eye. What did not fit is fixed:
  - Licences: all 19 of the game are in the lists with their names (six were missing), and those of your mods, too. The faction page suggests them.
  - Recipes: ways of building that a mod brought can be chosen, also for a faction.
  - Asteroid fields and nebulae show the height of a cylinder and the sides of a box, not only a radius, and those with holes cut into them show their size at all.
  - Belts of the Boron sectors are drawn in the view from above and can be bent. They were a dot without size, and changing one broke its shape.
  - The licences of a faction are readable again on narrow windows: the price was squeezed to a few pixels.
  - Movements of a ship's parts may take up to an hour: the game has some longer than the minute X4Kit allowed.
  - Values mods write a little differently, such as "0.75 " or "class.ship_m", are read as the game reads them.
  - Modules of a mod that stand in its own folder for one of the game's open again.
- **`entity --audit`** repeats that check, for the game and for your mod.

## [0.9.22]

- **Fields say what is in them:** click a field in the view of a sector from above and tick its resources, only ore for example, and set its size. That works for the game's own fields too, and changes only this
  one. A field can be duplicated. Below stands how much of each resource there is in the whole sector (X4 9.00): it comes and goes with the fields, and the game spreads it over all fields that hold it.
- **Belts can be bent:** click one of the game's curved fields and drag its points; a double-click on the line adds one, the plus at its ends makes it longer, two handles set how it curves, and points smooth themselves until you bend them by hand.
  Thickness and the height of each point can be set, and a round field can be turned into a belt. Belts the game has turned are drawn as they lie now. Not tried in the running game yet.
- **Fields of the game can be moved and taken out** like the mod's own, and come back with one click. A field that fills the view is clicked first, then dragged.
- **"Where the resources lie" is a checkbox now,** "Keep the deposits near the middle": only sectors whose fields reach far beyond them need it, such as Saturn's rings.
- **Unpacked mods whose folder is not named like their id,** such as Workshop items (`ws_...`), are read right as a project: the folder is the one their own index names, and they are built under that name.
  Before, their models and sectors were not found.
- **`map fields` says what it looked at:** "6 sectors checked, 0 without a field", with notes about what could not be read or checked. It exits with 1 when a sector has no field.

## [0.9.21]

- **A sector from above, on its page:** its gates, superhighways, stations, asteroid and gas fields, to scale. Drag a gate, a station or a field of your mod, or type its place and height; build a gate to any
  sector, add a station like one of the game's or a field, take one out. It is saved with the page's other values, "Original place" puts something of the game back. X4Kit leaves fields where you put
  them; "Place fields automatically" hands them back. Not tried in the running game yet. Command line: `map plan`, `map place`, `map unplace`, `map place-anew`.
- **The sky of a sector on its page:** which sky its cluster shows, with a click to change it. "Planet of the sector" was only about workers and is called "Workers from planets" now; the cluster's planets
  can be chosen there instead of typing their internal names.
- **Resource fields fit the areas (X4 9.00):** a sector with medium, large or huge resource areas gets two to four asteroid or gas fields of a kind instead of one, so that miners and the look
  spread out (the amount is the same: X4 gives an area its whole amount in the part that lies in a field). Fields that lie on each other, because the sector left little room for its
  resources, part when you give it more. Scrap gets a wreck field, too; Kha'ak scrap has none that fits, and the map no longer offers to add one.
- **No red message about a landing pad of another mod:** a tab left open from it now says on its own page that the pad is not there.

## [0.9.20]

- **A place of the map as a template:** "Use sector as template" and "Use cluster as template" on the map make a new cluster from an existing one, at a free place you click. Sky, sunlight,
  economy, security and resources come along, and if you tick them the stations and the jobs that belong there. The sectors of a cluster stay joined by their superhighways, and highways inside a
  sector come along. Stations that are one of a kind or part of a story are not copied, and neither are gates: build one next. Not tried in the running game yet, so tell me how it goes.
  Command line: `map template`, `map copy`.

- **Resources in a new sector can be mined (X4 9.00):** resources you gave a sector stayed empty, because X4 only fills them where the sector also has an asteroid or gas field for them. X4Kit
  now places the fitting fields when you save a sector's resources, and takes them out with the resources. For a sector you made before, the map and the checks of "My mod" tell you, and "Add the
  missing fields" on the map puts it right. Try it with a new game first; whether a running save picks the fields up is not known.

The whole kit was checked for changes that get lost, reach something else or leave something behind, by random sequences of changes, copies and resets on the game's data (`x4kit-soak`), and
area by area.

- **Other mods that load after yours:** their values no longer get into your mod when you save something in the same file, and your earlier changes there stay. If you change something such a
  mod brings, your mod now loads after it; until now the change had no effect.
- **Copies of copies** no longer share their places, pads or projectile with the copy they were made from. A copied ship keeps the hangar you gave the original, and nothing stays behind
  when both are gone.
- **Two variants of a ship open at once:** saving the second one no longer takes back the places you added in the first.
- **Closing a comparison table or the research tree** without saving no longer drops the edits of pages that are still open.
- **Saving while another mod opens** is refused instead of writing into that mod.
- Resetting a value you added leaves no empty lines in the mod, and saving a value as it is no longer creates files.
- Two changes in a patch you wrote by hand can be reset together, and your comments in it stay.
- "Duplicate" is gone from clusters, sectors and coloured places: the copy was one of nothing. New ones are made on the map, also from an existing one.
- **Map:** a cluster cannot come back to a cell where another one lies by now; a new cluster and its sector have names of their own; taking out a cluster stops when a station of the game was moved into it;
  a cluster you put back no longer has a sky you deleted meanwhile; the picture of a sky you tried goes with it; a sky you moved and moved back leaves nothing in the mod.
- **Unpacking** a mod whose later catalog deletes files no longer leaves empty files that stop it from being packed again. Packing into the mod's own folder is refused, and building for one X4 version
  works with a write-protected `content.xml`.
- Command line: removing a mod whose files are in use leaves it whole; nothing is written into packed mods; `entity ship <imported> --remove` takes its models and textures along; `motion list` works again.
- **Imported models:** what copies still use is no longer removed, X4Kit names the copies instead; importing again brings copies up to date; ways in and out of a landing pad follow a pad imported
  again; a copy moves its parts as the original does and keeps its cockpit.
- **Texts:** a new description for a copy leaves the original's alone, and the other way round. A text that a menu, a panel or a Lua file of yours names stays when the last page with it goes.
- **Missions, menus and panels:** a mission's briefing follows when you reword a step's task; removing a menu or panel leaves texts alone that something else still uses; one broken note no longer
  makes the others disappear with the next save; saving a mission or script as it is writes nothing. "Texts of your mod" counts uses in the whole mod, not only in scripts.
- A ship of the game that you renamed, took out and put back has its old name in space again, too.
- **Equipment modifications:** "Reset to game" takes changed extra effects back, too. Until now they stayed changed. One for engines, shields or
  ships that you took out comes back into its own group.
- A copy of an imported ship, or of a copy, has a picture in the game's menus.
- A new sector for a game start takes effect also when the start named a zone (command line and MCP).
- "As in the game" at a landing pad resets both sides if you move them together. A word typed into a list of tags counts without Enter.

## [0.9.19]

- **Copying a ship you changed first:** new or moved places and landing pads now belong to the copy, too. Until now it shared them with the original and lost them once you reset
  that one. The same for a weapon's projectile. The order no longer matters: change then copy, or copy then change. Thanks to Newton.
- Command line: `shapes` counts the shape of a wreck as in use, and no longer those of parts that nothing can hit or that take their shape from another model. Thanks to Torsten.

## [0.9.18]

- **Skies of your own:** the new category "Skies" under "Universe" shows the sky of every cluster in 3D, seen from the middle as in the game or from outside. Change it as it is, for the
  clusters that have it, or build one of your own like it:
  move, turn, resize and remove planets, moons, rings and nebulae, change the colour and brightness of the sun, and give any cluster the result.
  "Reset to game" brings a changed one back.
  Take planets and nebulae from other skies, or bring your own: a planet from a picture (with lights at night, relief and atmosphere), a picture in the sky or all around it, or a 3D
  model (GLB, glTF, FBX, OBJ). Own skies are tried in the game, a changed sky of the game is not yet, so tell me how it goes. Command line: `sky`.
- **Another sky for any cluster:** "Sky" on the cluster's page, or "Change the sky" on the map, gives a cluster of your mod or of the game the planets, sun and nebula of another
  one, or a sky of your own. All sectors of a cluster share one sky. For a cluster of the game only the view changes: its missions and terraforming stay, and one click brings the
  original back. Not tried in the running game yet, so tell me how it goes.
- **Add a value:** pages left out what a ship, weapon, engine or module does not have a value for, such as the factors for shield capacity, shield recharge and weapon heat, and there was no
  way to add it. "Add a value" at the end of a card now lists what is missing. Thanks to bardman2341.
- **Game starts with a sector of your choice begin again:** X4 went back to the main menu ("Player sector ... not found"), because it knows the names of places only in lower
  case there. If you have such a start, change anything on its page and save: that puts it right.
- **Imported models:** objects that are turned or mirrored in the file are lit from the right side now. Their shape was right, their shading was not: import such a ship, module or pad
  again to get it. A model of yours that has only unturned objects is as it was.
- Command line: negative numbers work as values (`map new-cluster Name -5 5 ...`).
- Command line: `verify` and `check` warn again about whole files at paths like "extensions/ego_dlc_boron/libraries/rooms.xml", which the game never opens, and say where
  they belong. `shapes` marks old collision shapes that no part uses: those are harmless, as the 20 of the Timelines DLC. Thanks to Torsten.

## [0.9.17]

- **Landing pads on any ship:** "Add a landing pad" on a ship's page, choose the size, click the spot on the hull. Move, turn and mirror it like
  the places for equipment, and choose what it looks like. A ship without a hangar gets one along with it. X4Kit warns where the ship stands in
  the way of those that land. Small ships work as carriers, too: X4Kit then also adjusts the game's two docking orders in your mod.
  Tried in the game with pads for S ships on a fighter and a destroyer; pads for M ships are untested, so tell me how it goes.
- **How ships come to a landing pad and leave it:** choose a pad and drag its approach and departure point in the 3D view, or give it a flight path with
  numbered points you can insert, move and remove. It applies to this ship only or to all ships with that pad, and one click brings the original back.
  Pads with several landing places work, too: change one place or all of them at once, on the ship's page or, for all ships, on the page of the pad.
  Not tried in the running game yet, so tell me how it goes.
- **Landing pads of your own:** the new category "Landing pads" under "Ships and equipment" shows all pads in 3D, with their landing places, approach and departure points
  and a ship of your choice standing on them.
  Build one with your own 3D model (GLB, FBX, OBJ) round the game's platform or instead of it, or an invisible one for an opening in the hull, for ships of
  size S or M. Save a pad of the game as a 3D model, work on yours in Blender and see every save at once. Not tried in the running game yet, so tell me how it goes.
- Landing pads are chosen in a window with a 3D preview. Some pads of other mods are invisible, because the hull itself has the opening: those are marked,
  and a frame shows where ships stand.
- The side buttons of the mouse go back and forward through the tabs, as in a browser.
- How many S and M ships fit inside a carrier, destroyer or any other ship with a hangar can be set on its page, under "Hull and crew".
  Only that ship changes, although the game shares one hangar among many. 0 means no limit. Not tried in the running game yet, so tell me how it goes.
- Engines, turrets, shields and weapons that a mod wrote without the word "component" can now be chosen on its ships, too: with the Star Wars
  mod nearly every engine was missing, so the list of engines stayed empty.
- Command line: `shapes` names the collision shapes for X4 8.00 and also reads installed mods with catalogs, one or a whole folder of them ("shapes <game>/extensions"):
  X4 9.00 can crash on those. `verify` and `check` no longer call new files under another extension's path "patches without a base file", and `macro --check` marks
  the right one of two entries with the same name. Thanks to Torsten for the report.
- What a changed value was is now marked "Original" instead of "In the game".

## [0.9.16]

- **X4 9.00 crashed on ships, station modules, weapons and rooms with models of your own** made with X4Kit: 9.00 stores collision
  shapes differently from 8.00, and X4Kit still wrote the old way. It now writes what your game reads. A mod you already have shows a
  notice in "My mod" and in the check, with one click to convert it; then build or install it again. Tried in the game with an imported ship.
- Mods with models of their own: "Build" and "As ZIP" ask whether the build is for X4 8.00 or 9.00.
- Main guns (weapons of size L and XL) for the pilot on any ship: "Add a place" now offers them, and "What fits here" says which ones the
  place takes. Tried in the game with a destroyer's gun on a small freighter; XL guns are untested, so tell me how it goes.
- Sizes made for larger ships are marked "may be too large" when you add a place, and at the place itself. You can add them all the same.
- Mods that Vortex deploys as links are read in full: before, X4Kit listed them in the settings, but their ships, wares and other files
  were missing.
- What you add to a mod (copied ships and wares, texts, pictures) no longer hangs on an entry of a DLC or another mod you have installed.
  Before, players without that DLC or mod could miss it. Saving an older mod again puts it right in the files X4Kit wrote itself.
- The mod check names ships, wares and other things that still hang on a DLC or mod yours does not require.

## [0.9.15]

- The movements of ships, the game's and those a mod brings, play on their page: landing gear, canopy and ramp, docking and turret hatches, below the 3D
  view, at the speed they have in the game, with a slider for every point in between.
- And they can be changed: how long each takes there and back, how far each part goes and turns. The 3D view shows it at once, "As in
  the game" takes it back. All ships with the same model share it. The game sets them off as before (landing, docking, flying
  off); a changed movement has not been tried in the running game yet, so tell me how it looks.
- "Movements" and "Places for equipment" below the 3D view start folded; what you open stays open.
- A new turret on a large ship can have a new medium shield of its own: set the shield down beside it, or choose the turret under
  "Same group as".
- A mod the game cannot find is no longer passed over in silence: the search and the settings name mods whose folder lies one level
  too deep in "extensions" or whose content.xml is broken.

## [0.9.14]

- Before you delete something, X4Kit shows what still names it: ships, wares, jobs, game starts, missions and more, by name, each
  a link to its page. The red warning comes only when something really loses by it.
- Ships, weapons and modules say what stays: the model remains in the game, and jobs or missions that name it can still use it.
- Every page ends with one card "Used by": ships, wares, jobs, scripts and all else that names it, with icon and kind, to filter by
  kind and to open. It takes the place of "Used in scripts". What stands only in the game's files is one folded line.
- The mod check reports what your mod removed and other things still name.
- Deleting a cluster names the clusters its gates lead to and the things of your own mod in it, not only their number.
- A mission whose mod does not bring the text of its name is called by its script instead of "=ReadText999840-811110=".

## [0.9.13]

- Imported ships can have moving parts of your own: folding wings, a ramp, a turning dish. Choose when an animation of your file
  plays (on landing, while the travel drive runs, while it boosts, always, or when a script asks for it), or let an object turn
  and shift without one. "Show it moving" plays it in the 3D view. The import page has it under "Movements of your own".
- Docks and shipyards can get a floor of your own to walk on: name objects "floor", or choose it on the import page. X4Kit
  says when nobody gets there from the landing places: a step too high, a slope too steep, a gap. Not yet tried in the game.
- "From inside" and "Walk around" in the 3D view of docks, too.
- "Walk around": doors open when you come near, as in the game; hatches, ramps, lockers and shutters open with E.
- Fixed: "Walk around" took seconds in small cockpits and could begin on the hull outside. Without room to stand you stay in the seat. When you stop, the camera goes back to where it was before.
- 3D views always show how to move at the bottom; the whole list behind "?" stays open until you close it.
- Fixed: names in the steps of a script stood in German quotation marks in every language.
- All input fields were gone through. Shares are percentages (50 % instead of 0.5); fields with a fixed range have a slider and a box
  for the exact value; a value outside the range is refused with the reason, in the compare table too.
- Many text fields are now a yes/no switch or a choice from the game's data: licences, factions, stations, production methods,
  containers, job tasks, ship types, and the settings of script steps. Unset fields say which value the game takes instead.
- Clearer labels where two fields could be mixed up, and units (Cr, px, s) where they were missing.
- Fixed: starts of mods with a main galaxy of their own could not change their place, further ships and stations.
- Fixed: the times of an imported animation could not be corrected without its preview.
- Fixed: a cluster's factor above 1 was refused, although the game has such values itself.
- Clusters of the game and its DLCs can be deleted, on the map and on the cluster's page. A warning first shows what hangs on it:
  game starts, missions, stations, jobs, gates. "My mod" puts it back with its gates and stations. Not yet tried in the game.
- Fixed: taking a cluster of another mod off the map left the gate in the neighbouring sector standing, leading nowhere. To
  repair an older removal, put the cluster and its gates back in "My mod" and take it out again.
- Fixed: colour codes of the game's texts showed in scripts, missions, tooltips and lists. Names are edited without the codes
  and keep their colours.
- "Both sides together" is now called "Mirror"; "There is no room to stand in here" stands in the 3D view.

## [0.9.12]

- AI scripts can be changed, and new ones made: what ships do, what they react to, and orders of your own for the ship's menu. Every
  part says what it is for, and names of scripts, orders and shared reactions are offered and linked. X4Kit raises the script's
  version and marks new steps by itself, so ships in a saved game go on where they were; it warns when an edit cannot keep that.
- Look at cockpits, bridges and rooms from inside: a page of its own under "Ships", and "From inside" in the 3D view of every ship.
- "Walk around" puts you on foot in there: W A S D to walk, Shift to run, Space to jump, C to crouch, with floors, stairs
  and walls and at the height and speed of the game; Esc ends it.
- Fly through every 3D view as in Unreal Engine or Unity: hold the right mouse button, look around with the mouse and fly with W A S D
  (Q and E down and up, Shift faster, the wheel sets the speed). The view is now shifted with the middle button. "?" shows the keys.
- Which rooms and corridors are found on whose stations and ships can be changed: "Kinds of rooms" and "Room selections" under "Stations".
- "Try out": the travel drive speeds up as the game does it.
- Paints show on a ship of your choice, with every change at once. Their pattern is picked from pictures, its colour with a colour picker.
- "As ZIP" in "My mod" makes one file of your mod for Nexus, a forum or friends. It holds nothing about your computer.
- Searching for something of a mod that is installed but not loaded now says so, and why, e.g. another mod it needs is missing.
- Extra effects of equipment modifications can be added, not only removed: X4Kit offers those that suit the piece. The same goes for
  other lists that had no "Add", such as the names of a crew role by skill.
- A number field you empty is "not set" again; it said "This is not a number." before.
- Large ships and stations show whole in 3D, docking bays included, and in finer detail: what repeats is loaded once. Two of the
  game's largest stations, which were "too large to show", can be looked at now.
- Fixed: animations of your own (also those from the webcam) distorted the arms and legs of Split and Teladi. Import such an
  animation again to get it right.
- Fixed: headgear and other rigid parts of a character stayed where they were when it moved, in the preview and in the exported file.
- Corridors and some rooms are no longer hidden inside a pink box in the 3D view.

## [0.9.11]

- Turrets on small (S) ships can fire. The game gives ships of that size no defence officer, and only that officer gives turrets
  their targets: a turret added there folded out and never fired. X4Kit now adds the officer when you save a small ship with a
  turret. The mod check names such ships made before: move one of the turrets a little and save.
- Imported ships can keep moving parts: landing gear, canopy, ladder, docking and turret hatches. Choose under "Moving parts" which
  piece of your model takes over which part of the template, or name the objects like the parts in your 3D program. Exporting a ship
  of the game gives you its parts with the right names and joints.
- Open in Blender: on the import pages, in the lists of your imported models and on your imported NPCs. Every save in Blender
  (Ctrl+S) shows in X4Kit at once, on the import page as well as in your mod. "Rework it in Blender" starts from the ship, module or
  weapon of the game you chose as the template. Your own file is never changed; Blender's files lie beside it as `<name>_x4kit`.
- Fixed: `x4kit-cli check` stopped with an error for mods with an imported ship.
- A mod you open is shown even when it needs an extension that is not installed. Until now nothing of it appeared, not even its
  ships. The start page, "My mod" and the check now say what is missing, and that X4 does not load the mod without it.

## [0.9.10]

- Every field now says what it does in the game, what a higher value changes and what happens when it is empty: rest the mouse on its
  name. The columns of lists and reports do so, too. The texts come from a look into X4.exe 9.00, the game's schemas and its files.
- Many new fields: how a modification's extra effects are drawn; shield disruption, damage to equipment and lock-on angle of
  weapons and missiles; factors a ship puts on its weapons and shields; sunlight, economy and security for a whole cluster; music and planet of a
  sector; money, building style and licences of factions; how many NPC ships and stations a game start keeps; and more.
- Fixed: a job or station copied into your mod now also works in the game's own sectors. Until now the game looked for its place only in
  sectors your mod brings. "Worth a look" in the reports names those you made before: switch off "Only where its own mod or DLC is".
- Turrets stand ready to fire in the 3D view instead of folded or half folded (Boron and Paranid ones, for example), and their firing
  arc begins at the gun. Parts with a place of their own within the model stand where the game puts them.
- Animations fit the character that plays them: the length of the bones comes from its own skeleton, as in the game, and several
  sounds that share a shape of the mouth are mixed as the game does it.
- Fixed: taking out a wait or a list of actions in a script could leave two lists in a row, of which the game reads only the first.
- X4Kit's patches now follow the game in rare cases, too, after a check of thousands of patches against the game's own steps:
  a value of nothing but spaces, a text with "&", and names with a prefix did not arrive in the game as shown.
- Fixed: one broken patch of a mod made X4Kit lose the whole file. The game skips only that patch, and so does X4Kit now.
- XML the game cannot load (a bare "&", "--" in a comment, an attribute written twice) is named with its line: in "My mod", in the mod
  check, and when you build. Until now X4Kit read some of it without a word, and in the game nothing of it worked.
- Fixed: an empty patch in a mod could not be edited; `silent` and Windows line ends in an author's patch are kept.
- Linux: where the 3D views do not start ("Error creating WebGL context"), X4Kit now tries other ways by itself and remembers the one that works.
  It may restart once or twice right after the start. `--graphics x11` or `--graphics software` chooses by hand.
- "Reload rate" and "Reload time" of a weapon are gone: with a projectile they do nothing.
- "Try out" flies more like the game: a push sets in and fades as gently as the ship's jerk values say, when it speeds up, boosts and
  brakes. "Reaches it in" and "Stops from it in" count that, so heavy ships show longer times than before. Change the jerk values
  in the ship's form and feel the difference at once.
- Parts of weapons that turn round several axes, or round the upright one, stand as in the game.
- A mod that asks for another version of the game or of an extension than there is, too old or too new, is named in the warnings.
- `{,123}`, a reference without a page, is only filled in for spoken lines, as the game does. Elsewhere you now see it as players would.

## [0.9.9]

- Fixed: ships and other models of some mods (XUP, for example) were drawn without their hull: parts a mod keeps below a DLC's path
  were not found. The same goes for their textures and collision.
- Fixed: mods load in the game's order now: after the DLCs, by folder name instead of by id. Where two mods change the same
  value, X4Kit shows the one that wins in the game. Mods whose dependencies go round in a circle are left out, as the game does.
- The settings list your extensions in the order they load, numbered, with their folders. Below them stands what is not loaded,
  and why. With many of them there is a search.
- X4Kit reads patches and catalogs more like the game itself, after a look into X4.exe 9.00: adding an attribute that is there
  overwrites it, a catalog wins over a loose file beside it, and of two index entries with one name the last one counts.
- The mod check names patches the game ignores: `pos="append"`, setting an attribute to nothing, removing a comment. X4Kit
  no longer writes such patches itself.
- A picture, model or sound at the path of one of the game's own does not replace it in the game, so X4Kit does not show it so any
  more either. Files under `subst/` in your project do replace.
- Fixed: "Try out" showed far too little damage for many beams (turrets, large ships): a beam's damage counts for every second it
  burns. Damage that only counts without shields (Boron guns), charging, and the heat of guns with several barrels are in the figures, too.
- Fixed: names and texts of your mod showed as `=ReadText...=` to people who play in a language you did not write. The game does not
  fall back to English, so a built mod now brings its English texts for all other languages. Build and publish your mod again.
- Texts read like in the game in odd cases, too: a bracket that is never closed takes the rest of the text with it.
- Extensions whose id or folder begins with `ego_` without being one of Egosoft's are left out, as in the game.
- Thanks to the player who tested X4Kit with 232 extensions and found both.

## [0.9.8]

- Fixed: with a mod that brings a galaxy of its own, the map and the reports could stay on the empty galaxy of the main game when
  that was the one chosen before: every faction with 0 sectors and 0 stations, and nothing to choose.

## [0.9.7]

- New area "Reports": how your ships, weapons, shields and engines compare with others of their class, what wares cost and
  bring, factions and sectors at a glance, and what an update of the game changed and whether your mod touches it.
- Two mods that put a cluster in the same place of the map: X4Kit tells you when you open your mod, marks the place on the map
  and takes one of them out with a click. The other mods stay as they are. Not tried in the running game yet; nor do I know
  what a running save makes of it, so better start a new game with it.
- The mod check finds more: things that do not exist, missing texts, wares nobody sells or can build, missing prices.
- Fixed: a mod with one broken XML file showed no changes at all in "My mod". Now that file is named and the rest is there.
- Fixed: sunlight, economy and security read 0 on the map in clusters of one sector (the Boron ones, all of Star Wars).
- Fixed: station modules of some mods were listed among the wares.

## [0.9.6]

- Ships: a place for equipment is moved and turned with one gizmo, arrows inside and rings around them; no more switching.
  The game's own places can be moved now, too, not only turned.
- Ships: turn many turrets at once. Ctrl+click chooses more places, in the list or in the 3D view, one button takes all of a kind.
  Each turns about its own middle; with "Both sides together" the other side of the ship does it mirrored. Another button points
  them all the same way.
- X4Kit speaks Turkish, Bulgarian and Ukrainian, too: all 16 languages X4 has texts in. The game does not offer these
  three yet and has translated only a part of its texts (Turkish 44 %, Ukrainian 14 %, Bulgarian 2 %); the rest reads English.
  No native speaker has read the new translations: tell me what sounds wrong.
- Searching texts, voices and names no longer minds upper and lower case in any alphabet: "корабль" finds "Корабль", too.
- Fixed: "Build" in "My mod" spoke of building stations in Japanese and Simplified Chinese.

## [0.9.5]

- X4Kit speaks every language X4 has: English, German, French, Italian, Spanish, Portuguese (Brazil), Polish, Czech, Russian,
  Chinese (simplified and traditional), Japanese and Korean. It starts in your system's language; choose another in the
  settings. The new translations have not been read by native speakers yet: tell me what sounds wrong (daebak91s on Discord).
- The language of the game's texts is a choice of its own: X4Kit in German with English ship and ware names, for example.

## [0.9.4]

- X4Kit runs on Linux now: one file, X4Kit.Linux.AppImage. Allow it to run as a program and start it. It is the same editor as
  on Windows. It is the first Linux version and new to most desktops: if something is off, write to me (daebak91s on Discord).
- Linux: X4 is found in Steam (also as Flatpak or Snap), GOG and Heroic, the Linux version as well as the Windows version
  under Proton. "Test in the game" starts it.
- The downloads are named after their system: X4Kit (Windows) and X4Kit (Linux).

## [0.9.3]

- Ships: "What fits here" says which weapons, turrets, shields or engines a new place takes: one kind, or everything of its
  size.
- Fixed: ships of mods that mark their weapon places in their own way (such as Star Wars Interworlds) did not list them, and
  new places on them took hardly anything.
- Fixed: missile launchers without a model of their own did not fire in the 3D view. Launchers now show how far the next
  missile is loaded.

## [0.9.2]

- Interface: panels of your own on the screen, placed with the mouse. Texts, bars, areas and pictures, bound to values such
  as hull, shield, money, sector or target; shown while flying, on foot or over menus.
- Interface: move and scale the game's radar, messages and target information.
- X4Kit is open source now, under the GPL 3. Mods made with it stay yours.
- Ships: add places for turrets, weapons, shields and engines to the game's own ships. Click the spot on the hull; both sides
  get one if you like. The place shows a gun and its field of fire at once, is moved and turned with grips in the 3D view or in
  numbers, and can be removed again.
- Weapons: damage, rate of fire, range, speed, spread and heat of the shots can be changed on the weapon's page, for missiles
  as well. The play button shows the effect before you save. If other weapons fire the same projectile, the page names them;
  a duplicated weapon gets a projectile of its own.
- "Test in the game", beside the search: one button installs your mod and starts X4. Afterwards X4Kit reads what the game
  reported about it, says in plain words what went wrong and takes you to the place.
- The 3D view has a play button: see a ship speed up, brake, boost, travel, turn and fire, or fly it yourself with the
  keyboard. Below are its numbers: top speed, braking distance, turn rate, damage per second, overheating; with your unsaved
  changes, beside the game's own values and another ship. A preview worked out from the game's values.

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
