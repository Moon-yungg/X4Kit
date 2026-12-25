#pragma once
// A component's visible geometry: its <connection>s with <parts>, placed by their <offset>s and `parent` chains, each
// part's LOD file (<source geometry>/<part>-lod<N>.xmf; <part ref="comp.part"> from that component's geometry) read
// and gathered for export. docs/formats/xmf.md ("Models")
#include <array>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <pugixml.hpp>

#include "x4/ani.h"
#include "x4/mesh.h"

namespace x4 {

class GameFs;
class AssetIndex;

// a part's texture coordinates moving over time (<uv_animations>), as its connection's "loop" animation plays them
struct UvAnimation {
    int set = 0;  // which coordinates: 0 the first (mapchannel - 1)
    struct Key {
        float frame = 0, value = 0;  // 30 frames a second
    };
    // sorted by frame; empty: does not move
    std::vector<Key> u_offset, v_offset, rotation, u_tile, v_tile;  // rotation in radians
    float start = 0, end = 0;  // the loop's frames
};

// a part that opens: a door, a hatch, a locker (ModelOptions::doors)
struct ModelDoor {
    std::string id;       // what opens together, in one attached component
    bool nearby = false;  // by itself for whoever comes near; else only when somebody opens it
    float range = 2;      // how near, metres over the ground (libraries/parameters.xml, <triggerranges>)
    float seconds = 0;
    bool handle = false;  // what somebody takes hold of: a locker itself, or the switch of a shutter
    std::vector<Transform> way;  // empty for a handle that stays where it is; at even steps from shut to open: what the mesh as it lies in the model is moved by
};

// a movement of the ship that takes the part along (ModelOptions::moves, ship_motion.h)
struct ModelMove {
    std::string id;     // "landinggears"; "loop": runs all the time
    float seconds = 0;  // there, or once round
    float back = 0;     // and back
    std::vector<Transform> way;  // as ModelDoor::way, from how it is in flight
};

struct ModelPart {
    std::string name;        // the part's name in this component
    std::string connection;  // the <connection name> holding it
    std::string parent;      // the connection's parent part, empty at the root
    std::string ref;         // <part ref="component.part">: geometry from another component, empty when own
    std::string tags;        // of that connection, as written
    std::string file;        // the virtual path of the chosen LOD file, empty when none
    Transform local, world;  // the connection's offset with the part's own; the mesh's placement in the component
    Transform within;        // the part's own share of `local`; an animation's key stands in its place
    Transform pivot;         // of the mesh alone: what hangs on the part does not follow it
    bool has_lods = false;   // the part lists <lods>; without, LOD files are looked for by name
    bool invisible = false;  // the game never draws it: tagged "collisiononly" or "geometryinvisible", a trigger volume ("triggerpart_...", "damagearea"),
                             // or a box that only keeps light out ("part_shadow_box", "shadowcaster", "part_shadowcatcher")
    std::vector<UvAnimation> uv_animations;  // of its loop; other animations (doors, weapons) stand still
    std::size_t vertices = 0, triangles = 0;
    std::optional<ModelDoor> door;
    std::vector<ModelMove> moves;
    std::string error;       // why it is not in the export (missing file, parse error, unresolved parent)
    std::string slot;        // where its component is attached: "con_engine_01", nested "con_a/con_b"; empty for the
                             // model's own parts (ModelOptions::connected adds the others, after them)
    std::array<float, 3> slot_at{0, 0, 0};       // and where it is
    std::array<float, 4> slot_turn{0, 0, 0, 1};  // the rotation of the root component's connection that slot begins at
};

// A place for equipment that is not in the game's files yet, or differs there: an unsaved one (docs/ENTITIES.md, "New places")
struct ModelPlace {
    std::string name, tags, group;
    std::array<float, 3> at{0, 0, 0};
    std::array<float, 4> turn{0, 0, 0, 1};
};
// the names of all places X4Kit makes start with this
inline constexpr std::string_view kOwnPlace = "con_x4kit_";

struct ModelOptions {
    int lod = 0;
    bool collision = false;  // each part's -collision.xmf instead of its LOD
    // also what is attached to the macro: the macros in its <connections>, recursively, and its equipment from a
    // loadout; docs/formats/xmf.md ("Connected macros")
    bool connected = false;
    // which loadout equips it: empty: the macro's own "default", else the first in libraries/loadouts.xml for this
    // macro, else none; "none": no equipment; else that id
    std::string loadout;
    // equipment chosen by hand, over the loadout: a slot's connection -> an equipment macro, or empty for an empty slot.
    // Needs `connected`. A slot the ship lacks, an unknown macro or one that does not fit throws Error.
    std::map<std::string, std::string> equip;
    // when not empty: only what hangs on these connections of the model, without its own parts (a view that swaps one
    // slot of a big ship)
    std::set<std::string> only;
    bool doors = false;  // also what opens, and how (ModelPart::door)
    bool moves = false;  // also the movements of the hull: landing gear, hatches (ModelPart::moves)
    // tracks in place of those in the game's files, by <source geometry>: a movement that is not saved yet
    std::map<std::string, std::vector<AniTrack>> tracks;
    bool meshes = true;  // false: the parts without their meshes
    // when set: X4Kit's own places are these, whatever the game's files say (a name without kOwnPlace throws Error)
    std::optional<std::vector<ModelPlace>> places;
};

// a macro attached to the model (ModelOptions::connected)
struct ModelAttachment {
    std::string slot;       // as ModelPart::slot
    std::string macro;
    std::string component;
    bool equipment = false; // from the loadout; else from the macro's <connections>
    Transform world;        // the attached component's origin
    std::size_t parts = 0;  // how many of Model::parts it added (0: a component without geometry)
    std::string error;      // why it was not attached
};

struct Model {
    std::string component;       // its name
    std::string component_file;  // virtual path
    std::string macro;           // the macro it was reached through, empty when named directly
    std::string geometry;        // <source geometry>, normalized
    std::vector<ModelPart> parts;
    std::vector<Mesh> meshes;    // parallel to parts; empty Mesh for a part with an error
    std::map<std::string, std::vector<ModelMove>> slot_moves;  // what hangs at these connections goes with a moving part (ModelOptions::moves)
    std::vector<ModelAttachment> attachments;  // in the order their parts were added
    std::string loadout;         // the loadout used, e.g. "default (macro)"; empty when none
};

// the component `name`, or the component of the macro `name` (tried first as a macro, then as a component), with every
// part loaded. Throws Error when neither index knows the name, the component file cannot be read, or a loadout asked
// for by id does not exist; per-part problems go into ModelPart::error, attachments' into ModelAttachment::error.
Model load_model(const GameFs& fs, const AssetIndex& index, std::string_view name, const ModelOptions& opt = {});

// --- equipment slots (docs/formats/xmf.md, "Equipment slots") ---

// whether a slot takes a piece of equipment, by the tags of the two <connection>s: everything the equipment's asks for
// (less "component"), the slot offers: "engine small standard" fits "engine small platformcollision standard"
bool equipment_fits(std::string_view slot_tags, std::string_view equipment_tags);

struct EquipmentSlot {
    std::string name;   // the ship component's connection: "con_turret_l_01"
    std::string kind;   // "engine", "weapon", "turret", "shield"
    std::string size;   // "small", "medium", "large", "extralarge", "extrasmall"; empty when no tag says
    std::string group;  // <connection group>, trimmed; often empty
    std::string tags;   // as written
    std::string macro;  // what the game's data puts there (ModelOptions::loadout's rule); empty when nothing
};

struct EquipmentSlots {
    std::string macro;    // the ship's
    std::string loadout;  // as Model::loadout; empty: the game equips this ship at run time
    std::vector<EquipmentSlot> slots;  // in file order
};

// the slots of a ship (any macro); throws Error for an unknown one
EquipmentSlots equipment_slots(const GameFs& fs, const AssetIndex& index, std::string_view macro, const std::string& loadout = {},
                               std::optional<std::vector<ModelPlace>> places = {});

// How far a weapon's parts turn, by the <restrictions> of its component's connections: degrees from ahead, up and to the
// right positive. A range that is not there is all around
struct TurningRange {
    bool turns = false, tilts = false;                 // has a part that goes sideways, up and down
    std::optional<std::array<float, 2>> yaw, tilt;     // from, to
    std::array<float, 3> at{0, 0, 0};                  // about where, in the component
};
TurningRange turning_range(const pugi::xml_node& component, const std::map<std::string, Transform>& ready = {});

// How the parts of a turret stand when it may fire, by their names in lower case: the first keys of "turret_active" in the
// .ani beside its geometry. Empty for everything else
std::map<std::string, Transform> ready_places(const GameFs& fs, const pugi::xml_node& component);

// Where a person's eyes are inside a component, for a look around: on the pilot's seat of a small ship, before the console
// of a bridge (of a big ship: of the bridge it carries), in a room where somebody stands; the first two look ahead (+z)
std::optional<std::array<float, 3>> inside_view(const GameFs& fs, const pugi::xml_node& component);

// what the <offset> of a connection, a part or a pivot says; the identity without one
Transform read_offset(const pugi::xml_node& holder);

struct Equipment {
    std::string macro;
    std::string cls;   // "engine", "turret", "missileturret", "shieldgenerator" ...
    std::string name;  // <identification name> as written: "{20107,1204}"
    std::string ware;  // the ware that sells it; empty for story variants, drone and missile engines
    std::string tags;  // of its connection tagged "component"
    TurningRange range;
};

// every engine, weapon, turret and shield macro with a model: those under assets/props and those a ware sells. Reads
// some 1000 files (about a second): keep the result.
std::vector<Equipment> load_equipment(const GameFs& fs, const AssetIndex& index);

// the materials the game draws as light or distortion over the scene (material library blend modes ADDITIVE, SCREEN,
// DISTORTION): "collection.material", lower-cased. Exhaust plumes, light cones and holograms wear nothing else.
std::set<std::string> effect_materials(const GameFs& fs);
bool is_effect(const MeshGroup& group, const std::set<std::string>& effect_materials);
bool is_effect(const Mesh& mesh, const std::set<std::string>& effect_materials);  // every group is

// adds every loaded part of `m` to `out` at its world placement; an attached part is named "<slot>.<part>"
void add_model(ObjWriter& out, const Model& m);

}  // namespace x4
