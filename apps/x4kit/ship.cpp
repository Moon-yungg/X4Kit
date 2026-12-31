// x4kit-cli ship: own ship models in and out of the game (docs/SHIPS.md); mesh --rewrite, the proof of the XMF writer
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <format>
#include <iostream>
#include <map>
#include <set>
#include <mutex>
#include <cstdio>
#include <fstream>
#include <ranges>
#include <thread>

#include "commands.h"
#include "x4/model.h"
#include "x4/walkmap.h"
#include "x4/ani.h"
#include "x4/collision.h"
#include "x4/error.h"
#include "x4/extension.h"
#include "x4/scene.h"
#include "x4/entity.h"
#include "x4/index.h"
#include "x4/ship.h"
#include "x4/text.h"
#include "x4/xmf.h"

// every .xmf read and written again on all cores: must come out byte for byte (docs/formats/xmf.md, "Writing")
int xmf_rewrite(const x4::GameFs& fs, const std::string& filter) {
    std::vector<const x4::FileRef*> files;
    for (auto& [path, vf] : fs.files()) {
        if (!path.ends_with(".xmf") || path.find(filter) == path.npos) continue;
        const auto& f = vf.base ? *vf.base : vf.patches.back();
        if (f.size) files.push_back(&f);
    }
    const auto t0 = std::chrono::steady_clock::now();
    std::atomic<std::size_t> next = 0, same = 0, content = 0;
    std::atomic<std::uint64_t> bytes = 0;
    std::mutex out;
    std::size_t shown = 0;
    auto work = [&] {
        for (std::size_t i; (i = next++) < files.size();) {
            const auto& f = *files[i];
            std::string wrong;
            try {
                const auto b = fs.read(f);
                bytes += b.size();
                const auto read = x4::read_xmf(b);
                const auto w = x4::write_xmf(read);
                if (w == b) {
                    ++same;
                    continue;
                }
                std::size_t at = 0;
                while (at < w.size() && at < b.size() && w[at] == b[at]) ++at;
                const auto again = x4::read_xmf(w);
                bool equal = again.buffers.size() == read.buffers.size();
                for (std::size_t k = 0; equal && k < read.buffers.size(); ++k) equal = again.buffers[k].data == read.buffers[k].data;
                content += equal;
                wrong = std::format("differs from byte {} of {} (written {}; the geometry is {})", at, b.size(), w.size(), equal ? "the same" : "NOT the same");
            } catch (const std::exception& e) {
                wrong = e.what();
            }
            std::lock_guard lock(out);
            if (++shown <= 40) std::cout << f.path << ": " << wrong << "\n";
        }
    };
    std::vector<std::jthread> threads;
    for (unsigned i = 0; i < std::max(1u, std::thread::hardware_concurrency() * 3 / 4); ++i) threads.emplace_back(work);
    threads.clear();
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::cout << std::format("{} of {} XMF files written byte for byte, {} more with the same geometry; {:.2f} GB in {:.0f} s\n", same.load(),
                             files.size(), content.load(), bytes / 1e9, secs);
    return same == files.size() ? 0 : 1;
}

// every .ani read and written again: must come out byte for byte (docs/formats/ani.md)
int ani_rewrite(const x4::GameFs& fs, const std::string& filter) {
    std::size_t files = 0, same = 0, tracks = 0, keys = 0;
    for (auto& [path, vf] : fs.files()) {
        if (!path.ends_with(".ani") || path.find(filter) == path.npos) continue;
        const auto& f = vf.base ? *vf.base : vf.patches.back();
        if (!f.size) continue;
        ++files;
        try {
            const auto b = fs.read(f);
            const auto read = x4::read_ani(b);
            tracks += read.size();
            for (auto& t : read)
                for (auto& k : t.keys) keys += k.size();
            if (x4::write_ani(read) == b) ++same;
            else std::cout << path << ": written differently\n";
        } catch (const std::exception& e) {
            std::cout << path << ": " << e.what() << "\n";
        }
    }
    std::cout << std::format("{} of {} .ani files written byte for byte, {} tracks, {} keys\n", same, files, tracks, keys);
    return same == files ? 0 : 1;
}

// every part's collision shapes worked out from its collision mesh and set against the game's (docs/formats/jcs.md)
int jcs_check(const x4::GameFs& fs, const std::string& filter) {
    const int version = std::atoi(fs.game_version().c_str());
    std::vector<std::string> stems;
    for (auto& [path, vf] : fs.files())
        if (path.ends_with("-hull.jcs") && path.find(filter) != path.npos) stems.push_back(path.substr(0, path.size() - 9));
    std::atomic<std::size_t> next = 0;
    std::mutex lock;
    std::map<std::string, std::pair<std::size_t, std::string>> facts;
    auto fact = [&](std::string what, const std::string& example) {
        std::lock_guard g(lock);
        auto& f = facts[std::move(what)];
        if (!f.first++) f.second = example;
    };
    auto read = [&](const std::string& path) -> std::vector<std::uint8_t> {
        const auto* vf = fs.find(path);
        if (!vf) return {};
        const auto& f = vf->base ? *vf->base : vf->patches.back();
        return f.size ? fs.read(f) : std::vector<std::uint8_t>{};
    };
    auto work = [&] {
        for (std::size_t i; (i = next++) < stems.size();) {
            const auto& stem = stems[i];
            const auto hull = read(stem + "-hull.jcs"), mesh = read(stem + "-mesh.jcs"), c0 = read(stem + "-collision.xmf");
            const auto c1 = read(stem + "-collision1.xmf");
            if (hull.empty()) continue;
            try {
                fact(std::format("layout of {}: hull", x4::jcs_layout(hull)), stem);
                if (x4::jcs_for(x4::jcs_for(hull, 800), version) != hull) fact("hull: not the same after going to 8.00 and back", stem);
                if (!mesh.empty() && x4::jcs_for(x4::jcs_for(mesh, 800), version) != mesh) fact("mesh: not the same after going to 8.00 and back", stem);
                const auto h = x4::read_trusted_jcs(hull);
                fact(std::format("hull: type {}{}", h.type, h.type == 7 ? std::format(" (compound of {:3})", h.children) : ""), stem);
                if (c0.empty()) {
                    fact("hull: no collision mesh", stem);
                    continue;
                }
                const auto m0 = x4::xmf_mesh(x4::read_xmf(c0));
                if (h.type == 7) {  // as many pieces as the collision mesh has parts that share no corner?
                    std::vector<std::uint32_t> up(m0.vertex_count());
                    for (std::uint32_t k = 0; k < up.size(); ++k) up[k] = k;
                    auto root = [&](std::uint32_t k) { while (up[k] != k) k = up[k] = up[up[k]]; return k; };
                    std::map<std::array<float, 3>, std::uint32_t> at;
                    for (std::uint32_t k = 0; k < up.size(); ++k) {
                        auto [it, fresh] = at.try_emplace({m0.positions[k * 3], m0.positions[k * 3 + 1], m0.positions[k * 3 + 2]}, k);
                        if (!fresh) up[root(k)] = root(it->second);
                    }
                    for (std::size_t k = 0; k + 2 < m0.indices.size(); k += 3) up[root(m0.indices[k])] = root(m0.indices[k + 1]), up[root(m0.indices[k + 2])] = root(m0.indices[k + 1]);
                    std::set<std::uint32_t> parts;
                    for (std::uint32_t k = 0; k < up.size(); ++k) parts.insert(root(k));
                    fact(parts.size() == h.children ? "compound: one piece per separate part of the collision mesh" : std::format("compound: {} pieces than the mesh has separate parts", h.children > parts.size() ? "more" : "fewer"), std::format("{} {} of {}", stem, h.children, parts.size()));
                }
                if (h.type == 6) {
                    const auto own = x4::jcs_for(x4::write_hull_jcs({m0.positions}), version);
                    std::size_t off = 0;
                    if (own.size() == hull.size())
                        for (std::size_t k = 0; k < own.size(); ++k) off += own[k] != hull[k];
                    fact(own.size() != hull.size() ? "hull: another size" : off == 0 ? "hull: the same bytes" : off <= 8 ? "hull: the same but for rounding (up to 8 bytes)" : "hull: the same size, other bytes", stem);
                }
                if (mesh.empty()) {
                    fact("mesh: none", stem);
                    continue;
                }
                const auto m = x4::read_trusted_jcs(mesh);
                const auto m1 = c1.empty() ? m0 : x4::xmf_mesh(x4::read_xmf(c1));
                const auto own = x4::jcs_for(x4::write_mesh_jcs(m1.positions, m1.indices), version);
                const auto o = x4::read_trusted_jcs(own);
                bool box = true;
                for (std::size_t k = 0; k < 3; ++k) box &= std::abs(o.min[k] - m.min[k]) < 1e-3f * (1 + std::abs(m.min[k])) && std::abs(o.max[k] - m.max[k]) < 1e-3f * (1 + std::abs(m.max[k]));
                if (o.triangles != m.triangles) fact(std::format("mesh: {}", m.triangles == x4::read_trusted_jcs(x4::write_mesh_jcs(m0.positions, m0.indices)).triangles ? "from collision, not collision1" : c1.empty() ? "fewer triangles than collision has" : "neither"), std::format("{} game {} ours {} of {}", stem, m.triangles, o.triangles, m1.indices.size() / 3));
                fact(own == mesh ? "mesh: the same bytes"
                     : o.triangles == m.triangles && box ? std::format("mesh: the same triangle count and box, {}", own.size() == mesh.size() ? "same size" : "sorted differently")
                                                         : "mesh: another triangle count or box",
                     stem);
            } catch (const std::exception& e) {
                fact(std::string("failed: ") + e.what(), stem);
            }
        }
    };
    std::vector<std::jthread> threads;
    for (unsigned i = 0; i < std::max(1u, std::thread::hardware_concurrency() * 3 / 4); ++i) threads.emplace_back(work);
    threads.clear();
    for (auto& [what, n] : facts) std::cout << std::format("{:6}  {}   e.g. {}\n", n.first, what, n.second);
    return 0;
}

// what X4Kit reads from a model file of any format: the import's first step, shown alone
int cmd_scene(const CommandLine& a, const x4::GameFsOptions& options) {
    if (a.pos.size() < 2) throw x4::Error("usage: scene <model.glb|.gltf|.fbx|.obj|.xmf|.xml> [--allow-outside] [--no-game]");
    x4::SceneOptions o;
    o.allow_outside = a.has("allow-outside");
    o.clips = a.has("clips");
    std::unique_ptr<x4::GameFs> game;
    if (const auto e = x4::utf8_path(a.pos[1]).extension(); (e == ".xmf" || e == ".xml") && !a.has("no-game")) game = x4::GameFs::open(options), o.game = game.get();  // (its materials may be the game's)
    const auto t0 = std::chrono::steady_clock::now();
    const auto g = x4::read_scene(x4::utf8_path(a.pos[1]), o);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    const auto global = x4::gltf_global(g);
    std::size_t tris = 0, verts = 0;
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    for (std::size_t n = 0; n < g.nodes.size(); ++n) {
        if (g.nodes[n].mesh < 0) continue;
        const auto& m = global[n];
        for (auto& p : g.meshes[static_cast<std::size_t>(g.nodes[n].mesh)].primitives) {
            tris += p.indices.size() / 3, verts += p.vertex_count();
            for (std::size_t i = 0; i < p.vertex_count(); ++i)
                for (int k = 0; k < 3; ++k) {
                    const float v = m[k] * p.positions[i * 3] + m[4 + k] * p.positions[i * 3 + 1] + m[8 + k] * p.positions[i * 3 + 2] + m[12 + k];
                    lo[k] = std::min(lo[k], v), hi[k] = std::max(hi[k], v);
                }
        }
    }
    std::cout << std::format("{} ({}), read in {:.0f} ms\n{} nodes, {} meshes, {} vertices, {} triangles, {} materials, {} pictures, {} skins{}\n",
                             a.pos[1], g.generator, ms, g.nodes.size(), g.meshes.size(), verts, tris, g.materials.size(), g.images.size(),
                             g.skins.size(), x4::scene_has_skeleton(g) ? " (a skeleton with weights)" : "");
    if (tris) std::cout << std::format("size {:.3f} x {:.3f} x {:.3f} m, from ({:.3f}, {:.3f}, {:.3f})\n", hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2], lo[0], lo[1], lo[2]);
    for (auto& m : g.materials) {
        auto pic = [&](int i) { return i < 0 ? std::string("-") : g.images[static_cast<std::size_t>(i)].name + (g.images[static_cast<std::size_t>(i)].bytes.empty() ? " (missing)" : ""); };
        std::cout << std::format("  material {}: colour {:.2f} {:.2f} {:.2f}, base {}, normal {}, roughness {}, metal {}, glow {}{}\n", m.name, m.base_color[0], m.base_color[1],
                                 m.base_color[2], pic(m.base_image), pic(m.normal_image), pic(m.roughness_image >= 0 ? m.roughness_image : m.metal_rough_image),
                                 pic(m.metallic_image), pic(m.emissive_image), m.alpha ? ", see-through" : "");
    }
    for (auto& c : g.clips) {
        float end = 0;
        for (auto& ch : c.channels) end = std::max(end, ch.times.empty() ? 0.0f : ch.times.back());
        std::cout << std::format("  clip {}: {} channels, {:.2f} s\n", c.name, c.channels.size(), end);
    }
    for (auto& n : g.notes) std::cout << "note: " << n.str() << "\n";
    return 0;
}

// ---- x4kit-cli ship: import, export, list, remove (docs/SHIPS.md) ----

namespace {

struct Views {
    std::shared_ptr<const x4::GameFs> with, without;
    std::shared_ptr<const x4::AssetIndex> index;
    std::unique_ptr<x4::EntityStore> store;
    std::filesystem::path folder;
    std::string project;
};

Views open_views(const x4::GameFsOptions& options, bool need_project) {
    Views v;
    const auto views = x4::open_views(options);
    v.with = views.with;
    v.without = views.without;
    v.project = views.project;
    if (options.extension_folders.size() == 1) {
        v.folder = options.extension_folders[0];
    } else if (need_project) {
        throw x4::Error("name the mod: --project <folder>");
    }
    v.index = std::make_shared<x4::AssetIndex>(x4::AssetIndex::load(*v.with));
    auto texts = [known = std::make_shared<std::map<int, std::shared_ptr<const x4::TextDb>>>(), game = v.with](int l) {
        auto& t = (*known)[l];
        if (!t) t = std::make_shared<x4::TextDb>(x4::TextDb::load(*game, l));
        return t;
    };
    v.store = std::make_unique<x4::EntityStore>(v.with, v.without, v.index, v.project, texts);
    return v;
}

std::vector<std::string> option_values(const CommandLine& a, const std::string& name) {
    std::vector<std::string> out;
    std::string at;
    for (char c : a.get(name) + "\n") {
        if (c != '\n') at += c;
        else if (!at.empty()) out.push_back(std::exchange(at, {}));
    }
    return out;
}

void print_points(const std::vector<x4::ShipPoint>& points) {
    for (auto& p : points)
        std::cout << std::format("  {:<8} {:<34} ({:8.2f} {:8.2f} {:8.2f}){}\n", x4::to_string(p.kind), p.name, p.place.pos[0], p.place.pos[1], p.place.pos[2],
                                 p.partner.empty() ? "" : "  pairs with " + p.partner);
}
void print_parts(const std::vector<x4::WeaponPart>& parts) {
    for (auto& p : parts) std::cout << std::format("  part     {:<34} {}{}\n", p.name, x4::to_string(p.role) + (p.motion.empty() ? std::string() : " with " + p.motion), p.parent.empty() ? "" : ", on " + p.parent);
}

// of a template that keeps its working parts: what may give way, how many always stay, and what the checks keep free
void print_shell(const x4::ShipTemplate& t) {
    std::size_t works = 0;
    for (auto& p : t.shell) {
        if (p.what == x4::ShellPart::What::Works) {
            ++works;
            continue;
        }
        std::cout << std::format("  {:<8} {:<34} {:<6} {} triangles{}\n", x4::to_string(p.what), p.name, x4::to_string(p.fate), p.triangles, p.collides ? ", collides" : "");
    }
    if (works) std::cout << "  and " << works << " working parts that always stay\n";
    for (auto& z : t.zones)
        std::cout << std::format("  {:<8} {:<34} ({:8.2f} {:8.2f} {:8.2f})  {:.0f} x {:.0f} x {:.0f} m\n", x4::to_string(z.kind), z.name, z.place.pos[0], z.place.pos[1], z.place.pos[2],
                                 z.box.max[0] - z.box.min[0], z.box.max[1] - z.box.min[1], z.box.max[2] - z.box.min[2]);
}

// --kind ship|module|weapon|cockpit|pad; without it `otherwise`
x4::OwnKind kind_option(const CommandLine& a, x4::OwnKind otherwise) { return a.has("kind") ? x4::parse_own_kind(a.get("kind")) : otherwise; }

void print_fit(const x4::ShipFit& fit, const x4::ShipTemplate& like) {
    const auto& b = fit.bounds;
    std::cout << std::format("hull: {} triangles, {:.2f} x {:.2f} x {:.2f} m (template {:.2f} x {:.2f} x {:.2f} m), scale {:.4f}\n", fit.triangles,
                             b.max[0] - b.min[0], b.max[1] - b.min[1], b.max[2] - b.min[2], like.bounds.max[0] - like.bounds.min[0],
                             like.bounds.max[1] - like.bounds.min[1], like.bounds.max[2] - like.bounds.min[2], fit.scale);
    print_points(fit.points);
    print_parts(fit.parts);
    for (auto& p : fit.pieces) std::cout << std::format("  piece    {:<34} {} triangles, part {}\n", p.name, p.triangles, p.part);
    for (auto& c : fit.clips) {
        std::cout << std::format("  clip     {:<34} {:.1f} s, moves", c.name, c.seconds);
        for (auto& o : c.moves) std::cout << " " << o;
        std::cout << "\n";
    }
    for (auto& p : fit.own) std::cout << std::format("  moves    {:<34} {}, {:.1f} s, as {}{}\n", p.object, x4::to_string(p.when), p.seconds, p.part, p.clip.empty() ? "" : ", with " + p.clip);
    for (auto& n : fit.notes) std::cout << "note: " << n.str() << "\n";
    for (auto& c : fit.checks) std::cout << "check: " << c.str() << "\n";
}

x4::ShipImportOptions import_options(const CommandLine& a, const std::string& id) {
    x4::ShipImportOptions o;
    o.id = id;
    o.like = a.get("like");
    if (a.has("forward")) o.forward = x4::parse_axis(a.get("forward"));
    if (a.has("up")) o.up = x4::parse_axis(a.get("up"));
    o.fit = !a.has("no-fit");
    o.centre = !a.has("no-centre");
    if (a.has("scale")) o.scale = static_cast<float>(number_of(a.get("scale"), "--scale", 0, 1e9));
    if (a.has("max-texture")) o.max_texture = static_cast<float>(number_of(a.get("max-texture"), "--max-texture", 1, 65536));
    o.name = a.get("name");
    o.description = a.get("description");
    o.allow_outside = a.has("allow-outside");
    o.reset_places = a.has("reset-places");
    if (a.has("picture")) {
        std::ifstream f(x4::utf8_path(a.get("picture")), std::ios::binary);
        o.picture.assign(std::istreambuf_iterator<char>(f), {});
        if (o.picture.empty()) throw x4::Error("cannot read " + a.get("picture"));
    }
    for (auto& p : option_values(a, "point")) {  // name=x,y,z[,axis]
        const auto eq = p.rfind('=');
        if (eq == p.npos) throw x4::Error("--point <connection>=<x>,<y>,<z>[,<axis it looks along: +x -x +y -y +z -z>]");
        x4::Transform t;
        std::sscanf(p.c_str() + eq + 1, "%f,%f,%f", &t.pos[0], &t.pos[1], &t.pos[2]);
        if (std::count(p.begin() + static_cast<std::ptrdiff_t>(eq), p.end(), ',') == 3) t.rot = x4::looking_along(x4::parse_axis(p.substr(p.rfind(',') + 1)));
        o.points[p.substr(0, eq)] = t;
    }
    for (auto& p : option_values(a, "piece")) {  // node=part
        const auto eq = p.rfind('=');
        if (eq == p.npos) throw x4::Error("--piece <object of the model>=<moving part of the template>");
        o.pieces[p.substr(0, eq)] = p.substr(eq + 1);
    }
    // --move-clip "<animation of the file>=<when>[,reverse]"
    for (auto& p : option_values(a, "move-clip")) {
        const auto eq = p.rfind('=');
        if (eq == p.npos) throw x4::Error("--move-clip <animation of the model>=landing|always|travel|boost|script[,reverse]");
        auto when = p.substr(eq + 1);
        const bool reverse = when.ends_with(",reverse");
        if (reverse) when.resize(when.size() - 8);
        o.clips[p.substr(0, eq)] = {x4::parse_move_when(when), reverse};
    }
    // --move "<object>=<when>[,turn=x/y/z][,shift=x/y/z][,seconds=n]"
    for (auto& p : option_values(a, "move")) {
        const char* usage = "--move <object of the model>=landing|always|travel|boost|script[,turn=<x>/<y>/<z> degrees][,shift=<x>/<y>/<z> metres][,seconds=<n>]";
        std::vector<std::string> words;
        for (std::size_t at = 0; at <= p.size();) {
            const auto end = std::min(p.find(',', at), p.size());
            words.push_back(p.substr(at, end - at));
            at = end + 1;
        }
        const auto eq = words[0].rfind('=');
        if (eq == p.npos) throw x4::Error(usage);
        x4::OwnPose pose;
        pose.when = x4::parse_move_when(words[0].substr(eq + 1));
        for (std::size_t i = 1; i < words.size(); ++i) {
            auto three = [&](std::array<float, 3>& v) {
                if (std::sscanf(words[i].c_str() + words[i].find('=') + 1, "%f/%f/%f", &v[0], &v[1], &v[2]) != 3) throw x4::Error(usage);
            };
            if (words[i].starts_with("turn=")) three(pose.turn);
            else if (words[i].starts_with("shift=")) three(pose.shift);
            else if (words[i].starts_with("seconds=")) pose.seconds = static_cast<float>(number_of(words[i].substr(8), "seconds", 0.1, x4::kMaxMoveSeconds));
            else throw x4::Error(usage);
        }
        o.poses[words[0].substr(0, eq)] = pose;
    }
    o.bullet = a.get("bullet");
    o.factions = !a.has("no-factions");
    for (auto& p : option_values(a, "part")) {  // name=keep|solid|drop
        const auto eq = p.rfind('=');
        if (eq == p.npos) throw x4::Error("--part <part of the template>=keep|solid|drop");
        o.shell[p.substr(0, eq)] = x4::parse_shell_fate(p.substr(eq + 1));
    }
    o.cockpit = a.has("keep-cockpit");
    o.bare = a.has("bare"), o.invisible = a.has("invisible"), o.size = a.get("size");
    if (!o.size.empty() && ((o.size != "s" && o.size != "m") || !(o.bare || o.invisible))) throw x4::Error("--size s|m is for a landing pad with --bare or --invisible");
    o.ships = option_values(a, "for");
    return o;
}

}  // namespace

int cmd_ship(const CommandLine& a, const x4::GameFsOptions& options) {
    const std::string sub = a.pos.size() > 1 ? a.pos[1] : "";
    if (sub == "templates") {
        auto v = open_views(options, false);
        auto db = x4::TextDb::load(*v.with, 44);
        const auto kind = kind_option(a, x4::OwnKind::Ship);
        for (auto& c : x4::ship_templates(*v.with, *v.index, kind))
            std::cout << (kind == x4::OwnKind::Ship ? "" : c.cls + "\t") << c.size << "\t" << c.ware << "\t" << x4::resolve_text(db, c.name) << (c.bullet.empty() ? "" : "\t" + c.bullet) << "\n";
        return 0;
    }
    if (sub == "points" && a.pos.size() > 2) {
        auto v = open_views(options, false);
        const auto made_from = x4::own_cockpits(v.folder);
        const auto t = x4::read_ship_template(*v.with, *v.index, a.pos[2], kind_option(a, x4::own_kind_of(*v.with, *v.index, a.pos[2])), made_from);
        std::cout << std::format("{} ({}), component {}, hull {} triangles, {:.2f} x {:.2f} x {:.2f} m\n", t.ware, t.macro, t.component, t.hull.indices.size() / 3,
                                 t.bounds.max[0] - t.bounds.min[0], t.bounds.max[1] - t.bounds.min[1], t.bounds.max[2] - t.bounds.min[2]);
        print_points(t.points);
        print_parts(t.parts);
        if (t.around) print_shell(t);
        if (t.kind == x4::OwnKind::Cockpit && t.cls.starts_with("ship_"))
            for (auto& s : x4::ships_like(*v.store, t.component, made_from)) std::cout << "  ship     " << s << "\n";
        if (!t.bullet.empty()) std::cout << "  fires " << t.bullet << "\n";
        return 0;
    }
    if (sub == "walk" && a.pos.size() > 2) {  // where people can walk, as the game reckons it (docs/MODELS.md, "Own floors")
        auto v = open_views(options, false);
        std::string macro = a.pos[2];
        const auto wares = v.with->merge_xml("libraries/wares.xml").doc;
        for (auto w : wares->document_element().children("ware"))
            if (macro == w.attribute("id").value()) macro = w.child("component").attribute("ref").value();
        const auto t0 = std::chrono::steady_clock::now();
        x4::ModelOptions with;
        with.collision = with.connected = true, with.loadout = "none";
        const auto model = x4::load_model(*v.with, *v.index, macro, with);
        const auto pieces = x4::walk_pieces(model);
        const auto map = x4::walk_map(pieces, x4::walk_rules(*v.with));
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        std::cout << std::format("{}: {} collision meshes, {} areas, {:.0f} ms\n", macro, pieces.size(), map.areas.size(), ms);
        const auto number = [&](const x4::WalkArea& area) { return &area - map.areas.data() + 1; };
        for (auto& area : map.areas) {
            if (number(area) > 40) break;
            std::cout << std::format("{:3} {:9.1f} m2  ({:.1f} {:.1f} {:.1f}) to ({:.1f} {:.1f} {:.1f})\n", number(area), area.size, area.box.min[0], area.box.min[1], area.box.min[2], area.box.max[0], area.box.max[1],
                                     area.box.max[2]);
            for (auto& [piece, size] : area.pieces) std::cout << std::format("      {:9.1f} m2  on {}\n", size, pieces[piece].name);
        }
        for (auto& at : option_values(a, "point")) {  // x,y,z: the area there
            std::array<float, 3> p{};
            if (std::sscanf(at.c_str(), "%f,%f,%f", &p[0], &p[1], &p[2]) != 3) throw x4::Error("--point <x>,<y>,<z>");
            const int found = map.at(p);
            std::cout << std::format("at {}: {}\n", at, found < 0 ? std::string("no ground") : std::format("area {}", found + 1));
        }
        return 0;
    }
    if (sub == "export" && a.pos.size() > 2) {
        if (!a.has("o")) throw x4::Error("usage: ship export <ware|macro> -o out.glb");
        auto v = open_views(options, false);
        const auto g = x4::export_ship(*v.with, *v.index, a.pos[2], kind_option(a, x4::own_kind_of(*v.with, *v.index, a.pos[2])), x4::own_cockpits(v.folder), a.has("bare"));
        const auto bytes = x4::write_glb(g);
        x4::write_file(x4::utf8_path(a.get("o")), bytes);
        std::size_t points = 0;
        for (auto& n : g.nodes) points += n.mesh < 0;
        std::cout << a.get("o") << ": " << g.meshes.size() << " meshes, " << points << " points, " << g.images.size() << " pictures, " << bytes.size() << " bytes\n";
        return 0;
    }
    if (sub == "list") {
        auto v = open_views(options, true);
        for (auto& s : x4::project_models(v.folder))
            std::cout << (s.kind == x4::OwnKind::Ship ? "" : std::string(x4::to_string(s.kind)) + "\t") << s.id << "\t" << s.ware << "\tlike " << s.like << "\t" << s.source << "\t" << s.triangles << " triangles\n";
        return 0;
    }
    if (sub == "remove" && a.pos.size() > 2) {
        auto v = open_views(options, true);
        // a module or weapon by its id alone, unless a ship has the same
        auto kind = x4::OwnKind::Ship;
        for (auto& s : x4::project_models(v.folder) | std::views::reverse)
            if (s.id == a.pos[2]) kind = s.kind;
        x4::remove_ship(*v.store, *v.without, v.folder, a.pos[2], kind_option(a, kind));
        std::cout << "removed " << a.pos[2] << "\n";
        return 0;
    }
    if (sub == "import" && (a.pos.size() > 2 || a.has("invisible"))) {
        if (!a.has("as") || !a.has("like")) throw x4::Error("usage: ship import <model> --project <mod> --as <id> --like <ship, module or weapon ware, bridge or room macro> [--forward +z] [--up +y] ...");
        auto v = open_views(options, !a.has("dry-run"));
        auto o = import_options(a, a.get("as"));
        if (o.invisible && a.pos.size() > 2) throw x4::Error("an invisible pad takes no model");
        const auto file = x4::utf8_path(o.invisible ? "" : a.pos[2]);
        const auto t0 = std::chrono::steady_clock::now();
        x4::SceneOptions so;
        so.allow_outside = o.allow_outside, so.clips = true, so.game = v.with.get();
        const auto model = o.invisible ? x4::GltfFile() : x4::read_scene(file, so);
        const auto like = x4::pad_template(x4::read_ship_template(*v.with, *v.index, o.like, kind_option(a, x4::own_kind_of(*v.with, *v.index, o.like)), x4::own_cockpits(v.folder)), o);
        if ((o.bare || o.invisible) && like.kind != x4::OwnKind::Pad) throw x4::Error("--bare and --invisible are for landing pads");
        if (!o.bullet.empty()) x4::weapon_bullet(*v.with, *v.index, o.bullet, like);  // (fails before the work starts)
        for (auto& [piece, part] : o.pieces)
            if (like.around && like.kind == x4::OwnKind::Module) {
                if (part != x4::kFloorPart && part != x4::kHullPart) throw x4::Error("--piece <object of the model>=floor|hull");
            } else if (std::none_of(like.parts.begin(), like.parts.end(), [&](auto& p) { return p.name == part; })) {
                throw x4::Error("the template has no part " + part + " (ship points " + o.like + ")");
            }
        for (auto& [part, fate] : o.shell)
            if (std::none_of(like.shell.begin(), like.shell.end(), [&](auto& p) { return p.name == part && p.what != x4::ShellPart::What::Works; }))
                throw x4::Error("the template has no part " + part + " that may be chosen (ship points " + o.like + ")");
        // named empties in the model (as `ship export` writes them) place points exactly
        const auto asked = o;
        x4::place_named_points(model, like, o);
        const auto fit = x4::fit_ship(model, like, o);
        print_fit(fit, like);
        if (a.has("dry-run")) return 0;
        auto files = x4::import_ship(*v.store, *v.with, v.store->project_dir(), model, like, o, [](std::size_t d, std::size_t n) { std::cerr << "\r" << d << "/" << n << std::flush; });
        std::cerr << "\n";
        x4::ProjectShip notes;
        notes.id = o.id, notes.ware = files.ware, notes.like = like.ware, notes.options = asked, notes.triangles = fit.triangles;
        if (!o.invisible) {
            std::error_code ec;
            notes.source = std::filesystem::absolute(file, ec).u8string() | std::ranges::to<std::string>();
            notes.source_size = std::filesystem::file_size(file, ec);
            notes.source_time = std::filesystem::last_write_time(file, ec).time_since_epoch().count();
        }
        for (auto& n : files.notes) std::cout << "note: " << n.str() << "\n";
        const auto written = x4::write_ship(*v.without, v.folder, files, notes);
        for (auto& w : written) std::cout << "  " << w << "\n";
        std::cout << std::format("{} as {} ({}), {} files in {:.1f} s\n", o.invisible ? "an invisible pad" : a.pos[2], files.ware, files.macro.empty() ? "a component" : files.macro, written.size(),
                                 std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
        return 0;
    }
    throw x4::Error("usage: ship import|export|points|walk|templates|list|remove ... (docs/CLI.md, \"Ships\")");
}

// how the game's meshes hold their tangent frame, counted over its files: the tangent against u, and the normal's
// fourth byte the sign that turns cross(normal, tangent) along v (what the ship import writes; docs/formats/xmf.md)
int xmf_frames(const x4::GameFs& fs, const std::string& filter) {
    std::size_t files = 0, tris = 0, t_against_u = 0, b_along_v = 0, b_along_v_inverted = 0;
    for (auto& [path, vf] : fs.files()) {
        if (!path.ends_with("-lod0.xmf") || path.find(filter) == path.npos || !vf.base) continue;
        try {
            const auto f = x4::read_xmf(fs.read(vf.base ? *vf.base : vf.patches.back()));
            const x4::XmfBuffer* vb = nullptr;
            std::uint32_t on = 0, ot = 0, ou = 0;
            bool n = false, t = false, u = false;
            for (auto& b : f.buffers)
                for (auto& e : b.elements) {
                    if (e.usage == x4::kNormal && e.type == x4::kD3dColor) vb = &b, on = e.offset, n = true;
                    if (e.usage == x4::kTangent && e.type == x4::kD3dColor) ot = e.offset, t = true;
                    if (e.usage == x4::kTexcoord && e.usage_index == 0 && e.type == x4::kFloat2) ou = e.offset, u = true;
                }
            if (!vb || !n || !t || !u) continue;
            const auto m = x4::xmf_mesh(f);
            ++files;
            auto frame = [&](std::uint32_t v, std::uint32_t off) {
                const std::uint8_t* p = vb->data.data() + std::size_t(v) * vb->item_size + off;
                return std::array<float, 4>{p[2] / 127.5f - 1, p[1] / 127.5f - 1, p[0] / 127.5f - 1, p[3] / 127.5f - 1};
            };
            (void)ou;
            for (std::size_t k = 0; k + 2 < m.indices.size(); k += 3) {
                const std::uint32_t i[3] = {m.indices[k], m.indices[k + 1], m.indices[k + 2]};
                float e1[3], e2[3];
                for (int c = 0; c < 3; ++c) e1[c] = m.positions[i[1] * 3 + c] - m.positions[i[0] * 3 + c], e2[c] = m.positions[i[2] * 3 + c] - m.positions[i[0] * 3 + c];
                const float s1 = m.uvs[i[1] * 2] - m.uvs[i[0] * 2], t1 = m.uvs[i[1] * 2 + 1] - m.uvs[i[0] * 2 + 1];
                const float s2 = m.uvs[i[2] * 2] - m.uvs[i[0] * 2], t2 = m.uvs[i[2] * 2 + 1] - m.uvs[i[0] * 2 + 1];
                const float det = s1 * t2 - s2 * t1;
                if (std::abs(det) < 1e-10f) continue;
                float du[3], dv[3];
                for (int c = 0; c < 3; ++c) du[c] = (e1[c] * t2 - e2[c] * t1) / det, dv[c] = (e2[c] * s1 - e1[c] * s2) / det;
                const auto N = frame(i[0], on), T = frame(i[0], ot);
                const float B[3] = {(N[1] * T[2] - N[2] * T[1]) * (N[3] >= 0 ? 1.0f : -1.0f), (N[2] * T[0] - N[0] * T[2]) * (N[3] >= 0 ? 1.0f : -1.0f),
                                    (N[0] * T[1] - N[1] * T[0]) * (N[3] >= 0 ? 1.0f : -1.0f)};
                ++tris;
                t_against_u += T[0] * du[0] + T[1] * du[1] + T[2] * du[2] < 0;
                b_along_v += B[0] * dv[0] + B[1] * dv[1] + B[2] * dv[2] > 0;
                b_along_v_inverted += -(B[0] * dv[0] + B[1] * dv[1] + B[2] * dv[2]) > 0;
            }
        } catch (const std::exception&) {
        }
    }
    std::cout << std::format("{} files, {} triangles with texture coordinates: tangent against u {:.2f} %, cross(N, T) * sign(normal w) along v {:.2f} % "
                             "(the opposite sign: {:.2f} %)\n",
                             files, tris, 100.0 * t_against_u / std::max<std::size_t>(tris, 1), 100.0 * b_along_v / std::max<std::size_t>(tris, 1),
                             100.0 * b_along_v_inverted / std::max<std::size_t>(tris, 1));
    return 0;
}
