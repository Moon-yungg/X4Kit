// The game's own models as a scene (x4/scene.h): a geometry file (.xmf) alone, or a component's XML with the files of its
// parts beside it, as a mod's folder holds them. No other program is needed in between. docs/formats/models_in.md
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <system_error>

#include "x4/edited.h"  // L()
#include "x4/error.h"
#include "x4/files.h"
#include "x4/gamefs.h"
#include "x4/image.h"
#include "x4/material.h"
#include "x4/message.h"
#include "x4/model.h"
#include "x4/scene.h"
#include "x4/xmf.h"
#include "x4/xml.h"
#include "scene_x4.h"

namespace x4 {
namespace {

namespace stdfs = std::filesystem;

constexpr std::uint64_t kMaxFile = 256ull << 20, kMaxAll = 2ull << 30;  // (the game's largest .xmf has 12 MB)
constexpr std::size_t kMaxVertices = 4'000'000, kMaxTriangles = 4'000'000, kMaxParts = 20'000;
constexpr std::uint32_t kMaxPicture = 4096;

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::string utf8(const stdfs::path& p) {
    const auto s = p.u8string();
    return {s.begin(), s.end()};
}
std::set<std::string> words(const char* text) {
    std::istringstream in(text);
    std::set<std::string> out;
    for (std::string w; in >> w;) out.insert(w);
    return out;
}

class Reader {
public:
    Reader(const stdfs::path& file, const GameFs* game) : file_(file), game_(game) {
        // the mod it lies in: the folder with a content.xml, some levels up
        std::error_code ec;
        auto at = file.parent_path();
        for (int i = 0; i < 12 && at.has_relative_path(); ++i, at = at.parent_path())
            if (stdfs::is_regular_file(in_folder(at, "content.xml"), ec)) {
                root_ = at;
                break;
            }
        scene.generator = "X4";
        if (game_) library_ = MaterialLibrary::load(*game_);
        if (!root_.empty())
            for (auto name : {"libraries/material_library.xml", "libraries/material_library_1.xml"}) {
                const auto lib = in_folder(root_, name);
                if (!stdfs::is_regular_file(lib, ec)) continue;
                try {  // (whole, or a <diff> that adds its collections)
                    own_libraries_.push_back(load_xml_file(lib));
                    for (auto c : own_libraries_.back()->select_nodes("//collection"))
                        for (auto m : c.node().children("material"))
                            own_.try_emplace(lower(std::string(c.node().attribute("name").value()) + "." + m.attribute("name").value()), m);
                } catch (const Error&) {  // (a broken library: its materials stay plain)
                }
            }
    }

    void geometry() {
        std::string name = utf8(file_.stem());
        if (const auto lod = lower(name).rfind("-lod"); lod != std::string::npos) name.resize(lod);
        add(name, read(file_), {});
        finish();
    }

    void component() {
        XmlDoc doc = load_xml_file(file_);
        auto node = doc->select_node("/components/component").node();
        if (!node)
            if (const std::string ref = doc->select_node("/macros/macro/component").node().attribute("ref").value(); !ref.empty() && ref.find_first_of("/\\:") == ref.npos) {
                // a macro: its component usually lies one folder up
                std::error_code ec;
                for (auto& folder : {file_.parent_path(), file_.parent_path().parent_path()})
                    if (const auto beside = in_folder(folder, stdfs::path(std::u8string(ref.begin(), ref.end()) + u8".xml")); !node && stdfs::is_regular_file(beside, ec)) {
                        doc = load_xml_file(beside), file_ = beside;
                        node = doc->select_node("/components/component").node();
                    }
            }
        if (!node) throw MessageError({L("%1 describes no model: choose the XML file of the component, the one with <connections> and <parts>."), {utf8(file_.filename())}});
        std::string geometry = normalize_path(node.child("source").attribute("geometry").value());
        const auto last = geometry.substr(geometry.rfind('/') + 1);
        std::vector<stdfs::path> folders;
        std::string within = geometry;
        if (within.starts_with("extensions/")) within = within.substr(std::min(within.size(), within.find('/', 11) == within.npos ? within.size() : within.find('/', 11) + 1));
        if (!root_.empty())
            if (auto p = below(root_, within)) folders.push_back(*p);
        if (auto p = below(file_.parent_path(), last)) folders.push_back(*p);
        folders.push_back(file_.parent_path());

        std::map<std::string, pugi::xml_node> holds;  // part -> its connection
        std::map<std::string, pugi::xml_node> part_of;
        std::vector<pugi::xml_node> connections;
        for (auto c : node.child("connections").children("connection")) {
            connections.push_back(c);
            for (auto p : c.child("parts").children("part")) holds.try_emplace(lower(p.attribute("name").value()), c), part_of.try_emplace(lower(p.attribute("name").value()), p);
        }
        if (part_of.size() > kMaxParts) throw Error("component: too many parts");
        std::map<std::string, Transform> placed;  // a connection by its first part or, without, computed anew
        auto place = [&](pugi::xml_node c) {
            Transform t = read_offset(c);
            std::string parent = lower(c.attribute("parent").value());
            for (int depth = 0; depth < 64 && !parent.empty(); ++depth) {  // (a circle ends there)
                const auto up = holds.find(parent);
                if (up == holds.end()) break;
                t = read_offset(up->second) * read_offset(part_of.at(parent)) * t;
                parent = lower(up->second.attribute("parent").value());
            }
            return t;
        };
        std::size_t wanted = 0, missing = 0;
        std::set<std::string> foreign;
        for (auto c : connections) {
            const auto tags = words(c.attribute("tags").value());
            const Transform at = place(c);
            bool any = false;
            for (auto p : c.child("parts").children("part")) {
                any = true;
                const std::string name = p.attribute("name").value(), plain = lower(name);
                if (name.empty() || name.find_first_of("/\\:") != name.npos) continue;
                if (tags.contains("collisiononly") || tags.contains("geometryinvisible") || plain.starts_with("triggerpart") || plain.starts_with("damagearea") ||
                    plain.starts_with("fx_") || plain.find("shadow") != plain.npos)
                    continue;
                if (const std::string ref = p.attribute("ref").value(); !ref.empty()) {
                    foreign.insert(ref);
                    continue;
                }
                ++wanted;
                const auto mesh = part_mesh(folders, geometry, name);
                if (!mesh) {
                    ++missing;
                    continue;
                }
                add(name, *mesh, at * read_offset(p) * read_offset(p.child("pivot")));
            }
            // places for engines, weapons, the cockpit: an import takes those its template knows by the same name
            if (!any && c.attribute("name")) point(c.attribute("name").value(), at);
        }
        if (scene.meshes.empty()) throw MessageError({L("The geometry of %1 is not beside it: X4Kit looks for the .xmf files in the folder %2."), {utf8(file_.filename()), last.empty() ? utf8(file_.parent_path().filename()) : last}});
        if (missing) scene.notes.push_back({L("%1 of %2 parts have no .xmf file here and are left out."), {std::to_string(missing), std::to_string(wanted)}});
        if (!foreign.empty()) {
            std::string some;
            std::size_t n = 0;
            for (auto& f : foreign)
                if (n++ < 5) some += (some.empty() ? "" : ", ") + f;
            if (foreign.size() > 5) some += ", ...";
            scene.notes.push_back({L("Parts taken from other components are left out: %1"), {some}});
        }
        finish();
    }

    GltfFile scene;

private:
    stdfs::path file_, root_;
    const GameFs* game_;
    MaterialLibrary library_;
    std::vector<XmlDoc> own_libraries_;
    std::map<std::string, pugi::xml_node> own_;
    std::map<std::string, int> materials_, pictures_;
    std::set<std::string> unknown_, solid_;
    std::vector<bool> paint_only_;  // per material
    std::size_t vertices_ = 0, triangles_ = 0;
    std::uint64_t bytes_ = 0;

    static std::optional<stdfs::path> below(const stdfs::path& folder, const std::string& rel) {
        if (rel.empty()) return std::nullopt;
        try {
            return in_folder(folder, safe_relative(rel));
        } catch (const Error&) {  // ("..", a drive: no path of a mod)
            return std::nullopt;
        }
    }

    std::vector<std::uint8_t> load(const stdfs::path& p) {
        std::error_code ec;
        const auto size = stdfs::file_size(p, ec);
        if (ec) throw MessageError({L("The file %1 cannot be read."), {utf8(p.filename())}});
        if (size > kMaxFile || (bytes_ += size) > kMaxAll) throw Error("model file too large: " + utf8(p.filename()));
        std::ifstream f(p, std::ios::binary);
        std::vector<std::uint8_t> b(static_cast<std::size_t>(size));
        if (!f.read(reinterpret_cast<char*>(b.data()), static_cast<std::streamsize>(b.size()))) throw MessageError({L("The file %1 cannot be read."), {utf8(p.filename())}});
        return b;
    }
    Mesh read(const stdfs::path& p) { return xmf_mesh(read_xmf(load(p))); }

    std::optional<Mesh> part_mesh(const std::vector<stdfs::path>& folders, const std::string& geometry, const std::string& part) {
        std::error_code ec;
        for (auto suffix : {"-lod0.xmf", ".xmf", "-lod1.xmf", "-lod2.xmf", "-lod3.xmf"}) {
            for (auto& folder : folders)
                if (const auto p = below(folder, part + suffix); p && stdfs::is_regular_file(*p, ec)) return read(*p);
            if (const auto* vf = game_ && !geometry.empty() ? game_->find(geometry + "/" + part + suffix) : nullptr; vf && (vf->base || !vf->patches.empty()))
                return xmf_mesh(read_xmf(game_->read(vf->base ? *vf->base : vf->patches.back())));
        }
        return std::nullopt;
    }

    int picture(const std::string& texture) {
        if (texture.empty()) return -1;
        auto [it, fresh] = pictures_.try_emplace(texture, -1);
        if (!fresh) return it->second;
        std::vector<std::uint8_t> bytes;
        std::error_code ec;
        std::string rel = normalize_path(texture);
        if (const auto dot = rel.rfind('.'); dot != rel.npos && dot > rel.rfind('/') + 1) rel.resize(dot);
        std::string within = rel;
        if (within.starts_with("extensions/")) within = within.substr(std::min(within.size(), within.find('/', 11) == within.npos ? within.size() : within.find('/', 11) + 1));
        try {
            if (!root_.empty())
                for (auto suffix : {".gz", ".dds"})
                    if (const auto p = below(root_, within + suffix); bytes.empty() && p && stdfs::is_regular_file(*p, ec)) bytes = load(*p);
            if (bytes.empty() && game_)
                if (const auto file = texture_file(*game_, texture); !file.empty())
                    if (const auto* vf = game_->find(file); vf && (vf->base || !vf->patches.empty())) bytes = game_->read(vf->base ? *vf->base : vf->patches.back());
            if (bytes.empty()) return -1;
            GltfImage img;
            img.name = rel.substr(rel.rfind('/') + 1);
            img.bytes = write_png(shrink(read_texture(bytes), kMaxPicture));
            it->second = static_cast<int>(scene.images.size());
            scene.images.push_back(std::move(img));
        } catch (const Error&) {  // (a picture nothing reads: the material goes without)
        }
        return it->second;
    }

    // -2: light or distortion laid over the scene, which is no hull
    int material(const std::string& name) {
        auto [it, fresh] = materials_.try_emplace(lower(name), -1);
        if (!fresh) return it->second;
        GltfMaterial m;
        m.name = name, m.metallic = 0, m.roughness = 0.5f;
        std::map<std::string, std::string> maps;
        std::string blend, shader;
        const auto own = own_.find(lower(name));
        const Material* known = own == own_.end() ? library_.find(name) : nullptr;
        if (own != own_.end()) {
            blend = own->second.attribute("blendmode").value(), shader = lower(own->second.attribute("shader").value());
            for (auto p : own->second.child("properties").children("property"))
                if (std::string_view(p.attribute("type").value()) == "BitMap") maps.try_emplace(lower(p.attribute("name").value()), p.attribute("value").value());
        } else if (known) {
            blend = known->blend, maps = known->maps;
            shader = known->shader;
            // The import names it instead of copying its pictures, but for shaders that want more of a point than an imported
            // hull has (a multimat's layer, the numbers of an id code)
            m.of_game = shader.starts_with("p1_complex_surface") || shader.starts_with("p2_complex_surface") || (blend.starts_with("ALPHA") && shader.find("logo") == shader.npos && shader.find("idcode") == shader.npos && shader.find("multimat") == shader.npos);
        } else if (!name.empty()) {
            unknown_.insert(name);
        }
        if (blend.starts_with("ADDITIVE") || blend == "SCREEN" || blend == "DISTORTION") return it->second = -2;
        auto map = [&](const char* key) { const auto at = maps.find(key); return at == maps.end() ? -1 : picture(at->second); };
        m.base_image = map("diffuse_map");
        if (m.base_image < 0) m.base_color = {0.5f, 0.5f, 0.5f, 1};
        if (!m.of_game) {
            m.normal_image = map("normal_map");
            if (const int smooth = map("smooth_map"); smooth >= 0) m.roughness_image = inverted(smooth), m.roughness = 1;  // (smoothness is 1 - roughness)
            if (m.metallic_image = map("metal_map"); m.metallic_image >= 0) m.metallic = 1;
            if (m.emissive_image = map("color_glow_map"); m.emissive_image >= 0) m.emissive = {1, 1, 1};
        }
        m.alpha = blend.starts_with("ALPHA");
        if (m.alpha && !m.of_game && shader.find("multimat") == shader.npos) solid_.insert(name);
        it->second = static_cast<int>(scene.materials.size());
        // read as the P1 hull shader does: of the masks the paint alone means the same (docs/formats/xmf.md, "Materials")
        paint_only_.push_back(!m.of_game && !shader.starts_with("p1_complex_surface"));
        scene.materials.push_back(std::move(m));
        return it->second;
    }

    bool is_layer(const std::string& name) const {  // (P1's multimat keeps smoothness where others have the paint)
        const auto* known = library_.find(name);
        return known && known->shader.starts_with("p1_multimat");
    }

    std::map<int, int> inverted_;
    int inverted(int index);

    void add(const std::string& name, const Mesh& m, const Transform& at) {
        vertices_ += m.vertex_count(), triangles_ += m.indices.size() / 3;
        if (vertices_ > kMaxVertices || triangles_ > kMaxTriangles) throw Error("the model has more than 4 million vertices or triangles");
        auto groups = m.groups;
        if (groups.empty()) groups.push_back({"", 0, static_cast<std::uint32_t>(m.indices.size())});
        GltfMesh out;
        out.name = name;
        for (auto& g : groups) {
            const int worn = material(g.material);
            if (worn == -2) continue;
            GltfPrimitive p;
            p.material = worn;
            std::map<std::uint32_t, std::uint32_t> used;
            for (std::size_t k = g.first; k < std::min<std::size_t>(std::size_t(g.first) + g.count, m.indices.size()); ++k) {
                const auto v = m.indices[k];
                auto [it, fresh] = used.try_emplace(v, static_cast<std::uint32_t>(p.vertex_count()));
                if (fresh) {  // the game's right is +x, glTF's -x; the mirror keeps the order of the triangles (ship_fit.cpp, export_ship)
                    const auto w = at.apply({m.positions[v * 3], m.positions[v * 3 + 1], m.positions[v * 3 + 2]});
                    p.positions.insert(p.positions.end(), {-w[0], w[1], w[2]});
                    if (m.normals.size() == m.positions.size()) {
                        const auto n = at.rotate({m.normals[v * 3], m.normals[v * 3 + 1], m.normals[v * 3 + 2]});
                        p.normals.insert(p.normals.end(), {-n[0], n[1], n[2]});
                    }
                    if (m.colors.size() == m.vertex_count() * 4) {
                        p.colors.insert(p.colors.end(), m.colors.begin() + static_cast<std::ptrdiff_t>(v) * 4, m.colors.begin() + static_cast<std::ptrdiff_t>(v) * 4 + 4);
                        std::array<std::uint8_t, 4> mask{};
                        if (m.masks.size() == m.colors.size()) std::copy_n(m.masks.begin() + static_cast<std::ptrdiff_t>(v) * 4, 4, mask.begin());
                        if (paint_only_[static_cast<std::size_t>(worn)]) mask = {is_layer(g.material) ? std::uint8_t(0) : mask[0], 0, 0, 0};
                        p.masks.insert(p.masks.end(), mask.begin(), mask.end());
                    }
                    if (m.uvs.size() == m.vertex_count() * 2) p.uvs.insert(p.uvs.end(), {m.uvs[v * 2], m.uvs[v * 2 + 1]});
                }
                p.indices.push_back(it->second);
            }
            if (!p.indices.empty()) out.primitives.push_back(std::move(p));
        }
        if (out.primitives.empty()) return;
        GltfNode n;
        n.name = name, n.mesh = static_cast<int>(scene.meshes.size());
        scene.meshes.push_back(std::move(out));
        scene.nodes.push_back(std::move(n));
    }
    void point(const std::string& name, const Transform& at) {
        GltfNode n;
        n.name = name;
        n.translation = {-at.pos[0], at.pos[1], at.pos[2]};
        n.local[12] = -at.pos[0], n.local[13] = at.pos[1], n.local[14] = at.pos[2];
        scene.nodes.push_back(std::move(n));
    }
    void finish() {
        if (scene.meshes.empty()) throw MessageError({L("%1 has no visible geometry."), {utf8(file_.filename())}});
        auto first = [](const std::set<std::string>& all) {
            std::string some;
            std::size_t n = 0;
            for (auto& u : all)
                if (n++ < 5) some += (some.empty() ? "" : ", ") + u;
            return all.size() > 5 ? some + ", ..." : some;
        };
        if (!unknown_.empty()) scene.notes.push_back({L("Materials found neither in this mod nor in the game stay grey: %1"), {first(unknown_)}});
        if (!solid_.empty()) scene.notes.push_back({L("See-through materials of this mod become solid: %1"), {first(solid_)}});
    }
};

int Reader::inverted(int index) {
    auto [it, fresh] = inverted_.try_emplace(index, -1);
    if (!fresh) return it->second;
    Image img = decode_image(scene.images[static_cast<std::size_t>(index)].bytes);
    for (std::size_t i = 0; i + 3 < img.rgba.size(); i += 4)
        for (std::size_t k = 0; k < 3; ++k) img.rgba[i + k] = static_cast<std::uint8_t>(255 - img.rgba[i + k]);
    GltfImage out;
    out.name = scene.images[static_cast<std::size_t>(index)].name + "_rough";
    out.bytes = write_png(img);
    it->second = static_cast<int>(scene.images.size());
    scene.images.push_back(std::move(out));
    return it->second;
}

}  // namespace

GltfFile read_x4_scene(const std::filesystem::path& file, SceneFormat format, const GameFs* game) {
    Reader r(file, game);
    try {
        if (format == SceneFormat::Xmf) r.geometry();
        else r.component();
    } catch (const std::system_error&) {  // (a name in the file that is no UTF-8, or one the system cannot turn into a path)
        throw Error("component: a name in it is no path");
    }
    return std::move(r.scene);
}

}  // namespace x4
