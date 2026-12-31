#pragma once
// Own ships, station modules and weapons: a model of another program becomes the hull of a thing of the game. A template
// of the game lends everything else (component structure, cockpit, docks, physics, engine, weapon and shield
// connections, cargo; a module's connection points and production; a weapon's moving parts and projectile); the model
// replaces its hull, with levels of detail, collision shapes and textures made for it. The types are named after the
// ship, the first of the kinds. docs/SHIPS.md, docs/MODELS.md
// Docks, shipyards, bridges, cockpits and rooms work by parts a new hull cannot bring (doors, lifts, landing places,
// screens, floors): their template keeps those and only its outer skin gives way (ShellPart, core/src/shell.cpp)
#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "x4/ani.h"
#include "x4/edited.h"
#include "x4/gltf.h"
#include "x4/mesh.h"
#include "x4/message.h"
#include "x4/text.h"
#include "x4/texture.h"
#include "x4/walkmap.h"

namespace x4 {

class GameFs;
class AssetIndex;
class EntityStore;

// what of the game an own model becomes; the names are the entity kinds' ids. Cockpit: a big ship's bridge, a small
// ship's cockpit or a room of a station; Pad: where ships land on another ship; Gate: a jump gate or an accelerator, chosen for a gate on
// the map (x4/map_edit.h, gate_models). No ware sells these three and no entity kind has them
enum class OwnKind { Ship, Module, Weapon, Cockpit, Pad, Gate };
const char* to_string(OwnKind k);  // "ship", "module", "weapon", "cockpit", "pad", "gatemodel" ("gate" is one on the map)
inline bool has_no_ware(OwnKind k) { return k == OwnKind::Cockpit || k == OwnKind::Pad || k == OwnKind::Gate; }
OwnKind parse_own_kind(std::string_view s);  // throws Error

// what a connection is for, as the import shows and moves it. Snap: where another module joins; Muzzle: where shots
// leave; Joint: the place a moving part of a weapon turns about
enum class ShipPointKind { Engine, Weapon, Turret, Shield, Dock, Cockpit, Camera, Exhaust, Storage, Other, Snap, Muzzle, Joint };
const char* to_string(ShipPointKind k);  // "engine", "weapon" ...

struct ShipPoint {
    std::string name;        // the connection: "con_engine_01"; an exhaust: "trail:<n>" (a trail emitter of the component)
    std::string tags;        // as written
    ShipPointKind kind = ShipPointKind::Other;
    std::string group;       // <connection group>
    Transform place;         // in the component, game space (left-handed, y up, z forward, metres)
    bool mirrored = false;   // has a partner on the other side (tags symmetry_left/right, or the same place mirrored in x)
    std::string partner;     // that partner's name
    std::string on;          // of a fitted model: the moving part of its own (OwnPart) its empty hangs below; goes along with it
};

// one part of a weapon that a new one has as well: what stands still, turns, tilts or recoils; of a ship: what an animation moves
// (landing gear, canopy, hatches), behind the hull itself
struct WeaponPart {
    enum class Role { Still, Turns, Tilts, Recoils, Moves };
    std::string name;        // the part, "part_gun"
    std::string connection;  // the template's connection that holds it; empty: the template has no still part
    std::string parent;      // the WeaponPart it hangs on; empty: the component
    Role role = Role::Still;
    Transform place;         // in the component, as the weapon stands when it is ready to fire and the ship when it flies
    std::string motion;      // Moves: its animation without the state, "landinggears", "cockpit", "dockingbay"
};
const char* to_string(WeaponPart::Role r);  // "still", "turns", "tilts", "recoils", "moves"

// what becomes of a part of a template that works by its own parts
enum class ShellFate {
    Keep,   // as the game has it
    Solid,  // unseen, but still walked on and bumped into
    Drop,   // gone; the new model stands for it
};
const char* to_string(ShellFate f);  // "keep", "solid", "drop"
ShellFate parse_shell_fate(std::string_view s);  // throws Error

struct ShellPart {
    enum class What { Skin, Paint, Glass, Screen, Light, Moving, Works };  // Works: a door, lift, trigger ...: always stays
    std::string name, connection;
    What what = What::Skin;
    ShellFate fate = ShellFate::Keep;  // unless the modder chooses otherwise
    bool collides = false;
    Bounds bounds;  // in the component
    std::size_t triangles = 0;
};
const char* to_string(ShellPart::What w);  // "skin", "paint", "glass", "screen", "light", "moving", "works"

// room a template needs free to work: what the checks measure a new model by and the 3D view shows
struct ShellZone {
    enum class Kind { Pad, Approach, Bay, Person, Eye, Opening };  // Opening: a gate's, where ships fly through
    Kind kind = Kind::Pad;
    std::string name;  // the connection
    Transform place;   // of the box; Eye: where the pilot looks from, forward +z
    Bounds box;
};
const char* to_string(ShellZone::Kind k);  // "pad", "approach", "bay", "person", "eye", "opening"

// a ship, module or weapon of the game as a template: its hull in the component and its points
struct ShipTemplate {
    OwnKind kind = OwnKind::Ship;
    std::string ware, macro, component, component_file, cls;  // cls: "ship_s", "production", "missileturret"
    std::string size;    // "s", "m", "l", "xl"; a module: the word its wares have for its kind ("prod", "stor")
    std::string folder;  // where its component lies, without an extension's: "assets/units/size_s"
    Mesh hull;         // the visible own parts, LOD 0, placed: what the new hull replaces
    Bounds bounds;     // of `hull`
    std::vector<ShipPoint> points;
    bool points_stay = false;  // a pier: its arms are other components and stay, so its points do too
    std::vector<WeaponPart> parts;     // of a weapon or a ship with moving parts, parents first; the first is the still one
    std::vector<AniTrack> animations;  // of these parts
    std::string bullet;                // of a weapon: the macro it fires
    std::vector<std::pair<std::string, Bounds>> boxes;  // invisible boxes a pier marks its room with: part, in the part
    // a template that keeps its working parts: `hull` is then only what gives way by default, and points stay
    bool around = false;
    std::vector<ShellPart> shell;  // its own parts, those that always stay (What::Works) included
    std::vector<ShellZone> zones;
    std::vector<WalkPiece> walk;   // of a module: what people may walk on, its rooms and landing places with it (walk_pieces)
    WalkRules walk_rules;
    // a landing pad: the landing places in it. With a single one `points` are where ships stand, come from and leave to
    struct PadBay {
        std::string connection, macro, macro_file, component, component_file;
        Transform base;                           // the bay's component in the pad's
        std::set<std::string> sizes;              // "dock_s", "dock_m"
        std::string stand, dock, line, leave;     // the connections: middle of the ship, its front, approach, departure
        std::map<std::string, Transform> places;  // of these four, in the pad
        Transform turned;                         // what moves it from where the template has it (pad_template)
        bool whole() const { return !dock.empty() && !line.empty() && !leave.empty(); }
    };
    std::vector<PadBay> bays;
    Bounds whole;                  // of a pad: everything drawn, its bays included
    std::size_t whole_triangles = 0;
    bool has_cockpit = false;      // a small ship with a pilot's seat in its own component (ShipImportOptions::cockpit)
};
// throws Error for a ware or macro that is none of `kind` with a model; MessageError for one whose parts an own model
// cannot replace (mines, a venture platform). `made_from`: own_cockpits(project), so that a ship whose cockpit was
// replaced is read with the one it had
ShipTemplate read_ship_template(const GameFs& fs, const AssetIndex& index, std::string_view ware_or_macro, OwnKind kind = OwnKind::Ship,
                                const std::map<std::string, std::string>& made_from = {});
// own small ships' cockpits of a project: their component -> the ship's component they were made from
std::map<std::string, std::string> own_cockpits(const std::filesystem::path& project);

// the wares a template can be chosen from (those with a macro and a component), by size, then id
struct ShipChoice {
    std::string ware, macro, size, name;  // name: as written ({page,id}); a bridge or room has its macro for a ware
    std::string cls;     // the macro's class; empty for a ship
    std::string bullet;  // of a weapon
};
std::vector<ShipChoice> ship_templates(const GameFs& fs, const AssetIndex& index, OwnKind kind = OwnKind::Ship);
// what a ware or macro of the game would become as a template, by its class; a ship when it is unknown
OwnKind own_kind_of(const GameFs& fs, const AssetIndex& index, std::string_view ware_or_macro);
// the projectile a weapon `name` fires, or `name` itself when it is a projectile, for a new weapon like `like`; throws
// MessageError when there is none, or when one of the two fires missiles and the other does not
std::string weapon_bullet(const GameFs& fs, const AssetIndex& index, std::string_view name, const ShipTemplate& like);

// ---- moving parts of the modder's own (docs/SHIPS.md, "Moving parts of your own") ----

// the occasions something is known to play them. Landing: the game, for its landing gear. Always: over and over. Travel, Boost:
// a mission script the import writes, for the ship the player flies (the game has no trigger for either). Script: another mod script
enum class MoveWhen { Landing, Always, Travel, Boost, Script };
const char* to_string(MoveWhen w);  // "landing", "always", "travel", "boost", "script"
MoveWhen parse_move_when(std::string_view s);  // throws Error
struct OwnClip {  // an animation of the file: it begins as the ship flies and ends as it is on the occasion
    MoveWhen when = MoveWhen::Landing;
    bool reverse = false;  // the file has it the other way round
};
struct OwnPose {  // the simple way: an object of the file and where it goes, about its own origin and axes
    MoveWhen when = MoveWhen::Landing;
    std::array<float, 3> turn{};   // degrees round the axes as the game has them (x right, y up, z front, if the object is not turned)
    std::array<float, 3> shift{};  // metres along them
    float seconds = 2;             // one way
};
inline constexpr float kMaxMoveSeconds = 60;
inline constexpr std::size_t kMaxOwnParts = 64;

enum class Axis { PlusX, MinusX, PlusY, MinusY, PlusZ, MinusZ };
std::array<float, 4> looking_along(Axis a);  // the rotation that turns +z to it, up staying up where it can
Axis parse_axis(std::string_view s);  // "+z", "-y", "x" ...; throws Error
const char* to_string(Axis a);

struct ShipImportOptions {
    std::string id;     // a-z, 0-9, _: the ware becomes ship_own_<size>_<id> (own_ware_id)
    std::string like;   // the template: a ware or macro
    // the model's front and top in its own file (glTF and FBX after their axes are applied: y up, front +z is usual)
    Axis forward = Axis::PlusZ, up = Axis::PlusY;
    bool fit = true;     // as long as the template; else the file's own size
    float scale = 1;     // on top of that: the slider
    bool centre = true;  // the middle of the model to the middle of the template's hull
    std::array<float, 3> offset{};  // then moved by hand, metres
    // points moved by hand (by name); others follow the template's onto the new hull
    std::map<std::string, Transform> points;
    float max_texture = 2048;
    std::string name, description;  // the ship's; empty: the template's name with "(own)"
    // levels of detail: triangles of LOD 1..3 as a share of LOD 0 (the game's own hulls lose about a third each)
    std::array<float, 3> lods{0.6f, 0.35f, 0.15f};
    bool allow_outside = false;  // the model may read files outside its folder (x4/scene.h)
    // the ship's picture in the menus (PNG, JPEG), e.g. rendered from the editor's 3D view; empty: the template's
    std::vector<std::uint8_t> picture;
    // a weapon or ship: which moving part a piece of the model (a node's name) belongs to; others by their names, see fit_ship.
    // An `around` module: kFloorPart or kHullPart
    std::map<std::string, std::string> pieces;
    std::map<std::string, OwnClip> clips;  // a ship: animations of the file by name; what they move becomes parts of their own
    std::map<std::string, OwnPose> poses;  // a ship: objects of the file by name, moved without an animation
    std::string bullet;    // a weapon: another projectile (weapon_bullet); empty: the template's
    // a module: the factions that build the template build it, too (libraries/modules.xml); a room: stations have it
    // where they may have the template (libraries/roomgroups.xml)
    bool factions = true;
    std::map<std::string, ShellFate> shell;  // parts of an `around` template chosen by hand
    bool cockpit = false;  // a small ship: seat, cockpit and way in of the template stay, moved with the point "cockpit"
    // a pad with one landing place: the game's platform goes as well and ships stand on the model, wherever `points` say
    bool bare = false;
    bool invisible = false;  // a pad without a model, for an opening of the ship's hull; bare as well
    std::string size;        // of a bare one: "s" or "m", which ships land; empty: the template's smallest (pad_template)
    std::vector<std::string> ships;  // a small ship's cockpit: the ship macros that get it; empty: the template
    // a ship imported again: its places for equipment as the template has them, without those added on its page and with those taken out there.
    // For this one import, so not in the notes; `points` still count
    bool reset_places = false;
};

// what a piece of an `around` module's model is: a floor people walk on lies in a room of its own beside the hull, as the
// game's own docks have theirs (docs/MODELS.md, "Own floors"). By its name when nothing is chosen: "floor", "floor.001", "floor_deck"
inline constexpr const char* kFloorPart = "floor";
inline constexpr const char* kHullPart = "hull";

// The sizes a bare pad can get from this template, and the template it is made from: of several landing places one for
// `options.size` alone, set in the middle and facing ahead. Any other template comes back as it is. MessageError when it has none of that size
std::set<std::string> pad_sizes(const ShipTemplate& like);
ShipTemplate pad_template(ShipTemplate like, const ShipImportOptions& options);

// the model in the game's space and place, with its points: what the editor previews and the import writes
struct ShipFit {
    Mesh hull;                       // game space, groups by the model's materials
    std::vector<int> group_material; // per hull group: index into the model's materials, -1 none
    std::vector<std::string> group_part;  // per hull group: the WeaponPart it belongs to; empty when nothing moves
    Bounds bounds;
    float scale = 1;                 // from the file's units to metres in the game
    std::array<float, 3> move{};     // then moved by this, metres
    std::vector<ShipPoint> points;   // placed on the new hull
    std::vector<Message> checks;     // in plain words: what may go wrong in the game
    std::vector<Message> notes;      // what reading the model left out
    std::size_t triangles = 0;
    std::vector<WeaponPart> parts;  // of a weapon or ship: the template's, with their places on the new one
    struct Piece {
        std::string name, part;
        std::size_t triangles = 0;
    };
    std::vector<Piece> pieces;      // of a ship or a dock, and with parts: the model's nodes with meshes and the part each belongs to
    struct Clip {
        std::string name;
        float seconds = 0;
        std::vector<std::string> moves;  // the objects
    };
    std::vector<Clip> clips;        // of a ship: the file's animations that move something with a mesh
    struct OwnPart {
        std::string part, object, clip;  // clip empty: an OwnPose
        MoveWhen when = MoveWhen::Landing;
        float seconds = 0;               // one way; Always: once round
        std::vector<AniTrack> tracks;    // one for each state
        std::vector<Transform> way;      // at even steps: what its shape as it lies in `hull` is moved by, before what its parent does
    };
    std::vector<OwnPart> own;       // each also in `parts`
    struct Person {
        std::string name;
        bool sits = false;
        Transform place;
    };
    std::vector<Person> people;     // empties "npc_stand...", "npc_sit..." of a module's model: people the game puts on an own floor
    bool only_floors = false;       // all pieces are floors: the template's skin stays, and there is no hull
    bool on_template = false;       // the model holds the exported template: its own size and place count
};
// the node an export gathers what stays of an `around` template under; an import leaves out what is below it
inline constexpr const char* kReferenceNode = "x4kit_reference";
// Fits a model read by read_scene (a ship's with its clips) to a template; throws MessageError for a model without triangles. A weapon's pieces go
// to the parts of the same name (also ".001" behind it, or below a node of that name); the others stand still, but
// when no piece has such a name, the model tilts and turns as a whole (a turret's only turns). A ship's stay in the hull then
ShipFit fit_ship(const GltfFile& model, const ShipTemplate& like, const ShipImportOptions& options);
// the room ships need at a bare pad's landing place and on their way to it and from it
std::vector<ShellZone> pad_zones(const ShipFit& fit, const ShipTemplate& like);

// The mission script that plays Travel and Boost parts, `seconds` one way (0: has none); empty without both
// `macros`: every ship on the model, copies included
std::string movement_script(const std::string& ware, const std::vector<std::string>& macros, float travel_seconds, float boost_seconds);
// A copy of a ship with such a script moves only when the script names it, too: `macro` beside `like` in the project's scripts;
// `like` empty: `macro` out of them, for a copy that is removed. `files`: as EntityStore::duplicate and remove give them
void join_movement(EditedFiles& files, const EntityStore& store, const std::string& like, const std::string& macro);
inline constexpr const char* kMoveGroup = "x4kit_";  // + "travel", "boost", "script": the connection group a script names

// where a point the model places itself (an empty node named like the connection, at `model` in the file's own space)
// lies on the ship fitted with `fit`'s scale and the options' axes and place
Transform ship_point_from_model(std::array<float, 3> model, const ShipFit& fit, const ShipImportOptions& options);
// the points the model places itself: empties named like a connection, and a weapon's pieces named like a part, which
// turn about their own origin. Adds them to options.points unless they are there; returns the names it added
std::vector<std::string> place_named_points(const GltfFile& model, const ShipTemplate& like, ShipImportOptions& options);

// what an import writes: documents (write_project_files) and the files of the mod's own (meshes, shapes, textures)
struct ShipFiles {
    EditedFiles documents;
    std::vector<std::pair<std::string, std::vector<std::uint8_t>>> files;  // project paths
    std::string ware, macro, component;
    OwnKind kind = OwnKind::Ship;
    std::string folder;  // ShipTemplate::folder
    std::string made_from;  // of a small ship's cockpit: ProjectShip::component
    std::map<std::string, Transform> places;  // ProjectShip::places
    std::vector<Message> notes;
};

// the import's notes in the project (.x4kit/ships/<id>.json, modules/, weapons/): what to read again and how
struct ProjectShip {
    OwnKind kind = OwnKind::Ship;
    std::string folder;  // ShipTemplate::folder
    std::string id, ware, like, source;
    std::string component;  // of a small ship's cockpit: the component it was made from
    std::uint64_t source_size = 0;
    std::int64_t source_time = 0;
    ShipImportOptions options;
    std::size_t triangles = 0;
    std::string written;  // MD5 of the component file as the import wrote it; empty in notes before 0.9.11
    std::map<std::string, Transform> places;  // a ship's places for equipment as the import set them; empty before 0.9.43
};
// whether the component is no longer the one the import wrote (places moved or added on its page), which reading the
// model again would replace, but for a ship's places for equipment; also when that is not known
bool component_edited(const std::filesystem::path& project, const ProjectShip& s);
// places for equipment moved on a ship's page are among `options.points`, as if moved in the import
std::vector<ProjectShip> project_ships(const std::filesystem::path& project, OwnKind kind = OwnKind::Ship);
std::vector<ProjectShip> project_models(const std::filesystem::path& project);  // of every kind

// everything an import of `options.id` into project `mod` needs, without writing; `progress(done, all)`.
// A ship of that id the project made before is replaced. `store`: the game with the project (its ware may exist)
ShipFiles import_ship(const EntityStore& store, const GameFs& fs, const std::string& mod, const GltfFile& model,
                      const ShipTemplate& like, const ShipImportOptions& options,
                      const std::function<void(std::size_t, std::size_t)>& progress = {});
// macros of ships whose component is `component`, or was before an own cockpit took its place: who may get that cockpit
std::vector<std::string> ships_like(const EntityStore& store, const std::string& component, const std::map<std::string, std::string>& made_from);
// writes it; returns the project paths written
std::vector<std::string> write_ship(const GameFs& base, const std::filesystem::path& project, const ShipFiles& files, const ProjectShip& notes);
// takes an imported ship out again, files, patches, texts and notes
void remove_ship(const EntityStore& store, const GameFs& base, const std::filesystem::path& project, const std::string& id,
                 OwnKind kind = OwnKind::Ship, int lang = kEnglish);
// "My mod": an imported ship's, module's or weapon's files and library entries under its own row (x4/summary.h)
std::vector<ProjectChange> with_ship_changes(const std::filesystem::path& project, const std::string& mod, std::vector<ProjectChange> changes);
// the ware id an import of `id` on `like` gets
std::string ship_ware_id(std::string_view size, std::string_view id);
// gate_own_<id>, accelerator_own_<id>, highwaysign_own_<id>, highwayentry_own_<id>, highwayexit_own_<id>; ship_own_s_<id>, module_own_stor_<id>, weapon_own_m_<id>, turret_own_l_<id>: size or kind of module is the third word,
// as in the game's ids, by which the lists group them
std::string own_ware_id(const ShipTemplate& like, std::string_view id);
bool is_own_ware(std::string_view ware);

// a ship, module or weapon of the game as a model for other programs: the hull's parts with their base colour pictures (a
// weapon's gathered to its WeaponParts, each at its own origin, ready to fire), and an empty node
// for each point (named like its connection; `whole`: of a pad the platforms, too, for a bare one), so that a modeller sees where things go and an import places them exactly
GltfFile export_ship(const GameFs& fs, const AssetIndex& index, std::string_view ware_or_macro, OwnKind kind = OwnKind::Ship,
                     const std::map<std::string, std::string>& made_from = {}, bool whole = false);
// the 3D view of an `around` template: its own parts as nodes "part:<name>", all else of its component and its docking
// bays as "kept", in plain colours
GltfFile shell_view(const GameFs& fs, const AssetIndex& index, const ShipTemplate& like);

// a picture for the menus (libraries/icons.xml) from an RGBA image: the uncompressed 32-bit DDS in a .gz the game's own
// ship icons are; modules and weapons: `size` 256
std::vector<std::uint8_t> ship_icon_file(const Image& picture, std::uint32_t size = 128);

}  // namespace x4
