// x4kit-cli: every core feature is reachable here before the editor gets it (docs/CLI.md)
#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cstring>
#include <chrono>
#include <format>
#include <optional>
#include <regex>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <numbers>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "commands.h"
#include "x4/mission.h"
#include "x4/blender.h"
#include "x4/summary.h"
#include "x4/entity.h"
#include "x4/effect.h"
#include "x4/faction.h"
#include "x4/film.h"
#include "x4/in_save.h"
#include "x4/diplomacy_event.h"
#include "x4/terraform_world.h"
#include "x4/error.h"
#include "x4/gamefs.h"
#include "x4/gamelog.h"
#include "x4/gametest.h"
#include "x4/icons.h"
#include "x4/index.h"
#include "x4/map.h"
#include "x4/map_edit.h"
#include "x4/material.h"
#include "x4/mesh.h"
#include "x4/model.h"
#include "x4/files.h"
#include "x4/project.h"
#include "x4/media.h"
#include "x4/report.h"
#include "x4/script.h"
#include "x4/ship.h"
#include "x4/sound_file.h"
#include "x4/voice.h"
#include "x4/sky.h"
#include "x4/station.h"
#include "x4/station_check.h"
#include "x4/sky_json.h"
#include "x4/ship_motion.h"
#include "x4/text.h"
#include "x4/texture.h"
#include "x4/xml_diff.h"
#include "x4/xml_patch.h"
#include "x4/xac.h"
#include "x4/xmf.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace {

constexpr const char* kUsage = R"(x4kit-cli - X4: Foundations modkit

usage: x4kit-cli [global options] <command> [arguments]

game files
  info                               game folder, version, catalogs, extensions
  ext                                extensions found and the load order of the active ones
  ls [text] [-l] [--patched]         virtual files whose path contains text (-l: size, source, patches)
  extract <text> <out> [--merged]    write matching files to <out> (--merged: XML with all patches applied)
  cat <path> [--raw] [--steps] [-o file]
                                     the merged XML the game sees at <path> (--raw: the base file only)
  verify [--roundtrip] [--overlaps [--list]]
                                     apply every active extension's patches to the game; --roundtrip also
                                     regenerates each merged file's patch and checks it reproduces the result;
                                     --overlaps counts where extensions change the same nodes (--list: each)

XML patches
  patch <base> <diff> [-o file]      apply a <diff> patch
  diff <original> <modified> [-o file] [--short] [--replace-threshold N] [--append-new]
                                     write the <diff> patch that turns original into modified (--append-new:
                                     new wares/jobs/factions go in by plain append, not after a neighbour)
  (<base>/<original> may be game:<path>: the merged game file)

AI programs (docs/MCP.md)
  mcp [--alone] [--tools]            an MCP server over stdin and stdout: everything the editor can do, as tools. Works
                                     in the open X4Kit window, else (or with --alone, --project) by itself; --tools lists them

texts (t/0001-lNNN.xml merged; default English 44, German 49; ids missing in a language fall back to English)
  text <page> <id> [--lang N] [--raw]  the text as the player reads it: references, comments, escapes resolved
  text --resolve <text> [--lang N]   resolve a value from game data, e.g. "{20101,10101}"
  text --find <substring> [--lang N] [--raw]
                                     every text containing <substring> (case-insensitive), as {page,id}: text
  text --languages                   the language ids the game has text files for

macros (index/macros.xml + index/components.xml merged: name -> file; docs/formats/index.md)
  macro <name> [--lang N]            the macro's file, class, component and its file, readable name (default
                                     English 44), connections, and the extension that added the index entry
  macro --find <text>                macro names containing <text> (case-insensitive)
  macro --check [--deep]             index entries whose file is missing, names given twice, counts per extension
                                     (--deep: also parse each file and check it holds the named macro/component)

entities (wares, ships, factions ... as forms, docs/ENTITIES.md; --lang N names them, default English 44)
  entity --coverage [kind] [--all]   attributes of the game's rows, macros and schemas that no form field reaches, by rows
  entity --audit [kind] [--sample N] [--all]   every field against the values the game itself has there and its schemas; saves N entities as they are; --all: every example, not six a line
  entity --kinds                     the kinds and the fields each has: key, name, type with its limits, place in the file, what it does
  entity <kind> [--find <text>]      every entity of a kind: id, name, group; * changed, + added by the project
  entity <kind> --table [<field>,...] [--sort [-]<field>]
                                     all of a kind side by side, tab-separated ("" for the usual fields; - sorts down)
  entity <kind> <id>                 its values, with the game's own where the project differs
  entity <kind> <id> <field>=<value> ...
                                     change them: writes the patches of the one --project
  entity <kind> <id> --say <field>=<file.wav|.ogg> [--say-in 44,49]
                                     what the game says of it aloud: a recording for a name (a ship's basename), in every spoken
                                     language or in these; without a file: takes the mod's recordings out
  entity <kind> <id> --duplicate <new id> [--name N] | --remove
  entity ship <id> --buildable       whether it can be built in the game, and what is missing
  entity gamestart --new <id> --name <name>   a plain new one
  entity <kind> <id> --uses          what names it, scripts included; breaks: loses something when it is removed
                                     a copy of its own (ships and modules with their own macro), or take it out
  entity --changes                   what the one --project changes, in plain words
  motion <ship>                      its movements (landing gear, canopy, hatches): seconds there and back, how far each part
                                     goes (m) and turns (degrees)
  motion <ship> <movement>[/<part>] there=<s> back=<s> [x=<m> y= z= turn="<x> <y> <z>"]
                                     change them, in the one --project; x to turn for one part
  motion --check                     every ship's: unchanged stays the game's file, a change comes back as typed

interface (colours, pictures, own menus and panels, the HUD; docs/formats/ui.md; the palette and its places: entity colour, uiplace)
  ui colour <place> #rrggbb[aa] [--glow G]
                                     a colour of its own for one place, e.g. crosshair_crosshair, in the one --project
  ui pictures [--find <text>]        the interface's pictures: name, size, file; * replaced, + added by the project
  ui picture <name> <file.png> | --reset    your picture there (or a new name), or the game's again; --like <name>: a
                                     new one gets that picture's size
  ui music <music_id> <file.ogg|wav> [--name <text>] | --reset    your own music, or it goes again
  ui menus | menu <id> [--from <file.json> | --remove]
                                     the project's own menus; --from writes one from its JSON; ui pages: what a button
                                     can open
  ui panels | panel <id> [--from <file.json> | --remove]
                                     the project's own panels: texts, bars, areas and pictures placed freely on the
                                     screen, in flight, on foot or over menus; ui values: what they can show
  ui hud [--from <file.json>]        where the game's radar, messages and target information are in flight; --from
                                     moves and scales them ({"parts": []}: back to the game's places)

missions (Mission Director scripts md/*.xml as a course of steps, docs/MISSIONS.md; --lang N as for entities)
  mission [--find <text>]            every script that offers or starts a mission: path, name, group, its missions
  mission <script> [--all]           its texts and steps with the values one can change (key = value); --all: also
                                     the inner workings; <script>: a virtual path, or a file name such as gm_escort
  mission <script> <key>=<value> ... change them: writes the patches of the one --project
  mission <script> --revert          the script and its texts as the game has them
  mission <script> insert <place> <block> <field>=<value> ...  |  remove|duplicate|up|down <place>
                                     change the steps: <place> as --all prints it, or <cue>: for the end of a cue
  mission new <file> <field>=<value> ... step:<block> <field>=<value> ...
                                     a mission of the project's own; mission <script> delete takes it away
  mission rewards [<key>=<value> ...] what mission offers pay: factors, base sums, each kind's share
  mission --blocks                   the building blocks and their fields, and what a new mission asks for
  mission --schema                   the game's scripts against the schema files it ships (the check of every new step)
  mission --changes                  what the one --project changes in missions
  mission --check                    read-only sweep over every script: saving each value as it is changes nothing,
                                     changing them all changes those attributes only, one alone is a one-op patch

scripts (all Mission Director and AI scripts, whatever they are about, docs/SCRIPTS.md; --lang N as for entities)
  script [--find <text>] [--mine]    every script: path, name, group
  script <script> [--source]         its cues, triggers and actions with their places; --source: as XML
  script <script> --check [--from <file>]  what the game's schema says; of a file with an edited text of it
  script <script> --from <file> [--force]  save an edited text: a patch of the one --project, or its own file
  script <script> set <place> <attribute>=<value> ...  |  insert <place> [conditions/|actions/|cues/|interrupts/]<element> <attribute>=<value> ...
                  remove|duplicate|up|down <place>  |  rename <place> <name>  |  delete  |  --revert
  script new <file> empty|start|repeat|count|event_... <name>=<value> ...
                                     a script of the project's own; repeat, count: interval=, begin=, step=
  script new <file> order [--title <name>] | aiscript   an AI script: a new order for ships, or one others run
  script --references <kind>:<id>    the scripts that name a ware, faction, ship, sector ... and where
  script --describe mdscript/cues/cue/actions/set_value   what the schema offers there (aiscript/... for AI scripts)
  script --texts | script text <words>   the project's own texts for scripts; add one
  script --check                     read-only sweep over every script

your own 3D models as ships, modules, weapons, cockpits (docs/SHIPS.md, docs/MODELS.md; all options: docs/CLI.md)
  ship import <model> --project <mod> --as <id> --like <template> [--dry-run]   --dry-run: only how it fits
    --move-clip "<animation>=<when>[,reverse]"   an animation of the file moves parts of the ship; when: landing |
                                     always | travel | boost | script (travel, boost: the ship the player is in)
    --move "<object>=<when>[,turn=x/y/z][,shift=x/y/z][,seconds=n]"   the same without an animation: degrees, metres

spoken lines (their lip sync files; docs/ANIMATIONS.md, "Webcam")
  music [<id>]                       the pieces of music of the sound library; <id>: its recordings and their share
  voice [--lang N] [--find <text>]   the voices: page, number of lines, whose; --find: lines that contain <text>
  voice <line> [--remove]            what moves the mouth in a line, e.g. l049/10201/1000001; --remove: the one
                                     --project's own lip sync for it
  voice --check                      every lip sync file made anew of its curves moves the face the same way

sky (what is seen around a cluster: planets, nebulae, stars, suns; docs/SKIES.md)
  sky list                           every sky and the clusters that show it; the --project's own first
  sky show <sky | cluster>           its parts and lights as JSON
  sky copy <sky | cluster> <id> [<title>]    one of the --project's own: sky_own_<id>
  sky edit <sky> <changes.json> [--dry-run]   places, sizes, looks, pictures, lights, parts taken out; one of the game by patches
                                     --dry-run: only what it would write
  sky add <sky> <addition.json>      parts of another sky, or an own planet, picture, backdrop or 3D model
  sky remove <sky>                   delete an own one no cluster shows; one of the game: as it was

map (the galaxy: clusters, sectors, gates; docs/MAP.md)
  map [--links] [--lang N]           clusters with grid position and their sectors: owner at the start, sunlight,
                                     economy, security, resources; --links: gates and superhighways
  map template <cluster | sector>    what a copy of it would take along, and which stations are one of a kind and stay
  map copy <cluster | sector> <name> <column> <row> [--like <cluster>] [--no-conditions] [--no-resources] [--stations] [--jobs]
                                     a new cluster from it, sectors with zones and highways, but without gates
  event                             diplomatic events and the relation they come up in
  event new <id> --name N --like <event> [--description T]
                                    an event of one's own: comes up where the other does, with answers like its
  event answer <event> --name N [--description T]
                                    another answer (three at most)
  world                             planets that can still be made a world to terraform: cluster, part, names
  world new <id> --name N --cluster <macro> --part <part> --like <world> --goal <project> [--description T] [--people N] [--reward Cr]
                                    such a world with its mission; it begins with the values and projects of another
  job new <id> --name N --faction F --task T --size S [--ship <id>] [--sector <macro>] [--count 5]
                                     ships of a faction that fly by themselves; --ship: always this one
  media [remove <path>]              the pictures, recordings and films of the --project, and which of its files name each
  media film <id> <file.mp4|.mkv>    a film of the --project's own for game starts and terraforming: H.264, sound AAC or none
  faction --templates                a new faction can be made after these
  faction new <id> --name N --prefix ABC --like <faction> --sectors <macro>,<macro> [--colour r,g,b] [--strength 0.25] [--stations <kind>@<macro>,...] [--description D]
                                     a faction of the --project's own with ships, stations in these sectors, jobs and its own logic
  map new-cluster <name> <column> <row> <like cluster>     a cluster of the --project's own with one sector; the sky
                                     comes from another cluster; new-sector <cluster> <name> adds to a cluster
  map sky <cluster> [<like>]         the cluster an own one has its sky from; or gives it another: a cluster's, or an own sky
  map system <cluster> <with>        the cluster joins the star system of another one; "none": it leaves its own;
                                     "original": back to the one it has without the mod (--systems lists them)
  map gate <sector> <sector>         a pair of gates; no-gate <connection> takes one out (--links names them)
  map way <sector> <sector>          a superhighway inside a cluster, both directions; no-way <cluster> <id> takes one out
  map ways <cluster>                 its superhighways with ids and courses; ways-original <cluster>: as without the mod
  map bend-way <cluster> <id> <"x,z[,y] x,z ..." | straight>   its course through these points (km from the cluster's middle)
  map lead <sector> <gate:.. | highway:..> <sector>   leads it to another sector, the own end stays
  map model <sector> gate:.. <macro | auto>           what this end of a gate or accelerator looks like
  map turn <sector> gate:.. <degrees | middle | original>     where its front looks from above: 0 north, 90 east, or to the sector's middle
  map gates                          every gate of the map with its model; map gate-look <id | all> <macro | auto> gives them one
  map highways [<sector | cluster>]  highways with their signs, entry and exit (~ changed, * of the project)
  map highway-look <highway | all> <sign | entry | exit> <macro | original>    what stands on it; map highway-look <highway | all> original
  map gate-original <connection> [to | model]         a gate of the game as it is without the mod
  map region <sector> <region>       a resource region there; own-region | no-region <cluster> <connection>
  map fields [<sector>]              sectors of the --project whose resources have no asteroid or gas field (since 9.00 nothing can
                                     be mined there); with a sector: places what is missing
  map plan <sector>                  its fields, gates and stations from above: km from the middle (east, north), * of the project, ~ moved, - taken out
  map place <sector> <field | region> <east> <north> [<height>]
                                     moves a field of the project (km), or places one of a region of the game
  map place <sector> gate:<zone/gate> | station:<id> <east> <north> [<height>]
                                     moves a gate or a station with a fixed place; gate:<sector> builds one there, station:+<id> a station like that one
  map fill <sector> <field> <ware,ware,..> [km across]
  map bend <sector> <field> <"x,z[,y] x,z ..." | round> [km thick]   a belt through these points
  map unplace <sector> <field | gate:.. | station:..> | map place-anew <sector>
                                     takes it out; lets X4Kit place all fields again
  map remove <cluster | sector>      take out what the --project added, with its gates
  map uses <cluster>                 what hangs on a cluster: game starts, scripts, stations, jobs, gates
  map take-out <connection> [n]      take a cluster of the game or of another mod off the map, by a patch of the --project
                                     (read map uses first); n: which one of that name, from 0 (report clashes lists them)
  map put-back <connection>          a cluster taken out, with its gates and stations

reports (tables over the whole game at its start; docs/REPORTS.md)
  report                             their names
  report <name> [--mine] [--galaxy <macro>] [--lang N]  balance:ship, balance:weapon, balance:shield, balance:engine, economy, factions,
                                     universe; --mine: only what the --project adds or changes
  report gaps                        what the --project's own things lack: texts, sellers, recipes, prices, pictures
  report clashes                     clusters of mods that lie on top of another
  report snapshot -o <file>          the values of this version of the game (no mods), for comparing later
  report versions <file> [<file>]    what changed since that snapshot (up to the second one, else the game as it is), and
                                     whether it touches the --project

models (*.xmf geometry, *.xac characters; OBJ is right-handed, y up; docs/formats/xmf.md, xac.md)
  mesh <path> [-o out.obj] [--info] [--collision]
                                     one model file (virtual path, or a file on disk): its layout, triangles
                                     and bounds; -o writes OBJ + MTL (XAC: every mesh, collision meshes only
                                     with --collision)
        [--textures <dir>]           also for `model`: the materials' textures as PNG in <dir>, named by the MTL, and
                                     the vertex tint in the OBJ; without it the MTL names the game's files
  mesh --rewrite [text]              read and write every .xmf: must come out byte for byte (all cores, minutes)
  mesh --rewrite-ani [text]          the same for every .ani (part animations)
  mesh --check-shapes [text]         build every part's collision shapes (.jcs) from its collision mesh and compare
  mesh --check [text]                parse and triangulate every .xmf/.xac (path containing text): counts,
                                     layouts seen, errors, time
  model <macro|component> [-o out.obj] [--lod N] [--collision]
                                     the component's parts at their connection offsets (LOD N, default 0) in
                                     one OBJ + MTL; lists each part and why one is left out
                                     (--collision: the parts' -collision.xmf meshes instead)
        [--no-connected] [--loadout <id>|none]
                                     a macro's connected macros (bridge, docks ...) and its equipment come along;
                                     --no-connected: the component alone; --loadout: which loadout equips it
                                     (default: the macro's own, else its first in libraries/loadouts.xml)
        [--equip <slot>=<macro>] ... repeatable: this equipment in that slot instead (<slot>= leaves it empty);
                                     x4kit_ship=<ship macro>: that ship stands on the landing pad
        [--doors]                    what opens: doors, hatches, lockers; by itself or by hand
        [--folded]                   turrets at rest instead of ready to fire
        [--moves]                    what the hull moves: landing gear, canopy, ramps, hatches
  model --pads [--lang N]            the landing pads ships have, with the size of each bay (field "pads" of a ship)
  pad <macro> [line=..] [leave=..] [path=..] | --reset
                                     where ships come to a landing pad and leave it, for all ships that have it, in metres
                                     from the pad: an entry "x y z" per landing place with ";" between them (empty: as the
                                     pad has it), a path as "x y z, x y z, ..."; writes to --project
  model <station module> --snaps      the points where other modules dock at it
  station <plan>                      what a station plan costs, makes and uses, and which of its modules run into each other
  station --overlaps [--share N]      that last for all plans (from N percent of the smaller module on)
  station --saved [<file>]            the plans you drew in the game's own planner (or those in another file)
  station --import <plan> --id <new id> --name <name> [<file>]
                                      one of them as a station plan of the open mod
  model --effect <name>              what an effect of libraries/effects.xml shows (a muzzle flash, a hit), and when
  model <ship> --slots [--lang N]    the ship's equipment slots, what the game puts there, and every engine, weapon,
                                     turret and shield that fits (* no ware sells it)

own ships, modules, weapons, bridges, cockpits, rooms, landing pads, gates (docs/CLI.md has every option)
  ship templates | points|walk <ware|macro> | export <ware|macro> -o out.glb | list | remove <id>
                                     walk [--point x,y,z]: where people can walk on a dock, in areas that hang together
  ship import <model> --project <dir> --as <id> --like <ware|macro> [--piece <object>=<part>]... [--dry-run]
                                     --piece on a dock or yard: floor (to walk on) or hull; on a landing pad --bare:
                                     without the game's platform, or --invisible without a model at all;
                                     --size s|m: which ships such a one is for

characters (*.xac to and from glTF, the format of Blender and other 3D programs; docs/CHARACTERS.md)
  character <macro> | --find <text>  a character macro's component and models | macro names containing <text>
  character export <macro|actor> -o out.glb [--slot head] [--no-textures] [--lod N]
                                     one model with skeleton, weights, materials and textures (default: the torso)
  character import <model.glb> --project <dir> --as <id> [--like <macro>] [--replace <macro>]... [--group <name>]...
                                     your model on a game skeleton: actor, textures, materials and the macro
                                     character_<id>_macro into the project. --like: whose skeleton, animations, race
                                     (default a male Argon); --replace: these characters look like it; --group: the
                                     game may pick it there (libraries/charactergroups.xml)
        [--body-only]                keep heads and props, replace the torso only
        [--bone <theirs>=<game's>]... [--rigid <game bone>] [--skeleton <macro|actor>] [--no-fit] [--two-sided]
        [--title <name>] [--named] [--max-texture N] [--game-head] [--no-lods] [--dry-run]
                                     --title: how you call it; --named: the players see that name; --game-head: leave
                                     out the model's head, the game's takes its place; --no-lods: one level of detail
  character remove <id> --project <dir>  take an imported character out again, with its files and patches
  character <macro> --parts          what it wears, and every part that fits by the evidence of the game's others
  character set <macro> <slot>=<model>[,<model>...] ... --project <dir>
                                     other parts for one of the game's (several: the game picks one; <slot>=: nothing)
  character reset <macro> --project <dir>           its own parts again
  character duplicate <macro> --as <id> [<slot>=<model>...] [--group <name>]... --project <dir>
                                     a variant of its own beside it
  character --check [text]           read and write every actor of the game: must come out byte for byte

animations (*.xsm bodies, *.xpm faces and lip sync; docs/ANIMATIONS.md)
  motion list [--find <text>] [--like <character macro>]
                                     what the game's characters play: what for, file, names, sequences that ask for it
  motion show <file|path|name>       length, bones and face shapes that move, who uses it
  motion export <animation>... -o out.glb [--like <macro>] [--slot torso] [--no-textures]
                                     a character with it; several are laid over each other (a body and a face)
  motion import <file.glb> --project <dir> --as <id> [--like <macro>] [--replace <animation>]... [--name <for scripts>
         [--gesture]] [--clip N] [--face] [--from S] [--to S] [--speed 1.0] [--loop S] [--way keep|stay|game]
         [--bone <theirs>=<game's>]... [--title T] [--dry-run] [-o look.glb]
                                     an animation of any rig onto the game's skeleton and into the mod. --face: its face
                                     shapes; --loop: the last S seconds lead over to the start; --way: over the floor as
                                     in the file, on the spot, or as far as the replaced one
  motion remove <id> --project <dir> take it out again
  motion check [--roundtrip] [text]  read and write every motion: byte for byte; --roundtrip: through glTF and back

pictures (textures are DDS, mostly inside .gz; docs/formats/texture.md)
  icon <name> [-o out.png] [--size N]
                                     an icon name from game data (ware_hullparts, ship_s_fighter_01, faction_argon)
                                     through libraries/icons.xml: its texture; -o writes a PNG, --size at most N
  icon --check                       how many icon names resolve and decode; lists the ones that do not
  texture <path> [-o out.png] [--mip N] [--layer N]
                                     a texture (virtual path with any extension, or a file on disk): its format
  texture --patterns                 the pictures a paint can lay over a hull
  texture --check [text]             unpack every texture (path containing text) and decode one mip level

game log
  log [file] [--all] [--top N]       read the game's debuglog.txt (default: the player's folder): error groups,
                                     missing models checked against the files, patch messages, and extensions
                                     changed after the log was written
  log [file] --mod <mod folder> [--all]
                                     what the game said about that mod; file: a log or the player's uidata.xml (default:
                                     the log of `start`)
  blender <model> [--blender <folder>]
                                     opens a model in Blender; every save there writes <name>_x4kit.glb
  start                              starts X4 with a log, x4kit_test.txt in the player's folder

projects (an extension in source form: content.xml + files at their game paths, docs/PROJECTS.md)
  new <dir> --id <id> [--name N] [--author A] [--description D]
                                     start a project (depends on the game version, loads after the DLCs)
  author <dir> <path> <edited.xml> [--short] [--append-new]
                                     write the project's patch for <path>: edited.xml against the game
                                     merged without the project
  check <dir>                        apply the project on top of the game and the active extensions; lists
                                     where it and other extensions change the same nodes
  unpack <packed> <dir>              the source form of a packed extension (ext_/subst_ catalogs) as a project:
                                     every file at its path, subst files under subst/, the mod's patches as written
  pack <dir> <out> [--zip]           build <out>/<id>/ (content.xml, ext_01.cat/.dat, subst_01, loose ui/);
                                     --zip: as one ZIP file to hand on
                                     --for 8.00|9.00: collision shapes (.jcs) as that X4 reads them
  shapes <dir> [--for 8.00|9.00]     for which X4 a mod's collision shapes are, packed or not, with the names of the old ones;
                                     a folder of mods: of each; --for: write a project's anew for that one
  copy <dir> --to <folder>           the whole mod into <folder>/<its name>, to work on there
  install <built> --to <folder>      copy a pack output into an extensions folder (replaces only its own)
  uninstall <id> --from <folder>     remove an extension install put there

global options
  --project <dir>                    a project, always active (cat, ls, verify ... see the game with it)
  --game <folder>                    X4 folder (else X4KIT_GAME, else Steam)
  --ext-dir <folder>                 another folder holding extensions (repeatable)
  --user <folder> | --no-user        the player's folder (Documents\Egosoft\X4\<id>; found by default): its
                                     content.xml decides which extensions are on, its extensions\ is scanned
  --no-workshop                      skip Steam's workshop\content\392160 folders (items the game synced
                                     into extensions\ still load; ws_<item> ids are marked [workshop])
  --all-extensions | --no-extensions | --ext id,id   which extensions are active (default: content.xml enabled)
  --nondiff append|ignore            an extension's whole XML file at a base path: append its root's
                                     children (default; research) or leave it out
)";

struct Args {
    std::vector<std::string> pos;
    std::map<std::string, std::string> opt;  // --name value / --flag ""
    bool has(const std::string& k) const { return opt.contains(k); }
    std::string get(const std::string& k, std::string def = {}) const {
        auto it = opt.find(k);
        return it == opt.end() ? def : it->second;
    }
};

x4::GameFsOptions g_fs_options;
std::unique_ptr<x4::GameFs> g_fs;
x4::NonDiffMode g_nondiff = x4::NonDiffMode::Append;
bool g_no_user = false;
bool g_no_workshop = false;

x4::GameFs& game() {
    if (!g_fs) g_fs = x4::GameFs::open(g_fs_options);
    return *g_fs;
}

void print_warnings() {
    if (!g_fs) return;
    for (auto& w : g_fs->warnings()) std::cerr << "warning: " << w << "\n";
}

std::string read_file(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) throw x4::Error("cannot open " + p.string());
    return std::string(std::istreambuf_iterator<char>(f), {});
}

void write_out(const std::string& text, const std::string& out) {
    if (out.empty()) {
        std::cout << text;
        return;
    }
    std::filesystem::path p = x4::utf8_path(out);
    x4::write_file(p, text);
}

// a file on disk, or game:<path> for the merged game file
x4::XmlDoc load_doc(const std::string& spec) {
    if (spec.starts_with("game:")) {
        auto m = game().merge_xml(spec.substr(5), g_nondiff);
        return std::move(m.doc);
    }
    return x4::load_xml_file(x4::utf8_path(spec));
}

void print_report(const x4::PatchReport& rep, const std::string& label, std::string_view source_text = {}, std::ostream& out = std::cerr) {
    for (auto& o : rep.ops) {
        if (o.status == x4::OpStatus::Applied || o.status == x4::OpStatus::SkippedByIf) continue;
        if (o.status == x4::OpStatus::NotFound && o.silent) continue;
        out << label;
        if (!source_text.empty() && o.offset >= 0) out << ":" << x4::line_col(source_text, o.offset).first;
        out << ": " << x4::to_string(o.kind) << " sel=\"" << o.sel << "\": " << x4::to_string(o.status);
        if (!o.message.empty()) out << " (" << o.message << ")";
        if (o.silent && o.status == x4::OpStatus::Ambiguous) out << "; silent: the game skips it, too, but does not log it";
        out << "\n";
    }
}

int cmd_info(const Args&) {
    auto& fs = game();
    std::size_t entries = 0;
    for (auto& [k, v] : fs.files()) entries += v.base.has_value();
    std::cout << "game      " << fs.game_folder().string() << "\n"
              << "version   " << fs.game_version() << "\n"
              << "catalogs  " << fs.catalog_count() << "\n"
              << "files     " << entries << " (" << fs.tombstones() << " deleted by 0-byte entries)\n"
              << "extensions " << fs.extensions().size() << " found, " << fs.load_order().size() << " active\n";
    std::size_t ws = std::count_if(fs.extensions().begin(), fs.extensions().end(), [](auto& e) { return !e.workshop.empty(); });
    if (ws) std::cout << "workshop  " << ws << " items\n";
    for (auto& e : fs.load_order())
        std::cout << "  " << e.id << " (" << e.name << ")" << (e.workshop.empty() ? "" : "  [workshop]") << "\n";
    print_warnings();
    return 0;
}

int cmd_ext(const Args&) {
    auto& fs = game();
    std::cout << "load order:\n";
    int i = 0;
    for (auto& e : fs.load_order()) {
        std::cout << "  " << ++i << ". " << e.id << "  v" << e.version << "  \"" << e.name << "\"";
        if (e.save) std::cout << "  [save]";
        if (!e.workshop.empty()) std::cout << "  [workshop]";
        std::cout << "\n";
        for (auto& d : e.dependencies)
            if (!d.id.empty()) std::cout << "       needs " << d.id << (d.optional ? " (optional)" : "") << "\n";
    }
    std::cout << "inactive:\n";
    for (auto& e : fs.extensions()) {
        bool active = std::any_of(fs.load_order().begin(), fs.load_order().end(), [&](auto& a) { return a.id == e.id; });
        if (!active)
            std::cout << "  " << e.id << "  \"" << e.name << "\"" << (e.enabled ? "" : "  (disabled in content.xml)")
                      << (e.workshop.empty() ? "" : "  [workshop]") << "\n";
    }
    print_warnings();
    return 0;
}

int cmd_ls(const Args& a) {
    auto& fs = game();
    std::string text = a.pos.size() > 1 ? x4::normalize_path(a.pos[1]) : "";
    bool longf = a.has("l"), patched = a.has("patched");
    std::size_t n = 0;
    for (auto& [path, vf] : fs.files()) {
        if (!text.empty() && path.find(text) == std::string::npos) continue;
        if (patched && vf.patches.empty()) continue;
        ++n;
        if (!longf) {
            std::cout << path << "\n";
            continue;
        }
        char size[32] = "-";
        if (vf.base) std::snprintf(size, sizeof size, "%llu", static_cast<unsigned long long>(vf.base->size));
        std::cout << size << "\t" << (vf.base ? vf.base->origin() : "(no base)") << "\t" << path;
        for (auto& p : vf.patches) std::cout << "\t+" << p.owner;
        std::cout << "\n";
    }
    std::cerr << n << " files\n";
    print_warnings();
    return 0;
}

int cmd_extract(const Args& a) {
    if (a.pos.size() < 3) throw x4::Error("usage: extract <text> <out> [--merged]");
    auto& fs = game();
    std::string text = x4::normalize_path(a.pos[1]);
    std::filesystem::path out = x4::utf8_path(a.pos[2]);
    bool merged = a.has("merged");
    std::size_t n = 0, errors = 0;
    for (auto& [path, vf] : fs.files()) {
        if (!vf.base || path.find(text) == std::string::npos) continue;
        try {
            const auto dest = out / x4::safe_relative(path);  // (a mod's catalog may say "../../x")
            std::filesystem::create_directories(dest.parent_path());
            if (merged && path.ends_with(".xml") && !vf.patches.empty()) {
                auto m = fs.merge_xml(path, g_nondiff);
                errors += m.errors();
                x4::save_xml(*m.doc, dest);
            } else {
                auto bytes = fs.read(*vf.base);
                std::ofstream f(dest, std::ios::binary);
                f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
                f.close();
                if (!f) throw x4::Error("cannot write " + dest.string());
            }
            ++n;
        } catch (const x4::Error& e) {
            std::cerr << path << ": " << e.what() << "\n";
            ++errors;
        }
    }
    std::cerr << n << " files written" << (errors ? ", " + std::to_string(errors) + " errors" : "") << "\n";
    print_warnings();
    return errors ? 1 : 0;
}

int cmd_cat(const Args& a) {
    if (a.pos.size() < 2) throw x4::Error("usage: cat <path> [--raw] [--steps] [-o file]");
    auto& fs = game();
    if (a.has("raw")) {
        auto vf = fs.find(a.pos[1]);
        if (!vf || !vf->base) throw x4::Error(a.pos[1] + ": no such file");
        auto bytes = fs.read(*vf->base);
        write_out(std::string(bytes.begin(), bytes.end()), a.get("o"));
        return 0;
    }
    auto m = fs.merge_xml(a.pos[1], g_nondiff);
    if (a.has("steps") || m.errors()) {
        for (auto& s : m.steps) {
            std::cerr << s.file.origin() << ": ";
            if (s.replaced) std::cerr << "replaces the file\n";
            else if (s.appended) std::cerr << "not a <diff>: root children appended (--nondiff)\n";
            else if (s.ignored) std::cerr << "not a <diff>: left out (--nondiff)\n";
            else
                std::cerr << s.report.count(x4::OpStatus::Applied) << " applied, "
                          << s.report.count(x4::OpStatus::SkippedByIf) << " skipped by if, " << s.report.errors()
                          << " errors\n";
            if (s.report.errors()) {
                auto text = fs.read(s.file);
                print_report(s.report, "  " + s.file.origin(), std::string_view(reinterpret_cast<const char*>(text.data()), text.size()));
            }
        }
    }
    write_out(x4::to_string(*m.doc), a.get("o"));
    print_warnings();
    return m.errors() ? 1 : 0;
}

int cmd_patch(const Args& a) {
    if (a.pos.size() < 3) throw x4::Error("usage: patch <base> <diff> [-o file]");
    auto doc = load_doc(a.pos[1]);
    auto text = read_file(x4::utf8_path(a.pos[2]));
    auto diff = x4::parse_xml(std::string_view(text), a.pos[2]);
    if (!x4::is_diff_document(*diff)) throw x4::Error(a.pos[2] + " is not a <diff> document");
    auto rep = x4::apply_diff(*doc, diff->document_element());
    print_report(rep, a.pos[2], text);
    std::cerr << rep.count(x4::OpStatus::Applied) << " applied, " << rep.count(x4::OpStatus::SkippedByIf)
              << " skipped by if, " << rep.errors() << " errors\n";
    write_out(x4::to_string(*doc), a.get("o"));
    return rep.errors() ? 1 : 0;
}

int cmd_diff(const Args& a) {
    if (a.pos.size() < 3) throw x4::Error("usage: diff <original> <modified> [-o file] [--short] [--replace-threshold N] [--append-new]");
    auto orig = load_doc(a.pos[1]);
    auto mod = load_doc(a.pos[2]);
    x4::DiffOptions o;
    o.short_selectors = a.has("short");
    o.append_new = a.has("append-new");
    if (a.has("replace-threshold")) o.replace_threshold = static_cast<std::size_t>(number_of(a.get("replace-threshold"), "--replace-threshold", 0, 1e9));
    auto r = x4::make_diff(*orig, *mod, o);
    std::cerr << r.ops << " ops";
    if (r.positional_steps || r.relative_steps)
        std::cerr << " (" << r.positional_steps << " positional steps, " << r.relative_steps << " relative to a neighbour)";
    std::cerr << "\n";
    write_out(x4::to_string(*r.diff), a.get("o"));
    return 0;
}

// the paths the game's indexes name, read when first asked for
class IndexPaths {
public:
    explicit IndexPaths(const x4::GameFs& fs) : fs_(fs) {}
    bool contains(const std::string& path) {
        if (!paths_) {
            paths_.emplace();
            const auto ix = x4::AssetIndex::load(fs_);
            for (auto kind : {x4::IndexKind::Macros, x4::IndexKind::Components})
                for (auto& e : ix.table(kind).entries()) paths_->insert(e.path);
        }
        return paths_->contains(path);
    }

private:
    const x4::GameFs& fs_;
    std::optional<std::set<std::string>> paths_;
};

// what to do about a file at extensions/<other>/<a path of the game>, which nothing opens
std::string instead_of(const x4::GameFs& fs, const std::string& path) {
    const auto slash = path.starts_with("extensions/") ? path.find('/', 11) : std::string::npos;
    if (slash == std::string::npos) return "";
    const auto own = path.substr(slash + 1);
    const auto game = fs.find(own);
    return game && game->base ? ", it belongs at " + own : "";
}

int cmd_verify(const Args& a) {
    auto& fs = game();
    IndexPaths names(fs);
    bool roundtrip = a.has("roundtrip"), overlaps = a.has("overlaps");
    std::map<std::string, std::size_t> overlap_counts;  // "later <- earlier: kind"
    auto t0 = std::chrono::steady_clock::now();
    struct Stat { std::size_t files = 0, applied = 0, skipped = 0, silent = 0, errors = 0, ignored = 0, appended = 0; };
    std::map<std::string, Stat> per_ext;
    std::map<std::string, std::vector<std::string>> neutral;  // what goes wrong in a t/0001.xml, which stands in for many languages -> those
    std::size_t merged = 0, failures = 0, rt_ok = 0, rt_fail = 0, rt_ops = 0, rt_pos = 0, rt_rel = 0;
    for (auto& [path, vf] : fs.files()) {
        if (vf.patches.empty() || !path.ends_with(".xml")) continue;
        std::optional<x4::FileRef> base = vf.base;
        if (!base) {
            if (const auto lost = fs.lost_patches(vf, [&] { return names.contains(path); }); !lost.empty()) {
                std::cerr << path << ": patches without a base file (";
                for (auto& p : lost) std::cerr << p.owner << " ";
                std::cerr << ")" << instead_of(fs, path) << "\n";
                continue;
            }
            base = fs.own_file(path);
            if (!base) continue;  // an extension's new file
        }
        try {
            auto m = vf.base ? fs.merge_xml(path, g_nondiff, overlaps) : fs.merge_own(path, g_nondiff, overlaps);
            for (auto& o : m.overlaps) {
                ++overlap_counts[o.later + " <- " + o.earlier + ": " + x4::to_string(o.kind)];
                if (a.has("list"))
                    std::cout << path << ": " << o.later << " " << x4::to_string(o.kind) << " " << o.earlier << " at " << o.target
                              << "\n    " << o.earlier << ": " << o.earlier_sel << "\n    " << o.later << ": " << o.later_sel << "\n";
            }
            ++merged;
            for (auto& s : m.steps) {
                auto& st = per_ext[s.file.owner];
                ++st.files;
                st.ignored += s.ignored;
                st.appended += s.appended;
                st.applied += s.report.count(x4::OpStatus::Applied);
                st.skipped += s.report.count(x4::OpStatus::SkippedByIf);
                for (auto& o : s.report.ops) st.silent += o.status == x4::OpStatus::NotFound && o.silent;
                if (s.report.errors() && x4::GameFs::any_language(s.file)) {
                    auto text = fs.read(s.file);
                    std::ostringstream lines;
                    print_report(s.report, s.file.origin() + ":t/0001.xml", std::string_view(reinterpret_cast<const char*>(text.data()), text.size()), lines);
                    std::istringstream each(lines.str());
                    for (std::string line; std::getline(each, line);) {
                        auto& in = neutral[line];
                        st.errors += in.empty();
                        in.push_back(path.substr(8, 3));  // t/0001-l044.xml
                    }
                } else if (s.report.errors()) {
                    st.errors += s.report.errors();
                    auto text = fs.read(s.file);
                    print_report(s.report, s.file.origin() + ":" + path,
                                 std::string_view(reinterpret_cast<const char*>(text.data()), text.size()));
                }
                if (s.ignored) std::cerr << s.file.origin() << ":" << path << ": not a <diff>, left out\n";
            }
            if (roundtrip) {
                auto original = x4::parse_xml(fs.read(*base), path);
                try {
                    auto d = x4::make_diff(*original, *m.doc);
                    rt_ops += d.ops;
                    rt_pos += d.positional_steps;  // selectors another mod's insertion can shift
                    rt_rel += d.relative_steps;
                    ++rt_ok;
                } catch (const x4::Error& e) {
                    ++rt_fail;
                    std::cerr << path << ": roundtrip: " << e.what() << "\n";
                }
            }
        } catch (const x4::Error& e) {
            ++failures;
            std::cerr << path << ": " << e.what() << "\n";
        }
    }
    for (auto& [line, languages] : neutral) {
        std::cerr << line << " [languages";
        for (auto& l : languages) std::cerr << " " << l;
        std::cerr << "]\n";
    }
    std::size_t errors = failures;
    std::cout << merged << " patched XML files merged\n";
    for (auto& [ext, st] : per_ext) {
        std::cout << "  " << (ext.empty() ? "(base)" : ext) << ": " << st.files << " files, " << st.applied << " applied, "
                  << st.skipped << " skipped by if, " << st.silent << " silent misses, " << st.errors << " errors";
        if (st.appended) std::cout << ", " << st.appended << " non-diff files appended";
        if (st.ignored) std::cout << ", " << st.ignored << " non-diff files left out";
        std::cout << "\n";
        errors += st.errors;
    }
    if (overlaps) {
        std::cout << "overlaps (later <- earlier):\n";
        for (auto& [k, n] : overlap_counts) std::cout << "  " << k << ": " << n << "\n";
    }
    if (roundtrip) std::cout << "roundtrip: " << rt_ok << " ok (" << rt_ops << " ops, " << rt_pos << " positional steps, "
                              << rt_rel << " relative), " << rt_fail << " failed\n";
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    std::cout << (errors + rt_fail ? "PROBLEMS" : "all good") << " (" << ms << " ms)\n";
    print_warnings();
    return errors + rt_fail ? 1 : 0;
}

std::filesystem::path project_dir(const Args& a) {
    if (a.pos.size() < 2) throw x4::Error("usage: " + a.pos[0] + " <project dir> ...");
    return x4::utf8_path(a.pos[1]);
}

int cmd_new(const Args& a) {
    auto dir = project_dir(a);
    x4::NewProject p;
    p.id = a.get("id");
    if (p.id.empty()) throw x4::Error("new needs --id <id>");
    p.name = a.get("name");
    p.author = a.get("author");
    p.description = a.get("description");
    try {
        // load after every DLC that is installed; the game version is the minimum
        auto& fs = game();
        p.game_version = fs.game_version();
        for (auto& e : fs.extensions())
            if (e.id.starts_with("ego_dlc_")) p.optional_dependencies.push_back(e.id);
    } catch (const x4::Error& e) {
        std::cerr << "warning: " << e.what() << "; no dependencies written\n";
    }
    x4::create_project(dir, p);
    std::cout << "created " << (dir / "content.xml").string() << "\n";
    return 0;
}

int cmd_author(const Args& a) {
    if (a.pos.size() < 4) throw x4::Error("usage: author <project dir> <path> <edited.xml> [--short] [--append-new]");
    auto dir = x4::utf8_path(a.pos[1]);
    x4::require_unpacked(dir);
    auto ext = x4::parse_extension(dir);
    // the base is the game without this project, wherever else it is installed or opened
    g_fs_options.exclude_ids.push_back(ext.id);
    std::erase(g_fs_options.extension_folders, dir);
    auto base = game().merge_xml(a.pos[2], g_nondiff);
    auto edited = x4::load_xml_file(x4::utf8_path(a.pos[3]));
    x4::DiffOptions o;
    o.short_selectors = a.has("short");
    o.append_new = a.has("append-new");
    auto r = x4::make_diff(*base.doc, *edited, o);
    auto vpath = x4::normalize_path(a.pos[2]);
    auto dest = dir / x4::utf8_path(vpath);
    if (r.ops == 0) {
        std::cout << "no changes against the game" << (std::filesystem::exists(dest) ? "; " + dest.string() + " left as it is" : "") << "\n";
        return 0;
    }
    x4::save_xml(*r.diff, dest);
    std::cout << r.ops << " ops written to " << dest.string();
    if (r.positional_steps) std::cout << " (" << r.positional_steps << " selectors by position: another mod's insertion can shift them)";
    std::cout << "\n";
    print_warnings();
    return 0;
}

std::vector<x4::EntityStore::Contradiction> project_contradictions();  // below ProjectStore

int cmd_check(const Args& a) {
    auto dir = project_dir(a);
    auto ext = x4::parse_extension(dir);
    if (std::find(g_fs_options.extension_folders.begin(), g_fs_options.extension_folders.end(), dir) ==
        g_fs_options.extension_folders.end())
        g_fs_options.extension_folders.push_back(dir);
    auto& fs = game();
    IndexPaths names(fs);
    std::size_t patches = 0, applied = 0, errors = 0, own = 0, subst = 0, other = 0, overlaps = 0, contradictions = 0;
    for (auto& [path, vf] : fs.files()) {
        if (vf.base && vf.base->owner == ext.id) {
            if (vf.base->source == x4::Source::SubstLoose) ++subst;
            else ++own;
        }
        auto mine = std::find_if(vf.patches.begin(), vf.patches.end(), [&](auto& p) { return p.owner == ext.id; });
        if (mine == vf.patches.end() || (x4::GameFs::any_language(*mine) && path != "t/0001-l044.xml")) continue;  // (stands in for every language: told once)
        if (!vf.base) {
            const auto lost = fs.lost_patches(vf, [&] { return names.contains(path); });
            if (std::any_of(lost.begin(), lost.end(), [&](auto& p) { return p.owner == ext.id; })) {
                const auto hint = instead_of(fs, path);
                std::cerr << path << (hint.empty() ? ": the project patches a file that does not exist" : ": the game never opens this" + hint) << "\n";
                ++errors;
                continue;
            }
            if (!path.ends_with(".xml") || !fs.own_file(path)) {  // new, below another extension's path
                ++own;
                continue;
            }
        }
        if (!path.ends_with(".xml")) {
            std::cerr << path << ": a non-XML file at a game path does not replace it; put it under subst/\n";
            ++other;
            continue;
        }
        ++patches;
        try {
            auto m = vf.base ? fs.merge_xml(path, g_nondiff, true) : fs.merge_own(path, g_nondiff, true);
            for (auto& o : m.overlaps) {
                if (o.earlier != ext.id && o.later != ext.id) continue;
                ++overlaps;
                std::cout << path << ": " << o.later << " " << x4::to_string(o.kind) << " " << o.earlier << " at " << o.target
                          << "\n    " << o.earlier << ": " << o.earlier_sel << "\n    " << o.later << ": " << o.later_sel << "\n";
            }
            std::vector<std::string> others;
            for (auto& s : m.steps) {
                if (s.file.owner != ext.id) {
                    if (!s.file.owner.empty()) others.push_back(s.file.owner);
                    continue;
                }
                if (s.appended || s.ignored)
                    std::cerr << path << ": a whole file, not a <diff>: " << (s.appended ? "appended to the game's (research)" : "left out") << "\n";
                applied += s.report.count(x4::OpStatus::Applied);
                errors += s.report.errors();
                if (s.report.errors()) {
                    auto text = fs.read(s.file);
                    print_report(s.report, path, std::string_view(reinterpret_cast<const char*>(text.data()), text.size()));
                }
            }
            if (!others.empty()) {
                std::cout << path << ": also patched by";
                for (auto& o : others) std::cout << " " << o;
                std::cout << "\n";
            }
        } catch (const x4::Error& e) {
            std::cerr << path << ": " << e.what() << "\n";
            ++errors;
        }
    }
    auto pos = std::find_if(fs.load_order().begin(), fs.load_order().end(), [&](auto& e) { return e.id == ext.id; });
    if (errors == 0) try {
        for (auto& c : project_contradictions()) {
            std::cerr << c.kind << " " << c.id << (c.name == c.id ? "" : " (" + c.name + ")") << ": " << c.label << ": " << c.message.str() << "\n";
            ++contradictions;
        }
    } catch (const x4::Error& e) {
        std::cerr << "values not checked: " << e.what() << "\n";
    }
    std::cout << ext.id << ": loads " << (pos - fs.load_order().begin() + 1) << " of " << fs.load_order().size() << ", "
              << patches << " patched files (" << applied << " ops applied, " << errors << " errors), " << own
              << " own files, " << subst << " substitutes, " << overlaps << " overlaps" << (other ? ", " + std::to_string(other) + " misplaced" : "")
              << (contradictions ? ", " + std::to_string(contradictions) + " values that contradict each other" : "") << "\n";
    print_warnings();
    return errors || contradictions ? 1 : 0;
}

// starts the user's game as "Test in the game" does; installing is `install`
int cmd_start(const Args&) {
    const auto s = x4::game_start(g_fs_options.game.empty() ? x4::find_game_folder() : g_fs_options.game, g_fs_options.steam);
    if (x4::game_running()) throw x4::Error("X4 is running already");
    x4::start_game(s);
    std::cout << "started " << (s.steam ? "through Steam" : s.program.string()) << "; the log: " << (g_fs_options.user_folder / x4::kTestLog).string() << "\n";
    return 0;
}

// a model in Blender, which writes it again on every save; --background "<python>": without a window, for tests
int cmd_blender(const Args& a) {
    if (a.pos.size() < 2) throw x4::Error("usage: blender <model> [--blender <folder>]");
    const auto blender = x4::find_blender(a.has("blender") ? x4::utf8_path(a.get("blender")) : std::filesystem::path());
    if (blender.empty()) throw x4::Error("Blender was not found: --blender <folder>");
    const auto files = x4::blender_files(std::filesystem::absolute(x4::utf8_path(a.pos[1])));
    std::vector<std::string> before, then;
    if (a.has("background")) before = {"--background"}, then = {"--python-expr", a.get("background")};
    x4::start_program(x4::blender_start(blender, files, before, then));
    std::cout << "started " << blender.string() << "; every save there writes " << files.model.string() << "\n";
    return 0;
}

int cmd_unpack(const Args& a) {
    if (a.pos.size() < 3) throw x4::Error("usage: unpack <packed extension> <new project dir>");
    int shown = -1;
    auto r = x4::unpack_extension(x4::utf8_path(a.pos[1]), x4::utf8_path(a.pos[2]), [&](std::uint64_t done, std::uint64_t total) {
        const int percent = total ? static_cast<int>(done * 100 / total) : 100;
        if (percent / 10 != shown / 10) std::cerr << percent << " %\n";
        shown = percent;
    });
    std::cout << "unpacked " << r.ext << " files from ext catalogs, " << r.subst << " from subst catalogs (into subst/), "
              << r.loose << " loose, " << r.bytes / 1'000'000 << " MB\n";
    for (auto& n : r.notes) std::cout << "note: " << n << "\n";
    return 0;
}

int cmd_pack(const Args& a) {
    if (a.pos.size() < 3) throw x4::Error("usage: pack <project dir> <out dir> [--zip] [--for 8.00|9.00]");
    const auto version = a.get("for");
    if (a.has("for") && version != "8.00" && version != "9.00") throw x4::Error("--for takes 8.00 or 9.00");
    const int target = version == "9.00" ? 900 : version == "8.00" ? 800 : 0;
    if (a.has("zip")) {
        auto z = x4::zip_project(x4::utf8_path(a.pos[1]), x4::utf8_path(a.pos[2]), target);
        std::cout << "wrote " << z.file.string() << ": " << z.files << " files, " << z.bytes << " bytes\n";
        return 0;
    }
    auto r = x4::pack_project(x4::utf8_path(a.pos[1]), x4::utf8_path(a.pos[2]), target);
    std::cout << "built " << r.folder.string() << ": " << r.ext << " files in ext_01.cat, " << r.subst
              << " in subst_01.cat, " << r.loose << " loose\n";
    return 0;
}

// a mod's collision shapes, or those of every mod in a folder: for which X4 they are, and a project's written anew for the other
int cmd_shapes(const Args& a) {
    if (a.pos.size() < 2) throw x4::Error("usage: shapes <mod, or a folder of mods> [--for 8.00|9.00]");
    const auto folder = x4::utf8_path(a.pos[1]);
    const auto version = a.get("for");
    if (a.has("for") && version != "8.00" && version != "9.00") throw x4::Error("--for takes 8.00 or 9.00");
    if (a.has("for")) {
        if (x4::is_packed_extension(folder)) throw x4::Error("this mod is packed in catalogs: \"unpack\" it into a folder of its own first, then convert and \"pack\" that");
        std::cout << x4::convert_shapes(folder, version == "9.00" ? 900 : 800) << " collision shapes written for X4 " << version << "\n";
    }
    std::vector<std::filesystem::path> mods{folder};
    const bool several = !std::filesystem::exists(folder / "content.xml");
    if (several) {
        mods.clear();
        std::error_code ec;
        for (auto& e : std::filesystem::directory_iterator(folder, ec))
            if (std::filesystem::exists(e.path() / "content.xml", ec)) mods.push_back(e.path());
        std::sort(mods.begin(), mods.end());
        if (mods.empty()) throw x4::Error(a.pos[1] + ": no mod (a folder with a content.xml), and none in it");
    }
    auto named = [](const std::filesystem::path& p) {
        const auto u = p.filename().u8string();
        return std::string(u.begin(), u.end());
    };
    std::size_t old = 0, with_old = 0, left = 0;
    for (auto& mod : mods) try {
        const auto s = x4::mod_shapes(mod);
        if (several && !s.count) continue;
        std::cout << (several ? named(mod) + ": " : "") << s.count << " collision shapes: " << s.v9.size() << " for X4 9.00, " << s.v8.size() << " for 8.00, "
                  << s.count - s.v9.size() - s.v8.size() << " neither\n";
        for (auto& name : s.v8) std::cout << "  8.00  " << name << (s.unused.contains(name) ? "  (never opened: no part that can be hit uses it)" : "") << "\n";
        const auto used = s.v8.size() - s.unused.size();
        old += used, with_old += used > 0, left += s.unused.size();
    } catch (const std::exception& e) {  // (one that cannot be read must not hide the others)
        if (!several) throw;
        std::cerr << named(mod) << ": " << e.what() << "\n";
    }
    if (several) std::cout << mods.size() << " mods, " << with_old << " of them with " << old << " shapes for 8.00 in use\n";
    if (old) std::cout << "X4 9.00 can crash on shapes for 8.00\n";
    if (left) std::cout << left << " shapes for 8.00 do no harm: no part that can be hit uses them, so the game never opens them\n";
    return 0;
}

// install / uninstall write where the user says (--to/--from) and nowhere by default: the game folder is the user's
int cmd_copy(const Args& a) {
    if (a.pos.size() < 2 || !a.has("to")) throw x4::Error("usage: copy <dir> --to <folder>");
    std::cout << x4::copy_project(x4::utf8_path(a.pos[1]), x4::utf8_path(a.get("to"))).string() << "\n";
    return 0;
}

int cmd_install(const Args& a) {
    if (a.pos.size() < 2 || !a.has("to")) throw x4::Error("usage: install <built folder> --to <extensions folder>");
    auto written = x4::install_extension(x4::utf8_path(a.pos[1]), x4::utf8_path(a.get("to")));
    for (auto& p : written) std::cout << "  " << p.string() << "\n";
    std::cout << written.size() << " files installed\n";
    return 0;
}

int cmd_uninstall(const Args& a) {
    if (a.pos.size() < 2 || !a.has("from")) throw x4::Error("usage: uninstall <id> --from <extensions folder>");
    x4::uninstall_extension(x4::utf8_path(a.get("from")), a.pos[1]);
    std::cout << "removed " << (x4::utf8_path(a.get("from")) / x4::utf8_path(a.pos[1])).string() << "\n";
    return 0;
}

std::string local_time(std::filesystem::file_time_type t) {
    auto sys = std::chrono::floor<std::chrono::seconds>(std::chrono::clock_cast<std::chrono::system_clock>(t));
    try {
        return std::format("{:%Y-%m-%d %H:%M:%S}", std::chrono::current_zone()->to_local(sys));
    } catch (...) {
        return std::format("{:%Y-%m-%d %H:%M:%S} UTC", sys);
    }
}

std::string printable_text(std::string_view s, bool newlines);

int cmd_log(const Args& a) {
    if (a.has("mod")) {  // what the game said about one mod; also from uidata.xml, the list it keeps without a log file
        const auto folder = x4::utf8_path(a.get("mod"));
        const auto ext = x4::parse_extension(folder);
        const auto file = a.pos.size() > 1 ? x4::utf8_path(a.pos[1]) : g_fs_options.user_folder / x4::kTestLog;
        const auto text = read_file(file);
        const auto log = file.extension() == ".xml" ? x4::parse_ui_log(text) : x4::parse_game_log(text);
        std::size_t others = 0;
        for (auto& f : x4::log_findings(log, x4::mod_traces(folder, ext.dir))) {
            if (!f.mine && !a.has("all")) { ++others; continue; }
            std::cout << (f.mine ? "" : "(other) ") << x4::to_string(f.kind) << "\t" << f.count << "x\t" << f.path << f.script_path << "\t" << printable_text(f.text, false).substr(0, 300) << "\n";
        }
        if (others) std::cout << others << " errors that are not about it (--all)\n";
        return 0;
    }
    std::filesystem::path file = a.pos.size() > 1 ? x4::utf8_path(a.pos[1]) : g_fs_options.user_folder / "debuglog.txt";
    if (file.empty() || !std::filesystem::exists(file))
        throw x4::Error("no debug log found; pass its path (the game writes it with -debug all -logfile debuglog.txt)");
    auto text = read_file(file);
    auto log = x4::parse_game_log(text);
    auto written = std::filesystem::last_write_time(file);
    std::cout << file.string() << "\n  started " << (log.started.empty() ? "?" : log.started) << ", last written "
              << local_time(written) << ", " << log.entries.size() << " entries\n";

    x4::GameFs* fs = nullptr;
    try {
        fs = &game();
    } catch (const x4::Error& e) {
        std::cerr << "warning: " << e.what() << "; no checks against the game files\n";
    }

    // a log from before the last change to an extension says nothing about its current files
    if (fs) {
        for (auto& e : fs->load_order()) {
            std::filesystem::file_time_type newest{};
            std::filesystem::path which;
            std::error_code ec;
            for (auto it = std::filesystem::recursive_directory_iterator(e.folder, ec);
                 it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
                if (ec) break;
                if (!it->is_regular_file()) continue;
                auto t = it->last_write_time(ec);
                if (!ec && t > newest) { newest = t; which = it->path(); }
            }
            if (newest > written)
                std::cout << "  STALE: " << e.id << " changed after the log (" << local_time(newest) << ", "
                          << which.lexically_relative(e.folder).generic_string() << "): run the game again\n";
        }
    }

    const bool all = a.has("all");
    std::size_t top = a.has("top") ? static_cast<std::size_t>(number_of(a.get("top"), "--top", 0, 1e9)) : 25;
    std::map<std::string, std::pair<std::size_t, std::size_t>> groups;  // text -> count, first line
    std::map<std::string, std::size_t> models;
    std::vector<const x4::LogEntry*> patch_lines;
    static const std::regex patchy(R"((diff|xpath|\bsel\b|patch))", std::regex::icase);
    for (auto& e : log.entries) {
        if (auto m = x4::missing_model(e); !m.empty()) ++models[m];
        if (e.category != "Network" && std::regex_search(e.text, patchy)) patch_lines.push_back(&e);
        if (!all && e.category != "=ERROR=") continue;
        auto& g = groups[(all ? "[" + e.category + "] " : std::string()) + e.text];
        if (g.first++ == 0) g.second = e.line;
    }
    std::vector<std::pair<std::string, std::pair<std::size_t, std::size_t>>> sorted(groups.begin(), groups.end());
    std::sort(sorted.begin(), sorted.end(), [](auto& x, auto& y) { return x.second.first > y.second.first; });
    std::cout << (all ? "messages" : "errors") << " (" << sorted.size() << " distinct):\n";
    for (std::size_t i = 0; i < sorted.size() && i < top; ++i) {
        std::string first = sorted[i].first;  // multi-line errors: "Caller():" then the reason
        std::replace(first.begin(), first.end(), '\n', ' ');
        if (first.size() > 160) first = first.substr(0, 157) + "...";
        std::cout << "  " << sorted[i].second.first << "x  line " << sorted[i].second.second << ": " << first << "\n";
    }
    if (sorted.size() > top) std::cout << "  ... " << sorted.size() - top << " more (--top N)\n";

    if (!models.empty()) {
        std::cout << "models the game could not load:\n";
        for (auto& [m, n] : models) {
            std::cout << "  " << m << " (" << n << "x): ";
            if (!fs) { std::cout << "?\n"; continue; }
            // the log names extension models without their extensions/<id>/ prefix
            std::vector<std::string> found;
            std::vector<std::string> candidates{m};
            for (auto& e : fs->load_order()) candidates.push_back("extensions/" + x4::normalize_path(e.dir) + "/" + m);
            for (auto& c : candidates)
                for (auto ext : {".xac", ".xmf", ".xml"})
                    if (auto vf = fs->find(c + ext); vf && vf->base) found.push_back(vf->path + " (" + vf->base->origin() + ")");
            if (found.empty()) std::cout << "no such file in the game or an active extension\n";
            else {
                std::cout << "the file exists, so it failed to load (bad file?) or the log predates it:\n";
                for (auto& f : found) std::cout << "      " << f << "\n";
            }
        }
    }
    if (!patch_lines.empty()) {
        std::cout << "patch-related messages (" << patch_lines.size() << "):\n";
        for (std::size_t i = 0; i < patch_lines.size() && i < top; ++i)
            std::cout << "  line " << patch_lines[i]->line << " [" << patch_lines[i]->category << "] "
                      << patch_lines[i]->text.substr(0, 200) << "\n";
    } else {
        std::cout << "no patch-related messages\n";
    }
    print_warnings();
    return 0;
}

// control characters as \NNN so the game's ESC markup (\033[icon], \033#colour#) stays visible
std::string printable_text(std::string_view s, bool newlines) {
    std::string out;
    for (char c : s) {
        auto u = static_cast<unsigned char>(c);
        if (c == '\n' && newlines) out += c;
        else if (c == '\n') out += "\\n";
        else if (u < 0x20 || u == 0x7F) out += std::format("\\{:03o}", u);
        else out += c;
    }
    return out;
}

int cmd_text(const Args& a) {
    auto& fs = game();
    if (a.has("languages")) {
        for (int l : x4::TextDb::languages(fs)) std::cout << l << "\t" << x4::TextDb::path_for(l) << "\n";
        return 0;
    }
    int lang = x4::kEnglish;
    if (a.has("lang")) {
        auto v = a.get("lang");
        auto [p, ec] = std::from_chars(v.data(), v.data() + v.size(), lang);
        if (ec != std::errc() || p != v.data() + v.size()) throw x4::Error("--lang takes a number, e.g. 49");
    }
    auto db = x4::TextDb::load(fs, lang);
    if (db.merge_errors()) std::cerr << "warning: " << db.merge_errors() << " patch errors in " << x4::TextDb::path_for(lang) << "\n";
    std::optional<x4::TextDb> en;  // ids missing in the chosen language fall back to English
    x4::ResolveOptions opt;
    if (lang != x4::kEnglish) {
        en = x4::TextDb::load(fs, x4::kEnglish);
        opt.fallback = &*en;
    }
    bool raw = a.has("raw");
    if (a.has("resolve")) {
        std::cout << printable_text(x4::resolve_text(db, a.get("resolve"), 0, opt), true) << "\n";
    } else if (a.has("find")) {
        std::string needle = x4::folded(a.get("find"));
        std::size_t n = 0;
        for (auto& [k, t] : db.texts()) {
            std::string shown = raw ? t : x4::resolve_text(db, t, k.page, opt);
            if (x4::folded(shown).find(needle) == std::string::npos) continue;
            std::cout << "{" << k.page << "," << k.id << "}: " << printable_text(shown, false) << "\n";
            ++n;
        }
        std::cerr << n << " matches\n";
    } else if (a.pos.size() >= 3) {
        auto ref = x4::parse_text_ref("{" + a.pos[1] + "," + a.pos[2] + "}");
        if (!ref) throw x4::Error("page and id are numbers: text 20101 10101");
        if (raw) {
            const std::string* t = db.raw(*ref);
            if (!t && opt.fallback) t = opt.fallback->raw(*ref);
            std::cout << (t ? *t : x4::missing_text(*ref)) << "\n";
        } else {
            std::cout << printable_text(x4::text(db, *ref, opt), true) << "\n";
        }
    } else {
        throw x4::Error("usage: text <page> <id> | --resolve <text> | --find <substring> | --languages [--lang N] [--raw]");
    }
    print_warnings();
    return 0;
}

std::string owner_label(const std::string& owner) { return owner.empty() ? "base" : owner; }

// --check: dangling entries and duplicates per index, counted per contributing extension
void macro_check(const x4::GameFs& fs, const x4::AssetIndex& ix, bool deep) {
    for (auto kind : {x4::IndexKind::Macros, x4::IndexKind::Components}) {
        const auto& t = ix.table(kind);
        auto r = t.report();
        std::cout << x4::index_path(kind) << ": " << r.entries << " entries (" << r.wildcards << " patterns), "
                  << r.dangling.size() << " dangling, " << r.duplicates.size() << " duplicate names";
        if (r.skipped) std::cout << ", " << r.skipped << " skipped (no name or value)";
        std::cout << "\n";
        struct Counts {
            std::size_t entries = 0, dangling = 0, missing_inside = 0;
        };
        std::map<std::string, Counts> per;
        for (auto& e : t.entries()) ++per[owner_label(e.owner)].entries;
        for (auto* e : r.dangling) {
            ++per[owner_label(e->owner)].dangling;
            std::cout << "  dangling  " << e->name << " -> " << e->path << "  (" << owner_label(e->owner) << ")\n";
        }
        for (auto& d : r.duplicates) {
            std::cout << "  duplicate " << d.key << (d.same_path ? "  (same file)" : "") << "\n";
            for (auto* e : d.entries)
                std::cout << "      " << (e == d.entries.back() ? "wins " : "     ") << e->path << (e->exists ? "" : " [missing]")
                          << "  (" << owner_label(e->owner) << ")\n";
        }
        if (deep) {
            // every exact entry with a file: is the named element really in it (merged, as the game sees it)?
            std::size_t checked = 0;
            for (auto& e : t.entries()) {
                if (e.wildcard || !e.exists) continue;
                auto m = t.resolve(e.name);
                if (!m || m->entry != &e) continue;  // a duplicate that loses: the winner is checked
                ++checked;
                bool found = false;
                std::string why;
                try {
                    auto doc = x4::read_index_file(fs, e.path);
                    found = kind == x4::IndexKind::Macros ? x4::read_macro(*doc, e.name).has_value()
                                                          : static_cast<bool>(x4::find_component(*doc, e.name));
                } catch (const x4::Error& err) {
                    why = std::string(": ") + err.what();
                }
                if (!found) {
                    ++per[owner_label(e.owner)].missing_inside;
                    std::cout << "  not in its file  " << e.name << " -> " << e.path << why << "  (" << owner_label(e.owner) << ")\n";
                }
            }
            std::cout << "  deep: " << checked << " files parsed\n";
        }
        std::cout << "  per extension: entries, dangling" << (deep ? ", not in file" : "") << "\n";
        for (auto& [o, c] : per) {
            std::cout << "    " << o << "\t" << c.entries << "\t" << c.dangling;
            if (deep) std::cout << "\t" << c.missing_inside;
            std::cout << "\n";
        }
    }
    if (ix.merge_errors) std::cout << ix.merge_errors << " patch errors in the index files\n";
}

int cmd_macro(const Args& a) {
    auto& fs = game();
    auto ix = x4::AssetIndex::load(fs);
    if (a.has("check")) {
        macro_check(fs, ix, a.has("deep"));
    } else if (a.has("find")) {
        auto hits = ix.macros.find(a.get("find"));
        for (auto* e : hits) std::cout << e->name << "\t" << e->path << "\t" << owner_label(e->owner) << "\n";
        std::cerr << hits.size() << " matches\n";
    } else if (a.pos.size() >= 2) {
        int lang = x4::kEnglish;
        if (a.has("lang")) {
            auto v = a.get("lang");
            auto [p, ec] = std::from_chars(v.data(), v.data() + v.size(), lang);
            if (ec != std::errc() || p != v.data() + v.size()) throw x4::Error("--lang takes a number, e.g. 49");
        }
        const std::string& name = a.pos[1];
        std::string err;
        auto r = x4::find_macro(fs, ix, name, &err);
        if (!r) {
            // still show where the index points, so a dangling entry is visible
            if (auto m = ix.macros.resolve(name))
                std::cout << "entry      " << m->entry->name << " = " << m->entry->value << "  ("
                          << owner_label(m->entry->owner) << ")\n";
            throw x4::Error(err);
        }
        auto& e = *r->match.entry;
        std::cout << "macro      " << r->info.name << "\n";
        std::cout << "entry      " << e.name << " = " << e.value << "  (" << owner_label(e.owner) << ")\n";
        std::cout << "file       " << r->match.path << "  (" << r->origin << ")"
                  << (r->colocated ? "  found beside other macros: its entry names " + r->match.entry->path : "") << "\n";
        std::cout << "class      " << r->info.cls << "\n";
        std::cout << "component  " << r->info.component;
        if (r->component)
            std::cout << " -> " << r->component->path << (r->component->exists ? "" : " [missing]") << "  ("
                      << owner_label(r->component->entry->owner) << ")";
        else if (!r->info.component.empty())
            std::cout << "  (not in index/components.xml)";
        std::cout << "\n";
        if (!r->info.ident_name.empty() || !r->info.ident_basename.empty()) {
            auto db = x4::TextDb::load(fs, lang);
            std::optional<x4::TextDb> en;  // ids missing in the chosen language fall back to English
            x4::ResolveOptions opt;
            if (lang != x4::kEnglish) {
                en = x4::TextDb::load(fs, x4::kEnglish);
                opt.fallback = &*en;
            }
            std::cout << "name       " << printable_text(x4::macro_display_name(r->info, db, opt), false) << "  ("
                      << (r->info.ident_name.empty() ? r->info.ident_basename : r->info.ident_name) << ", lang "
                      << lang << ")\n";
        }
        std::cout << "connections " << r->info.connections.size() << "\n";
        for (auto& c : r->info.connections) {
            std::cout << "  " << c.ref;
            if (!c.macro.empty()) std::cout << " -> " << c.macro << (c.connection.empty() ? "" : " (" + c.connection + ")");
            std::cout << "\n";
        }
    } else {
        throw x4::Error("usage: macro <name> [--lang N] | --find <text> | --check [--deep]");
    }
    print_warnings();
    return 0;
}


// ---- models (docs/formats/xmf.md, docs/formats/xac.md) ----

// the bytes of a model file: a file on disk when the path exists there, else the virtual path (an extension's whole
// file at that path wins over the base; research, docs/formats/extensions.md)
std::vector<std::uint8_t> read_model_file(const std::string& spec, std::string* where = nullptr) {
    std::error_code ec;
    auto disk = x4::utf8_path(spec);
    if (std::filesystem::is_regular_file(disk, ec)) {
        auto s = read_file(disk);
        if (where) *where = "disk";
        return {s.begin(), s.end()};
    }
    auto& fs = game();
    auto* vf = fs.find(spec);
    if (!vf) throw x4::Error("no such file on disk or in the game: " + spec);
    if (vf->patches.empty() && !vf->base) throw x4::Error("no file at " + spec);
    const x4::FileRef& f = vf->base ? *vf->base : vf->patches.back();
    if (where) *where = f.origin();
    return fs.read(f);
}

bool is_xac(const std::vector<std::uint8_t>& b) { return b.size() >= 4 && std::memcmp(b.data(), "XAC ", 4) == 0; }

std::string bounds_text(const x4::Bounds& b) {
    if (b.empty) return "empty";
    return std::format("min ({:.3f}, {:.3f}, {:.3f}) max ({:.3f}, {:.3f}, {:.3f}) size ({:.3f}, {:.3f}, {:.3f})", b.min[0],
                       b.min[1], b.min[2], b.max[0], b.max[1], b.max[2], b.max[0] - b.min[0], b.max[1] - b.min[1],
                       b.max[2] - b.min[2]);
}

// writes <out> and <out minus .obj>.mtl beside it
std::string path_text(const std::filesystem::path& p) {  // UTF-8, as write_out and the MTL take it
    auto u = p.u8string();
    return {u.begin(), u.end()};
}

// the MTL lines of a game material: its textures by their game paths as comments, or with `dir` as PNG files written
// there (each once). PBR keys (map_Pr, map_Pm, norm) as Blender and most viewers read them
std::string mtl_lines(const x4::MaterialLibrary& lib, const std::string& name, const std::filesystem::path& dir,
                      const std::string& shown_dir, std::set<std::string>& written) {
    const auto* m = lib.find(name);
    if (!m) return {};
    const bool light = lib.effects().contains(m->name);
    std::string s = "# " + m->shader + " " + m->blend + "\nKd 1 1 1\nKa 0 0 0\nKs 0.2 0.2 0.2\nNs 30\n";
    if (light) s += "d 0.3\n";
    if (m->shader.find("_logo") != std::string::npos) s += "d 0\n";  // the game puts its owner's logo there
    const std::pair<const char*, const char*> keys[] = {
        {"diffuse_map", "map_Kd"}, {"normal_map", "map_Bump -bm 1"},       {"smooth_map", "map_Ps"},
        {"metal_map", "map_Pm"},   {"color_glow_map", "map_Ke"},
    };
    for (auto& [property, key] : keys) {
        const std::string file = m->map(property);
        if (file.empty()) continue;
        if (dir.empty()) {
            s += std::format("# {} {}\n", key, file);
            continue;
        }
        // tools read roughness, the game stores smoothness; and a normal's green up the texture, the game's runs down
        const bool smooth = std::string_view(property) == "smooth_map", normal = std::string_view(property) == "normal_map";
        std::string png = file.substr(0, file.rfind('.'));
        std::replace(png.begin(), png.end(), '/', '.');  // the whole path: names repeat between folders
        png += smooth ? ".roughness.png" : normal ? ".gl.png" : ".png";
        if (written.insert(png).second) {
            try {
                auto img = x4::read_texture(x4::read_whole(game(), file));
                for (std::size_t i = 0; (smooth || normal) && i + 4 <= img.rgba.size(); i += 4) {
                    if (normal) img.rgba[i + 1] = static_cast<std::uint8_t>(255 - img.rgba[i + 1]);
                    else img.rgba[i] = img.rgba[i + 1] = img.rgba[i + 2] = static_cast<std::uint8_t>(255 - img.rgba[i]);
                }
                auto bytes = x4::write_png(img);
                write_out(std::string(bytes.begin(), bytes.end()), path_text(dir / x4::utf8_path(png)));
            } catch (const x4::Error& e) {
                std::cerr << "warning: " << file << ": " << e.what() << "\n";
                continue;
            }
        }
        s += std::format("{} {}/{}\n", smooth ? "map_Pr" : key, shown_dir, png);
        if (std::string_view(property) == "diffuse_map" && m->blend.starts_with("ALPHA"))
            s += std::format("map_d -imfchan m {}/{}\n", shown_dir, png);
    }
    return s;
}

// OBJ has no place for a tint times a picture, light or number pictures: a script does that in Blender
constexpr const char* kBlenderScript = R"~(# Written by x4kit-cli. In Blender: Scripting > Open > Run, or
#   blender --python "<this file>"
# Imports the OBJ beside it and sets up what OBJ cannot say: the hull's colour is its vertex tint times the texture,
# roughness and metalness are numbers, not colours, and plumes and light cones shine instead of standing there as solids.
import os
import re
import bpy

here = os.path.dirname(os.path.abspath(__file__)) if "__file__" in globals() else bpy.path.abspath("//")
name = "@NAME@"
bpy.ops.wm.obj_import(filepath=os.path.join(here, name + ".obj"))

light = {}  # material -> its blend mode
with open(os.path.join(here, name + ".mtl"), encoding="utf-8") as f:
    current = ""
    for line in f:
        if line.startswith("newmtl "):
            current = line[7:].strip()
        elif current not in light and (m := re.match(r"# (\S+) (\S+)$", line)):
            light[current] = m.group(2)

for obj in bpy.context.selected_objects:
    for slot in obj.material_slots:
        material = slot.material
        if not material or material.get("x4kit"):
            continue
        material["x4kit"] = True
        nodes, links = material.node_tree.nodes, material.node_tree.links
        shader = next((n for n in nodes if n.type == "BSDF_PRINCIPLED"), None)
        if not shader:
            continue
        for socket in ("Roughness", "Metallic", "Normal"):
            stack = [l.from_node for l in shader.inputs[socket].links]
            while stack:
                node = stack.pop()
                if node.type == "TEX_IMAGE" and node.image:
                    node.image.colorspace_settings.name = "Non-Color"
                stack += [l.from_node for i in node.inputs for l in i.links]
        base = shader.inputs["Base Color"]
        tint = nodes.new("ShaderNodeVertexColor")
        tint.layer_name = "Color"
        mix = nodes.new("ShaderNodeMix")
        mix.data_type, mix.blend_type = "RGBA", "MULTIPLY"
        mix.inputs["Factor"].default_value = 1
        a, b = (s for s in mix.inputs if s.name in "AB" and s.type == "RGBA")
        out = next(s for s in mix.outputs if s.type == "RGBA")
        if base.links:
            links.new(base.links[0].from_socket, a)
        else:
            a.default_value = base.default_value
        links.new(tint.outputs["Color"], b)
        links.new(out, base)
        blend = light.get(material.name, "NONE")
        if blend.startswith("ADDITIVE") or blend in ("SCREEN", "DISTORTION"):
            glow, clear, add = nodes.new("ShaderNodeEmission"), nodes.new("ShaderNodeBsdfTransparent"), nodes.new("ShaderNodeAddShader")
            links.new(out, glow.inputs["Color"])
            glow.inputs["Strength"].default_value = 0 if blend == "DISTORTION" else 1
            links.new(glow.outputs[0], add.inputs[0])
            links.new(clear.outputs[0], add.inputs[1])
            surface = next(n for n in nodes if n.type == "OUTPUT_MATERIAL").inputs["Surface"]
            links.new(add.outputs[0], surface)
            material.surface_render_method = "BLENDED"
)~";

void write_obj(const x4::ObjWriter& w, const std::string& out, const std::string& textures = {}) {
    auto p = x4::utf8_path(out);
    auto mtl = p;
    mtl.replace_extension(".mtl");
    const auto lib = x4::MaterialLibrary::load(game());
    std::set<std::string> written;
    std::filesystem::path dir;
    std::string shown;
    if (!textures.empty()) {
        dir = x4::utf8_path(textures);
        std::filesystem::create_directories(dir);
        std::error_code ec;  // as the MTL names them: from its own folder where that works
        auto rel = std::filesystem::relative(dir, p.has_parent_path() ? p.parent_path() : std::filesystem::path("."), ec);
        shown = path_text(ec || rel.empty() ? dir : rel);
        std::replace(shown.begin(), shown.end(), '\\', '/');
    }
    write_out(w.mtl([&](const std::string& name) { return mtl_lines(lib, name, dir, shown, written); }), path_text(mtl));
    write_out(w.obj(path_text(mtl.filename())), out);
    std::cout << "wrote " << out << " (" << w.vertices() << " vertices, " << w.triangles() << " triangles) and "
              << mtl.filename().string() << "\nbounds " << bounds_text(w.bounds()) << "\n";
    if (!textures.empty()) {
        std::string script = kBlenderScript;
        const std::string place = "@NAME@", stem = path_text(p.stem());
        std::string quoted;
        for (char c : stem) quoted += c == '"' || c == '\\' ? std::string("\\") + c : std::string(1, c);
        script.replace(script.find(place), place.size(), quoted);
        auto py = p;
        py.replace_extension(".blender.py");
        write_out(script, path_text(py));
        std::cout << written.size() << " textures in " << textures << "; " << path_text(py.filename()) << " sets them up in Blender\n";
    }
}

std::string xmf_signature(const x4::XmfFile& f) {
    std::string s = std::format("v{} prim{}", f.version, f.primitive);
    for (auto& b : f.buffers) {
        s += " |";
        if (b.is_index()) {
            s += b.format == x4::kXmfIndex16 ? " I16" : " I32";
        } else {
            s += std::format(" t{} f{} {}B", b.type, b.format, b.item_size);
            for (auto& e : b.layout())
                s += std::format(" {}:{}{}", x4::xmf_type_name(e.type), x4::xmf_usage_name(e.usage), e.usage_index);
        }
        if (!b.compressed) s += " plain";
    }
    return s;
}

void xmf_info(const x4::XmfFile& f) {
    std::cout << std::format("XMF version {}, {} bytes; vertices {}, indices {}, primitive {}, culling_cw {}, right_hand {}",
                             f.version, f.file_size, f.vertex_count, f.index_count, f.primitive, f.culling_cw,
                             f.right_hand)
              << "\n";
    std::cout << std::format("bbox center ({}, {}, {}) size ({}, {}, {})", f.bbox_center[0], f.bbox_center[1],
                             f.bbox_center[2], f.bbox_size[0], f.bbox_size[1], f.bbox_size[2])
              << "\n";
    for (std::size_t i = 0; i < f.buffers.size(); ++i) {
        auto& b = f.buffers[i];
        std::cout << std::format("buffer {}: {} type {} format {} items {} x {} B, {} {} B at {}", i,
                                 b.is_index() ? "index" : "vertex", b.type, b.format, b.item_count, b.item_size,
                                 b.compressed ? "zlib" : "plain", b.stored_size, f.data_start + b.data_offset)
                  << "\n";
        for (auto& e : b.layout())
            std::cout << std::format("    +{:<3} {:<10} {}{}", e.offset, x4::xmf_type_name(e.type),
                                     x4::xmf_usage_name(e.usage), e.usage_index)
                      << "\n";
    }
    for (std::size_t i = 0; i < f.materials.size(); ++i)
        std::cout << std::format("material {}: indices {}..{} ({} triangles) {}", i, f.materials[i].first,
                                 f.materials[i].first + f.materials[i].count, f.materials[i].count / 3,
                                 f.materials[i].name)
                  << "\n";
    for (auto& n : f.notes) std::cout << "note: " << n << "\n";
}

void xac_info(const x4::XacActor& a) {
    std::cout << std::format("XAC {}.{}; source '{}', file '{}', exported '{}', actor '{}'", a.major, a.minor,
                             a.source_app, a.original_file, a.export_date, a.actor_name)
              << "\n";
    std::cout << "chunks:";
    std::map<std::string, int> kinds;
    for (auto& c : a.chunks) ++kinds[std::format("{}v{}", c.type, c.version)];
    for (auto& [k, n] : kinds) std::cout << " " << k << "x" << n;
    std::cout << "\nnodes " << a.nodes.size() << ", materials " << a.materials.size() << " (declared "
              << a.material_total << "), meshes " << a.meshes.size() << ", skins " << a.skins.size()
              << ", morph targets " << a.morph_targets << "\n";
    for (std::size_t i = 0; i < a.materials.size(); ++i) {
        std::cout << "material " << i << ": " << a.materials[i].name;
        for (auto& l : a.materials[i].layers) std::cout << "  [map " << int(l.map_type) << " " << l.texture << "]";
        std::cout << "\n";
    }
    for (std::size_t i = 0; i < a.meshes.size(); ++i) {
        auto& m = a.meshes[i];
        std::cout << std::format("mesh {}: node {} '{}'{}, {} vertices, {} indices, {} submeshes, layers", i, m.node,
                                 a.nodes[m.node].name, m.collision ? " (collision)" : "", m.vertex_count,
                                 m.index_count, m.submeshes.size());
        for (auto& at : m.attributes) std::cout << " " << at.type << ":" << at.size << "B";
        std::cout << "\n";
        for (auto& s : m.submeshes)
            std::cout << std::format("    submesh: {} vertices, {} triangles, {} bones, material {}", s.vertex_count,
                                     s.indices.size() / 3, s.bones, a.materials[s.material].name)
                      << "\n";
    }
    for (auto& n : a.notes) std::cout << "note: " << n << "\n";
}

// --check: every .xmf and .xac the game has, parsed and turned into triangles; what varies, what fails, how long
int mesh_check(const std::string& filter) {
    auto& fs = game();
    auto t0 = std::chrono::steady_clock::now();
    std::size_t n_xmf = 0, ok_xmf = 0, n_xac = 0, ok_xac = 0, compressed = 0, plain = 0, deleted = 0;
    std::size_t bbox_set = 0, unknown_set = 0, flags_set = 0, mats_exact = 0, mats_gap = 0;
    std::map<std::size_t, std::size_t> mat_counts;
    std::uint64_t bytes = 0, verts = 0, tris = 0;
    std::map<std::string, std::size_t> variants, notes, errors;
    std::map<std::string, std::string> variant_example, error_example;
    auto shape = [](std::string s) {  // group messages by their wording, numbers removed
        std::string o;
        for (char c : s)
            if (!(c >= '0' && c <= '9')) o += c;
            else if (o.empty() || o.back() != '#') o += '#';
        return o;
    };
    for (auto& [path, vf] : fs.files()) {
        bool xmf = path.ends_with(".xmf"), xac = path.ends_with(".xac");
        if (!xmf && !xac) continue;
        if (!filter.empty() && path.find(filter) == std::string::npos) continue;
        if (vf.patches.empty() && !vf.base) continue;
        const x4::FileRef& ref = vf.base ? *vf.base : vf.patches.back();
        if (ref.size == 0) {  // a 0-byte entry deletes an earlier file (docs/formats/catalog.md): nothing to read
            ++deleted;
            continue;
        }
        (xmf ? n_xmf : n_xac)++;
        try {
            auto b = fs.read(ref);
            bytes += b.size();
            if (xmf) {
                auto f = x4::read_xmf(b);
                auto sig = xmf_signature(f);
                if (!variants[sig]++) variant_example[sig] = path;
                for (auto& bf : f.buffers) (bf.compressed ? compressed : plain)++;
                for (auto& n : f.notes) ++notes[shape(n)];
                if (f.bbox_size != std::array<float, 3>{} || f.bbox_center != std::array<float, 3>{}) ++bbox_set;
                if (f.culling_cw || f.right_hand || f.optimization) {
                    ++flags_set;
                    auto k = std::format("header culling_cw {} right_hand {} optimization {}", f.culling_cw,
                                         f.right_hand, f.optimization);
                    if (!notes[k]++) variant_example[k] = path;
                }
                for (auto& bf : f.buffers)
                    if (bf.unknown != std::array<std::uint32_t, 5>{}) {
                        ++unknown_set;
                        break;
                    }
                ++mat_counts[f.materials.size()];
                if (!f.materials.empty()) {  // do the ranges tile the index buffer in order?
                    std::uint64_t at = 0;
                    bool exact = true;
                    for (auto& mt : f.materials) {
                        if (mt.first != at) exact = false;
                        at = std::uint64_t(mt.first) + mt.count;
                    }
                    (exact && at == f.index_count ? mats_exact : mats_gap)++;
                    if (!(exact && at == f.index_count) && !notes["material ranges do not tile the indices"]++)
                        variant_example["material ranges do not tile the indices"] = path;
                }
                auto m = x4::xmf_mesh(f);
                verts += m.vertex_count();
                tris += m.indices.size() / 3;
                ++ok_xmf;
            } else {
                auto a = x4::read_xac(b);
                static const std::regex sizes(R"(\(\d+ bytes\)|\d+ of \d+)");  // keep chunk types, drop sizes
                for (auto& n : a.notes) ++notes["xac: " + std::regex_replace(n, sizes, "#")];
                for (auto& m : a.meshes) {
                    auto mm = x4::xac_mesh(a, m);
                    verts += mm.vertex_count();
                    tris += mm.indices.size() / 3;
                }
                ++ok_xac;
            }
        } catch (const std::exception& e) {
            auto k = shape(e.what());
            if (!errors[k]++) error_example[k] = path + ": " + e.what();
        }
    }
    double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::cout << std::format("xmf: {} of {} parse and triangulate; xac: {} of {}; {:.1f} MB read in {:.1f} s", ok_xmf,
                             n_xmf, ok_xac, n_xac, bytes / 1e6, secs)
              << "\n";
    std::cout << std::format("buffers: {} zlib, {} plain; {} vertices, {} triangles in all; {} 0-byte (deleted) entries",
                             compressed, plain, verts, tris, deleted)
              << "\n";
    std::cout << std::format("xmf headers: {} with a bounding box, {} with culling/handedness/optimization set, {} with "
                             "non-zero unknown descriptor fields; material ranges tile the indices in {}, not in {}",
                             bbox_set, flags_set, unknown_set, mats_exact, mats_gap)
              << "\nmaterials per file:";
    for (auto& [k, n] : mat_counts) std::cout << " " << k << ":" << n;
    std::cout << "\n";
    std::vector<std::pair<std::size_t, std::string>> v;
    for (auto& [k, n] : variants) v.push_back({n, k});
    std::sort(v.rbegin(), v.rend());
    std::cout << "xmf layouts (" << v.size() << "):\n";
    for (auto& [n, k] : v) std::cout << std::format("  {:>6}  {}\n          e.g. {}\n", n, k, variant_example[k]);
    if (!notes.empty()) std::cout << "notes:\n";
    for (auto& [k, n] : notes) {
        std::cout << std::format("  {:>6}  {}\n", n, k);
        if (variant_example.contains(k)) std::cout << "          e.g. " << variant_example[k] << "\n";
    }
    if (!errors.empty()) std::cout << "errors:\n";
    for (auto& [k, n] : errors) std::cout << std::format("  {:>6}  {}\n          e.g. {}\n", n, k, error_example[k]);
    return errors.empty() ? 0 : 1;
}

int cmd_mesh(const Args& a) {
    if (a.has("rewrite-ani")) return ani_rewrite(game(), a.pos.size() >= 2 ? x4::normalize_path(a.pos[1]) : std::string());
    if (a.has("rewrite")) return xmf_rewrite(game(), a.pos.size() >= 2 ? x4::normalize_path(a.pos[1]) : std::string());
    if (a.has("check")) {
        int r = mesh_check(a.pos.size() >= 2 ? x4::normalize_path(a.pos[1]) : std::string());
        print_warnings();
        return r;
    }
    if (a.has("check-frames")) return xmf_frames(game(), a.pos.size() >= 2 ? x4::normalize_path(a.pos[1]) : std::string());
    if (a.has("check-shapes")) return jcs_check(game(), a.pos.size() >= 2 ? x4::normalize_path(a.pos[1]) : std::string());
    if (a.pos.size() < 2) throw x4::Error("usage: mesh <path.xmf|path.xac> [-o out.obj] [--info] | mesh --check [text]");
    std::string where;
    auto bytes = read_model_file(a.pos[1], &where);
    std::cout << a.pos[1] << "  (" << where << ")\n";
    x4::ObjWriter w;
    w.vertex_colors = a.has("textures");
    if (is_xac(bytes)) {
        auto actor = x4::read_xac(bytes);
        if (a.has("info") || !a.has("o")) xac_info(actor);
        for (auto& m : actor.meshes) {
            if (m.collision && !a.has("collision")) continue;
            auto mesh = x4::xac_mesh_right_handed(actor, m);
            if (a.has("info")) std::cout << "  " << actor.nodes[m.node].name << ": " << bounds_text(x4::bounds(mesh)) << "\n";
            w.add(mesh, actor.nodes[m.node].name, {}, false);
        }
    } else {
        auto f = x4::read_xmf(bytes);
        if (a.has("info") || !a.has("o")) xmf_info(f);
        auto mesh = x4::xmf_mesh(f);
        std::cout << "triangles " << mesh.indices.size() / 3 << ", bounds " << bounds_text(x4::bounds(mesh)) << " (game space)\n";
        auto stem = x4::utf8_path(a.pos[1]).stem().string();
        w.add(mesh, stem);
    }
    if (a.has("o")) write_obj(w, a.get("o"), a.get("textures"));
    print_warnings();
    return 0;
}

int number_opt(const Args& a, const char* key, int def);  // below

int model_slots(const std::string& name, const std::string& loadout, int lang) {
    auto& fs = game();
    auto ix = x4::AssetIndex::load(fs);
    auto ship = x4::equipment_slots(fs, ix, name, loadout);
    auto all = x4::load_equipment(fs, ix);
    auto db = x4::TextDb::load(fs, lang);
    std::cout << "macro      " << ship.macro << "\nloadout    "
              << (ship.loadout.empty() ? "none (the game equips it at run time)" : ship.loadout) << "\n";
    std::map<std::vector<const x4::Equipment*>, std::vector<const x4::EquipmentSlot*>> groups;  // slots taking the same
    std::vector<std::vector<const x4::Equipment*>> order;
    for (auto& s : ship.slots) {
        std::vector<const x4::Equipment*> fit;
        for (auto& e : all)
            if (x4::equipment_fits(s.tags, e.tags)) fit.push_back(&e);
        auto [it, fresh] = groups.try_emplace(fit);
        if (fresh) order.push_back(fit);
        it->second.push_back(&s);
    }
    for (auto& fit : order) {
        std::cout << "\n";
        for (auto* s : groups[fit])
            std::cout << std::format("  {:<28} {} {}{}  {}\n", s->name, s->size.empty() ? "-" : s->size, s->kind,
                                     s->group.empty() ? "" : "  " + s->group, s->macro.empty() ? "(empty)" : s->macro);
        std::cout << "    " << fit.size() << " fit:\n";
        for (auto* e : fit) {
            x4::MacroInfo info;
            info.ident_name = e->name;
            std::cout << std::format("    {} {:<44} {}\n", e->ware.empty() ? "*" : " ", e->macro,
                                     e->name.empty() ? "" : printable_text(x4::macro_display_name(info, db), false));
        }
    }
    std::cout << "\n" << ship.slots.size() << " slots\n";
    return 0;
}

// what ships can be given to land on: the value of `macro` in the field `pads`
int landing_pads(int lang) {
    auto& fs = game();
    const auto pads = x4::load_pads(fs, x4::AssetIndex::load(fs));
    auto db = x4::TextDb::load(fs, lang);
    for (auto& p : pads) {
        x4::MacroInfo info;
        info.ident_name = p.name;
        std::map<std::string, int> sizes;
        for (auto& b : p.bays) ++sizes[b.size];
        std::string has;
        for (auto& [size, n] : sizes) has += std::format("{}{} x {}", has.empty() ? "" : ", ", n, size);
        std::cout << std::format("{:<44} {:<24} {:>3} ships, {}{}\n", p.macro, has, p.ships, p.own ? "own: " + x4::resolve_text(db, p.title) : p.name.empty() ? p.ship : printable_text(x4::macro_display_name(info, db), false), p.seen ? "" : "  (nothing to see)");
    }
    std::cout << "\n" << pads.size() << " landing pads\n";
    return 0;
}

// what an effect of libraries/effects.xml shows, and when
int effect_models(const std::string& effect) {
    auto& fs = game();
    const auto index = x4::AssetIndex::load(fs);
    for (auto& l : x4::effect_layers(fs, effect)) {
        std::size_t triangles = 0;
        std::string wrong;
        try {
            for (auto& m : x4::load_model(fs, index, l.macro, {}).meshes) triangles += m.indices.size() / 3;
        } catch (const x4::Error& e) {
            wrong = e.what();
        }
        std::cout << std::format("{:<48} from {:g} s for {:g} s, fades {:g} s, x{:g}, {:g} %\t{}\n", l.macro, l.delay, l.duration, l.fadeout, l.scale, l.chance, wrong.empty() ? std::to_string(triangles) + " triangles" : wrong);
    }
    return 0;
}

int cmd_model(const Args& a) {
    if (a.has("effect")) return effect_models(a.get("effect"));
    if (a.has("pads")) return landing_pads(number_opt(a, "lang", x4::kEnglish));
    if (a.pos.size() < 2) throw x4::Error("usage: model <macro or component> [-o out.obj] [--lod N] [--collision] [--no-connected] [--loadout id|none] [--equip slot=macro] [--doors] [--moves] [--folded] | --slots; model --pads");
    if (a.has("snaps")) {
        const auto m = x4::load_snaps(game(), x4::AssetIndex::load(game()), a.pos[1]);
        if (!m) throw x4::Error("no macro " + a.pos[1]);
        for (auto& p : m->points) std::cout << std::format("{:<24} {:>9.2f} {:>9.2f} {:>9.2f}  turned {:<20} {}\n", p.name, p.at.pos[0], p.at.pos[1], p.at.pos[2], x4::angles_text(p.at.rot), p.tags);
        std::cout << m->points.size() << " points where other modules dock\n";
        return 0;
    }
    if (a.has("slots")) return model_slots(a.pos[1], a.get("loadout"), number_opt(a, "lang", x4::kEnglish));
    auto& fs = game();
    auto ix = x4::AssetIndex::load(fs);
    x4::ModelOptions opt;
    if (a.has("lod")) {
        auto v = a.get("lod");
        auto [p, ec] = std::from_chars(v.data(), v.data() + v.size(), opt.lod);
        if (ec != std::errc() || p != v.data() + v.size() || opt.lod < 0) throw x4::Error("--lod takes a number >= 0");
    }
    opt.collision = a.has("collision");
    opt.connected = !a.has("no-connected");
    opt.doors = a.has("doors");
    opt.moves = a.has("moves");
    opt.folded = a.has("folded");
    opt.loadout = a.get("loadout");
    std::istringstream choices(a.get("equip"));
    for (std::string line; std::getline(choices, line);) {
        const auto eq = line.find('=');
        if (eq == std::string::npos || !eq) throw x4::Error("--equip takes <slot>=<macro>, got " + line);
        opt.equip[line.substr(0, eq)] = line.substr(eq + 1);
    }
    auto m = x4::load_model(fs, ix, a.pos[1], opt);
    if (!m.macro.empty()) std::cout << "macro      " << m.macro << "\n";
    std::cout << "component  " << m.component << "  (" << m.component_file << ")\n";
    std::cout << "geometry   " << m.geometry << "\n";
    if (!m.macro.empty() && opt.connected)
        std::cout << "loadout    " << (m.loadout.empty() ? "none (equipment slots stay empty)" : m.loadout) << "\n";
    if (auto where = ix.components.resolve(m.component); where && where->exists)
        if (auto doc = x4::read_index_file(fs, where->path); auto v = x4::inside_view(fs, x4::find_component(*doc, m.component)))
            std::cout << std::format("inside     the eyes at ({:.2f}, {:.2f}, {:.2f})\n", (*v)[0], (*v)[1], (*v)[2]);
    std::size_t loaded = 0, own = 0, own_loaded = 0, effects = 0, mixed = 0;
    const auto light = x4::effect_materials(fs);
    for (auto& p : m.parts) {
        const bool effect = x4::is_effect(m.meshes[&p - m.parts.data()], light);
        effects += effect;
        std::size_t light_groups = 0, light_triangles = 0;  // light inside a part with hull
        if (!effect)
            for (auto& g : m.meshes[&p - m.parts.data()].groups)
                if (g.count && x4::is_effect(g, light)) ++light_groups, light_triangles += g.count / 3;
        mixed += light_groups > 0;
        if (p.vertices) ++loaded;
        if (!p.slot.empty()) continue;  // attached: summed up per macro below
        ++own;
        if (p.vertices) ++own_loaded;
        auto b = x4::bounds(m.meshes[&p - m.parts.data()]);
        std::cout << std::format("  {:<36} {:>7} v {:>7} t  pos ({:.2f}, {:.2f}, {:.2f})", p.name, p.vertices,
                                 p.triangles, p.world.pos[0], p.world.pos[1], p.world.pos[2]);
        if (!b.empty)
            std::cout << std::format("  size {:.2f} x {:.2f} x {:.2f}", b.max[0] - b.min[0], b.max[1] - b.min[1],
                                     b.max[2] - b.min[2]);
        if (!p.parent.empty()) std::cout << "  parent " << p.parent;
        if (!p.ref.empty()) std::cout << "  ref " << p.ref;
        if (effect) std::cout << "  effect";
        if (light_groups) std::cout << std::format("  {} effect groups ({} t)", light_groups, light_triangles);
        if (p.invisible) std::cout << "  never drawn";
        if (!p.error.empty()) std::cout << "  -- " << p.error;
        std::cout << "\n";
    }
    std::cout << own_loaded << " of " << own << " parts loaded\n";
    std::size_t failed = 0;
    for (auto& at : m.attachments) {
        std::size_t tris = 0, n = 0;
        std::string bad;
        for (std::size_t i = 0; i < m.parts.size(); ++i) {
            auto& p = m.parts[i];
            if (p.slot != at.slot) continue;
            tris += p.triangles;
            if (p.vertices) ++n;
            if (!p.error.empty()) bad += "\n      " + p.name + " -- " + p.error;
        }
        const auto same = static_cast<std::size_t>(std::ranges::count(m.attachments, at.slot, &x4::ModelAttachment::slot));  // (ships on a landing pad)
        n /= same, tris /= same;
        std::cout << std::format("  {:<40} {} {}  {} of {} parts, {} t  pos ({:.2f}, {:.2f}, {:.2f})", at.slot,
                                 at.equipment ? "equipment" : "macro", at.macro, n, at.parts, tris, at.world.pos[0],
                                 at.world.pos[1], at.world.pos[2]);
        if (!at.error.empty()) std::cout << "  -- " << at.error;
        std::cout << bad << "\n";
        if (!at.error.empty()) ++failed;
    }
    if (!m.attachments.empty())
        std::cout << m.attachments.size() - failed << " of " << m.attachments.size() << " connected macros attached, "
                  << loaded << " of " << m.parts.size() << " parts loaded in all\n";
    if (opt.doors) {
        std::map<std::pair<std::string, std::string>, std::vector<const x4::ModelPart*>> doors;
        for (auto& p : m.parts)
            if (p.door) doors[{p.slot, p.door->id}].push_back(&p);
        std::cout << doors.size() << " doors, hatches and lockers\n";
        for (auto& [id, parts] : doors) {
            const auto& d = *parts[0]->door;
            std::cout << std::format("  {:<28} {:<28} {}  {:.1f} s ", id.first.empty() ? "-" : id.first, id.second.substr(id.second.find(' ') + 1),
                                     d.nearby ? std::format("opens within {:.0f} m", d.range) : "when used", d.seconds);
            for (auto p : parts) std::cout << " " << p->name;
            std::cout << "\n";
        }
    }
    if (opt.moves) {
        std::map<std::pair<std::string, std::string>, std::vector<std::pair<const x4::ModelPart*, const x4::ModelMove*>>> moves;
        for (auto& p : m.parts)
            for (auto& v : p.moves) moves[{p.slot, v.id}].emplace_back(&p, &v);
        std::cout << moves.size() << " movements\n";
        for (auto& [id, parts] : moves) {
            std::cout << std::format("  {:<28} {:<16} {:.2f} s there, {:.2f} s back\n", id.first.empty() ? "-" : id.first, id.second, parts[0].second->seconds, parts[0].second->back);
            for (auto& [p, v] : parts) {  // where the part's own middle goes: that is what one sees
                const auto to = v->way.back() * p->world;
                const float w = std::min(1.0f, std::abs(v->way.back().rot[3]));
                std::cout << std::format("      {:<36} ({:.2f}, {:.2f}, {:.2f}) to ({:.2f}, {:.2f}, {:.2f}), turned {:.1f} degrees\n", p->name, p->world.pos[0], p->world.pos[1], p->world.pos[2], to.pos[0], to.pos[1], to.pos[2],
                                         2 * std::acos(w) * 57.29578f);
            }
        }
    }
    if (mixed) std::cout << mixed << " parts hold effect groups beside solid ones\n";
    if (effects) std::cout << effects << " parts are effects (drawn as light: exhaust plumes, light cones, holograms)\n";
    if (a.has("o")) {
        x4::ObjWriter w;
        w.vertex_colors = a.has("textures");
        if (w.vertex_colors && !m.macro.empty()) {
            // in the paint of the race that makes it, as the editor shows it: bare, a hull has the odd colours it is keyed in
            std::string race;
            if (auto mac = x4::find_macro(fs, ix, m.macro)) {
                auto doc = x4::read_index_file(fs, mac->match.path);
                for (auto n : doc->document_element().children("macro"))
                    if (x4::normalize_path(n.attribute("name").as_string()) == x4::normalize_path(m.macro))
                        race = n.child("properties").child("identification").attribute("makerrace").as_string();
            }
            const auto paint = x4::race_paint(fs, race);
            const auto lib = x4::MaterialLibrary::load(fs);
            if (!paint.id.empty())
                for (auto& mesh : m.meshes) {
                    if (mesh.masks.size() != mesh.colors.size()) continue;
                    std::vector<bool> hull(mesh.colors.size() / 4);  // painted: only what the paint's shaders draw
                    for (auto& g : mesh.groups) {
                        const auto* mat = lib.find(g.material);
                        if (mat && mat->shader.find("surface") != std::string::npos || (mat && mat->shader.find("boron") != std::string::npos))
                            for (std::size_t i = g.first; i < std::size_t(g.first) + g.count && i < mesh.indices.size(); ++i)
                                if (mesh.indices[i] < hull.size()) hull[mesh.indices[i]] = true;
                    }
                    for (std::size_t v = 0; v < hull.size(); ++v) {
                        if (!hull[v] || !mesh.masks[v * 4]) continue;
                        auto* c = &mesh.colors[v * 4];
                        const auto p = x4::painted(paint, {c[0] / 255.0f, c[1] / 255.0f, c[2] / 255.0f}, mesh.masks[v * 4] / 255.0f);
                        for (int i = 0; i < 3; ++i) c[i] = static_cast<std::uint8_t>(p[i] * 255 + 0.5f);
                    }
                }
            std::cout << "paint      " << (paint.id.empty() ? "none" : paint.id + " (" + paint.faction + ")") << "\n";
        }
        x4::add_model(w, m);
        write_obj(w, a.get("o"), a.get("textures"));
    }
    print_warnings();
    return 0;
}

int number_opt(const Args& a, const char* key, int def) {
    if (!a.has(key)) return def;
    const std::string s = a.get(key);
    int v = 0;
    auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    if (r.ec != std::errc() || r.ptr != s.data() + s.size() || v < 0) throw x4::Error(std::string("--") + key + " takes a number");
    return v;
}

void save_png(const x4::Image& img, const std::string& out) {
    auto png = x4::write_png(img);
    write_out(std::string(png.begin(), png.end()), out);
    std::cout << std::format("{}: {} x {}\n", out, img.width, img.height);
}

// runs job(i) for every i below n on all cores (decoding thousands of textures); a job catches its own errors
template <class Job>
void on_all_cores(std::size_t n, Job job) {
    std::atomic<std::size_t> next = 0;
    std::vector<std::jthread> threads;
    for (unsigned t = std::max(1u, std::thread::hardware_concurrency()); t > 0; --t)
        threads.emplace_back([&] {
            for (std::size_t i; (i = next++) < n;) job(i);
        });
}

std::string describe(const x4::DdsInfo& d) {
    std::string s = std::format("{} x {}", d.width, d.height);
    if (d.depth > 1) s += std::format(" x {}", d.depth);
    s += std::format(", {} ({}), {} mip levels", x4::to_string(d.format), d.format_name, d.mips);
    if (d.cube) s += ", cube map";
    if (d.layers > 1) s += std::format(", {} layers", d.layers);
    return s;
}

// every name icons.xml gives: patterns as the files they cover, states through their active icon
int icon_check() {
    auto& fs = game();
    auto t0 = std::chrono::steady_clock::now();
    auto icons = x4::IconIndex::load(fs);
    std::vector<std::string> names;
    std::size_t exact = 0, states = 0, patterns = 0, covered = 0;
    for (auto& e : icons.entries()) {
        if (!e.wildcard) {
            names.push_back(e.name);
            ++(e.texture.empty() ? states : exact);
            continue;
        }
        ++patterns;
        // (invert the pattern: the files in its folder, back to the names that reach them)
        std::string path = x4::normalize_path(e.texture);
        const auto star = path.find('*'), dot = path.rfind('.');
        if (star == path.npos || dot == path.npos || dot < star) continue;
        const std::string head = path.substr(0, star), tail = path.substr(star + 1, dot - star - 1);
        for (auto it = fs.files().lower_bound(head); it != fs.files().end() && it->first.starts_with(head); ++it) {
            const std::string& f = it->first;
            const auto end = f.rfind('.');
            if (end == f.npos || end < head.size() + tail.size() || f.find('/', head.size()) != f.npos) continue;
            std::string part = f.substr(head.size(), end - head.size());
            if (!part.ends_with(tail) || part.ends_with("-small")) continue;  // -small: the low quality twin of a file
            part.resize(part.size() - tail.size());
            std::string name = e.name;
            name.replace(name.find('*'), 1, part);
            names.push_back(std::move(name));
            ++covered;
        }
    }
    struct Result {
        bool file = false, ok = false;
        std::string what, wanted;
    };
    std::vector<Result> results(names.size());
    on_all_cores(names.size(), [&](std::size_t i) {
        auto& r = results[i];
        try {
            auto m = icons.find(names[i]);
            r.wanted = m.wanted;
            r.file = !m.file.empty();
            if (!r.file) return;
            x4::load_icon(fs, m, 64);
            r.ok = true;
        } catch (const std::exception& e) {
            r.what = e.what();
        }
    });
    std::size_t found = 0, decoded = 0;
    for (std::size_t i = 0; i < names.size(); ++i) {
        auto& r = results[i];
        found += r.file, decoded += r.ok;
        if (!r.file) std::cout << "no texture: " << names[i] << " -> " << (r.wanted.empty() ? "?" : r.wanted) << "\n";
        else if (!r.ok) std::cout << "FAILED " << names[i] << ": " << r.what << "\n";
    }
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    std::cout << std::format("{} icon names: {} with a texture, {} with states, {} from {} patterns\n", names.size(), exact,
                             states, covered, patterns);
    std::cout << std::format("{} have a file, {} name one that does not exist; {} decoded, {} failed ({} ms)\n", found,
                             names.size() - found, decoded, found - decoded, ms);
    return found == decoded ? 0 : 1;
}

int cmd_icon(const Args& a) {
    if (a.has("check")) return icon_check();
    if (a.pos.size() < 2) throw x4::Error("usage: icon <name> [-o out.png] [--size N] | icon --check");
    auto icons = x4::IconIndex::load(game());
    auto m = icons.find(a.pos[1]);
    if (m.file.empty()) {
        std::cerr << (m.entry ? "the icon's texture does not exist: " + m.wanted : "no icon " + a.pos[1] + " in libraries/icons.xml")
                  << "; the game's menus show " << x4::icon_fallback(a.pos[1]) << " instead\n";
        return 1;
    }
    std::cout << a.pos[1] << ": " << m.file << " (entry " << m.entry->name << ")\n";
    if (a.has("o")) save_png(x4::load_icon(game(), m, static_cast<std::uint32_t>(number_opt(a, "size", 0))), a.get("o"));
    return 0;
}

int texture_check(const std::string& filter) {
    auto& fs = game();
    auto t0 = std::chrono::steady_clock::now();
    std::vector<const x4::VirtualFile*> files;
    for (auto& [path, vf] : fs.files())
        if ((path.ends_with(".gz") || path.ends_with(".dds")) && path.find(filter) != path.npos &&
            (vf.base ? vf.base->size > 0 : !vf.patches.empty() && vf.patches.back().size > 0))  // 0 bytes: deleted
            files.push_back(&vf);
    std::vector<std::string> formats(files.size()), errors(files.size());
    std::atomic<std::uint64_t> packed = 0, plain = 0;
    on_all_cores(files.size(), [&](std::size_t i) {
        try {
            auto b = x4::read_whole(fs, files[i]->path);
            packed += b.size();
            if (x4::is_gzip(b)) b = x4::gunzip(b);
            plain += b.size();
            auto d = x4::dds_info(b);
            formats[i] = std::format("{} ({}){}", x4::to_string(d.format), d.format_name,
                                     d.cube ? ", cube" : d.depth > 1 ? ", volume" : d.layers > 1 ? ", array" : "");
            x4::read_texture(b, 256);
            x4::decode_dds(b, d.mips - 1, d.depth > 1 ? 0 : d.layers - 1);  // (the last picture: the file is all there)
        } catch (const std::exception& e) {
            errors[i] = e.what();
        }
    });
    std::map<std::string, std::size_t> count;
    std::size_t failed = 0;
    for (std::size_t i = 0; i < files.size(); ++i) {
        if (!formats[i].empty()) ++count[formats[i]];
        if (errors[i].empty()) continue;
        ++failed;
        std::cout << "FAILED " << files[i]->path << ": " << errors[i] << "\n";
    }
    for (auto& [f, n] : count) std::cout << std::format("{:7} {}\n", n, f);
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    std::cout << std::format("{} textures, {} failed; {} MB, {} MB unpacked, {} ms\n", files.size(), failed, packed / 1000000,
                             plain / 1000000, ms);
    return failed ? 1 : 0;
}

void print_value(const x4::Field& f, const x4::EntityValue& v, const std::string& indent) {
    if (f.type != x4::FieldType::Rows) {
        std::cout << v.text << (v.display.empty() || v.display == v.text ? "" : "  (" + printable_text(v.display, true) + ")") << "\n";
        return;
    }
    std::cout << v.rows.size() << "\n";
    for (auto& row : v.rows) {
        std::cout << indent << "-\n";
        for (auto& c : f.columns)
            if (auto cell = row.find(c.key); cell != row.end()) {
                std::cout << indent << "  " << c.key << ": ";
                print_value(c, cell->second, indent + "    ");
            }
    }
}

// the entity store over two views of the game, as the editor has them: with the one --project and without it
struct ProjectStore {
    std::shared_ptr<const x4::GameFs> with, without;
    std::unique_ptr<x4::EntityStore> store;
    std::string project;  // its id
    std::function<std::shared_ptr<const x4::TextDb>(int)> texts;
    ProjectStore() {
        auto views = x4::open_views(g_fs_options);
        with = views.with;
        without = views.without;
        project = views.project;
        texts = [known = std::make_shared<std::map<int, std::shared_ptr<const x4::TextDb>>>(), game = with](int l) {
            auto& t = (*known)[l];
            if (!t) t = std::make_shared<x4::TextDb>(x4::TextDb::load(*game, l));
            return t;
        };
        store = std::make_unique<x4::EntityStore>(with, without, std::make_shared<x4::AssetIndex>(x4::AssetIndex::load(*with)), project,
                                                  texts);
    }
    int write(x4::EditedFiles files) const {
        // texts nothing names any more go in the same commit (those of a file edited here are made from that edit)
        for (auto& [path, doc] : store->unused_texts(files)) files[path] = std::move(doc);
        for (auto& w : x4::write_project_files(*without, g_fs_options.extension_folders.at(0), files)) std::cout << w.path << "\t" << w.ops << " ops\n";
        return 0;
    }
};

// entity <kind> --table: tab-separated, a line per entity, numbers as the files write them
int entity_table(const x4::EntityStore& store, const x4::EntityKind& kind, const Args& a, int lang) {
    std::vector<std::string> fields;
    std::istringstream list(a.get("table"));
    for (std::string f; std::getline(list, f, ',');)
        if (!f.empty()) fields.push_back(f);
    auto t = store.table(kind, fields, lang);
    auto sort = a.get("sort");
    if (!sort.empty()) {
        const bool down = sort.starts_with("-");
        if (down) sort.erase(0, 1);
        const auto col = std::find_if(t.fields.begin(), t.fields.end(), [&](auto f) { return f->key == sort; }) - t.fields.begin();
        const bool by_id = sort == "id", by_name = sort == "name";
        if (!by_id && !by_name && col == std::ssize(t.fields)) throw x4::Error("--sort " + sort + ": no column of the table");
        using Key = std::pair<double, std::string>;  // numbers by value, the rest by what is read
        auto key = [&](const x4::EntityTable::Row& r) -> std::optional<Key> {
            if (by_id || by_name) return Key(0, by_id ? r.summary.id : r.summary.name);
            auto& v = r.values[col];
            if (!v.present) return std::nullopt;
            double n = 0;
            auto [p, ec] = std::from_chars(v.text.data(), v.text.data() + v.text.size(), n);
            const bool number = ec == std::errc() && p == v.text.data() + v.text.size();
            return number ? Key(n, "") : Key(0, v.display.empty() ? v.text : v.display);
        };
        std::stable_sort(t.rows.begin(), t.rows.end(), [&](auto& x, auto& y) {
            const auto i = key(x), j = key(y);
            if (!i || !j) return i.has_value() && !j.has_value();  // without a value: last either way
            return down ? *j < *i : *i < *j;
        });
    }
    std::cout << "id\tname";
    for (auto f : t.fields) std::cout << "\t" << f->key;
    std::cout << "\n";
    for (auto& r : t.rows) {
        std::cout << r.summary.id << "\t" << printable_text(r.summary.name, false);
        for (auto& v : r.values) std::cout << "\t" << printable_text(v.display.empty() ? v.text : v.display, false);
        std::cout << "\n";
    }
    return 0;
}

std::vector<x4::EntityStore::Contradiction> project_contradictions() { return ProjectStore().store->contradictions(x4::kEnglish); }

// Every movement of every ship: that rows as the game has them leave its file as it is, and that others come back as they
// were typed, in the tracks and in the component's frames
int motion_check(const x4::EntityStore& store) {
    const auto& kind = *x4::find_entity_kind("ship");
    std::set<std::string> done;
    std::size_t rows = 0, wrong = 0;
    std::map<std::string, std::size_t> ids;
    for (auto& s : store.list(kind, x4::kEnglish)) {
        const auto d = store.read(kind, s.id, x4::kEnglish);
        if (!d || d->motion_path.empty() || !done.insert(d->motion_path).second || !d->values.contains("motions")) continue;
        auto bad = [&](const std::string& what) { ++wrong, std::cout << s.id << "\t" << what << "\n"; };
        const std::string geometry = d->motion_path.substr(0, d->motion_path.size() - 4);
        const auto now = x4::component_tracks(store.game(), geometry), game = x4::component_tracks(store.own_file(d->motion_path) ? store.game() : store.base(), geometry);
        const auto same = store.motion_tracks(kind, s.id, d->values.at("motions"), x4::kEnglish);
        if (!same || x4::write_ani(same->second) != x4::write_ani(now)) bad("not the same without a change");
        auto edited = d->values.at("motions");
        for (auto& r : edited.rows) {
            ++rows;
            const std::string name = r.at("name").text;
            ++ids[name.substr(0, name.find('/'))];
            r["there"].text = "3.7";
            if (!r["back"].text.empty()) r["back"].text = "2.4";
            if (r["loop"].text == "1") continue;
            r["x"].text = "0.35", r["y"].text = "-1.2", r["turn"].text = "12.5 -40 77.25";
        }
        const auto files = store.edit(kind, s.id, {{"motions", edited}}, x4::kEnglish);
        const auto tracks = x4::moved_tracks(game, *files.at(d->motion_path));
        const auto doc = store.document(d->component_path);
        const auto component = x4::find_component(*doc, doc->document_element().child("component").attribute("name").value());
        const auto again = x4::motion_document(component, x4::read_ani(x4::write_ani(tracks)), game);
        std::size_t i = 0;
        for (auto m : again->document_element().children()) {
            if (i >= edited.rows.size()) break;
            for (auto& [key, cell] : edited.rows[i])
                if (std::string(m.attribute(key.c_str()).value()) != cell.text) bad(edited.rows[i].at("name").text + " " + key + ": " + cell.text + " came back as " + m.attribute(key.c_str()).value());
            ++i;
        }
        if (i != edited.rows.size()) bad("other rows came back");
        for (auto& t : tracks)
            for (auto& keys : t.keys)
                for (std::size_t k = 0; k < keys.size(); ++k)
                    if (!std::isfinite(keys[k].time) || (k && keys[k].time < keys[k - 1].time) || keys[k].time > t.duration + 0.07f) {
                        if (!std::ranges::any_of(game, [&](auto& g) { return g.part == t.part && g.animation == t.animation && std::ranges::any_of(g.keys, [&](auto& c) { return !std::ranges::is_sorted(c, {}, &x4::AniKey::time) || (!c.empty() && c.back().time > g.duration * 1.001f); }); }))
                            bad(t.part + " " + t.animation + ": keys out of order");
                        break;
                    }
        // each piece as long in the component as in the tracks, but for the frame the game's own files are off by
        for (auto& [path, file] : files) {
            if (!file || !path.ends_with(".xml")) continue;
            for (auto x : file->select_nodes("//connection[parts/part][not(.//uv_animations)]/animations/animation")) {
                const auto con = x.node().parent().parent();
                for (auto& t : tracks)
                    if (t.animation == x.node().attribute("name").value() && con.child("parts").find_child_by_attribute("part", "name", t.part.c_str())) {
                        const auto s2 = x4::motion_state(t.animation);
                        const float frames = x.node().attribute("end").as_float() - x.node().attribute("start").as_float();
                        // (a mod's own file may disagree with its component from the start: both keep their share)
                        const auto was = con.child("animations") ? x4::find_component(*doc, doc->document_element().child("component").attribute("name").value()).child("connections").find_child_by_attribute("connection", "name", con.attribute("name").value()).child("animations").find_child_by_attribute("animation", "name", t.animation.c_str()) : pugi::xml_node();
                        const float was_frames = was.attribute("end").as_float() - was.attribute("start").as_float();
                        if (std::ranges::any_of(game, [&](auto& g) { return g.part == t.part && g.animation == t.animation && std::abs(was_frames / 30 - g.duration) > 0.1f; })) continue;
                        if (s2 && s2->piece != x4::MotionState::Held && std::abs(frames / 30 - t.duration) > 0.1f && (t.keys[0].size() > 1 || t.keys[1].size() > 1))
                            bad(std::format("{} {}: {} frames for {} s", t.part, t.animation, frames, t.duration));
                    }
            }
        }
    }
    for (auto& [id, n] : ids) std::cout << id << "\t" << n << "\n";
    std::cout << done.size() << " models, " << rows << " moving parts, " << wrong << " problems\n";
    return wrong ? 1 : 0;
}

// what a station plan comes to, or where modules of all plans run into each other
int cmd_station(const Args& a) {
    auto& fs = game();
    const auto ix = x4::AssetIndex::load(fs);
    const auto plans = fs.merge_xml("libraries/constructionplans.xml").doc;
    std::map<std::string, x4::Solid> solids;
    auto solid = [&](const std::string& macro) -> const x4::Solid* {
        auto [at, fresh] = solids.try_emplace(macro);
        if (fresh) try { at->second = x4::load_solid(fs, ix, macro); } catch (const x4::Error&) {}
        return at->second.cubes.empty() ? nullptr : &at->second;
    };
    auto check = [&](const pugi::xml_node& plan, double least) {
        std::vector<const x4::Solid*> of;
        std::vector<x4::Transform> places;
        std::vector<std::string> names;
        for (auto e : plan.children("entry")) {
            names.push_back(x4::normalize_path(e.attribute("macro").value()));
            of.push_back(solid(names.back()));
            places.push_back(x4::plan_place(e));
        }
        for (auto& o : x4::find_clashes(of, places, least))
            std::cout << std::format("  {:>3} and {:>3}: {:5.1f} % ({:.0f} m\u00B3)  {}  {}  deep {:.1f} %\n", o.a + 1, o.b + 1, o.share * 100, o.volume, names[o.a], names[o.b], o.deep * 100);
    };
    if (a.has("overlaps")) {
        const double least = a.get("share").empty() ? -1 : std::strtod(a.get("share").c_str(), nullptr) / 100;
        for (auto p : plans->document_element().children("plan")) std::cout << p.attribute("id").value() << "\n", check(p, least);
        return 0;
    }
    const auto known = [&](std::string_view m) { return ix.macros.resolve(m).has_value(); };
    const auto files = [&](std::size_t at) { return a.pos.size() > at ? std::vector{x4::utf8_path(a.pos[at])} : x4::saved_plan_files(); };
    if (a.has("saved")) {
        for (auto& f : files(1))
            for (auto& p : x4::read_saved_plans(f, known)) {
                std::cout << std::format("{}\t{}\t{} modules", p.id, p.name, p.modules);
                for (auto& m : p.missing) std::cout << "\tnot in the game: " << m;
                std::cout << "\n";
            }
        return 0;
    }
    if (!a.get("import").empty()) {
        if (a.get("id").empty() || a.get("name").empty()) throw x4::Error("usage: station --import <plan of --saved> --id <new id> --name <name> [<file>]");
        for (auto& f : files(1))
            for (auto& p : x4::read_saved_plans(f, known))
                if (p.id == a.get("import")) {
                    const ProjectStore s;
                    const auto plan = x4::known_part_of_plan(*x4::load_xml_file(f), p.id, known);
                    return s.write(s.store->create(*x4::find_entity_kind("stationplan"), a.get("id"), a.get("name"), number_opt(a, "lang", x4::kEnglish), plan->document_element()));
                }
        throw x4::Error("no saved plan " + a.get("import"));
    }
    if (a.pos.size() < 2) throw x4::Error("usage: station <plan> | --overlaps [--share <percent>] | --saved [<file>] | --import <plan> --id <new id> --name <name> [<file>]");
    pugi::xml_node plan;
    for (auto p : plans->document_element().children("plan"))
        if (p.attribute("id").value() == a.pos[1]) plan = p;
    if (!plan) throw x4::Error("no station plan " + a.pos[1]);
    const auto wares = fs.merge_xml("libraries/wares.xml").doc;
    const x4::WareBook book(wares->document_element());
    std::map<std::string, x4::ModuleFacts> facts;
    std::vector<const x4::ModuleFacts*> modules;
    std::vector<std::pair<std::string, double>> equipment;
    for (auto e : plan.children("entry")) {
        const auto macro = x4::normalize_path(e.attribute("macro").value());
        auto [at, fresh] = facts.try_emplace(macro);
        if (fresh) at->second = book.module(fs, ix, macro);
        modules.push_back(&at->second);
        for (auto kind : {"turrets", "shields"})
            for (auto n : e.child("upgrades").child("groups").children(kind)) equipment.emplace_back(n.attribute("macro").value(), n.attribute("exact").as_double(1));
    }
    const auto s = x4::station_sums(book, modules, equipment);
    std::cout << std::format("{} modules, {:.0f} credits of material, {:.1f} hours to build\n", modules.size(), s.cost_credits, s.build_seconds / 3600);
    for (auto& w : s.cost) std::cout << std::format("  {:<28} {:>12.0f}\n", w.ware, w.amount);
    std::cout << std::format("workers needed {:.0f}, places to live {:.0f}\n", s.workers, s.housing);
    for (auto& [kind, volume] : s.storage) std::cout << std::format("storage {:<20} {:>12.0f} m\u00B3\n", kind, volume);
    if (!s.flows.empty()) std::cout << std::format("{:<30} {:>12} {:>12} {:>12}\n", "an hour", "made", "used", "eaten");
    for (auto& f : s.flows) std::cout << std::format("  {:<28} {:>12.0f} {:>12.0f} {:>12.0f}{}\n", f.ware, f.made, f.used, f.eaten, f.sunlight ? "  at 100 % sunlight" : "");
    std::cout << "modules that run into each other:\n";
    check(plan, -1);
    return 0;
}

int cmd_motion(const Args& a) {
    const ProjectStore opened;
    const auto& store = *opened.store;
    if (a.has("check")) return motion_check(store);
    if (a.pos.size() < 2) throw x4::Error("usage: motion <ship> [<movement>[/<part>] <column>=<value> ...] | --check");
    const auto& kind = *x4::find_entity_kind("ship");
    const auto d = store.read(kind, a.pos[1], x4::kEnglish);
    if (!d) throw x4::Error("no ship " + a.pos[1]);
    if (!d->values.contains("motions") || d->values.at("motions").rows.empty()) throw x4::Error(a.pos[1] + " has no movements");
    auto value = d->values.at("motions");
    if (a.pos.size() == 2) {
        std::cout << d->motion_path << "\nmovement/part\tthere\tback\tx\ty\tz\tturn\n";
        for (auto& r : value.rows) {
            std::cout << r.at("name").text;
            for (auto key : {"there", "back", "x", "y", "z", "turn"}) std::cout << "\t" << r.at(key).text;
            std::cout << "\n";
        }
        return 0;
    }
    bool any = false;
    for (auto& r : value.rows) {
        const std::string& name = r.at("name").text;
        const bool whole = a.pos[2] == name.substr(0, name.find('/'));
        if (!whole && a.pos[2] != name) continue;
        any = true;
        for (std::size_t i = 3; i < a.pos.size(); ++i) {
            const auto eq = a.pos[i].find('=');
            const std::string key = a.pos[i].substr(0, eq);
            if (eq == std::string::npos || (key != "there" && key != "back" && (whole || !r.contains(key) || key == "name" || key == "loop"))) throw x4::Error("expected there=, back= or, for one part, x= y= z= turn=, got " + a.pos[i]);
            r[key].text = a.pos[i].substr(eq + 1);
        }
    }
    if (!any) throw x4::Error("no movement " + a.pos[2]);
    return opened.write(store.edit(kind, a.pos[1], {{"motions", value}}, x4::kEnglish));
}

// where ships come to a landing pad and leave it, for all ships that have it
int cmd_pad(const Args& a) {
    if (a.pos.size() < 2) throw x4::Error("usage: pad <macro> [line=<x y z; ...>] [leave=<x y z; ...>] [path=<x y z, x y z, ...; ...>] | --reset");
    const ProjectStore opened;
    const auto& store = *opened.store;
    auto points = store.pad_points(a.pos[1]);
    if (a.has("reset")) return opened.write(store.edit_pad(a.pos[1], {}));
    if (a.pos.size() == 2) {
        const auto pad = x4::load_pad(*opened.with, store.index(), a.pos[1]);
        auto shown = [](const std::array<float, 3>& p) { return std::format("{:.6g} {:.6g} {:.6g}", p[0] + 0.0f, p[1] + 0.0f, p[2] + 0.0f); };
        std::cout << "place\tsize\tat\tline (approach)\tleave (departure)\tgroup\n";
        for (std::size_t i = 0; i < pad.bays.size(); ++i) {
            auto& b = pad.bays[i];
            std::cout << i + 1 << "\t" << b.size << "\t" << shown(b.at) << "\t" << (b.points ? shown(b.from) + "\t" + shown(b.leave) : "none\tnone") << "\t" << b.group << "\n";
        }
        for (std::size_t i = 0; i < pad.groups.size(); ++i) {
            std::cout << "path " << i + 1 << "\t" << pad.groups[i] << "\t";
            for (std::size_t k = 0; i < pad.paths.size() && k < pad.paths[i].size(); ++k) std::cout << (k ? ", " : "") << shown(pad.paths[i][k]);
            std::cout << "\n";
        }
        if (!points.empty()) std::cout << "changed: line=" << points.line << "\n         leave=" << points.leave << "\n         path=" << points.path << "\n";
        return 0;
    }
    for (std::size_t i = 2; i < a.pos.size(); ++i) {
        const auto eq = a.pos[i].find('=');
        const std::string key = a.pos[i].substr(0, eq);
        if (eq == std::string::npos || (key != "line" && key != "leave" && key != "path")) throw x4::Error("expected line=, leave= or path=, got " + a.pos[i]);
        (key == "line" ? points.line : key == "leave" ? points.leave : points.path) = a.pos[i].substr(eq + 1);
    }
    return opened.write(store.edit_pad(a.pos[1], points));
}

int cmd_entity(const Args& a) {
    if (a.has("audit")) {
        const ProjectStore opened;
        return cmd_audit({a.pos, a.opt, g_fs_options.extension_folders, {}}, *opened.store, *opened.with);
    }
    if (a.has("kinds")) {
        const std::function<void(const std::vector<x4::Field>&, std::string)> print = [&](const std::vector<x4::Field>& fields, const std::string& before) {
            for (auto& f : fields) {
                static constexpr const char* kTypes[] = {"text", "name", "number", "integer", "bool", "choice", "ref", "tags", "rows"};
                std::string type = kTypes[static_cast<int>(f.type)];
                if (!f.ref.empty()) type += " " + f.ref;
                if (std::isfinite(f.min) || std::isfinite(f.max))
                    type += " " + (std::isfinite(f.min) ? std::format("{}", f.min) : "") + ".." + (std::isfinite(f.max) ? std::format("{}", f.max) : "");
                if (f.percent) type += " percent";
                if (f.bar) type += " bar";
                std::cout << "    " << before << f.key << "\t" << f.label << (f.unit.empty() ? "" : " [" + f.unit + "]") << "\t" << type << "\t" << f.path << "\t" << f.help << "\n";
                print(f.columns, before + f.key + "/");
            }
        };
        for (auto& k : x4::entity_kinds()) {
            std::cout << k.id << "\t" << k.plural << "\t" << k.file << "\n";
            for (auto& s : k.sections) print(s.fields, "");
        }
        return 0;
    }
    if (a.has("coverage")) {
        const ProjectStore opened;
        return cmd_coverage({a.pos, a.opt, g_fs_options.extension_folders, {}}, *opened.store, *opened.with);
    }
    if (a.has("uses")) {
        if (a.pos.size() != 3) throw x4::Error("usage: entity <kind> <id> --uses");
        if (a.pos[1] != "character" && a.pos[1] != "script" && !x4::find_entity_kind(a.pos[1])) throw x4::Error("unknown kind " + a.pos[1]);
        const int lang = static_cast<int>(number_opt(a, "lang", x4::kEnglish));
        const ProjectStore opened;
        const auto all = opened.store->uses(a.pos[1], a.pos[2], lang);
        auto line = [](bool breaks, const std::string& kind, const std::string& id, const std::string& name) { std::cout << (breaks ? "breaks" : "stays") << "\t" << kind << "\t" << id << "\t" << name << "\n"; };
        for (auto& u : all.uses) line(!u.minor && !(u.by_macro && all.macro_stays), u.kind.empty() ? u.path : u.kind, u.id, u.name);
        auto missions = std::make_shared<const x4::MissionStore>(opened.with, opened.without, opened.project, opened.texts);
        const x4::ScriptStore store(missions, opened.with, opened.without, opened.project, opened.texts);
        const auto scripts = *x4::scripts_of(store, *opened.store, a.pos[1], a.pos[2], all.macro_stays, lang);
        for (auto& s : scripts) line(s.breaks, "script", s.use.script.id, s.use.script.name);
        std::cerr << all.uses.size() << " entities, " << scripts.size() << " scripts\n";
        return 0;
    }
    const bool changes = a.has("changes"), whole = a.has("duplicate") || a.has("remove") || a.has("new"), save = a.pos.size() > 3 || whole || a.has("say");
    const auto projects = g_fs_options.extension_folders;
    if ((changes || save) && projects.size() != 1) throw x4::Error("this needs exactly one --project <dir>");
    int lang = static_cast<int>(number_opt(a, "lang", x4::kEnglish));
    const ProjectStore opened;
    auto& store = *opened.store;
    if (changes) {
        const x4::MissionStore missions(opened.with, opened.without, opened.project, opened.texts);
        for (auto& c : x4::project_summary(store, missions, projects[0], opened.project, lang)) {  // as "My mod" in the editor
            std::cout << c.action << "\t" << (c.kind.empty() ? c.path : c.kind + " " + c.id + (c.name == c.id ? "" : " (" + c.name + ")"));
            if (!c.where.empty()) std::cout << "\t" << c.where;
            if (!c.label.empty()) std::cout << "\t" << c.label << ": " << c.before << " -> " << c.after;
            if (!c.kind.empty()) std::cout << "\t[savegame: " << x4::in_save_name(x4::in_save(c.kind, c.field, c.action).reach) << "]";
            std::cout << "\n";
        }
        return 0;
    }
    if (a.pos.size() < 2) throw x4::Error("usage: entity --kinds | --changes | <kind> [<id> [<field>=<value> ...]]");
    auto kind = x4::find_entity_kind(a.pos[1]);
    if (!kind) throw x4::Error("no kind " + a.pos[1] + " (entity --kinds lists them)");
    if (a.has("table")) return entity_table(store, *kind, a, lang);
    if (a.has("new")) return opened.write(store.create(*kind, a.get("new"), a.get("name"), lang));
    if (a.pos.size() == 2) {
        auto lower = [](std::string s) {
            for (auto& ch : s) if (ch >= 'A' && ch <= 'Z') ch += 32;
            return s;
        };
        auto want = lower(a.get("find"));
        for (auto& s : store.list(*kind, lang))
            if (want.empty() || lower(s.id).contains(want) || lower(s.name).contains(want) || lower(s.source).contains(want))
                std::cout << (s.added ? "+" : s.modified ? "*" : " ") << s.id << "\t" << s.name << "\t" << s.group_name << (s.source.empty() ? "" : "\t" + s.source) << "\n";
        return 0;
    }
    if (a.has("buildable") && kind->id == "ship") {
        for (auto& c : x4::ship_buildable(store, a.pos[2], lang)) std::cout << (c.state == x4::BuildCheck::Yes ? "yes " : c.state == x4::BuildCheck::No ? "NO  " : "look") << " " << c.id << "\t" << c.message.str() << "\n";
        return 0;
    }
    if (whole) {
        if (a.pos.size() != 3) throw x4::Error("usage: entity <kind> <id> --duplicate <new id> [--name N] | --remove");
        if (a.has("remove"))  // an imported one goes with its meshes, textures and note, as in the editor
            for (auto& s : x4::project_models(projects[0]))
                if (x4::to_string(s.kind) == kind->id && s.ware == a.pos[2]) {
                    x4::remove_ship(store, *opened.without, projects[0], s.id, s.kind);
                    std::cout << "removed " << s.id << "\n";
                    return 0;
                }
        return opened.write(a.has("remove") ? store.remove(*kind, a.pos[2]) : store.duplicate(*kind, a.pos[2], a.get("duplicate"), a.get("name"), lang));
    }
    if (save) {
        std::vector<x4::EntityChange> edits;
        for (std::size_t i = 3; i < a.pos.size(); ++i) {
            auto eq = a.pos[i].find('=');
            if (eq == std::string::npos) throw x4::Error("expected <field>=<value>, got " + a.pos[i]);
            x4::EntityChange c{a.pos[i].substr(0, eq), {}};
            auto f = x4::find_field(*kind, c.key);
            if (f && f->type == x4::FieldType::Rows) throw x4::Error(c.key + " is a list: edit it in X4Kit.exe");
            c.value.text = a.pos[i].substr(eq + 1);
            c.value.present = !c.value.text.empty();
            edits.push_back(std::move(c));
        }
        std::istringstream said(a.get("say"));
        for (std::string line; std::getline(said, line);) {
            const auto eq = line.find('=');
            const std::string key = line.substr(0, eq), file = eq == line.npos ? "" : line.substr(eq + 1);
            auto f = x4::find_field(*kind, key);
            if (!f || !f->spoken) throw x4::Error("--say " + key + ": the game says no such name of a " + kind->id);
            auto at = std::find_if(edits.begin(), edits.end(), [&](auto& e) { return e.key == key; });
            if (at == edits.end()) {
                const auto d = store.read(*kind, a.pos[2], lang);
                if (!d) throw x4::Error("no " + kind->id + " " + a.pos[2]);
                at = edits.insert(edits.end(), {key, d->values.at(key)});
            }
            std::set<int> langs = x4::spoken_languages(store.game());
            if (a.has("say-in")) {
                langs.clear();
                std::istringstream list(a.get("say-in"));
                for (std::string l; std::getline(list, l, ',');) langs.insert(static_cast<int>(number_of(l, "--say-in", 0, 999)));
            }
            std::vector<std::uint8_t> sound;
            if (!file.empty()) {
                std::ifstream in(x4::utf8_path(file), std::ios::binary);
                if (!in) throw x4::Error("cannot open " + file);
                sound.assign(std::istreambuf_iterator<char>(in), {});
            }
            if (!file.empty()) x4::read_recording(sound);  // (a file it cannot read is told before anything else)
            for (int l : langs) at->value.voice[l] = sound;
        }
        return opened.write(store.edit(*kind, a.pos[2], edits, lang));
    }
    auto d = store.read(*kind, a.pos[2], lang);
    if (!d) throw x4::Error("no " + kind->id + " " + a.pos[2]);
    std::cout << d->summary.name << "\n";
    if (!d->macro.empty()) std::cout << "macro: " << d->macro << "\t" << d->macro_path << "\n";
    for (auto& s : kind->sections) {
        std::cout << "\n" << s.label << "\n";
        for (auto& f : s.fields) {
            std::cout << "  " << f.key << ": ";
            print_value(f, d->values[f.key], "    ");
            if (d->summary.added || d->values[f.key] == d->game_values[f.key]) continue;
            std::cout << "    in the game: ";
            print_value(f, d->game_values[f.key], "      ");
        }
    }
    return 0;
}

// map new-cluster | new-sector | gate | no-gate | region | no-region | own-region | remove
int map_edit(const Args& a, int lang) {
    if (g_fs_options.extension_folders.size() != 1) throw x4::Error("this needs exactly one --project <dir>");
    const ProjectStore opened;
    auto& store = *opened.store;
    const auto& what = a.pos[1];
    auto arg = [&](std::size_t i) {
        if (a.pos.size() <= i) throw x4::Error("map " + what + ": something is missing (x4kit-cli --help)");
        return a.pos[i];
    };
    auto number = [&](const std::string& s) {
        double v = 0;
        auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
        if (ec != std::errc() || p != s.data() + s.size()) throw x4::Error("'" + s + "' is not a number");
        return v;
    };
    auto made = [&](x4::MapEdit e) {
        std::cout << e.id << "\n";
        return opened.write(std::move(e.files));
    };
    // "x,z[,y] x,z ..."
    auto points_km = [&](const std::string& text) {
        std::vector<x4::WayPoint> way;
        std::istringstream list(text);
        for (std::string at; list >> at;) {
            double v[3] = {};
            std::istringstream in(at);
            std::string n;
            for (int k = 0; k < 3 && std::getline(in, n, ','); ++k) v[k] = number(n) * 1000;
            way.push_back({v[0], v[2], v[1]});
        }
        return way;
    };
    if (what == "new-cluster")
        return made(x4::add_cluster(store, {arg(2), number(arg(3)) * x4::kClusterWidth, number(arg(4)) * x4::kClusterHeight, arg(5)}, lang));
    if (what == "template") {
        const auto t = x4::place_template(store, arg(2), lang);
        std::cout << t.name << "\t" << t.cluster << "\nsectors\t" << t.sectors << "\nsky\t" << t.sky << "\t" << t.sky_name << "\nregions\t" << t.regions << "\nresource areas\t" << t.areas << "\n";
        auto list = [](const char* label, const std::vector<x4::PlaceTemplate::Named>& all) {
            for (auto& x : all) std::cout << label << "\t" << x.id << "\t" << x.name << "\n";
        };
        list("station", t.stations), list("one of a kind", t.once), list("job", t.jobs);
        return 0;
    }
    if (what == "copy")
        return made(x4::copy_place(store, arg(2), {arg(3), number(arg(4)) * x4::kClusterWidth, number(arg(5)) * x4::kClusterHeight, a.get("like"), !a.has("no-conditions"),
                                                   !a.has("no-resources"), a.has("stations"), a.has("jobs")}, lang));
    if (what == "sky") {
        if (a.pos.size() < 4) return std::cout << x4::sky_of(store, arg(2)) << "\n", 0;
        return opened.write(x4::set_sky(store, arg(2), arg(3)));
    }
    if (what == "new-sector") return made(x4::add_sector(store, {arg(2), arg(3)}, lang));
    if (what == "system" && arg(3) == "original") return opened.write(x4::reset_system(store, arg(2)));
    if (what == "system") return opened.write(x4::set_system(store, arg(2), arg(3) == "none" ? "" : arg(3)));
    if (what == "gate") return made(x4::add_gate(store, arg(2), arg(3)));
    if (what == "way") return made(x4::add_way(store, arg(2), arg(3)));
    if (what == "highways" || what == "gates") {
        if (what == "gates")
            for (auto& g : x4::gate_ends(store, lang)) std::cout << g.id << "\t" << g.name << "\t" << g.to_name << "\t" << g.model << (g.chosen ? "\tchosen" : "") << "\n";
        else
            for (auto& h : x4::highway_looks(store, a.pos.size() > 2 ? arg(2) : "", lang)) {
                auto part = [](const std::string& now, const std::string& was) { return (x4::normalize_path(now) == x4::normalize_path(was) ? "" : "~ ") + (now.empty() ? "-" : now); };
                std::cout << (h.own ? "* " : h.now == h.was ? "  " : "~ ") << h.id << "\t" << x4::highway_name(h) << "\t" << part(h.now.sign, h.was.sign) << "\t" << part(h.now.entry, h.was.entry) << "\t" << part(h.now.exit, h.was.exit) << "\t" << h.way.size() << "\n";
            }
        return 0;
    }
    if (what == "highway-look" || what == "gate-look") {  // "<id>" or "all" of them
        const bool sign = arg(3) == "sign", entry = arg(3) == "entry", exit = arg(3) == "exit";
        if (what == "gate-look") {
            std::map<std::string, std::string> models;
            for (auto& g : x4::gate_ends(store, lang))
                if (arg(2) == "all" || g.id == x4::normalize_path(arg(2))) models[g.id] = arg(3) == "auto" ? "" : arg(3);
            if (models.empty()) throw x4::Error("no gate " + arg(2));
            return opened.write(x4::choose_gate_models(store, models));
        }
        if (!sign && !entry && !exit && arg(3) != "original") throw x4::Error("sign, entry, exit or original: " + arg(3));
        const std::string model = arg(3) == "original" || arg(4) == "original" ? "" : arg(4);
        std::vector<x4::HighwayChoice> choices;
        for (auto& h : x4::highway_looks(store, {}, lang)) {
            if (arg(2) != "all" && x4::normalize_path(h.id) != x4::normalize_path(arg(2))) continue;
            if (h.super && sign && arg(2) == "all") continue;
            auto& c = choices.emplace_back(x4::HighwayChoice{h.id});
            if (sign || arg(3) == "original") c.sign = model;
            if (entry || arg(3) == "original") c.entry = model;
            if (exit || arg(3) == "original") c.exit = model;
        }
        if (choices.empty()) throw x4::Error("no highway " + arg(2));
        return opened.write(x4::choose_highway_looks(store, choices));
    }
    if (what == "ways") {
        const auto p = x4::cluster_plan(store, arg(2), lang);
        for (auto& w : p.ways) {
            std::cout << (w.own ? "* " : w.changed ? "~ " : "  ") << w.id << "\t" << w.from << "\t" << w.to << "\t" << (w.straight ? "straight" : "bent");
            for (auto& at : w.course) std::cout << (&at == &w.course.front() ? "\t" : " ") << std::llround(at.x / 1000) << "," << std::llround(at.z / 1000) << (std::abs(at.y) >= 500 ? "," + std::to_string(std::llround(at.y / 1000)) : "");
            std::cout << "\n";
        }
        return 0;
    }
    if (what == "gate-original") return opened.write(x4::reset_gate(store, arg(2), a.pos.size() > 3 ? arg(3) : ""));
    if (what == "ways-original") return opened.write(x4::reset_ways(store, arg(2)));
    if (what == "no-way") return opened.write(x4::arrange_ways(store, arg(2), {{arg(3), {}, {}, true}}));
    if (what == "bend-way") {  // (the points between the ends)
        x4::WayChange c{arg(3)};
        auto& way = c.way.emplace();
        if (arg(4) != "straight") {
            for (auto& w : x4::cluster_plan(store, arg(2), lang).ways)
                if (x4::normalize_path(w.id) == x4::normalize_path(arg(3))) way = {w.course.front(), w.course.back()};
            if (way.empty()) throw x4::Error("no superhighway " + arg(3) + " in this cluster");
            const auto points = points_km(arg(4));
            way.insert(way.begin() + 1, points.begin(), points.end());
            x4::smooth_way(way);
        }
        return opened.write(x4::arrange_ways(store, arg(2), {c}));
    }
    if (what == "lead" || what == "model" || what == "turn") {
        std::vector<x4::SpotPlace> spots;
        bool found = false;
        for (auto& s : x4::sector_plan(store, arg(2), lang).spots) {
            spots.push_back({s.kind, s.id, {}, s.x, s.y, s.z});
            if (x4::normalize_path(s.kind + ":" + s.id) != x4::normalize_path(arg(3))) continue;
            found = true;
            if (what == "lead") spots.back().lead = arg(4);
            else if (what == "turn") spots.back().yaw = arg(4) == "original" ? s.was_yaw.value_or(s.yaw) : arg(4) == "middle" ? std::atan2(-s.x, -s.z) * 180 / std::numbers::pi : number(arg(4));
            else spots.back().model = arg(4) == "auto" ? "" : arg(4);
        }
        if (!found) throw x4::Error("not in this sector: " + arg(3));
        return opened.write(x4::arrange_spots(store, arg(2), spots));
    }
    if (what == "region") return made(x4::add_region(store, arg(2), arg(3)));
    if (what == "fields") {
        if (a.pos.size() > 2) return opened.write(x4::settle_fields(store, arg(2)));
        if (std::atoi(store.game().game_version().c_str()) < 900) return std::cout << "not checked: resources need a field since X4 9.00, this is " << store.game().game_version() << "\n", 0;
        x4::FieldCheck check;
        const auto bare = x4::resources_without_field(store, &check);
        for (auto& [sector, wares] : bare) {
            std::cout << sector;
            for (auto& w : wares) std::cout << "\t" << w;
            std::cout << "\n";
        }
        // an empty list alone would look the same for "all have one" and "none was found"
        const auto index = x4::AssetIndex::load(store.game());
        for (auto& n : x4::load_map(index, [&](const std::string& p) { return store.document(p); }, [&](std::string_view raw) { return store.readable(raw, lang); }).notes)
            std::cout << "note: " << n << "\n";
        for (auto& [sector, why] : check.skipped) std::cout << "not checked: " << sector << ": " << why << "\n";
        std::cout << check.sectors << (check.sectors == 1 ? " sector" : " sectors") << " checked, " << bare.size() << " without a field";
        if (!check.skipped.empty()) std::cout << ", " << check.skipped.size() << " not checked";
        std::cout << "\n";
        return !bare.empty() || (!check.sectors && !check.skipped.empty()) ? 1 : 0;
    }
    if (what == "plan") {
        const auto p = x4::sector_plan(store, arg(2), lang);
        auto km = [](double v) { return std::to_string(std::llround(v / 1000)); };
        for (auto& f : p.fields) {
            std::cout << (f.own ? "* " : f.moved ? "~ " : "  ") << f.id << "\t" << f.region << "\t" << km(f.x) << "\t" << km(f.z) << "\t" << km(f.y) << "\tradius " << km(f.radius);
            for (auto& w : f.wares) std::cout << "\t" << w;
            std::cout << "\n";
        }
        for (auto& f : p.gone) std::cout << "- " << f.id << "\t" << f.region << "\n";
        for (auto& s : p.spots) std::cout << (s.accelerator ? "accelerator" : s.kind) << "\t" << s.id << "\t" << s.name << "\t" << km(s.x) << "\t" << km(s.z) << "\t" << km(s.y) << (s.own ? "\town" : s.moved ? "\tmoved" : "") << (s.model.empty() ? "" : "\t" + s.model + (s.chosen ? " (chosen)" : "")) << (s.kind == "highway" ? s.away ? "\tleaves" : "\tarrives" : "") << (s.kind == "gate" ? "\tlooks " + std::to_string(std::lround(s.yaw)) + (s.was_yaw ? " (was " + std::to_string(std::lround(*s.was_yaw)) + ")" : "") : "") << "\n";
        return 0;
    }
    if (what == "place-anew") return opened.write(x4::arrange_fields_anew(store, arg(2)));
    if (what == "place" || what == "unplace")
        if (const auto colon = arg(3).find(':'); colon != std::string::npos) {
            const auto kind = arg(3).substr(0, colon);
            auto id = arg(3).substr(colon + 1);
            const bool fresh = kind == "gate" ? id.find('/') == std::string::npos : kind == "highway" ? !id.ends_with("_connection") : id.starts_with("+");
            std::vector<x4::SpotPlace> spots;
            auto at = [&](double height) { return x4::SpotPlace{kind, fresh ? "" : id, kind != "station" || !fresh ? id : id.substr(1), number(arg(4)) * 1000, a.pos.size() > 6 ? number(arg(6)) * 1000 : height, number(arg(5)) * 1000}; };
            bool found = false;
            for (auto& s : x4::sector_plan(store, arg(2), lang).spots) {
                const bool it = s.kind == kind && x4::normalize_path(s.id) == x4::normalize_path(id);
                found |= it;
                if (!it) spots.push_back({s.kind, s.id, {}, s.x, s.y, s.z});
                else if (what == "place") spots.push_back(at(s.y));
            }
            if (!found && (!fresh || what == "unplace")) throw x4::Error("not in this sector: " + arg(3));
            if (fresh && what == "place") spots.push_back(at(0));
            return opened.write(x4::arrange_spots(store, arg(2), spots));
        }
    if (what == "place" || what == "unplace") {
        std::vector<x4::FieldPlace> places;
        bool found = false;
        const auto plan = x4::sector_plan(store, arg(2), lang);
        for (auto& f : plan.fields) {
            const bool it = x4::normalize_path(f.id) == x4::normalize_path(arg(3));
            found |= it;
            if (it && what == "unplace") continue;
            if (it) places.push_back({f.id, {}, number(arg(4)) * 1000, a.pos.size() > 6 ? number(arg(6)) * 1000 : f.y, number(arg(5)) * 1000});
            else places.push_back({f.id, {}, f.x, f.y, f.z});
        }
        if (!found && what == "unplace") throw x4::Error("no field in this sector: " + arg(3));
        for (auto& f : plan.gone)
            if (!found && what == "place" && x4::normalize_path(f.id) == x4::normalize_path(arg(3))) places.push_back({f.id, {}, f.x, f.y, f.z}), found = true;  // (back to its old place)
        if (!found) places.push_back({{}, arg(3), number(arg(4)) * 1000, a.pos.size() > 6 ? number(arg(6)) * 1000 : 0, number(arg(5)) * 1000});
        return opened.write(x4::arrange_fields(store, arg(2), places));
    }
    if (what == "fill" || what == "bend") {
        std::vector<x4::FieldPlace> places;
        bool found = false;
        for (auto& f : x4::sector_plan(store, arg(2), lang).fields) {
            places.push_back({f.id, {}, f.x, f.y, f.z});
            if (x4::normalize_path(f.id) != x4::normalize_path(arg(3))) continue;
            found = true;
            if (a.pos.size() > 5) places.back().radius = number(arg(5)) * 500;
            std::istringstream list(arg(4));
            if (what == "bend") {
                auto& way = places.back().way.emplace();
                if (arg(4) == "round") continue;
                way = points_km(arg(4));
                x4::smooth_way(way);
                continue;
            }
            for (std::string w; std::getline(list, w, ',');)
                if (!w.empty()) places.back().wares.push_back(w);
        }
        if (!found) throw x4::Error("no field in this sector: " + arg(3));
        return opened.write(x4::arrange_fields(store, arg(2), places));
    }
    if (what == "own-region") return made(x4::own_region(store, arg(2), arg(3), lang));
    if (what == "no-region") return opened.write(x4::remove_region(store, arg(2), arg(3)));
    if (what == "no-gate") return opened.write(x4::remove_gate(store, arg(2)));
    if (what == "remove") return opened.write(x4::remove_place(store, arg(2)));
    if (what == "uses") {
        const auto u = x4::cluster_uses(store, arg(2), lang);
        std::cout << u.name << "\t" << u.connection << "\t" << (u.owner.empty() ? "the game" : u.owner) << "\ngates\t" << u.gates << "\nof the project\t" << u.own.size() << "\n";
        auto list = [](const char* label, const std::vector<x4::ClusterUses::Named>& all) {
            for (auto& x : all) std::cout << label << "\t" << x.id << "\t" << x.name << "\n";
        };
        list("cut off", u.cut_off), list("begins there", u.begin), list("named by the start", u.starts), list("station", u.stations), list("job", u.jobs);
        auto missions = std::make_shared<const x4::MissionStore>(opened.with, opened.without, opened.project, opened.texts);
        for (auto& s : x4::ScriptStore(missions, opened.with, opened.without, opened.project, opened.texts).naming(u.keys, lang)->scripts) std::cout << "script\t" << s.script.id << "\t" << s.count << "x\n";
        return 0;
    }
    if (what == "put-back") return opened.write(store.put_back(*x4::find_entity_kind("clusterposition"), arg(2)));
    if (what == "take-out") {
        const int nth = a.pos.size() > 3 ? static_cast<int>(number(arg(3))) : 0;
        std::string owner;
        for (auto& c : x4::cluster_clashes(store, lang))
            for (auto* s : {&c.a, &c.b})
                if (x4::normalize_path(s->connection) == x4::normalize_path(arg(2)) && s->nth == nth) owner = s->owner;
        if (owner.empty() && nth) throw x4::Error("map take-out: " + arg(2) + " is not there twice (report clashes lists them)");
        auto out = x4::take_out_cluster(store, arg(2), nth);
        const int r = opened.write(std::move(out.files));
        for (auto& other : out.after)
            if (other != store.project() && other != owner && x4::load_after(g_fs_options.extension_folders[0], other)) std::cout << "content.xml\tloads after " << other << "\n";
        if (!owner.empty() && owner != store.project() && x4::load_after(g_fs_options.extension_folders[0], owner)) std::cout << "content.xml\tloads after " << owner << "\n";
        return r;
    }
    throw x4::Error("map " + what + ": no such command");
}

// sky list | show <sky or cluster> | copy <like> <id> [title] | edit <sky> <changes.json> | add <sky> <addition.json> | remove <sky>
int cmd_sky(const Args& a) {
    if (a.pos.size() < 2) throw x4::Error("sky: list, show, copy, edit, add or remove (x4kit-cli --help)");
    const auto& what = a.pos[1];
    auto arg = [&](std::size_t i) {
        if (a.pos.size() <= i) throw x4::Error("sky " + what + ": something is missing (x4kit-cli --help)");
        return a.pos[i];
    };
    const int lang = static_cast<int>(number_opt(a, "lang", x4::kEnglish));
    const ProjectStore opened;
    const auto& store = *opened.store;
    if (what == "list") {
        for (auto& s : x4::list_skies(store)) {
            const auto j = x4::sky_summary_json(store, s, lang);
            std::cout << s.id << "\t" << (s.own ? "own\t" + s.title : "\t") << "\t";
            for (auto& c : j["clusters"]) std::cout << (&c == &j["clusters"][0] ? "" : ", ") << c["name"].get<std::string>();
            std::cout << "\n";
        }
        return 0;
    }
    if (what == "show") {
        auto id = arg(2);
        for (auto& s : x4::list_skies(store))
            for (auto& c : s.clusters)
                if (x4::normalize_path(c) == x4::normalize_path(id)) id = s.id;
        const auto materials = x4::MaterialLibrary::load(*opened.with);
        std::cout << x4::sky_json(store, x4::read_sky(store, materials, id), lang).dump(2) << "\n";
        return 0;
    }
    if (g_fs_options.extension_folders.size() != 1) throw x4::Error("this needs exactly one --project <dir>");
    auto write = [&](const x4::SkyFiles& f) {
        if (a.has("dry-run") && what == "edit") {
            for (auto& w : x4::preview_sky(store, arg(2), &f)) {
                std::cout << "== " << (w.path.empty() ? "meshes and pictures" : w.path) << "\n";
                for (auto& t : w.taken) std::cout << "- " << t << "\n";
                for (auto& t : {w.added, w.diff}) std::cout << t << (t.empty() || t.back() == '\n' ? "" : "\n");
                for (auto& b : w.binary) std::cout << b << "\n";
            }
            return 0;
        }
        x4::write_sky(*opened.without, g_fs_options.extension_folders[0], f);
        for (auto& n : f.notes) std::cout << "note: " << n.str() << "\n";
        std::cout << f.id << "\t" << f.files.size() << " files written, " << f.gone.size() << " taken out\n";
        return 0;
    };
    if (what == "copy") return write(x4::copy_sky(store, arg(2), arg(3), a.pos.size() > 4 ? a.pos[4] : ""));
    if (what == "remove") return write(x4::remove_sky(store, arg(2)));
    if (what != "edit" && what != "add") throw x4::Error("sky " + what + ": no such command");
    std::ifstream in(x4::utf8_path(arg(3)), std::ios::binary);
    const auto j = nlohmann::json::parse(in, nullptr, false);
    if (!j.is_object()) throw x4::Error(arg(3) + " is no JSON object");
    const auto materials = x4::MaterialLibrary::load(*opened.with);
    if (what == "edit") return write(x4::edit_sky(store, materials, arg(2), x4::sky_changes(j, x4::read_sky(store, materials, arg(2)))));
    return write(x4::add_to_sky(store, materials, arg(2), x4::sky_addition(j)));
}

int cmd_map(const Args& a) {
    if (a.pos.size() > 1) return map_edit(a, static_cast<int>(number_opt(a, "lang", x4::kEnglish)));
    auto& fs = game();
    const int lang = static_cast<int>(number_opt(a, "lang", x4::kEnglish));
    auto texts = x4::TextDb::load(fs, lang), english = x4::TextDb::load(fs, x4::kEnglish);
    x4::ResolveOptions opt;
    opt.fallback = &english;
    auto index = x4::AssetIndex::load(fs);
    auto map = x4::load_map(index, [&](const std::string& p) { return std::shared_ptr<const pugi::xml_document>(fs.merge_xml(p, g_nondiff).doc); },
                            [&](std::string_view raw) { return printable_text(x4::resolve_text(texts, raw, 0, opt), true); });
    std::map<std::string, std::string> names, owners;
    for (auto& f : map.factions) owners[f.id] = f.name;
    std::size_t sectors = 0;
    for (auto& c : map.clusters)
        for (auto& s : c.sectors) names[s.macro] = s.name, ++sectors;
    if (a.has("links")) {
        for (auto& l : map.links) std::cout << (l.highway ? "highway" : l.accelerator ? "accelerator" : "gate") << "\t" << l.name << "\t" << names[l.from] << "\t" << names[l.to] << "\n";
    } else if (a.has("systems")) {
        std::map<int, std::vector<const x4::MapCluster*>> systems;
        for (auto& c : map.clusters)
            if (c.system) systems[c.system].push_back(&c);
        for (auto& [number, members] : systems) {
            std::cout << members[0]->name << "\t" << number;
            for (auto* c : members) std::cout << "\t" << c->macro;
            std::cout << "\n";
        }
    } else {
        for (auto& c : map.clusters) {
            std::cout << std::format("{}\t{}\t{:.0f}, {:.0f}\n", c.name, c.macro, c.x / x4::kClusterWidth, c.z / x4::kClusterHeight);
            for (auto& s : c.sectors) {
                std::cout << std::format("  {}\t{}\t{}\t{} stations\tsun {:.2f}\teconomy {:.2f}\tsecurity {:.2f}", s.name, s.macro,
                                         s.owner.empty() ? "-" : owners[s.owner], s.stations.size(), s.sunlight, s.economy, s.security);
                std::map<std::string, std::pair<int, double>> wares;  // how many, and what they hold together
                for (auto& r : s.resources) wares[r.ware].first += r.amount, wares[r.ware].second += r.amount * r.holds;
                for (auto& [w, n] : wares) std::cout << "\t" << w << " x" << n.first << (n.second > 0 ? std::format(" ({:.0f})", n.second) : "");
                std::cout << "\n";
            }
        }
    }
    for (auto& n : map.notes) std::cerr << "note: " << n << "\n";
    std::cerr << map.clusters.size() << " clusters, " << sectors << " sectors, " << map.links.size() << " links\n";
    return 0;
}

int cmd_report(const Args& a) {
    const int lang = static_cast<int>(number_opt(a, "lang", x4::kEnglish));
    if (a.pos.size() < 2) {
        for (auto& id : x4::report_ids()) std::cout << id << "\n";
        std::cout << "gaps\nclashes\nsnapshot\nversions\n";
        return 0;
    }
    const auto& what = a.pos[1];
    auto file_text = [](const std::string& name) {
        std::ifstream in(x4::utf8_path(name), std::ios::binary);
        if (!in) throw x4::Error("cannot read " + name);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    if (what == "snapshot") {
        const auto out = a.get("o");
        if (out.empty()) throw x4::Error("usage: report snapshot -o <file>");
        const auto s = x4::snapshot_of_game(g_fs_options);
        x4::write_file(x4::utf8_path(out), x4::write_snapshot(s));
        std::size_t n = 0;
        for (auto& [kind, all] : s.kinds) n += all.size();
        std::cout << s.version << "\t" << n << " entities of " << s.kinds.size() << " kinds\n";
        return 0;
    }
    const ProjectStore opened;
    auto& store = *opened.store;
    if (what == "versions") {
        if (a.pos.size() < 3) throw x4::Error("usage: report versions <file> [<file>]");
        auto one_line = [](std::string s) {
            std::replace(s.begin(), s.end(), '\n', ' ');
            return s;
        };
        const auto before = x4::read_snapshot(file_text(a.pos[2])), after = a.pos.size() > 3 ? x4::read_snapshot(file_text(a.pos[3])) : x4::snapshot_of_game(g_fs_options);
        const auto changes = x4::compare_versions(before, after, store.project().empty() ? std::vector<x4::ProjectChange>() : store.project_changes(lang));
        for (auto& c : changes) {
            if (a.has("mine") && !c.mine) continue;
            std::cout << (c.same_field ? "!!" : c.mine ? "!" : "") << "\t" << c.action << "\t" << c.kind << "\t" << c.id << "\t" << c.name;
            if (!c.field.empty()) std::cout << "\t" << c.label << "\t" << one_line(c.before) << " -> " << one_line(c.after);
            std::cout << "\n";
        }
        std::cerr << before.version << " -> " << after.version << ": " << changes.size() << " changes\n";
        return 0;
    }
    if (what == "gaps") {
        if (store.project().empty()) throw x4::Error("report gaps: needs exactly one --project <dir>");
        auto missions = std::make_shared<const x4::MissionStore>(opened.with, opened.without, opened.project, opened.texts);
        const x4::ScriptStore scripts(missions, opened.with, opened.without, opened.project, opened.texts);
        const auto found = x4::find_gaps(store, lang, [&](const std::string& kind, const std::string& id) {
            const auto all = x4::scripts_of(scripts, store, kind, id, true, lang);
            return static_cast<std::size_t>(std::count_if(all->begin(), all->end(), [](auto& u) { return u.breaks; }));
        });
        for (auto& f : found) std::cout << (f.serious ? "problem" : "hint") << "\t" << f.kind << "\t" << f.id << "\t" << f.name << "\t" << f.label << "\t" << f.message.str() << (f.uses ? " (" + std::to_string(f.uses) + ")" : "") << "\n";
        std::cerr << found.size() << " findings\n";
        return 0;
    }
    if (what == "clashes") {
        const auto found = x4::cluster_clashes(store, lang);
        auto side = [](const x4::ClusterClash::Side& s) { return s.name + "\t" + s.connection + "\t" + std::to_string(s.nth) + "\t" + (s.owner.empty() ? "the game" : s.owner); };
        for (auto& c : found) std::cout << (c.same_macro ? "the same cluster twice" : "two in one place") << "\n  " << side(c.a) << "\n  " << side(c.b) << "\n";
        std::cerr << found.size() << " clashes\n";
        return 0;
    }
    const auto r = x4::make_report(store, what, lang, a.get("galaxy"));
    for (std::size_t i = 0; i < r.columns.size(); ++i) std::cout << (i ? "\t" : "id\tgroup\t") << r.columns[i].label;
    std::cout << "\n";
    std::size_t shown = 0;
    for (auto& row : r.rows) {
        if (a.has("mine") && !row.mine) continue;
        ++shown;
        std::cout << (row.mine ? "*" : "") << row.id << "\t";
        for (std::size_t i = 0; i < row.group.size(); ++i) std::cout << (i ? " / " : "") << row.group[i];
        for (auto& c : row.cells) {
            std::cout << "\t" << c.text;
            if (c.number) std::cout << std::format("{:.4g}", *c.number);
            if (c.number && c.usual && *c.usual != 0) std::cout << std::format(" ({:+.0f} %)", (*c.number / *c.usual - 1) * 100);
            for (auto& l : c.labels) std::cout << l << ". ";
        }
        std::cout << "\n";
    }
    std::cerr << shown << " rows\n";
    for (auto& n : r.notes) std::cerr << "note: " << n << "\n";
    return 0;
}

int cmd_texture(const Args& a) {
    if (a.has("patterns")) {
        for (auto& p : x4::pattern_files(game())) std::cout << p.value << "\t" << p.file << "\n";
        return 0;
    }
    if (a.has("check")) return texture_check(a.pos.size() > 1 ? x4::normalize_path(a.pos[1]) : "");
    if (a.pos.size() < 2) throw x4::Error("usage: texture <path> [-o out.png] [--mip N] [--layer N] | texture --check [text]");
    std::vector<std::uint8_t> bytes;
    std::error_code ec;
    if (std::filesystem::is_regular_file(x4::utf8_path(a.pos[1]), ec)) {
        auto s = read_file(x4::utf8_path(a.pos[1]));
        bytes.assign(s.begin(), s.end());
    } else {
        // (the path as materials and icons.xml write it, too: .tga, .png or no extension)
        auto index = x4::IconIndex::build({}, [](const std::string& p) { return game().find(p) != nullptr; });
        auto path = index.texture_file(a.pos[1]);
        if (path.empty()) throw x4::Error("no texture " + a.pos[1]);
        std::cout << path << "\n";
        bytes = x4::read_whole(game(), path);
    }
    if (x4::is_gzip(bytes)) bytes = x4::gunzip(bytes);
    std::cout << describe(x4::dds_info(bytes)) << "\n";
    if (a.has("o"))
        save_png(x4::decode_dds(bytes, static_cast<std::uint32_t>(number_opt(a, "mip", 0)),
                                static_cast<std::uint32_t>(number_opt(a, "layer", 0))), a.get("o"));
    return 0;
}

// "motion" is two things: the characters' animations by these words, else a ship's movements
bool is_animation_command(const Args& a) {
    static const std::set<std::string> words = {"list", "show", "export", "import", "remove", "check"};
    return a.pos.size() > 1 && words.contains(a.pos[1]);
}

// faction --templates | faction new <id> --name N --prefix ABC --like <faction> --sectors a,b
int cmd_faction(const Args& a) {
    const int lang = static_cast<int>(number_opt(a, "lang", x4::kEnglish));
    if (a.has("templates")) {
        const ProjectStore opened;
        for (auto& f : x4::faction_templates(*opened.store, lang)) {
            std::cout << f.id << "\t" << f.name << "\t" << f.factories << " factories\t" << f.jobs << " jobs";
            for (auto& s : f.stations) std::cout << "\t" << s;
            std::cout << "\n";
        }
        return 0;
    }
    if (a.pos.size() != 3 || a.pos[1] != "new") throw x4::Error("usage: faction --templates | faction new <id> --name N --prefix ABC --like <faction> --sectors <macro>,<macro> [--colour r,g,b] [--strength 0.25] [--stations <kind>@<macro>,...] [--description D]");
    if (g_fs_options.extension_folders.size() != 1) throw x4::Error("this needs exactly one --project <dir>");
    auto parts = [](const std::string& text) {
        std::vector<std::string> out;
        std::istringstream in(text);
        for (std::string s; std::getline(in, s, ',');) out.push_back(s);
        return out;
    };
    auto number = [](const std::string& s) {
        double v = 0;
        auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
        if (ec != std::errc() || p != s.data() + s.size()) throw x4::Error("'" + s + "' is not a number");
        return v;
    };
    x4::NewFaction what{a.pos[2], a.get("name"), a.get("prefix"), a.get("description"), a.get("like"), parts(a.get("sectors"))};
    if (a.has("colour")) {
        const auto c = parts(a.get("colour"));
        if (c.size() != 3) throw x4::Error("--colour is r,g,b");
        what.r = static_cast<int>(number(c[0])), what.g = static_cast<int>(number(c[1])), what.b = static_cast<int>(number(c[2]));
    }
    if (a.has("strength")) what.strength = number(a.get("strength"));
    if (a.has("stations")) {
        what.stations.emplace();
        for (auto& s : parts(a.get("stations"))) {
            const auto at = s.find('@');
            if (at == s.npos) throw x4::Error("--stations is <kind>@<sector macro>,... (kinds: defence and those of faction --templates)");
            what.stations->push_back({s.substr(0, at), s.substr(at + 1)});
        }
    }
    const ProjectStore opened;
    auto made = x4::add_faction(*opened.store, what, lang);
    std::cout << made.stations << " stations, " << made.factories << " sorts of factories, " << made.jobs << " jobs, " << made.ships << " kinds of ships\n";
    return opened.write(std::move(made.files));
}

// media [remove <path>]: what the --project brings to look at and to hear
int cmd_media(const Args& a) {
    if (g_fs_options.extension_folders.size() != 1) throw x4::Error("this needs exactly one --project <dir>");
    const auto project = x4::parse_extension(g_fs_options.extension_folders[0]);
    const auto views = x4::open_views(g_fs_options);
    if (a.pos.size() == 3 && a.pos[1] == "remove") {
        const auto own = "extensions/" + x4::normalize_path(project.dir) + "/", path = x4::normalize_path(a.pos[2]);
        const ProjectStore opened;  // (a film goes with the scene that shows it)
        if (path.starts_with(own) && x4::own_film(*opened.store, path.substr(own.size()))) x4::write_picture(*views.without, project.folder, x4::remove_film(*opened.store, path.substr(own.size())));
        else x4::remove_media(*views.with, *views.without, project, a.pos[2]);
        return 0;
    }
    if (a.pos.size() == 4 && a.pos[1] == "film") {
        std::error_code ec;
        const auto file = x4::utf8_path(a.pos[3]);
        if (const auto size = std::filesystem::file_size(file, ec); ec || size > x4::kLargestFilm) throw x4::Error("cannot read " + a.pos[3] + (ec ? "" : ": larger than 1 GB"));
        std::ifstream in(file, std::ios::binary);
        const std::string bytes((std::istreambuf_iterator<char>(in)), {});
        const ProjectStore opened;
        const auto made = x4::add_film(*opened.store, a.pos[2], {reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()});
        x4::write_picture(*views.without, project.folder, made);
        std::cout << made.file << "\t" << made.bytes.size() << " bytes\n";
        return 0;
    }
    if (a.pos.size() != 1) throw x4::Error("usage: media [remove <path> | film <id> <file>]");
    for (auto& m : x4::project_media(*views.with, *views.without, project)) {
        std::cout << m.kind << "\t" << m.path << "\t" << m.size << (m.replaces ? "\treplaces the game's" : "") << (m.voice ? "\tvoice " + std::to_string(m.voice) : "");
        for (auto& f : m.used_by) std::cout << "\t" << f;
        std::cout << "\n";
    }
    return 0;
}

// event [new <id> --name N --like <event> | answer <event> --name N]
int cmd_event(const Args& a) {
    const int lang = static_cast<int>(number_opt(a, "lang", x4::kEnglish));
    if (a.pos.size() == 1) {
        const ProjectStore opened;
        for (auto& [id, mood] : x4::event_moods(*opened.store)) std::cout << id << "\t" << mood << "\n";
        return 0;
    }
    if (a.pos.size() != 3 || (a.pos[1] != "new" && a.pos[1] != "answer"))
        throw x4::Error("usage: event | event new <id> --name N --like <event> [--description T] | event answer <event> --name N [--description T]");
    if (g_fs_options.extension_folders.size() != 1) throw x4::Error("this needs exactly one --project <dir>");
    const ProjectStore opened;
    if (a.pos[1] == "new") return opened.write(x4::add_event(*opened.store, {a.pos[2], a.get("name"), a.get("description"), a.get("like")}, lang));
    std::string id;
    auto files = x4::add_answer(*opened.store, {a.pos[2], a.get("name"), a.get("description")}, lang, &id);
    std::cout << id << "\n";
    return opened.write(std::move(files));
}

// world [new <id> --name N --cluster <macro> --part <part> --like <world> --goal <project> ...]
int cmd_world(const Args& a) {
    const int lang = static_cast<int>(number_opt(a, "lang", x4::kEnglish));
    if (a.pos.size() == 1) {
        const ProjectStore opened;
        for (auto& c : x4::world_places(*opened.store, lang))
            for (auto& p : c.planets) std::cout << c.cluster << "\t" << p.part << "\t" << c.name << "\t" << p.name << (p.changes ? "\tchanges its looks" : "") << "\n";
        return 0;
    }
    if (a.pos.size() != 3 || a.pos[1] != "new")
        throw x4::Error("usage: world | world new <id> --name N --cluster <macro> --part <part> --like <world> --goal <project> [--description T] [--people N] [--reward Cr]");
    if (g_fs_options.extension_folders.size() != 1) throw x4::Error("this needs exactly one --project <dir>");
    const ProjectStore opened;
    return opened.write(x4::add_world(*opened.store, {a.pos[2], a.get("name"), a.get("description"), a.get("cluster"), a.get("part"), a.get("like"), a.get("goal"),
                                                     static_cast<std::int64_t>(number_opt(a, "people", 0)), static_cast<std::int64_t>(number_opt(a, "reward", 0))}, lang));
}

// job new <id> --name N --faction F --task T [--size S | --ship <id>] [--sector <macro>] [--count N]
int cmd_job(const Args& a) {
    if (a.pos.size() != 3 || a.pos[1] != "new") throw x4::Error("usage: job new <id> --name N --faction F --task Patrol|TradeRoutine|MiningRoutine|Recon|Plunder --size ship_s|ship_m|ship_l|ship_xl [--ship <id>] [--sector <macro>] [--count 5]");
    if (g_fs_options.extension_folders.size() != 1) throw x4::Error("this needs exactly one --project <dir>");
    const ProjectStore opened;
    return opened.write(x4::add_job(*opened.store, {a.pos[2], a.get("name"), a.get("faction"), a.get("task"), a.get("size"), a.get("ship"), a.get("sector"), static_cast<int>(number_opt(a, "count", 5))},
                                    static_cast<int>(number_opt(a, "lang", x4::kEnglish))));
}

// whether this command line changes the --project. Here in one place: the commands write in ways of their own
bool changes_project(const Args& a) {
    const std::string& c = a.pos[0];
    const std::string what = a.pos.size() > 1 ? a.pos[1] : "";
    const std::size_t n = a.pos.size();
    auto one_of = [&](std::initializer_list<std::string_view> words) { return std::find(words.begin(), words.end(), what) != words.end(); };
    if (c == "entity") return n > 3 || a.has("duplicate") || a.has("remove") || a.has("new") || a.has("say");
    if (c == "pad") return n > 2 || a.has("reset");
    if (c == "faction" || c == "job" || c == "world") return what == "new";
    if (c == "event") return one_of({"new", "answer"});
    if (c == "media") return what == "remove" || what == "film";
    if (c == "motion") return is_animation_command(a) ? one_of({"import", "remove"}) && !a.has("dry-run") : n > 2 && !a.has("check");
    if (c == "mission") return n > 2 || a.has("revert");
    if (c == "script") return !a.has("check") && !a.has("references") && !a.has("describe") && !a.has("texts") && (n > 2 || a.has("revert") || a.has("from"));
    if (c == "map") return what == "sky" ? n > 3 : what == "fields" ? n > 2 : one_of({"new-cluster", "copy", "new-sector", "system", "gate", "no-gate", "way", "no-way", "bend-way", "ways-original", "lead", "model", "turn", "highway-look", "gate-look", "gate-original", "region", "own-region", "no-region", "fill", "bend", "place", "unplace", "place-anew", "remove", "take-out", "put-back"});
    if (c == "sky") return one_of({"copy", "edit", "add", "remove"}) && !a.has("dry-run");
    if (c == "ui") return (what == "colour" && n > 3) || ((what == "picture" || what == "music") && (n > 3 || a.has("reset"))) || (one_of({"menu", "panel", "hud"}) && (a.has("from") || a.has("remove")));
    if (c == "voice") return a.has("remove");
    if (c == "ship") return one_of({"import", "remove"}) && !a.has("dry-run");
    if (c == "character") return one_of({"import", "remove", "set", "reset", "duplicate"}) && !a.has("dry-run");
    return false;
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    Args a;
    for (int i = 1; i < argc; ++i) {
        std::string s = argv[i];
        auto value = [&]() -> std::string {
            if (i + 1 >= argc) throw x4::Error(s + " needs a value");
            return argv[++i];
        };
        try {
            if (s == "--game") g_fs_options.game = x4::utf8_path(value());
            else if (s == "--project") g_fs_options.extension_folders.push_back(x4::utf8_path(value()));
            else if (s == "--user") g_fs_options.user_folder = x4::utf8_path(value());
            else if (s == "--no-user") g_no_user = true;
            else if (s == "--no-workshop") g_no_workshop = true;
            else if (s == "--id" || s == "--strength" || s == "--colour" || s == "--sectors" || s == "--prefix" || s == "--sample" || s == "--name" || s == "--author" || s == "--description" || s == "--to" ||
                     s == "--from" || s == "--for")
                a.opt[s.substr(2)] = value();
            else if (s == "--ext-dir") g_fs_options.extension_dirs.push_back(x4::utf8_path(value()));
            else if (s == "--nondiff") {
                std::string m = value();
                if (m != "append" && m != "ignore") throw x4::Error("--nondiff takes append or ignore");
                g_nondiff = m == "append" ? x4::NonDiffMode::Append : x4::NonDiffMode::Ignore;
            } else if (s == "--all-extensions") g_fs_options.select = x4::ExtensionSelect::All;
            else if (s == "--no-extensions") g_fs_options.select = x4::ExtensionSelect::None;
            else if (s == "--ext") {
                g_fs_options.select = x4::ExtensionSelect::List;
                std::string list = value();
                for (std::size_t p = 0; p <= list.size();) {
                    auto c = list.find(',', p);
                    if (c == std::string::npos) c = list.size();
                    if (c > p) g_fs_options.extension_ids.push_back(list.substr(p, c - p));
                    p = c + 1;
                }
            } else if (s == "--mod" || s == "--top" || s == "--lod" || s == "--loadout" || s == "--size" || s == "--mip" ||
                       s == "--layer" || s == "--share" || s == "--import") a.opt[s.substr(2)] = value();
            else if (s == "--textures") a.opt["textures"] = value();
            else if (s == "--effect" || s == "--cluster" || s == "--part" || s == "--goal" || s == "--people" || s == "--reward") a.opt[s.substr(2)] = value();  // world new
            else if (s == "--task" || s == "--ship" || s == "--sector" || s == "--count" || s == "--faction") a.opt[s.substr(2)] = value();  // job new
            else if (s == "--stations" && !a.pos.empty() && a.pos[0] == "faction") a.opt["stations"] = value();  // (map copy: a switch)
            else if (s == "--equip") a.opt["equip"] += value() + "\n";  // repeatable
            else if (s == "--say") a.opt["say"] += value() + "\n";  // repeatable
            else if (s == "--say-in") a.opt["say-in"] = value();
            else if (s == "--bone" || s == "--replace" || s == "--group") a.opt[s.substr(2)] += value() + "\n";  // repeatable
            else if (s == "--as" || s == "--title" || s == "--like" || s == "--skeleton" || s == "--slot" || s == "--rigid" || s == "--max-texture")
                a.opt[s.substr(2)] = value();
            else if (s == "--forward" || s == "--up" || s == "--scale" || s == "--picture") a.opt[s.substr(2)] = value();  // ship import
            else if (s == "--point" || s == "--piece" || s == "--part" || s == "--for" || s == "--move" || s == "--move-clip") a.opt[s.substr(2)] += value() + "\n";  // repeatable
            else if (s == "--bullet" || s == "--kind") a.opt[s.substr(2)] = value();
            else if (s == "--blender" || s == "--background") a.opt[s.substr(2)] = value();
            else if (s == "--clip" || s == "--speed" || s == "--loop" || s == "--way" || s == "--glow") a.opt[s.substr(2)] = value();
            else if (s == "--duplicate" || s == "--new" || s == "--table" || s == "--sort" || s == "--references" || s == "--describe" || s == "--from" || s == "--data") a.opt[s.substr(2)] = value();
            else if (s == "--lang" || s == "--resolve" || s == "--find") a.opt[s.substr(2)] = value();
            else if (s == "-o" || s == "--replace-threshold") a.opt[s == "-o" ? "o" : s.substr(2)] = value();
            else if (s == "-h" || s == "--help") { std::cout << kUsage; return 0; }
            else if (s.starts_with("--")) a.opt[s.substr(2)] = "";
            else if (s.starts_with("-") && s.size() > 1 && !(s[1] >= '0' && s[1] <= '9'))  // (-3 is a number)
                a.opt[s.substr(1)] = "";
            else a.pos.push_back(s);
        } catch (const x4::Error& e) {
            std::cerr << "error: " << e.what() << "\n";
            return 2;
        }
    }
#ifdef X4KIT_MCP
    if (!a.pos.empty() && a.pos[0] == "mcp") {  // (its backend finds the folders as the editor does, with the settings)
        try {
            return cmd_mcp({a.pos, a.opt, {}, {}}, g_fs_options);
        } catch (const std::exception& e) {
            std::cerr << "error: " << e.what() << "\n";
            return 1;
        }
    }
#endif
    // the player's folder: their extension choices, their extensions folder, their debug log
    if (!g_no_user && g_fs_options.user_folder.empty()) g_fs_options.user_folder = x4::find_user_folder();
    if (g_no_user) g_fs_options.user_folder.clear();
    g_fs_options.workshop = !g_no_workshop;  // subscribed Steam Workshop items, ids ws_<item>
    if (!g_fs_options.user_folder.empty()) {
        auto user_ext = g_fs_options.user_folder.parent_path() / "extensions";
        std::error_code ec;
        if (std::filesystem::is_directory(user_ext, ec)) g_fs_options.extension_dirs.push_back(user_ext);
    }
    if (a.pos.empty()) {
        std::cout << kUsage;
        return 0;
    }
    try {
        const std::string& c = a.pos[0];
        if (changes_project(a))
            for (auto& p : g_fs_options.extension_folders) x4::require_unpacked(p);
        if (c == "info") return cmd_info(a);
        if (c == "ext") return cmd_ext(a);
        if (c == "ls") return cmd_ls(a);
        if (c == "extract") return cmd_extract(a);
        if (c == "cat") return cmd_cat(a);
        if (c == "verify") return cmd_verify(a);
        if (c == "patch") return cmd_patch(a);
        if (c == "diff") return cmd_diff(a);
        if (c == "new") return cmd_new(a);
        if (c == "check") return cmd_check(a);
        if (c == "author") return cmd_author(a);
        if (c == "pack") return cmd_pack(a);
        if (c == "shapes") return cmd_shapes(a);
        if (c == "unpack") return cmd_unpack(a);
        if (c == "copy") return cmd_copy(a);
        if (c == "install") return cmd_install(a);
        if (c == "log") return cmd_log(a);
        if (c == "start") return cmd_start(a);
        if (c == "blender") return cmd_blender(a);
        if (c == "icon") return cmd_icon(a);
        if (c == "texture") return cmd_texture(a);
        if (c == "uninstall") return cmd_uninstall(a);
        if (c == "text") return cmd_text(a);
        if (c == "entity") return cmd_entity(a);
        if (c == "motion" && !is_animation_command(a)) return cmd_motion(a);
        if (c == "pad") return cmd_pad(a);
        if (c == "mission") return cmd_mission({a.pos, a.opt, {}, {}}, g_fs_options);
        if (c == "script") return cmd_script({a.pos, a.opt, {}, {}}, g_fs_options);
        if (c == "map") return cmd_map(a);
        if (c == "faction") return cmd_faction(a);
        if (c == "job") return cmd_job(a);
        if (c == "world") return cmd_world(a);
        if (c == "event") return cmd_event(a);
        if (c == "media") return cmd_media(a);
        if (c == "sky") return cmd_sky(a);
        if (c == "report") return cmd_report(a);
        if (c == "macro") return cmd_macro(a);
        if (c == "mesh") return cmd_mesh(a);
        if (c == "scene") return cmd_scene({a.pos, a.opt, {}, {}}, g_fs_options);
        if (c == "ship") return cmd_ship({a.pos, a.opt, {}, {}}, g_fs_options);
        if (c == "model") return cmd_model(a);
        if (c == "station") return cmd_station(a);
        if (c == "music") return cmd_music({a.pos, a.opt, {}, {}}, game());
        if (c == "ui") {
            const ProjectStore opened;
            return cmd_ui({a.pos, a.opt, g_fs_options.extension_folders, {}}, *opened.store, *opened.without);
        }
        if (c == "voice") return cmd_voice({a.pos, a.opt, g_fs_options.extension_folders, {}}, game());
        if (c == "motion") {
            const auto projects = g_fs_options.extension_folders;
            const auto with_project = [o = g_fs_options] { return x4::GameFs::open(o); };
            if (a.pos.size() > 1 && (a.pos[1] == "import" || a.pos[1] == "remove") && projects.size() == 1) {  // (as for character)
                g_fs_options.exclude_ids.push_back(x4::parse_extension(projects[0]).id);
                g_fs_options.extension_folders.clear();
            }
            const int r = cmd_motion({a.pos, a.opt, projects, with_project}, game());
            print_warnings();
            return r;
        }
        if (c == "character") {
            const auto projects = g_fs_options.extension_folders;
            const auto with_project = [o = g_fs_options] { return x4::GameFs::open(o); };
            if (a.pos.size() > 1 && std::set<std::string>{"import", "remove", "set", "reset", "duplicate"}.contains(a.pos[1]) && projects.size() == 1) {
                // patches are written against the game without this project, wherever else it is installed (as `author`)
                g_fs_options.exclude_ids.push_back(x4::parse_extension(projects[0]).id);
                g_fs_options.extension_folders.clear();
            }
            const int r = cmd_character({a.pos, a.opt, projects, with_project}, game());
            print_warnings();
            return r;
        }
        std::cerr << "unknown command " << c << "\n" << kUsage;
        return 2;
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << "\n";
        return 1;
    }
}
