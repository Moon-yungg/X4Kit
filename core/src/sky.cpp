// Skies (x4/sky.h, docs/SKIES.md)
#include "x4/sky.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <numbers>

#include <nlohmann/json.hpp>

#include "own_meshes.h"
#include "project_text.h"
#include "shell.h"
#include "sky_places.h"
#include "x4/ani.h"
#include "x4/collision.h"
#include "x4/entity.h"
#include "x4/error.h"
#include "x4/files.h"
#include "x4/gamefs.h"
#include "x4/icons.h"
#include "x4/image.h"
#include "x4/index.h"
#include "x4/map_edit.h"
#include "x4/material.h"
#include "x4/model.h"
#include "x4/ship.h"
#include "x4/xmf.h"
#include "x4/xml_diff.h"

namespace x4 {
namespace {

using json = nlohmann::json;
using V3 = std::array<float, 3>;
constexpr const char* kComponents = "index/components.xml";
constexpr const char* kMaterials = "libraries/material_library.xml";
constexpr const char* kGalaxyFile = "maps/xu_ep2_universe/galaxy.xml";
constexpr const char* kFolder = "assets/environments/cluster/";  // where the game has its own
constexpr const char* kMine = "x4kit_";                          // how the connections of added parts begin
constexpr float kFar = 1e10f;                                    // metres; the game's largest parts reach 9e8

std::string lower(std::string_view s) {
    std::string out(s);
    for (auto& c : out)
        if (c >= 'A' && c <= 'Z') c += 32;
    return out;
}
bool same(std::string_view a, std::string_view b) { return a.size() == b.size() && lower(a) == lower(b); }
bool has(std::string_view s, std::string_view part) { return s.find(part) != s.npos; }
V3 sub(V3 a, V3 b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
V3 mul(V3 a, float s) { return {a[0] * s, a[1] * s, a[2] * s}; }
float length(V3 a) { return std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); }

V3 numbers(const pugi::xml_node& n) { return {n.attribute("x").as_float(), n.attribute("y").as_float(), n.attribute("z").as_float()}; }
void set_attribute(pugi::xml_node n, const char* name, const std::string& value) {
    auto a = n.attribute(name);
    (a ? a : n.append_attribute(name)).set_value(value.c_str());
}
std::string number(float v) { return std::format("{}", v); }

// `game`: the same element without the project, or none; `missing`: what no attribute means. A number that stays or goes back to the
// game's is written as the game does ("-313192512.0"), else the patch would say what changes nothing
void put_number(pugi::xml_node n, const char* name, float v, const pugi::xml_node& game, float missing) {
    const auto was = game.attribute(name), now = n.attribute(name);
    if (was && was.as_float() == v) set_attribute(n, name, was.value());
    else if (game && !was && v == missing) n.remove_attribute(name);
    else if (now.as_float(missing) != v) set_attribute(n, name, number(v));
}
float reach(const Transform& t) { return std::max({std::abs(t.pos[0]), std::abs(t.pos[1]), std::abs(t.pos[2])}); }
// (a place comes back out of the page's sums: the last digits of a float are no move. `slack`: what the sums themselves lose)
bool same_place(const Transform& a, const Transform& b, float slack) {
    float off = 0, along = 0;
    for (std::size_t i = 0; i < 3; ++i) off = std::max(off, std::abs(a.pos[i] - b.pos[i]));
    for (std::size_t i = 0; i < 4; ++i) along += a.rot[i] * b.rot[i];
    float turn = 0;  // (a rotation and its opposite are one)
    for (std::size_t i = 0; i < 4; ++i) turn = std::max(turn, std::abs(a.rot[i] - (along < 0 ? -b.rot[i] : b.rot[i])));
    return off <= reach(a) * 2.5e-7f + slack && turn <= 1e-6f;
}
void move_connection(pugi::xml_node c, const Transform& place, const pugi::xml_node& game, float slack) {
    if (game && same_place(read_offset(game), place, slack)) {
        c.remove_child("offset");
        if (const auto was = game.child("offset")) {
            pugi::xml_node behind;  // (where the game has it)
            for (auto n = was.next_sibling(); n && !behind; n = n.next_sibling())
                if (n.type() == pugi::node_element) behind = c.child(n.name());
            if (behind) c.insert_copy_before(was, behind);
            else c.append_copy(was);
        }
    } else if (!same_place(read_offset(c), place, slack)) {
        place_connection(c, place);
    }
}

pugi::xml_node connection_of(const pugi::xml_node& component, std::string_view id) {
    for (auto c : component.child("connections").children("connection"))
        if (same(c.attribute("name").value(), id)) return c;
    return {};
}
pugi::xml_node part_of(const pugi::xml_node& connection) { return connection.child("parts").child("part"); }

std::filesystem::path notes_folder(const std::filesystem::path& project) { return project / ".x4kit" / "skies"; }
std::string data_folder(const std::string& id) { return kFolder + id + "_data"; }
std::string texture_folder(const std::string& id) { return "assets/textures/" + id; }

// ---- reading ----

struct Found {
    std::string path;
    std::shared_ptr<const pugi::xml_document> doc;
    pugi::xml_node component;
    std::string geometry;
};
Found find_sky(const EntityStore& store, std::string_view id) {
    const auto at = store.index().components.resolve(id);
    if (!at || !at->exists) throw Error("no sky " + std::string(id));
    Found f;
    f.path = at->path;
    f.doc = std::shared_ptr<const pugi::xml_document>(read_index_file(store.game(), f.path));
    f.component = find_component(*f.doc, id);
    if (std::string_view(f.component.attribute("class").value()) != "celestialbody") throw Error(std::string(id) + " is no sky");
    f.geometry = normalize_path(f.component.child("source").attribute("geometry").value());
    return f;
}

SkyKind kind_of(const pugi::xml_node& connection, const pugi::xml_node& part, const Material* m) {
    const std::string id = lower(connection.attribute("name").value()), name = lower(part.attribute("name").value());
    for (auto [mine, kind] : {std::pair("x4kit_planet", SkyKind::Planet), {"x4kit_atmosphere", SkyKind::Atmosphere}, {"x4kit_picture", SkyKind::Nebula},
                              {"x4kit_backdrop", SkyKind::Background}, {"x4kit_model", SkyKind::Object}})
        if (id.starts_with(mine)) return kind;
    if (!m || tags_of_connection(connection).contains("geometryinvisible")) return SkyKind::Hidden;
    const auto &s = m->shader, &mat = m->name;
    if (has(s, "atmosphere")) return SkyKind::Atmosphere;
    if (has(s, "planet_moon")) return SkyKind::Moon;
    if (has(s, "planet_sun") || has(s, "sun_surface") || has(mat, "corona") || has(mat, "korona")) return SkyKind::Sun;
    if (has(s, "p1_planet")) return SkyKind::Planet;
    if (has(name, "ring") || has(mat, "ring")) return SkyKind::Ring;
    if (has(name, "nebula") || has(s, "aurora")) return SkyKind::Nebula;
    if (has(s, "starfield") || has(s, "p1_stars")) return SkyKind::Stars;
    if (has(mat, "env_bg") || name == "part_bg") return SkyKind::Background;
    if (has(s, "distortion")) return SkyKind::Object;
    if (has(s, "unlit")) return SkyKind::Nebula;
    if (has(name, "planet") || has(name, "moon")) return has(name, "moon") ? SkyKind::Moon : SkyKind::Planet;
    return SkyKind::Object;
}

// "p1_stars" lists the shifts and color_emissive but its code (background.f) never uses them: such a part shines as its picture does.
// To colour one it gets "p1_complex_unlit", which reads the same pictures and corner colours
bool stars_shader(const std::string& shader) { return has(shader, "p1_stars"); }
// air takes its colour only while red is below 1 (planet_atmosphere_scattering.f); at full red it falls back to its own white and blue
std::array<int, 3> air_color(std::array<int, 3> c) { return {std::min(c[0], 254), c[1], c[2]}; }

// what the shaders can (shadergl/ogl/<shader>.xml)
bool shifts(const std::string& shader) { return has(shader, "p1_complex_unlit") || has(shader, "p1_stars") || has(shader, "p1_aurora") || (has(shader, "p1_planet_") && !has(shader, "atmosphere")); }
const char* color_property(const std::string& shader) {
    return has(shader, "atmosphere") ? "color_atmo" : has(shader, "unlit") || has(shader, "star") || has(shader, "aurora") ? "color_emissive" : nullptr;
}
bool on_surface(SkyKind k) { return k == SkyKind::Planet || k == SkyKind::Moon || k == SkyKind::Sun; }

SkyLook look_of(const Material& m) {
    SkyLook l;
    if (stars_shader(m.shader)) {
        l.hue = 0.0f, l.saturation = 1.0f, l.brightness = 1.0f, l.color = std::array<int, 3>{255, 255, 255};
        return l;
    }
    if (shifts(m.shader)) l.hue = m.value("base_hue_shift", 0), l.saturation = m.value("base_saturation_shift", 1), l.brightness = m.value("base_brightness_shift", 1);
    if (const char* p = color_property(m.shader)) {
        const auto it = m.colors.find(p);
        std::array<int, 3> c{255, 255, 255};
        if (it != m.colors.end())
            for (std::size_t i = 0; i < 3; ++i) c[i] = static_cast<int>(std::lround(std::clamp(it->second[i], 0.0f, 1.0f) * 255));
        l.color = c;
    }
    return l;
}

std::vector<SkyPart> parts_of(const GameFs& fs, const MaterialLibrary& materials, const Found& sky) {
    std::vector<SkyPart> out;
    std::set<std::string> turning;
    if (const auto ani = sky.geometry + ".ani"; fs.find(ani)) try {
            for (auto& t : read_ani(read_whole(fs, ani)))
                if (std::any_of(t.keys.begin(), t.keys.end(), [](auto& k) { return k.size() > 1; })) turning.insert(lower(t.part));
        } catch (const Error&) {  // (a damaged one: nothing moves)
        }
    std::map<std::string, std::string> holder;  // part -> connection
    for (auto c : sky.component.child("connections").children("connection"))
        for (auto p : c.child("parts").children("part")) holder[lower(p.attribute("name").value())] = c.attribute("name").value();
    std::vector<bool> flat;
    for (auto c : sky.component.child("connections").children("connection")) {
        const auto node = part_of(c);
        if (!node) continue;
        SkyPart p;
        p.id = c.attribute("name").value(), p.name = node.attribute("name").value();
        if (const auto it = holder.find(lower(c.attribute("parent").value())); it != holder.end()) p.parent = it->second;
        for (auto m : node.select_nodes("lods/lod[1]/materials/material")) p.materials.push_back(m.node().attribute("ref").value());
        const auto* m = p.materials.empty() ? nullptr : materials.find(p.materials[0]);
        p.kind = kind_of(c, node, m);
        p.place = place_of_connection(sky.component, c);
        const auto size = numbers(node.child("size").child("max"));
        const auto inner = p.place * read_offset(node);
        p.middle = inner.apply(numbers(node.child("size").child("center")));
        p.radius = *std::max_element(size.begin(), size.end());
        flat.push_back(*std::min_element(size.begin(), size.end()) < p.radius * 0.03f);
        p.moves = turning.contains(lower(p.name)) || node.child("uv_animations") || c.child("uv_animations");
        if (m && p.kind != SkyKind::Hidden) p.look = look_of(*m), p.picture = m->maps.contains("diffuse_map") && p.kind != SkyKind::Atmosphere && !has(m->shader, "starfield");
        out.push_back(std::move(p));
    }
    // a globe with what lies round it, and what hangs on it
    std::vector<std::size_t> bodies;
    for (std::size_t i = 0; i < out.size(); ++i)
        if (on_surface(out[i].kind) && out[i].radius > 0) bodies.push_back(i);
    std::stable_sort(bodies.begin(), bodies.end(), [&](auto a, auto b) { return out[a].radius > out[b].radius; });
    for (std::size_t i = 0; i < out.size(); ++i) {
        auto& p = out[i];
        p.group = p.id;
        if (p.kind == SkyKind::Background || p.kind == SkyKind::Stars) continue;
        float best = 1;
        for (auto b : bodies) {
            const auto& body = out[b];
            if (b == i || p.radius > 9 * body.radius || (on_surface(p.kind) && (p.radius > body.radius || (p.radius == body.radius && b > i)))) continue;
            const float near = length(sub(p.middle, body.middle)) / (0.35f * std::max(body.radius, on_surface(p.kind) ? 0 : p.radius * 0.5f));
            if (near >= best) continue;
            best = near, p.group = body.group.empty() ? body.id : body.group;
            if (flat[i] && !on_surface(p.kind)) p.kind = SkyKind::Ring;
        }
    }
    for (auto& p : out)  // (a group's first may belong to another one)
        for (int guard = 0; guard < 8; ++guard) {
            const auto it = std::find_if(out.begin(), out.end(), [&](auto& q) { return q.id == p.group; });
            if (it == out.end() || it->group == p.group) break;
            p.group = it->group;
        }
    for (auto& p : out) {
        const SkyPart* top = &p;
        for (int guard = 0; guard < 32 && !top->parent.empty(); ++guard) {
            const auto it = std::find_if(out.begin(), out.end(), [&](auto& q) { return q.id == top->parent; });
            if (it == out.end()) break;
            top = &*it;
        }
        if (top != &p && p.group == p.id) p.group = top->group;
    }
    return out;
}

std::vector<SkyLight> lights_of(const pugi::xml_node& component, std::size_t* stars) {
    std::vector<SkyLight> out;
    for (auto layer : component.child("layers").children("layer"))
        for (auto n : layer.child("lights").children()) {
            const std::string_view tag = n.name();
            if (tag == "star" && stars) ++*stars;
            if (tag != "omni" && tag != "ambient") continue;
            SkyLight l;
            l.name = n.attribute("name").value(), l.sun = tag == "omni";
            l.color = {n.attribute("r").as_int(255), n.attribute("g").as_int(255), n.attribute("b").as_int(255)};
            l.intensity = n.attribute("intensity").as_float(1);
            l.at = numbers(n.child("offset").child("position"));
            l.lens = n.attribute("lenseffect").value();
            out.push_back(std::move(l));
        }
    return out;
}

// ---- meshes ----

void scale_xmf(XmfFile& f, float by) {
    for (auto& b : f.buffers) {
        if (b.is_index()) continue;
        for (auto& e : b.layout()) {
            if (e.usage != kPosition) continue;
            if (e.type != kFloat3) throw Error("a mesh whose places are not three plain numbers cannot be resized");
            for (std::size_t i = 0; i < b.item_count; ++i)
                for (std::size_t k = 0; k < 3; ++k) {
                    float v;
                    auto* at = b.data.data() + i * b.item_size + e.offset + k * 4;
                    std::memcpy(&v, at, 4);
                    v *= by;
                    std::memcpy(at, &v, 4);
                }
        }
    }
    for (std::size_t k = 0; k < 3; ++k) f.bbox_center[k] *= by, f.bbox_size[k] *= by;
}

// (front faces clockwise, as the game draws them: the other way round only the far side would show)
Mesh globe(float radius, bool inside, std::uint32_t round, std::uint32_t rings) {
    Mesh m;
    for (std::uint32_t j = 0; j <= rings; ++j)
        for (std::uint32_t i = 0; i <= round; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(round), v = static_cast<float>(j) / static_cast<float>(rings);
            const float a = (u - 0.5f) * 2 * std::numbers::pi_v<float>, t = v * std::numbers::pi_v<float>;
            // east is to the right, seen from where one looks at it: from outside, or from the middle
            const V3 d = {std::sin(t) * std::sin(a), std::cos(t), (inside ? 1.0f : -1.0f) * std::sin(t) * std::cos(a)};
            const V3 p = mul(d, radius), n = mul(d, inside ? -1.0f : 1.0f);
            m.positions.insert(m.positions.end(), p.begin(), p.end());
            m.normals.insert(m.normals.end(), n.begin(), n.end());
            m.uvs.insert(m.uvs.end(), {u, v});
        }
    for (std::uint32_t j = 0; j < rings; ++j)
        for (std::uint32_t i = 0; i < round; ++i) {
            const std::uint32_t a = j * (round + 1) + i, b = a + 1, c = a + round + 1, d = c + 1;
            if (j > 0) m.indices.insert(m.indices.end(), {a, d, b});
            if (j + 1 < rings) m.indices.insert(m.indices.end(), {a, c, d});
        }
    m.groups = {{"", 0, static_cast<std::uint32_t>(m.indices.size())}};
    return m;
}

Mesh plane(float width, float height) {  // seen from -z
    Mesh m;
    m.positions = {-width, height, 0, width, height, 0, width, -height, 0, -width, -height, 0};
    m.normals = {0, 0, -1, 0, 0, -1, 0, 0, -1, 0, 0, -1};
    m.uvs = {0, 0, 1, 0, 1, 1, 0, 1};
    m.indices = {0, 2, 1, 0, 3, 2};
    m.groups = {{"", 0, 6}};
    return m;
}

// ---- writing ----

std::string simple_name(std::string_view s, std::size_t longest = 72) {
    std::string out;
    for (char c : s) out += (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ? c : c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : '_';
    while (out.starts_with("_")) out.erase(0, 1);
    return out.empty() ? "part" : out.substr(0, longest);
}

// one edit of a sky
class Work {
public:
    Work(const EntityStore& store, std::string id) : store_(store), fs_(store.game()), documents_([&store](const std::string& p, bool with) { return store.document(p, with); }) {
        if (store.project().empty()) throw MessageError({L("Open or create a mod first."), {}});
        root_ = "extensions/" + normalize_path(store.project_dir()) + "/";
        out.id = out.key = std::move(id);
    }

    SkyFiles out;
    pugi::xml_node component;
    bool foreign = false;  // not made here: a patch where it is

    std::string path() const { return root_ + kFolder + out.id + ".xml"; }
    std::string geometry() const { return root_ + data_folder(out.key); }
    const std::string& before() const { return before_; }  // where its meshes are as this edit begins

    void open() {
        const auto found = find_sky(store_, out.id);
        before_ = found.geometry;
        if (const auto ani = before_ + ".ani"; fs_.find(ani)) tracks_ = read_ani(read_whole(fs_, ani));
        if (!out.id.starts_with(kOwnSky) || found.path != normalize_path(path())) {
            foreign = true;
            component = find_component(editable_document(out.documents, documents_, found.path), out.id);
            out.id = component.attribute("name").value();
            out.key = std::string(kChangedSky) + simple_name(out.id);
            if (!found.path.starts_with(root_)) out.changes = found.path;
            return;
        }
        for (auto& s : own_skies(store_.project_folder()))
            if (s.id == out.id) out.title = s.title, out.like = s.like;
        if (out.title.empty()) out.title = out.id.substr(kOwnSky.size());
        take(found);
    }
    // One of the game reads its meshes from the game's folder until the first one of its own is needed: then all come along, since a
    // component has one folder
    void own_geometry() {
        if (!foreign || before_ == geometry()) return;
        std::set<std::string> done;
        for (auto p : component.select_nodes("connections/connection/parts/part"))
            if (const std::string name = p.node().attribute("name").value(); !p.node().attribute("ref") && done.insert(lower(name)).second) put_meshes(before_, name, name);
        if (!component.child("source")) component.prepend_child("source");
        set_attribute(component.child("source"), "geometry", backslashes(geometry()));
        own_now_ = true;
    }
    void take(const Found& from) {
        auto doc = std::make_unique<pugi::xml_document>();
        component = doc->append_child("components").append_copy(from.component);
        out.documents[path()] = std::move(doc);
    }

    // files of a part whose name begins with `<geometry>/<part>-`
    std::vector<std::string> files_of(const std::string& geometry, const std::string& part) const {
        std::vector<std::string> found;
        const std::string begin = geometry + "/" + lower(part) + "-";
        for (auto it = fs_.files().lower_bound(begin); it != fs_.files().end() && it->first.starts_with(begin); ++it) found.push_back(it->first);
        return found;
    }

    // the part's meshes under the sky's own name for it; `worn`: other materials, old -> new
    void put_meshes(const std::string& geometry, const std::string& from, const std::string& to, float scale = 1, const std::map<std::string, std::string>& worn = {}) {
        Mesh solid;
        for (auto& path : files_of(geometry, from)) {
            const std::string end = path.substr(geometry.size() + 1 + from.size()), at = data_folder(out.key) + "/" + lower(to) + end;
            auto bytes = pending(path);
            if (path.ends_with(".xmf") && (scale != 1 || !worn.empty())) {
                auto f = read_xmf(bytes);
                if (scale != 1) scale_xmf(f, scale);
                for (auto& m : f.materials)
                    if (const auto it = worn.find(lower(m.name)); it != worn.end()) m.name = it->second;
                bytes = write_xmf(f);
                if (end == "-collision.xmf") solid = xmf_mesh(f);
            }
            if (path.ends_with(".jcs") && scale != 1) continue;  // (made anew below)
            put(at, std::move(bytes));
        }
        if (scale != 1) put_shapes(to, solid);
    }
    // nobody comes near what is a million kilometres away: a shape Jolt does not take is left out, as other mods leave all of them out
    void put_shapes(const std::string& part, const Mesh& solid) {
        const std::string stem = data_folder(out.key) + "/" + lower(part);
        const int version = std::atoi(fs_.game_version().c_str());
        for (auto* end : {"-hull.jcs", "-mesh.jcs"}) out.gone.insert(stem + end);
        if (solid.indices.empty()) return;
        try {
            const auto mesh = jcs_for(write_mesh_jcs(solid.positions, solid.indices), version);
            std::vector<std::uint8_t> hull;
            try {
                hull = write_hull_jcs(convex_pieces(solid.positions, solid.indices, 1));
            } catch (const Error&) {
                Bounds box = bounds(solid);
                const float thick = 0.01f * std::max({box.max[0] - box.min[0], box.max[1] - box.min[1], box.max[2] - box.min[2]});
                for (std::size_t k = 0; k < 3; ++k)
                    if (box.max[k] - box.min[k] < thick) box.min[k] -= thick / 2, box.max[k] += thick / 2;
                hull = write_hull_jcs({box_mesh(box).positions});
            }
            put(stem + "-hull.jcs", jcs_for(hull, version));
            put(stem + "-mesh.jcs", mesh);
        } catch (const Error&) {
        }
    }
    void put_mesh(const std::string& part, const Mesh& mesh, const std::vector<std::string>& materials) {
        const std::string stem = data_folder(out.key) + "/" + lower(part);
        put(stem + "-lod0.xmf", hull_xmf(mesh, materials));
        const Mesh solid = welded(mesh);
        put(stem + "-collision.xmf", collision_xmf(solid));
        put_shapes(part, solid);
    }
    void drop_meshes(const std::string& part) {
        for (auto& path : files_of(geometry(), part)) out.gone.insert(path.substr(root_.size()));  // (none while they are the game's)
        const std::string begin = data_folder(out.key) + "/" + lower(part) + "-";
        std::erase_if(out.files, [&](auto& f) { return f.first.starts_with(begin); });
        std::erase_if(tracks_, [&](auto& t) { return same(t.part, part); });
    }

    std::string free_part(const std::string& wanted) const {
        std::set<std::string> taken;
        for (auto c : component.child("connections").children("connection"))
            for (auto p : c.child("parts").children("part")) taken.insert(lower(p.attribute("name").value()));
        std::string name = wanted.substr(0, 50);
        for (int n = 2; taken.contains(lower(name)); ++n) name = wanted.substr(0, 50) + "_" + std::to_string(n);
        return name;
    }
    std::string free_connection(const std::string& wanted) const {
        std::string name = wanted;
        for (int n = 2; connection_of(component, name); ++n) name = wanted + "_" + std::to_string(n);
        return name;
    }
    pugi::xml_node new_part(const std::string& connection, const std::string& part, const Transform& place, const Mesh& mesh, const std::vector<std::string>& materials) {
        auto c = component.child("connections").append_child("connection");
        c.append_attribute("name") = connection.c_str();
        c.append_attribute("tags") = "part nocollision ";
        place_connection(c, place);
        auto p = c.append_child("parts").append_child("part");
        p.append_attribute("name") = part.c_str();
        fill_part(p, bounds(mesh), materials, 1);
        put_mesh(part, mesh, materials);
        return c;
    }

    // a material of the game to be changed for this sky alone; one of its own is changed as it is
    pugi::xml_node own_material(const std::string& of, const std::string& name) {
        const auto dot = of.find('.');
        if (dot != of.npos && same(of.substr(0, dot), out.key))
            for (auto m : collection().children("material"))
                if (same(m.attribute("name").value(), of.substr(dot + 1))) return m;
        const auto from = find_material(of);
        if (!from) throw Error("no material " + of);
        const std::string free = free_material(name);  // (before the copy brings the name itself)
        auto m = collection().append_copy(from);
        set_attribute(m, "name", free);
        // the pictures of another own sky come along: that one may be deleted
        for (auto p : m.child("properties").children("property")) {
            const std::string value = normalize_path(p.attribute("value").value());
            if (std::string_view(p.attribute("type").value()) != "BitMap" || !value.starts_with(root_ + "assets/textures/" + std::string(kOwnSky)) || value.starts_with(root_ + texture_folder(out.key) + "/")) continue;
            const auto file = texture_file(fs_, value);
            if (file.empty()) continue;
            const std::string at = texture_folder(out.key) + "/" + value.substr(value.rfind('/') + 1);
            put(at + file.substr(file.rfind('.')), read_whole(fs_, file));
            set_attribute(p, "value", backslashes(root_ + at));
        }
        return m;
    }
    // (one that is there is worn by another part: done() takes out the others)
    std::string free_material(const std::string& wanted) {
        auto mine = collection();
        std::string name = wanted;
        for (int n = 2; mine.find_child_by_attribute("material", "name", name.c_str()); ++n) name = wanted + "_" + std::to_string(n);
        return name;
    }
    pugi::xml_node new_material(const std::string& name, const char* shader, const char* blend) {
        auto mine = collection();
        while (auto old = mine.find_child_by_attribute("material", "name", name.c_str())) mine.remove_child(old);
        auto m = mine.append_child("material");
        m.append_attribute("name") = name.c_str(), m.append_attribute("shader") = shader, m.append_attribute("blendmode") = blend, m.append_attribute("preview") = "none";
        m.append_child("properties");
        return m;
    }
    static pugi::xml_node property(pugi::xml_node material, const char* type, const std::string& name) {
        auto all = material.child("properties");
        for (auto p : all.children("property"))
            if (same(p.attribute("name").value(), name)) return p;
        auto p = all.append_child("property");
        p.append_attribute("type") = type, p.append_attribute("name") = name.c_str();
        return p;
    }
    static void put_value(pugi::xml_node material, const std::string& name, float v) { set_attribute(property(material, "Float", name), "value", number(v)); }
    static void put_color(pugi::xml_node material, const std::string& name, const std::array<int, 3>& c) {
        auto p = property(material, "Color", name);
        const char* channel[] = {"r", "g", "b"};
        for (std::size_t i = 0; i < 3; ++i) set_attribute(p, channel[i], std::to_string(std::clamp(c[i], 0, 255)));
        if (!p.attribute("a")) p.append_attribute("a") = "255";
        set_attribute(p, "value", std::format("(color {} {} {})", c[0], c[1], c[2]));
    }
    // "p1_complex_unlit" fades out at 120 km unless told otherwise (as "planetsv8.sun_corona_v3" does)
    void reach_far(pugi::xml_node m) {
        put_value(m, "angle_fade", 0);
        put_value(m, "camera_fade_range_near_start", 0.1f), put_value(m, "camera_fade_range_near_end", 1);
        put_value(m, "camera_fade_range_far_start", 5e9f), put_value(m, "camera_fade_range_far_end", 8e9f);
    }
    void put_picture(pugi::xml_node material, const std::string& property_name, const std::string& stem, const std::vector<std::uint8_t>& file, TextureKind kind, std::uint32_t side = 4096) {
        const auto img = decode_image(file);
        if (kind == TextureKind::Color)
            for (std::size_t i = 3; i < img.rgba.size(); i += 4)
                if (img.rgba[i] < 250) {
                    kind = TextureKind::ColorAlpha;
                    break;
                }
        set_attribute(property(material, "BitMap", property_name), "value", texture(stem, img, kind, side));
    }
    std::string texture(const std::string& stem, const Image& img, TextureKind kind, std::uint32_t side = 4096) {
        const std::string at = texture_folder(out.key) + "/" + stem;
        put(at + ".gz", gzip(write_dds(img, kind, side)));
        return backslashes(root_ + at);
    }
    pugi::xml_node collection() {
        auto root = editable_document(out.documents, documents_, kMaterials).document_element();
        if (auto c = root.find_child_by_attribute("collection", "name", out.key.c_str())) return c;
        auto c = root.append_child("collection");
        c.append_attribute("name") = out.key.c_str();
        return c;
    }
    pugi::xml_node library() { return documents_(kMaterials, true)->document_element(); }

    void adopt(std::vector<AniTrack> tracks) { std::move(tracks.begin(), tracks.end(), std::back_inserter(tracks_)); }
    void enter_index() { index_entry(editable_document(out.documents, documents_, kComponents).document_element(), out.id, path()); }
    void leave_index() { index_entry(editable_document(out.documents, documents_, kComponents).document_element(), out.id, ""); }
    void drop_materials() {
        if (documents_(kMaterials, true)->document_element().find_child_by_attribute("collection", "name", out.key.c_str())) {
            auto c = collection();
            c.parent().remove_child(c);
        }
    }

    SkyFiles done() {
        // materials and pictures no part wears any more
        std::set<std::string> worn;
        for (auto m : component.select_nodes(".//material")) worn.insert(lower(m.node().attribute("ref").value()));
        if (out.documents.contains(kMaterials) || !out.gone.empty())
            if (library().find_child_by_attribute("collection", "name", out.key.c_str()) || out.documents.contains(kMaterials)) {
                auto mine = collection();
                std::string pictures;
                for (auto m = mine.child("material"); m;) {
                    const auto next = m.next_sibling("material");
                    if (!worn.contains(lower(out.key + "." + m.attribute("name").value()))) mine.remove_child(m);
                    else
                        for (auto p : m.child("properties").children("property")) pictures += lower(p.attribute("value").value()) + "\n";
                    m = next;
                }
                if (!mine.first_child()) mine.parent().remove_child(mine);
                const std::string folder = root_ + texture_folder(out.key) + "/";
                auto unused = [&](const std::string& path) { return !has(pictures, backslashes(path.substr(0, path.rfind('.'))) + "\n"); };
                for (auto it = fs_.files().lower_bound(folder); it != fs_.files().end() && it->first.starts_with(folder); ++it)
                    if (unused(it->first)) out.gone.insert(it->first.substr(root_.size()));
                std::erase_if(out.files, [&](auto& f) { return f.first.starts_with(texture_folder(out.key) + "/") && unused(root_ + f.first); });
            }
        if (!foreign || own_now_ || before_ == geometry()) put(data_folder(out.key) + ".ani", write_ani(tracks_));
        for (auto& [path, bytes] : out.files) out.gone.erase(path);
        // (what the game tells of its own planets stays, and with it terraforming and stories: it copes with one that is not to be seen)
        if (foreign) {
            // back to what the game has: no patch is left, so no note of one
            if (!out.changes.empty() && xml_equal(out.documents.at(out.changes)->document_element(), documents_(out.changes, false)->document_element())) out.changes.clear();
            return std::move(out);
        }
        std::set<std::string> parts;
        for (auto p : component.select_nodes("connections/connection/parts/part")) parts.insert(lower(p.node().attribute("name").value()));
        for (auto& [path, doc] : planets_gone(store_, out.id, parts)) out.documents[path] = std::move(doc);
        return std::move(out);
    }

private:
    void put(const std::string& at, std::vector<std::uint8_t> bytes) {
        std::erase_if(out.files, [&](auto& f) { return f.first == at; });
        out.gone.erase(at);
        out.files.emplace_back(at, std::move(bytes));
    }
    // what this edit has already made of a file, else the game's
    std::vector<std::uint8_t> pending(const std::string& path) const {
        for (auto& [at, bytes] : out.files)
            if (root_ + at == path) return bytes;
        return read_whole(fs_, path);
    }
    pugi::xml_node find_material(const std::string& name) {
        const auto dot = name.find('.');
        if (dot == name.npos) return {};
        const std::string prefix = "libraries/material_library";
        for (auto it = fs_.files().lower_bound(prefix); it != fs_.files().end() && it->first.starts_with(prefix); ++it) {
            if (!it->first.ends_with(".xml")) continue;
            kept_.push_back(documents_(it->first, true));
            for (auto c : kept_.back()->document_element().children("collection"))
                if (same(c.attribute("name").value(), name.substr(0, dot)))
                    for (auto m : c.children("material"))
                        if (same(m.attribute("name").value(), name.substr(dot + 1))) return m;
        }
        return {};
    }

    const EntityStore& store_;
    const GameFs& fs_;
    DocumentSource documents_;
    std::string root_;
    std::string before_;
    bool own_now_ = false;
    std::vector<AniTrack> tracks_;
    std::vector<std::shared_ptr<const pugi::xml_document>> kept_;
};

std::vector<AniTrack> tracks_for(const GameFs& fs, const std::string& geometry, const std::map<std::string, std::string>& names) {
    std::vector<AniTrack> out;
    if (!fs.find(geometry + ".ani")) return out;
    for (auto& t : read_ani(read_whole(fs, geometry + ".ani"))) {
        const auto it = names.find(lower(t.part));
        if (it == names.end()) continue;
        if (!same(it->second, t.part)) {
            auto named = ani_track(it->second, t.animation, t.duration);
            t.part = named.part, t.part_raw = named.part_raw;
        }
        out.push_back(std::move(t));
    }
    return out;
}

// where a part's meshes are: its own component's folder, or that of the one it is taken from
std::pair<std::string, std::string> source_of(const EntityStore& store, const std::string& geometry, const pugi::xml_node& part) {
    const std::string ref = part.attribute("ref").value();
    const auto dot = ref.find('.');
    if (dot == ref.npos) return {geometry, part.attribute("name").value()};
    const auto at = store.index().components.resolve(ref.substr(0, dot));
    if (!at || !at->exists) throw Error("no component " + ref.substr(0, dot));
    const auto doc = read_index_file(store.game(), at->path);
    return {normalize_path(find_component(*doc, ref.substr(0, dot)).child("source").attribute("geometry").value()), ref.substr(dot + 1)};
}

// a globe's atmosphere is worked out from its size, which its material holds
bool has_radius(pugi::xml_node material) {
    for (auto p : material.child("properties").children("property"))
        if (same(p.attribute("name").value(), "fOuterRadius")) return true;
    return false;
}
void scale_radius(pugi::xml_node material, float by) {
    for (auto p : material.child("properties").children("property"))
        if (same(p.attribute("name").value(), "fOuterRadius") || same(p.attribute("name").value(), "fInnerRadius")) p.attribute("value").set_value(number(p.attribute("value").as_float() * by).c_str());
}
void scale_numbers(pugi::xml_node n, float by) {
    for (auto* axis : {"x", "y", "z"})
        if (auto a = n.attribute(axis)) a.set_value(a.as_float() * by);
}

void check_place(const Transform& t) {
    for (float v : t.pos)
        if (!std::isfinite(v) || std::abs(v) > kFar) throw MessageError({L("That is too far away: the game draws nothing beyond 10 million kilometres."), {}});
    for (float v : t.rot)
        if (!std::isfinite(v)) throw Error("a rotation that is no number");
}

// turned so that its -z looks to the middle of the sky
Transform facing_middle(V3 at) {
    const float n = length(at);
    if (n < 1) return {at, {0, 0, 0, 1}};
    const V3 d = mul(at, 1 / n);
    const float yaw = std::atan2(d[0], d[2]) / 2, tilt = -std::asin(std::clamp(d[1], -1.0f, 1.0f)) / 2;
    return {at, (Transform{{}, {0, std::sin(yaw), 0, std::cos(yaw)}} * Transform{{}, {std::sin(tilt), 0, 0, std::cos(tilt)}}).rot};
}

}  // namespace

const char* to_string(SkyKind k) {
    static const char* n[] = {"background", "stars", "nebula", "planet", "moon", "atmosphere", "ring", "sun", "object", "hidden"};
    return n[static_cast<int>(k)];
}

std::vector<SkySummary> own_skies(const std::filesystem::path& project) {
    std::vector<SkySummary> out;
    std::error_code ec;
    if (project.empty()) return out;
    for (auto& e : std::filesystem::directory_iterator(notes_folder(project), ec)) {
        if (e.path().extension() != ".json") continue;
        try {
            std::ifstream in(e.path(), std::ios::binary);
            const auto j = json::parse(in);
            SkySummary s;
            const auto stem = e.path().stem().u8string();
            s.id = std::string(stem.begin(), stem.end()), s.title = j.value("title", ""), s.like = j.value("like", ""), s.own = true;
            if (s.id.starts_with(kOwnSky) && !s.id.starts_with(kChangedSky)) out.push_back(std::move(s));
        } catch (const json::exception&) {  // (a damaged note: the sky is still in the index, under its id)
        }
    }
    std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.id < b.id; });
    return out;
}

std::vector<SkySummary> list_skies(const EntityStore& store) {
    std::vector<SkySummary> out;
    std::map<std::string, std::size_t> at;
    const auto notes = own_skies(store.project_folder());
    auto add = [&](const std::string& id) -> SkySummary& {
        const auto [it, fresh] = at.try_emplace(lower(id), out.size());
        if (fresh) {
            SkySummary s;
            s.id = id;
            out.push_back(std::move(s));
        }
        return out[it->second];
    };
    const std::string mine = "extensions/" + normalize_path(store.project_dir()) + "/";
    if (!store.project().empty())
        for (auto& e : store.index().components.entries())
            if (e.name.starts_with(kOwnSky) && e.exists && e.path.starts_with(mine)) {
                auto& s = add(e.name);
                s.own = true, s.title = e.name.substr(kOwnSky.size());
                for (auto& n : notes)
                    if (n.id == e.name) s.title = n.title, s.like = n.like;
            }
    const auto galaxy = store.document(kGalaxyFile)->document_element().find_child_by_attribute("macro", "class", "galaxy");
    for (auto c : galaxy.child("connections").children("connection")) {
        if (std::string_view(c.attribute("ref").value()) != "clusters") continue;
        const std::string cluster = c.child("macro").attribute("ref").value();
        const auto id = sky_component(store, cluster);
        if (const auto e = store.index().components.resolve(id); id.empty() || !e || !e->exists) continue;
        add(id).clusters.push_back(cluster);
    }
    // (also one that the project's clusters gave up: it can be chosen again)
    const auto game = store.document(kGalaxyFile, false)->document_element().find_child_by_attribute("macro", "class", "galaxy");
    for (auto c : game.child("connections").children("connection")) {
        if (std::string_view(c.attribute("ref").value()) != "clusters") continue;
        const std::string cluster = c.child("macro").attribute("ref").value();
        const auto id = game_sky(store, cluster);
        if (const auto e = store.index().components.resolve(id); id.empty() || !e || !e->exists) continue;
        add(id).of.push_back(cluster);
    }
    std::error_code ec;
    if (!store.project().empty())
        for (auto& s : out)
            if (const auto e = store.index().components.resolve(s.id); !s.own && e && !e->path.starts_with(mine)) s.changed = std::filesystem::exists(in_folder(store.project_folder(), safe_relative(e->path)), ec);
    return out;
}

Sky read_sky(const EntityStore& store, const MaterialLibrary& materials, std::string_view id) {
    const auto found = find_sky(store, id);
    Sky s;
    for (auto& x : list_skies(store))
        if (same(x.id, id)) static_cast<SkySummary&>(s) = x;
    if (s.id.empty()) s.id = found.component.attribute("name").value();
    s.file = found.path, s.geometry = found.geometry;
    s.parts = parts_of(store.game(), materials, found);
    s.lights = lights_of(found.component, &s.stars);
    return s;
}

std::vector<std::array<float, 6>> sky_stars(const EntityStore& store, std::string_view id) {
    const auto found = find_sky(store, id);
    std::vector<std::array<float, 6>> out;
    for (auto layer : found.component.child("layers").children("layer"))
        for (auto n : layer.child("lights").children("star")) {
            const float light = n.attribute("intensity").as_float(1) / 255;
            std::array<float, 6> s{n.attribute("x").as_float(), n.attribute("y").as_float(), n.attribute("z").as_float(),
                                   n.attribute("r").as_float(255) * light, n.attribute("g").as_float(255) * light, n.attribute("b").as_float(255) * light};
            if (std::all_of(s.begin(), s.end(), [](float v) { return std::isfinite(v); })) out.push_back(s);
        }
    return out;
}

SkyFiles copy_sky(const EntityStore& store, std::string_view like, std::string_view id, std::string_view title) {
    if (id.empty() || id.size() > 40 || id[0] < 'a' || id[0] > 'z' || !std::all_of(id.begin(), id.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; }))
        throw MessageError({L("The id may only have a-z, 0-9 and _, and starts with a letter: %1"), {std::string(id)}});
    std::string from(like);
    auto shown = game_sky(store, like);  // (a cluster stands for the sky it has in the game)
    if (shown.empty()) shown = sky_component(store, like);
    if (!shown.empty()) from = shown;
    Work w(store, std::string(kOwnSky) + std::string(id));
    if (const auto there = store.index().components.resolve(w.out.id); there && there->entry && !there->entry->wildcard) throw MessageError({L("Your mod already has a sky with the id %1."), {std::string(id)}});
    const auto found = find_sky(store, from);
    w.take(found);
    w.component.attribute("name").set_value(w.out.id.c_str());
    if (!w.component.child("source")) w.component.prepend_child("source");
    set_attribute(w.component.child("source"), "geometry", backslashes(w.geometry()));
    std::map<std::string, std::string> names;
    std::set<std::string> done;
    std::map<std::string, std::string> worn;  // one for all its parts and their levels of detail
    for (auto c : w.component.child("connections").children("connection"))
        for (auto p : c.child("parts").children("part")) {
            const std::string name = p.attribute("name").value();
            if (!done.insert(lower(name)).second || p.attribute("ref")) continue;
            // what another own sky has made for itself goes along under the new name
            for (auto m : p.select_nodes(".//material")) {
                const std::string ref = m.node().attribute("ref").value();
                if (!lower(ref).starts_with(kOwnSky)) continue;
                if (!worn.contains(lower(ref))) worn[lower(ref)] = w.out.id + "." + w.own_material(ref, ref.substr(ref.find('.') + 1)).attribute("name").value();
                set_attribute(m.node(), "ref", worn[lower(ref)]);
            }
            w.put_meshes(found.geometry, name, name, 1, worn);
            names[lower(name)] = name;
        }
    w.adopt(tracks_for(store.game(), found.geometry, names));
    w.enter_index();
    w.out.title = title.empty() ? std::string(id) : std::string(title);
    for (auto& s : list_skies(store))
        if (same(s.id, from)) w.out.like = s.own ? s.like : !s.of.empty() ? s.of[0] : s.clusters.empty() ? "" : s.clusters[0];
    if (!game_sky(store, like).empty()) w.out.like = std::string(like);  // (not a cluster of the project, which may go: the game's that lent it the sky)
    return w.done();
}

SkyFiles edit_sky(const EntityStore& store, const MaterialLibrary& materials, std::string_view id, const SkyChanges& changes) {
    Work w(store, std::string(id));
    w.open();
    if (changes.title && !changes.title->empty()) w.out.title = *changes.title;
    auto connections = w.component.child("connections");
    auto need = [&](const std::string& part) {
        const auto c = connection_of(w.component, part);
        if (!c || !part_of(c)) throw Error("the sky has no part " + part);
        return c;
    };
    // taken out, with what hangs on it
    std::set<std::string> gone;
    for (auto& part : changes.removed) need(part), gone.insert(lower(part));
    for (bool more = !gone.empty(); more;) {
        more = false;
        std::set<std::string> parts;
        for (auto c : connections.children("connection"))
            if (gone.contains(lower(c.attribute("name").value())))
                for (auto p : c.child("parts").children("part")) parts.insert(lower(p.attribute("name").value()));
        for (auto c : connections.children("connection"))
            if (c.attribute("parent") && parts.contains(lower(c.attribute("parent").value()))) more |= gone.insert(lower(c.attribute("name").value())).second;
    }
    for (auto c = connections.child("connection"); c;) {
        const auto next = c.next_sibling("connection");
        if (gone.contains(lower(c.attribute("name").value()))) {
            for (auto p : c.child("parts").children("part")) w.drop_meshes(p.attribute("name").value());
            connections.remove_child(c);
        }
        c = next;
    }
    // looks and sizes: both change files
    std::set<std::string> touched;
    for (auto& [part, look] : changes.looks) touched.insert(lower(part));
    for (auto& [part, picture] : changes.pictures) touched.insert(lower(part));
    for (auto& [part, place] : changes.places) {
        check_place(place.place);
        if (!std::isfinite(place.scale) || place.scale < 1e-4f || place.scale > 1e4f) throw Error("a scale out of range");
        if (std::abs(place.scale - 1) > 1e-6f) touched.insert(lower(part));
    }
    std::erase_if(touched, [&](auto& key) { return gone.contains(key); });
    if (!touched.empty()) w.own_geometry();
    for (auto& key : touched) {
        auto c = need(key);
        auto p = part_of(c);
        auto of = [&](auto& map) {
            return std::find_if(map.begin(), map.end(), [&](auto& x) { return lower(x.first) == key; });
        };
        const auto place = of(changes.places);
        const auto look = of(changes.looks);
        const auto picture = of(changes.pictures);
        const float scale = place == changes.places.end() ? 1 : place->second.scale;
        const std::string name = p.attribute("name").value();
        std::map<std::string, std::string> worn;
        std::size_t n = 0;
        for (auto m : p.select_nodes(".//material")) {
            const std::string ref = m.node().attribute("ref").value();
            if (worn.contains(lower(ref))) {
                set_attribute(m.node(), "ref", worn[lower(ref)]);
                continue;
            }
            const auto* known = materials.find(ref);
            if (!known) continue;
            const bool already = lower(ref).starts_with(lower(w.out.key) + ".");
            const std::string own = already ? ref.substr(ref.find('.') + 1) : w.free_material(simple_name(key) + (n ? "_" + std::to_string(n + 1) : ""));
            const bool first = n++ == 0;
            pugi::xml_node mine;
            if (picture != changes.pictures.end() && first) {
                const auto kind = kind_of(c, p, known);
                const std::string stem = own + "_diff";
                if (on_surface(kind) && has(known->shader, "p1_planet")) {  // these paint a globe from several masks: a plain surface shows one picture as it is
                    mine = w.new_material(own, "P1_complex_surface.fx", "NONE");
                    w.put_value(mine, "AnisoX", 0.5f), w.put_value(mine, "AnisoY", 0.5f), w.put_value(mine, "environmentStr", 0), w.put_value(mine, "diffuseStr", 1);
                } else {
                    mine = w.own_material(ref, own);
                }
                w.put_picture(mine, "diffuse_map", stem, picture->second, TextureKind::Color);
            }
            if (look != changes.looks.end()) {
                const auto& l = look->second;
                const bool plain = mine && std::string_view(mine.attribute("shader").value()) == "P1_complex_surface.fx";
                if (stars_shader(known->shader) && !plain && (l.hue || l.saturation || l.brightness || l.color)) {
                    if (!mine) mine = w.own_material(ref, own);
                    set_attribute(mine, "shader", "P1_complex_unlit.fx");
                    w.put_color(mine, "color_emissive", {255, 255, 255});  // (what stood there had no effect)
                    w.put_value(mine, "base_hue_shift", 0), w.put_value(mine, "base_saturation_shift", 1), w.put_value(mine, "base_brightness_shift", 1), w.put_value(mine, "base_contrast_shift", 1);
                    w.reach_far(mine);
                }
                if ((l.hue || l.saturation || l.brightness) && shifts(known->shader) && !plain) {
                    if (!mine) mine = w.own_material(ref, own);
                    if (l.hue) w.put_value(mine, "base_hue_shift", *l.hue);
                    if (l.saturation) w.put_value(mine, "base_saturation_shift", *l.saturation);
                    if (l.brightness) w.put_value(mine, "base_brightness_shift", *l.brightness);
                }
                if (const char* color = color_property(known->shader); l.color && color && !plain) {
                    if (!mine) mine = w.own_material(ref, own);
                    w.put_color(mine, color, has(known->shader, "atmosphere") ? air_color(*l.color) : *l.color);
                }
            }
            if (scale != 1 && (mine ? has_radius(mine) : known->values.contains("fouterradius"))) {
                if (!mine) mine = w.own_material(ref, own);
                scale_radius(mine, scale);
            }
            if (!mine) continue;
            worn[lower(ref)] = w.out.key + "." + mine.attribute("name").value();
            set_attribute(m.node(), "ref", worn[lower(ref)]);
        }
        if (scale == 1 && worn.empty()) continue;
        const auto [geometry, mesh] = source_of(store, w.before(), p);
        p.remove_attribute("ref");
        w.put_meshes(geometry, mesh, name, scale, worn);
        if (scale != 1) {
            for (auto* s : {"size", "size_raw"})
                for (auto* x : {"max", "center"}) scale_numbers(p.child(s).child(x), scale);
            scale_numbers(p.child("offset").child("position"), scale);
            scale_numbers(p.child("pivot").child("offset").child("position"), scale);
        }
    }
    // places, what others hang on first
    std::vector<std::pair<int, std::string>> order;
    std::map<std::string, std::string> holder;
    for (auto c : connections.children("connection"))
        for (auto p : c.child("parts").children("part")) holder[lower(p.attribute("name").value())] = c.attribute("name").value();
    for (auto& [part, place] : changes.places) {
        if (gone.contains(lower(part))) continue;
        int depth = 0;
        for (auto c = need(part); c.attribute("parent") && depth < 64; ++depth) {
            const auto it = holder.find(lower(c.attribute("parent").value()));
            if (it == holder.end()) break;
            c = connection_of(w.component, it->second);
        }
        order.emplace_back(depth, part);
    }
    std::sort(order.begin(), order.end());
    std::shared_ptr<const pugi::xml_document> held;
    pugi::xml_node in_game;  // the sky without the project
    if (!w.out.changes.empty()) held = store.document(w.out.changes, false), in_game = find_component(*held, w.out.id);
    for (auto& [depth, part] : order) {
        auto c = need(part);
        const auto outer = c.attribute("parent") ? place_of_connection(w.component, c) * read_offset(c).inverse() : Transform();
        move_connection(c, outer.inverse() * changes.places.at(part).place, connection_of(in_game, part), reach(outer) * 5e-7f);
    }
    // light
    for (auto layer : w.component.child("layers").children("layer")) {
        auto lights = layer.child("lights");
        for (auto n : lights.children()) {
            const auto it = changes.lights.find(n.attribute("name").value());
            if (it == changes.lights.end() || (std::string_view(n.name()) != "omni" && std::string_view(n.name()) != "ambient")) continue;
            const auto& l = it->second;
            check_place({l.at, {0, 0, 0, 1}});
            pugi::xml_node was;
            for (auto x : in_game.child("layers").children("layer"))
                if (!was) was = x.child("lights").find_child_by_attribute(n.name(), "name", n.attribute("name").value());
            const char* channel[] = {"r", "g", "b"};
            for (std::size_t i = 0; i < 3; ++i) put_number(n, channel[i], static_cast<float>(std::clamp(l.color[i], 0, 255)), was, 255);
            if (!std::isfinite(l.intensity) || l.intensity < 0) throw Error("a light's intensity out of range");
            put_number(n, "intensity", l.intensity, was, 1);
            if (l.sun && !l.lens.empty()) set_attribute(n, "lenseffect", l.lens);
            if (l.at == std::array<float, 3>{} && (!n.child("offset") || (was && !was.child("offset")))) {
                n.remove_child("offset");
                continue;
            }
            auto offset = n.child("offset") ? n.child("offset") : n.append_child("offset");
            auto at = offset.child("position") ? offset.child("position") : offset.append_child("position");
            const char* axis[] = {"x", "y", "z"};
            for (std::size_t i = 0; i < 3; ++i) put_number(at, axis[i], l.at[i], was.child("offset").child("position"), 0);
        }
        if (changes.no_stars)
            while (lights.remove_child("star")) {}
    }
    return w.done();
}

SkyFiles add_to_sky(const EntityStore& store, const MaterialLibrary& materials, std::string_view id, const SkyAddition& what) {
    Work w(store, std::string(id));
    w.open();
    w.own_geometry();
    using Kind = SkyAddition::Kind;
    if (what.place) check_place(*what.place);
    if (what.kind == Kind::Parts) {
        const auto from = find_sky(store, what.from);
        std::map<std::string, std::string> names, connections;  // of the parts there -> here
        std::set<std::string> wanted;
        for (auto& p : what.parts) wanted.insert(lower(p));
        bool any = false;
        // in the file's order: what others hang on may stand behind them, so all names first
        for (auto c : from.component.child("connections").children("connection"))
            if (wanted.contains(lower(c.attribute("name").value())) && part_of(c)) {
                any = true;
                for (auto p : c.child("parts").children("part")) names[lower(p.attribute("name").value())] = "";
            }
        if (!any) throw Error("no such part in " + what.from);
        for (auto& [part, name] : names) name = w.free_part(part);
        for (auto c : from.component.child("connections").children("connection")) {
            if (!wanted.contains(lower(c.attribute("name").value())) || !part_of(c)) continue;
            const auto world = place_of_connection(from.component, c);
            auto mine = w.component.child("connections").append_copy(c);
            set_attribute(mine, "name", w.free_connection(c.attribute("name").value()));
            if (const auto it = names.find(lower(c.attribute("parent").value())); c.attribute("parent") && it != names.end()) set_attribute(mine, "parent", it->second);
            else mine.remove_attribute("parent"), place_connection(mine, world);
            for (auto p : mine.child("parts").children("part")) {
                const std::string was = p.attribute("name").value(), now = names[lower(was)];
                const auto [geometry, mesh] = source_of(store, from.geometry, p);
                std::map<std::string, std::string> worn;
                for (auto m : p.select_nodes(".//material")) {
                    const std::string ref = m.node().attribute("ref").value();
                    if (!lower(ref).starts_with(kOwnSky) || same(ref.substr(0, ref.find('.')), w.out.key)) continue;
                    if (!worn.contains(lower(ref))) worn[lower(ref)] = w.out.key + "." + w.own_material(ref, simple_name(now)).attribute("name").value();
                    set_attribute(m.node(), "ref", worn[lower(ref)]);
                }
                p.remove_attribute("ref");
                set_attribute(p, "name", now);
                w.put_meshes(geometry, mesh, now, 1, worn);
                w.adopt(tracks_for(store.game(), geometry, {{lower(mesh), now}}));
            }
        }
        return w.done();
    }
    if (!std::isfinite(what.radius) || what.radius <= 0 || what.radius > kFar) {
        if (what.kind != Kind::Backdrop) throw MessageError({L("The size has to be above 0."), {}});
    }
    const std::string name = simple_name(what.name, 32);
    if (what.kind == Kind::Planet) {
        const Transform place = what.place.value_or(Transform{{0, 0, what.radius * 5}, {0, 0, 0, 1}});
        const std::string part = w.free_part(name), connection = w.free_connection(std::string(kMine) + "planet_" + part);
        // as mods paint their planets: a plain surface with one picture
        const std::string own = w.free_material(simple_name(connection));
        auto m = w.new_material(own, "P1_complex_surface.fx", "NONE");
        w.put_value(m, "AnisoX", 0.5f), w.put_value(m, "AnisoY", 0.5f), w.put_value(m, "environmentStr", 0), w.put_value(m, "diffuseStr", 1);
        w.put_picture(m, "diffuse_map", own + "_diff", what.picture, TextureKind::Color);
        if (!what.relief.empty()) w.put_picture(m, "normal_map", own + "_normal", what.relief, TextureKind::Normal), w.put_value(m, "normalStr", 1);
        if (!what.glow.empty()) w.put_picture(m, "color_glow_map", own + "_glow", what.glow, TextureKind::Color), w.put_value(m, "color_glowStr", 1);
        w.new_part(connection, part, place, globe(what.radius, false, 128, 64), {w.out.key + "." + own});
        if (what.atmosphere) {
            const std::string air = w.free_part(name + "_air"), at = w.free_connection(std::string(kMine) + "atmosphere_" + air), mat = w.free_material(simple_name(at));
            auto a = w.new_material(mat, "P1_planet_atmosphere_scattering.fx", "PLANET_ATMOSPHERE");
            set_attribute(a, "priority", "-1");
            constexpr float kThick = 1.025f;  // of the globe's radius: as most of the game's have it
            w.put_color(a, "color_Atmo", air_color(*what.atmosphere));
            w.put_value(a, "fOuterRadius", what.radius * kThick), w.put_value(a, "fInnerRadius", what.radius);
            w.put_value(a, "fDensity", 1), w.put_value(a, "fScaleDepth", 0.25f), w.put_value(a, "m_ESun", 10);
            w.new_part(at, air, place, globe(what.radius * kThick, false, 256, 128), {w.out.key + "." + mat});  // (its light is worked out by vertex)
        }
    } else if (what.kind == Kind::Picture) {
        const Transform place = what.place.value_or(facing_middle({0, 0, 3e8f}));
        const std::string part = w.free_part(name), connection = w.free_connection(std::string(kMine) + "picture_" + part), own = w.free_material(simple_name(connection));
        const auto img = decode_image(what.picture);
        auto m = w.new_material(own, "P1_complex_unlit.fx", "ADDITIVE");
        w.put_color(m, "color_emissive", {255, 255, 255});
        w.put_picture(m, "diffuse_map", own + "_diff", what.picture, TextureKind::Color);
        w.put_value(m, "diffuseStr", 1);
        w.reach_far(m);
        w.put_value(m, "base_hue_shift", 0), w.put_value(m, "base_saturation_shift", 1), w.put_value(m, "base_brightness_shift", 1);
        const float wide = static_cast<float>(img.width), high = static_cast<float>(img.height), longer = std::max(wide, high);
        w.new_part(connection, part, place, plane(what.radius * wide / longer, what.radius * high / longer), {w.out.key + "." + own});
    } else if (what.kind == Kind::Backdrop) {
        // in place of the coloured shell the game has there
        float radius = 5.9e8f;
        const auto parts = parts_of(store.game(), materials, find_sky(store, w.out.id));
        for (auto& p : parts)
            if (p.kind == SkyKind::Background && p.parent.empty()) {
                radius = std::max(radius, p.radius);
                w.drop_meshes(p.name);
                w.component.child("connections").remove_child(connection_of(w.component, p.id));
            }
        const std::string part = w.free_part(name), connection = w.free_connection(std::string(kMine) + "backdrop_" + part), own = w.free_material(simple_name(connection));
        auto m = w.new_material(own, "P1_simple_unlit.fx", "NONE");
        w.put_color(m, "color_emissive", {255, 255, 255});
        w.put_color(m, "diffuse_color", {255, 255, 255});
        w.put_picture(m, "diffuse_map", own + "_diff", what.picture, TextureKind::Color, 8192);
        w.put_value(m, "diffuseStr", 1);
        w.new_part(connection, part, {}, globe(radius, true, 96, 48), {w.out.key + "." + own});
    } else {
        if (!what.model) throw Error("no model");
        ShipImportOptions raw;
        raw.fit = raw.centre = false;
        auto fit = fit_ship(*what.model, {}, raw);
        auto& hull = fit.hull;
        if (hull.indices.empty()) throw MessageError({L("The file has no model in it."), {}});
        const auto box = bounds(hull);
        V3 middle{};
        float half = 0;
        for (std::size_t k = 0; k < 3; ++k) middle[k] = (box.max[k] + box.min[k]) / 2, half = std::max(half, (box.max[k] - box.min[k]) / 2);
        if (!(half > 0)) throw MessageError({L("The file has no model in it."), {}});
        for (std::size_t i = 0; i < hull.positions.size(); ++i) hull.positions[i] = (hull.positions[i] - middle[i % 3]) * what.radius / half;
        const std::string part = w.free_part(name), connection = w.free_connection(std::string(kMine) + "model_" + part), own = w.free_material(simple_name(connection));
        // (one collection per sky: its materials get the part's name in front)
        pugi::xml_document apart;
        const auto worn = write_materials({apart.append_child("collection"), w.library(), *what.model, w.out.key, [&](const std::string& stem, const Image& img, TextureKind kind) {
            return w.texture(own + "_" + stem, img, kind);
        }, {}, w.out.notes}, fit.group_material);
        std::vector<std::string> names;
        for (auto& m : worn) names.push_back(w.out.key + "." + own + "_" + m.substr(m.find('.') + 1));
        for (auto m : apart.first_child().children("material")) {
            auto mine = w.collection().append_copy(m);
            set_attribute(mine, "name", own + "_" + m.attribute("name").value());
        }
        w.new_part(connection, part, what.place.value_or(Transform{{0, 0, what.radius * 5}, {0, 0, 0, 1}}), hull, names);
        for (auto& n : fit.notes) w.out.notes.push_back(n);
    }
    return w.done();
}

SkyFiles remove_sky(const EntityStore& store, std::string_view id) {
    std::string on;
    for (auto& s : list_skies(store))
        if (same(s.id, id) && s.own)
            for (auto& c : s.clusters) on += (on.empty() ? "" : ", ") + store.readable(cluster_name(store, c), 44);
    if (!on.empty()) throw MessageError({L("These clusters still have this sky: %1. Give them another one first."), {on}});
    Work w(store, std::string(id));
    w.open();
    w.drop_materials();
    if (!w.foreign) {
        w.leave_index();
        w.out.documents[w.path()] = nullptr;
    } else {
        if (w.out.changes.empty()) throw Error(std::string(id) + " stands in the mod's own file: nothing to go back to");
        auto was = std::make_unique<pugi::xml_document>();
        was->reset(*store.document(w.out.changes, false));
        w.out.documents[w.out.changes] = std::move(was);
        w.out.changes.clear();
    }
    const std::string root = "extensions/" + normalize_path(store.project_dir()) + "/";
    for (auto& folder : {data_folder(w.out.key) + "/", data_folder(w.out.key) + ".ani", texture_folder(w.out.key) + "/"})
        for (auto it = store.game().files().lower_bound(root + folder); it != store.game().files().end() && it->first.starts_with(root + folder); ++it) w.out.gone.insert(it->first.substr(root.size()));
    w.out.title.clear();  // (no note either)
    // a cluster that is off the map keeps its patch: it gets the game's sky again, else it would come back with one that is gone
    if (!w.foreign)
        for (auto c : store.document(kGalaxyFile, false)->document_element().find_child_by_attribute("macro", "class", "galaxy").child("connections").children("connection"))
            if (const std::string cluster = c.child("macro").attribute("ref").value(); std::string_view(c.attribute("ref").value()) == "clusters" && same(sky_component(store, cluster), id))
                w.out.documents = set_sky(store, cluster, cluster, std::move(w.out.documents));
    return std::move(w.out);
}

void write_sky(const GameFs& base, const std::filesystem::path& project, const SkyFiles& files) {
    FileSet set;
    for (auto& [path, bytes] : files.files) set.write(in_folder(project, safe_relative(path)), bytes);
    const auto note = notes_folder(project) / utf8_path(files.key + ".json");
    if (!files.changes.empty()) set.write(note, json{{"id", files.id}, {"file", files.changes}}.dump(2) + "\n");
    else if (files.title.empty()) set.remove(note);
    else set.write(note, json{{"title", files.title}, {"like", files.like}}.dump(2) + "\n");
    for (auto& path : files.gone) set.remove(in_folder(project, safe_relative(path)));
    write_project_files(base, project, files.documents, &set);
    std::error_code ec;  // (folders only when empty)
    for (auto& p : {data_folder(files.key), texture_folder(files.key), std::string("assets/textures"), std::string("assets/environments/cluster"), std::string("assets/environments"), std::string("assets"), std::string(".x4kit/skies"), std::string(".x4kit")})
        std::filesystem::remove(in_folder(project, utf8_path(p)), ec);
}

std::vector<SkyWrite> preview_sky(const EntityStore& store, std::string_view id, const SkyFiles* files) {
    const auto project = store.project_folder();
    if (project.empty()) throw Error("no project is open");
    const auto found = find_sky(store, id);
    const std::string name = found.component.attribute("name").value();
    const bool own = store.own_file(found.path);
    const std::string key = own ? simple_name(name) : std::string(kChangedSky) + simple_name(name);
    // (a sky with its stars one by one is megabytes of text: nobody reads that here)
    const auto cut = [](std::string text) {
        constexpr std::size_t kMost = 100'000;
        if (text.size() <= kMost) return text;
        text.resize(text.rfind('\n', kMost) == std::string::npos ? kMost : text.rfind('\n', kMost));
        return text + "\n\u2026";
    };
    std::map<std::string, SkyWrite> out;
    const auto at = [&](const std::string& path) -> SkyWrite& {
        auto& w = out[path];
        if (w.path.empty()) {
            const std::string root = "extensions/" + normalize_path(store.project_dir()) + "/";
            w.path = path.starts_with(root) ? path.substr(root.size()) : path;
            if (store.exists(path)) w.shown = path;
        }
        return w;
    };
    // what is there
    for (const std::string& path : {found.path, std::string(kMaterials)}) {
        if (store.own_file(path)) {
            at(path).mine.push_back(cut(to_string(*store.document(path))));
            continue;
        }
        std::ifstream in(in_folder(project, utf8_path(path)), std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), {});
        if (text.empty()) continue;
        const auto patch = parse_xml(text, path);
        if (!is_diff_document(*patch)) continue;
        const bool alone = path == found.path && std::distance(found.doc->document_element().children("component").begin(), found.doc->document_element().children("component").end()) == 1;
        for (auto op : patch->document_element().children()) {
            if (op.type() != pugi::node_element) continue;
            const auto span = patch_op_span(text, op, false);
            if (!span) continue;
            auto line = text.substr(span->first, span->second - span->first);
            if (alone || line.find(path == found.path ? name : key) != std::string::npos) at(path).mine.push_back(cut(std::move(line)));
        }
    }
    if (files) {
        for (auto& [path, doc] : files->documents) {
            if (!doc) continue;
            if (!store.own_file(path)) {
                auto p = project_patch(store.base(), project, path, *doc);
                if (p.fresh.empty() && p.taken.empty()) continue;
                auto& w = at(path);
                if (!p.file.empty()) w.path = p.file;
                w.added = cut(std::move(p.fresh));
                for (auto& t : p.taken) w.taken.push_back(cut(std::move(t)));
            } else if (!store.exists(path)) {
                at(path).added = cut(to_string(*doc));
            } else if (auto d = make_diff(*store.document(path), *doc, project_diff_options(path)); d.ops) {
                at(path).diff = cut(to_string(*d.diff));
            }
        }
    }
    std::vector<SkyWrite> all;
    for (auto& [path, w] : out) all.push_back(std::move(w));
    if (files && !files->files.empty()) {
        SkyWrite w;
        for (auto& [path, bytes] : files->files) w.binary.push_back(std::format("{} ({} KB)", path, (bytes.size() + 1023) / 1024));
        all.push_back(std::move(w));
    }
    return all;
}

std::vector<ProjectChange> with_sky_changes(const EntityStore& store, const std::filesystem::path& project, const std::string& mod, std::vector<ProjectChange> changes, int lang) {
    struct Row { std::string id, key, name, path, action; };
    std::vector<Row> mine;
    for (auto& s : own_skies(project)) mine.push_back({s.id, s.id, s.title.empty() ? s.id : s.title, "", "added"});
    std::vector<SkySummary> all;
    if (std::any_of(changes.begin(), changes.end(), [](auto& c) { return c.kind.empty() && has(c.path, kFolder); })) all = list_skies(store);
    for (auto& s : all) {
        if (!s.changed) continue;
        const auto& in = s.of.empty() ? s.clusters : s.of;
        const std::string name = in.empty() ? "" : store.readable(cluster_name(store, in[0]), lang);
        mine.push_back({s.id, std::string(kChangedSky) + simple_name(s.id), name.empty() ? s.id : name, store.index().components.resolve(s.id)->path, "changed"});
    }
    if (mine.empty()) return changes;
    const std::string root = "extensions/" + normalize_path(mod) + "/";
    // the material library, when all the mod adds to it is materials X4Kit made for own things
    pugi::xml_document library;
    bool made = library.load_file((project / kMaterials).c_str()) && std::string_view(library.document_element().name()) == "diff";
    for (auto op : library.document_element().children()) {
        if (op.type() != pugi::node_element) continue;
        made = made && std::string_view(op.name()) == "add" && std::string_view(op.attribute("sel").value()) == "/materiallibrary";
        for (auto n : op.children()) made = made && (n.type() != pugi::node_element || has(n.attribute("name").value(), "_own_"));
    }
    std::erase_if(changes, [&](auto& c) {
        if (!c.kind.empty()) return false;
        if (made && c.path == kMaterials) return true;
        return std::any_of(mine.begin(), mine.end(), [&](auto& s) {
            for (auto& p : {kFolder + s.key + ".xml", data_folder(s.key) + "/", data_folder(s.key) + ".ani", texture_folder(s.key) + "/"})
                if (c.path.starts_with(root + p)) return true;
            return c.path == s.path || ((c.path == kComponents || c.path == kMaterials) && has(c.target, s.key));
        });
    });
    for (auto& s : mine) {
        ProjectChange c;
        c.kind = "sky", c.id = s.id, c.name = s.name, c.path = s.path.empty() ? root + kFolder + s.id + ".xml" : s.path, c.action = s.action;
        changes.push_back(std::move(c));
    }
    return changes;
}

}  // namespace x4
