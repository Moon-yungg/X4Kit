#pragma once
// Own ships: a model of another program becomes the hull of a ship of the game. A ship of the game lends everything
// else (component structure, cockpit, docks, physics, engine, weapon and shield connections, cargo); the model replaces
// its hull, with levels of detail, collision shapes and textures made for it. docs/SHIPS.md
#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "x4/entity.h"
#include "x4/gltf.h"
#include "x4/mesh.h"
#include "x4/message.h"
#include "x4/texture.h"

namespace x4 {

class GameFs;
class AssetIndex;
class EntityStore;

// what a connection of a ship is for, as the import shows and moves it
enum class ShipPointKind { Engine, Weapon, Turret, Shield, Dock, Cockpit, Camera, Exhaust, Storage, Other };
const char* to_string(ShipPointKind k);  // "engine", "weapon" ...

struct ShipPoint {
    std::string name;        // the connection: "con_engine_01"; an exhaust: "trail:<n>" (a trail emitter of the component)
    std::string tags;        // as written
    ShipPointKind kind = ShipPointKind::Other;
    std::string group;       // <connection group>
    Transform place;         // in the component, game space (left-handed, y up, z forward, metres)
    bool mirrored = false;   // has a partner on the other side (tags symmetry_left/right, or the same place mirrored in x)
    std::string partner;     // that partner's name
};

// a ship of the game as a template: its hull in the component and its points
struct ShipTemplate {
    std::string ware, macro, component, component_file, cls;  // cls: "ship_s"
    std::string size;  // "s", "m", "l", "xl"
    Mesh hull;         // the visible own parts, LOD 0, placed: what the new hull replaces
    Bounds bounds;     // of `hull`
    std::vector<ShipPoint> points;
};
// throws Error for a ware or macro that is no ship with a model
ShipTemplate read_ship_template(const GameFs& fs, const AssetIndex& index, std::string_view ware_or_macro);

// the ship wares a template can be chosen from (those with a macro and a component), by size, then id
struct ShipChoice {
    std::string ware, macro, size, name;  // name: as written ({page,id})
};
std::vector<ShipChoice> ship_templates(const GameFs& fs, const AssetIndex& index);

enum class Axis { PlusX, MinusX, PlusY, MinusY, PlusZ, MinusZ };
Axis parse_axis(std::string_view s);  // "+z", "-y", "x" ...; throws Error
const char* to_string(Axis a);

struct ShipImportOptions {
    std::string id;     // a-z, 0-9, _: the ware becomes ship_own_<size>_<id>
    std::string like;   // the template: a ship ware or macro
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
};

// the model in the game's space and place, with its points: what the editor previews and the import writes
struct ShipFit {
    Mesh hull;                       // game space, groups by the model's materials
    std::vector<int> group_material; // per hull group: index into the model's materials, -1 none
    Bounds bounds;
    float scale = 1;                 // from the file's units to metres in the game
    std::array<float, 3> move{};     // then moved by this, metres
    std::vector<ShipPoint> points;   // placed on the new hull
    std::vector<Message> checks;     // in plain words: what may go wrong in the game
    std::vector<Message> notes;      // what reading the model left out
    std::size_t triangles = 0;
};
// fits a model read by read_scene to a template; throws MessageError for a model without triangles
ShipFit fit_ship(const GltfFile& model, const ShipTemplate& like, const ShipImportOptions& options);

// where a point the model places itself (an empty node named like the connection, at `model` in the file's own space)
// lies on the ship fitted with `fit`'s scale and the options' axes and place
Transform ship_point_from_model(std::array<float, 3> model, const ShipFit& fit, const ShipImportOptions& options);

// what an import writes: documents (write_project_files) and the files of the mod's own (meshes, shapes, textures)
struct ShipFiles {
    EditedFiles documents;
    std::vector<std::pair<std::string, std::vector<std::uint8_t>>> files;  // project paths
    std::string ware, macro, component;
    std::vector<Message> notes;
};

// the import's notes in the project (.x4kit/ships/<id>.json): what to read again and how
struct ProjectShip {
    std::string id, ware, like, source;
    std::uint64_t source_size = 0;
    std::int64_t source_time = 0;
    ShipImportOptions options;
    std::size_t triangles = 0;
};
std::vector<ProjectShip> project_ships(const std::filesystem::path& project);

// everything an import of `options.id` into project `mod` needs, without writing; `progress(done, all)`.
// A ship of that id the project made before is replaced. `store`: the game with the project (its ware may exist)
ShipFiles import_ship(const EntityStore& store, const GameFs& fs, const std::string& mod, const GltfFile& model,
                      const ShipTemplate& like, const ShipImportOptions& options,
                      const std::function<void(std::size_t, std::size_t)>& progress = {});
// writes it; returns the project paths written
std::vector<std::string> write_ship(const GameFs& base, const std::filesystem::path& project, const ShipFiles& files, const ProjectShip& notes);
// takes an imported ship out again, files, patches, texts and notes
void remove_ship(const EntityStore& store, const GameFs& base, const std::filesystem::path& project, const std::string& id);
// "My mod": an imported ship's files and library entries under the ship's own row (x4/summary.h)
std::vector<ProjectChange> with_ship_changes(const std::filesystem::path& project, const std::string& mod, std::vector<ProjectChange> changes);
// the ware id an import of `id` on `like` gets
std::string ship_ware_id(std::string_view size, std::string_view id);

// a ship of the game as a model for other programs: the hull's parts with their base colour pictures, and an empty node
// for each point (named like its connection), so that a modeller sees where things go and an import places them exactly
GltfFile export_ship(const GameFs& fs, const AssetIndex& index, std::string_view ware_or_macro);

// a picture for the menus (libraries/icons.xml) from an RGBA image: the uncompressed 32-bit DDS in a .gz the game's own
// ship icons are
std::vector<std::uint8_t> ship_icon_file(const Image& picture);

}  // namespace x4
