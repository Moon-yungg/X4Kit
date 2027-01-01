#pragma once
// Skies: what is seen around a cluster (planets, moons, rings, nebulae, stars, suns). One component of class "celestialbody"
// per cluster, whose macro names it at the connection "content". A mod changes one of the game where it is, by a patch, or makes its
// own as a copy. Meshes of its own a sky has as soon as a part gets another size, look or company. docs/SKIES.md
#include <array>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "x4/edited.h"
#include "x4/gltf.h"
#include "x4/mesh.h"

namespace x4 {

class MaterialLibrary;

inline constexpr std::string_view kOwnSky = "sky_own_";  // how the components of X4Kit's own begin
inline constexpr std::string_view kChangedSky = "sky_own__";  // and the folder and materials of one of the game that is changed (no id begins with _)

struct SkySummary {
    std::string id;        // the component
    std::string title;     // of an own one
    std::string like;      // of an own one: the cluster (macro) whose planets' names and people go with it
    bool own = false;      // made in the open project, as a copy
    bool changed = false;  // the game's (or another mod's), and the open project patches it
    std::vector<std::string> of;        // macros whose sky it is without the project: they name it
    std::vector<std::string> clusters;  // macros that show it, in the galaxy's order
};
// those the clusters of the galaxy show, and the project's own
std::vector<SkySummary> list_skies(const EntityStore& store);

enum class SkyKind { Background, Stars, Nebula, Planet, Moon, Atmosphere, Ring, Sun, Object, Hidden };
const char* to_string(SkyKind k);  // "background" ...

// how a part looks, as far as its material's shader can: what is empty it cannot
struct SkyLook {
    std::optional<float> hue, saturation, brightness;  // degrees; factors, 1: as the pictures are
    std::optional<std::array<int, 3>> color;           // of light, or of an atmosphere
    bool operator==(const SkyLook&) const = default;
};

struct SkyPart {
    std::string id;       // its connection
    std::string name;     // the part: its meshes are called so
    std::string parent;   // the connection it hangs on; empty: none
    std::string group;    // the id of the first of those that belong together: a planet with its atmosphere, clouds and rings
    SkyKind kind = SkyKind::Object;
    std::vector<std::string> materials;
    Transform place;      // of the connection in the sky
    std::array<float, 3> middle{};  // of what is drawn
    float radius = 0;     // half its longest side, metres
    bool moves = false;   // turns or flies by an animation of its own
    bool picture = false; // whether it can get another picture
    SkyLook look;
};

struct SkyLight {
    std::string name;
    bool sun = false;     // else the light from everywhere
    std::array<int, 3> color{255, 255, 255};
    float intensity = 1;
    std::array<float, 3> at{};
    std::string lens;     // how the sun's disc is drawn (libraries/effects.xml): "sun_c_01"
    bool operator==(const SkyLight&) const = default;
};

struct Sky : SkySummary {
    std::string file, geometry;  // virtual paths
    std::vector<SkyPart> parts;
    std::vector<SkyLight> lights;
    std::size_t stars = 0;       // that are written one by one
};
Sky read_sky(const EntityStore& store, const MaterialLibrary& materials, std::string_view id);  // throws Error for none
// those stars: x, y, z in metres, and red, green, blue from 0 to 1 by their intensity
std::vector<std::array<float, 6>> sky_stars(const EntityStore& store, std::string_view id);

// what is written: documents (write_project_files), the mod's own files and those that go, at paths in the project
struct SkyFiles {
    EditedFiles documents;
    std::vector<std::pair<std::string, std::vector<std::uint8_t>>> files;
    std::set<std::string> gone;
    std::string id, title, like;
    std::string key;      // names its folder, its materials and the note
    std::string changes;  // the component's file, where it is not the project's own
    std::vector<Message> notes;
};
// `like`: a sky or a cluster; `id`: a-z, 0-9, _
SkyFiles copy_sky(const EntityStore& store, std::string_view like, std::string_view id, std::string_view title);

struct SkyPlace {
    Transform place;
    float scale = 1;  // of what it is now
};
struct SkyChanges {
    std::optional<std::string> title;
    std::map<std::string, SkyPlace> places;  // by part id. What hangs on a moved part and is not named goes with it
    std::set<std::string> removed;
    std::map<std::string, SkyLook> looks;    // only what is set changes
    std::map<std::string, std::vector<std::uint8_t>> pictures;  // PNG, JPEG ...: instead of the part's own
    std::map<std::string, SkyLight> lights;  // by name
    bool no_stars = false;                   // takes out those written one by one
};
// (both take a sky of the game too, and change it where it is)
SkyFiles edit_sky(const EntityStore& store, const MaterialLibrary& materials, std::string_view id, const SkyChanges& changes);

struct SkyAddition {
    enum class Kind {
        Parts,     // of another sky, as they are there
        Planet,    // a globe with an own picture (twice as wide as high)
        Picture,   // light on a plane: a nebula, a galaxy; black is clear
        Backdrop,  // a picture all around, in place of the background
        Model,     // an own 3D model
    } kind = Kind::Parts;
    std::string from;                 // Parts
    std::vector<std::string> parts;
    std::string name;                 // the others: what it is called
    std::optional<Transform> place;   // Picture: its front looks along -z; none: turned to the middle of the sky
    float radius = 0;                 // metres
    std::vector<std::uint8_t> picture, glow, relief;  // Planet: also what shines by itself, and a normal map
    std::optional<std::array<int, 3>> atmosphere;     // Planet: its colour; none: without
    std::shared_ptr<const GltfFile> model;
};
SkyFiles add_to_sky(const EntityStore& store, const MaterialLibrary& materials, std::string_view id, const SkyAddition& what);

// an own one goes, unless a cluster shows it (MessageError); one of the game is again as it was
SkyFiles remove_sky(const EntityStore& store, std::string_view id);
void write_sky(const GameFs& base, const std::filesystem::path& project, const SkyFiles& files);

// What writing would do, as text, a file at a time; files: null shows only what the mod already has of this sky. Needs a project
struct SkyWrite {
    std::string path;                // where it stands in the mod
    std::string shown;               // the file as the game sees it; empty: not there yet
    std::vector<std::string> mine;   // what the mod changes now
    std::string added, diff;         // new operations of the patch (or a new file whole); what changes in a file of the mod's own
    std::vector<std::string> taken;
    std::vector<std::string> binary; // instead of all that: meshes and pictures, "name (size)"
};
std::vector<SkyWrite> preview_sky(const EntityStore& store, std::string_view id, const SkyFiles* files);

// the project's own by their notes (.x4kit/skies/<id>.json): id, title, like
std::vector<SkySummary> own_skies(const std::filesystem::path& project);
// what the project's changes are of a sky goes under one row (kind "sky")
std::vector<ProjectChange> with_sky_changes(const EntityStore& store, const std::filesystem::path& project, const std::string& mod, std::vector<ProjectChange> changes, int lang);

}  // namespace x4
