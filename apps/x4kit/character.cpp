// x4kit-cli character: game characters out to glTF and own models back in (docs/CHARACTERS.md)
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <format>
#include <fstream>
#include <iostream>
#include <set>
#include <utility>

#include "commands.h"
#include "x4/character.h"
#include "x4/error.h"
#include "x4/extension.h"
#include "x4/xac.h"

namespace {

// every actor the game has, read and written again: the writer's proof (docs/formats/xac.md)
int check(x4::GameFs& fs, const std::string& filter) {
    std::size_t files = 0, same = 0, lods = 0, lods_same = 0;
    std::uint64_t bytes = 0;
    auto t0 = std::chrono::steady_clock::now();
    auto round = [&](const std::vector<std::uint8_t>& b, const std::string& name) {
        try {
            auto a = x4::read_xac(b);
            auto w = x4::write_xac(a);
            if (w == b) {
                // what a hand-made actor gets must be what the game's files have: chunk order and derived counts
                return std::pair(true, std::move(a));
            }
            std::size_t at = 0;
            while (at < w.size() && at < b.size() && w[at] == b[at]) ++at;
            std::cout << std::format("DIFFERS {}: {} bytes, written {}, first difference at {}\n", name, b.size(), w.size(), at);
        } catch (const std::exception& e) {
            std::cout << "FAILED " << name << ": " << e.what() << "\n";
        }
        return std::pair(false, x4::XacActor{});
    };
    std::map<std::string, std::size_t> facts;
    std::size_t max_bones = 0, max_vertices = 0, max_triangles = 0;
    std::string max_path;
    for (auto& [path, vf] : fs.files()) {
        if (!path.ends_with(".xac") || path.find(filter) == path.npos) continue;
        const auto& f = vf.patches.empty() ? *vf.base : vf.patches.back();
        if (f.size == 0) continue;  // deleted
        auto b = fs.read(f);
        bytes += b.size();
        ++files;
        auto [ok, a] = round(b, path);
        same += ok;
        ++facts[std::format("{} LOD chunks", a.lods.size())];
        for (auto& l : a.lods) {
            ++lods;
            lods_same += round(l.file, std::format("{} LOD {}", path, l.level)).first;
        }
        std::size_t roots = 0, influences = 0;
        std::vector<std::uint32_t> children(a.nodes.size());
        for (auto& n : a.nodes) n.parent < 0 ? void(++roots) : void(++children[static_cast<std::size_t>(n.parent)]);
        facts["root count is the nodes without a parent"] += roots == a.root_nodes;
        bool counts = true, sorted = true;
        for (std::size_t i = 0; i < a.nodes.size(); ++i) {
            counts &= children[i] == a.nodes[i].children;
            sorted &= a.nodes[i].parent < static_cast<std::int32_t>(i);
        }
        facts["child counts match"] += counts;
        facts["parents come before children"] += sorted;
        bool layer = true, bones = true, local = true, sum = true;
        for (auto& m : a.materials)
            for (auto& l : m.layers) layer &= l.material < a.materials.size() && &a.materials[l.material] == &m;
        for (auto& s : a.skins) {
            std::vector<char> used(a.nodes.size());
            for (auto& w : s.table) used[w.bone] = 1;
            local &= static_cast<std::size_t>(std::count(used.begin(), used.end(), 1)) == s.local_bones;
            for (auto& g : s.range_table) {
                influences = std::max<std::size_t>(influences, g.count);
                float total = 0;
                for (std::uint32_t i = 0; i < g.count; ++i) total += s.table[g.first + i].weight;
                sum &= g.count == 0 || std::abs(total - 1) < 1e-3f;
            }
            for (auto& m : a.meshes)
                for (auto& sm : m.submeshes)
                    if (m.node == s.node)
                        for (auto x : sm.bone_ids) bones &= used[x] != 0;
        }
        facts["texture layers name their own material"] += layer;
        facts["skins count the bones they use"] += local;
        facts["weights sum to 1"] += sum;
        facts["submesh bones occur in the skin"] += bones;
        ++facts[std::format("at most {:2} influences a vertex", influences)];
        std::size_t tris = 0;
        for (auto& m : a.meshes) tris += m.collision ? 0 : m.index_count / 3;
        if (tris > max_triangles) max_triangles = tris, max_path = path;
        std::string order;
        for (auto& c : a.chunks) {
            auto t = std::to_string(c.type);
            if (!order.ends_with(" " + t)) order += " " + t;
        }
        ++facts["chunk order" + order];
        for (auto& m : a.meshes) {
            std::string sig = "mesh layers";
            for (auto& at : m.attributes) sig += std::format(" {}/{}", at.type, int(at.flags[0]));
            ++facts[sig];
            if (m.range_count > m.vertex_count) ++facts["meshes with more original than render vertices"];
            for (auto& s : m.submeshes)
                if (s.vertex_count > 65535) ++facts["submeshes over 65535 vertices"];
            for (auto& s : m.submeshes) {
                max_bones = std::max(max_bones, s.bone_ids.size());
                max_vertices = std::max<std::size_t>(max_vertices, s.vertex_count);
                if (s.bone_ids.size() > 50) ++facts["submeshes over 50 bones"];
                if (s.bone_ids.size() == 50) ++facts["submeshes with 50 bones"];
            }
        }
    }
    double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    for (auto& [k, n] : facts) std::cout << std::format("{:6}  {}\n", n, k);
    std::cout << std::format("largest submesh: {} bones, {} vertices; largest actor: {} triangles ({})\n", max_bones, max_vertices, max_triangles, max_path);
    std::cout << std::format("{} of {} actors written byte for byte, {} of {} LOD actors inside them; {:.1f} MB in {:.1f} s\n",
                             same, files, lods_same, lods, bytes / 1e6, secs);
    return same == files && lods_same == lods ? 0 : 1;
}

std::string option(const CommandLine& a, const std::string& name) {
    auto v = a.get(name);
    while (!v.empty() && v.back() == '\n') v.pop_back();
    return v;
}

// a repeated option's values, each also a comma-separated list
std::vector<std::string> values(const CommandLine& a, const std::string& name, bool commas = true) {
    std::vector<std::string> out;
    std::string at;
    for (char c : a.get(name) + "\n") {
        if (c != '\n' && !(commas && c == ',')) at += c;
        else if (!at.empty()) out.push_back(std::exchange(at, {}));
    }
    return out;
}

std::vector<std::uint8_t> read_disk(const std::string& path) {
    std::ifstream f(x4::utf8_path(path), std::ios::binary);
    if (!f) throw x4::Error("cannot open " + path);
    return {std::istreambuf_iterator<char>(f), {}};
}

x4::CharacterMacro macro(const x4::GameFs& fs, const std::string& name) {
    auto m = x4::read_character_macro(*fs.merge_xml("libraries/character_macros.xml").doc, name);
    if (!m) throw x4::Error("no character macro " + name + " (character --find <text> lists them)");
    return *m;
}

// a file on disk, a game path, or a macro's model
x4::XacActor actor(const x4::GameFs& fs, const std::string& spec, const std::string& slot, std::string& where) {
    std::error_code ec;
    if (std::filesystem::is_regular_file(x4::utf8_path(spec), ec)) {
        where = spec;
        return x4::read_xac(read_disk(spec));
    }
    std::size_t choices = 1;
    auto a = x4::load_actor(fs, *fs.merge_xml("libraries/character_macros.xml").doc, spec, slot, where, &choices);
    if (choices > 1) std::cout << "the first of " << choices << " models the game picks from\n";
    return a;
}

// ---- are two actors the same model? Vertex and triangle order do not count, so an actor can be compared with what
// came back from another program ----

struct Corner {
    std::array<float, 12> v{};  // position, normal, texture coordinate, tangent
    std::map<std::string, float> weights;
    std::uint32_t node = 0, vertex = 0;
};
struct Triangle {
    std::array<Corner, 3> c;
    std::string material;
};

std::vector<Triangle> triangles(const x4::XacActor& a) {
    std::vector<Triangle> out;
    for (auto& m : a.meshes) {
        if (m.collision) continue;
        const x4::XacSkin* skin = nullptr;
        for (auto& s : a.skins)
            if (s.node == m.node && !s.collision) skin = &s;
        std::vector<Corner> corners(m.vertex_count);
        for (std::uint32_t i = 0; i < m.vertex_count; ++i) corners[i].node = m.node, corners[i].vertex = i;
        auto take = [&](std::uint32_t type, std::size_t comps, std::size_t to) {
            if (auto* at = m.attribute(type); at && at->size == comps * 4)
                for (std::size_t i = 0; i < corners.size(); ++i) std::memcpy(&corners[i].v[to], at->data.data() + i * at->size, comps * 4);
        };
        take(x4::kXacPosition, 3, 0);
        take(x4::kXacNormal, 3, 3);
        take(x4::kXacUv, 2, 6);
        take(x4::kXacTangent, 4, 8);
        if (auto* at = m.attribute(x4::kXacInfluenceRange); at && skin && at->size == 4)
            for (std::size_t i = 0; i < corners.size(); ++i) {
                std::uint32_t r = 0;
                std::memcpy(&r, at->data.data() + i * 4, 4);
                if (r >= skin->range_table.size()) continue;
                auto& g = skin->range_table[r];
                float sum = 0;
                for (std::uint32_t k = g.first; k < g.first + g.count; ++k) sum += skin->table[k].weight;
                for (std::uint32_t k = g.first; k < g.first + g.count; ++k)
                    if (skin->table[k].weight > 0) corners[i].weights[a.nodes[skin->table[k].bone].name] += skin->table[k].weight / (sum > 0 ? sum : 1);
            }
        if (x4::xac_rigid(a, m)) {  // in its node's space, tied to the bone above
            const auto g = x4::xac_global(a)[m.node];
            for (auto& c : corners) {
                const auto v = c.v;
                for (std::size_t from : {0, 3, 8}) {
                    double len = 0;
                    for (std::size_t k = 0; k < 3; ++k) {
                        c.v[from + k] = g[k] * v[from] + g[4 + k] * v[from + 1] + g[8 + k] * v[from + 2] + (from ? 0 : g[12 + k]);
                        len += c.v[from + k] * c.v[from + k];
                    }
                    for (std::size_t k = 0; from && len > 0 && k < 3; ++k) c.v[from + k] /= static_cast<float>(std::sqrt(len));
                }
                if (const int p = a.nodes[m.node].parent; p >= 0) c.weights = {{a.nodes[static_cast<std::size_t>(p)].name, 1.0f}};
            }
        }
        for (auto& s : m.submeshes)
            for (std::size_t i = 0; i + 2 < s.indices.size(); i += 3) {
                if (s.indices[i] == s.indices[i + 1] || s.indices[i + 1] == s.indices[i + 2] || s.indices[i] == s.indices[i + 2]) continue;
                Triangle t;
                for (std::size_t k = 0; k < 3; ++k) t.c[k] = corners[s.vertex_start + s.indices[i + k]];
                t.material = a.materials[s.material].name;
                out.push_back(std::move(t));
            }
    }
    return out;
}

// face shapes: what each does to a vertex (position in cm, normal)
using Moves = std::map<std::string, std::map<std::pair<std::uint32_t, std::uint32_t>, std::array<float, 6>>>;
Moves shapes(const x4::XacActor& a) {
    Moves out;
    for (auto& set : a.morphs)
        for (auto& t : set.targets) {
            auto& moves = out[t.name];
            for (auto& d : t.deforms)
                for (std::size_t i = 0; i < d.vertices.size(); ++i) {
                    std::array<float, 6> v{};
                    for (std::size_t k = 0; k < 3; ++k)
                        v[k] = d.min + d.positions[i * 3 + k] * ((d.max - d.min) / 65535), v[3 + k] = (d.normals[i * 3 + k] - 125.5f) / 127.5f;
                    moves.emplace(std::pair(d.node, d.vertices[i]), v);
                }
        }
    return out;
}

struct Comparison {
    std::size_t expected = 0, got = 0, missing = 0, material = 0, turned = 0;
    double position = 0, normal = 0, uv = 0, tangent = 0, weight = 0;  // largest differences
    std::size_t normal_off = 0, tangent_off = 0, uv_off = 0, weight_off = 0;
    std::size_t shapes = 0, shapes_got = 0, shape_off = 0;
    double shape = 0, shape_normal = 0;
    bool exact() const { return expected == got && !missing && !material && !turned && !uv_off && !weight_off && shapes == shapes_got && !shape_off; }
};

Comparison compare(const x4::XacActor& want, const x4::XacActor& have) {
    Comparison r;
    const auto a = triangles(want);
    auto b = triangles(have);
    const Moves shapes_a = shapes(want), shapes_b = shapes(have);
    std::set<std::string> names;
    for (auto& [n, m] : shapes_a) names.insert(n);
    for (auto& [n, m] : shapes_b) names.insert(n);
    r.shapes = shapes_a.size();
    r.shapes_got = shapes_b.size();
    std::set<std::array<std::uint32_t, 4>> seen;
    r.expected = a.size();
    r.got = b.size();
    constexpr double cell = 0.02;  // cm
    auto key = [&](const Triangle& t, int k) {
        return static_cast<std::int64_t>(std::floor((t.c[0].v[k] + t.c[1].v[k] + t.c[2].v[k]) / 3 / cell));
    };
    std::multimap<std::array<std::int64_t, 3>, std::size_t> grid;
    for (std::size_t i = 0; i < b.size(); ++i) grid.emplace(std::array{key(b[i], 0), key(b[i], 1), key(b[i], 2)}, i);
    auto off = [](const Corner& x, const Corner& y, int from, int n) {
        double s = 0;
        for (int k = from; k < from + n; ++k) s += (x.v[k] - y.v[k]) * (x.v[k] - y.v[k]);
        return std::sqrt(s);
    };
    for (auto& t : a) {
        // stacked triangles share a place: the one nearest in everything else is it
        double best = 1e30;
        auto best_at = grid.end();
        int best_turn = 0;
        for (int dx = -1; dx <= 1; ++dx)
            for (int dy = -1; dy <= 1; ++dy)
                for (int dz = -1; dz <= 1; ++dz) {
                    auto [lo, hi] = grid.equal_range({key(t, 0) + dx, key(t, 1) + dy, key(t, 2) + dz});
                    for (; lo != hi; ++lo)
                        for (int turn = 0; turn < 6; ++turn) {  // 0-2: the same winding, 3-5: turned round
                            double p = 0, rest = 0;
                            for (int k = 0; k < 3; ++k) {
                                auto& o = b[lo->second].c[static_cast<std::size_t>(turn < 3 ? (k + turn) % 3 : (5 - turn + 3 - k) % 3)];
                                p = std::max(p, off(t.c[static_cast<std::size_t>(k)], o, 0, 3));
                                rest += off(t.c[static_cast<std::size_t>(k)], o, 3, 5);
                            }
                            const double score = p * 100 + rest * 0.01 + (turn >= 3 ? 0.05 : 0);
                            if (p < cell && score < best) best = score, best_at = lo, best_turn = turn;
                        }
                }
        if (best_at == grid.end()) {
            ++r.missing;
            continue;
        }
        const Triangle& o = b[best_at->second];
        r.turned += best_turn >= 3;
        r.material += o.material != t.material;
        for (int k = 0; k < 3; ++k) {
            auto& x = t.c[static_cast<std::size_t>(k)];
            auto& y = o.c[static_cast<std::size_t>(best_turn < 3 ? (k + best_turn) % 3 : (5 - best_turn + 3 - k) % 3)];
            r.position = std::max(r.position, off(x, y, 0, 3));
            const double n = off(x, y, 3, 3), uv = off(x, y, 6, 2), tan = off(x, y, 8, 4);
            r.normal = std::max(r.normal, n), r.uv = std::max(r.uv, uv), r.tangent = std::max(r.tangent, tan);
            r.normal_off += n > 0.02, r.uv_off += uv > 1e-4, r.tangent_off += tan > 0.05;
            double w = 0;
            auto all = x.weights;
            for (auto& [name, v] : y.weights) all[name] -= v;
            for (auto& [name, v] : all) w = std::max<double>(w, std::abs(v));
            if (!names.empty() && seen.insert({x.node, x.vertex, y.node, y.vertex}).second)
                for (auto& face : names) {
                    auto move = [&](const Moves& m, const Corner& c) {
                        auto it = m.find(face);
                        if (it == m.end()) return std::array<float, 6>{};
                        auto v = it->second.find({c.node, c.vertex});
                        return v == it->second.end() ? std::array<float, 6>{} : v->second;
                    };
                    const auto p = move(shapes_a, x), q = move(shapes_b, y);
                    double moved = 0, turned = 0;
                    for (std::size_t i = 0; i < 3; ++i) moved = std::max<double>(moved, std::abs(p[i] - q[i])), turned = std::max<double>(turned, std::abs(p[3 + i] - q[3 + i]));
                    r.shape = std::max(r.shape, moved), r.shape_normal = std::max(r.shape_normal, turned);
                    r.shape_off += moved > 0.0015;
                }
            r.weight = std::max(r.weight, w);
            r.weight_off += w > 0.002;
        }
        grid.erase(best_at);
    }
    return r;
}

std::string describe(const Comparison& c) {
    return std::format("{} triangles, {} there, {} missing, {} turned round, {} of another material; largest differences: position {:.5f} cm, "
                       "normal {:.4f} ({} corners over 0.02), uv {:.6f} ({} over 0.0001), tangent {:.4f} ({} over 0.05), weight {:.5f} ({} over 0.002); "
                       "{} of {} face shapes, position {:.5f} cm ({} over 0.0015), normal {:.4f}",
                       c.expected, c.got, c.missing, c.turned, c.material, c.position, c.normal, c.normal_off, c.uv, c.uv_off, c.tangent,
                       c.tangent_off, c.weight, c.weight_off, c.shapes_got, c.shapes, c.shape, c.shape_off, c.shape_normal);
}

// every actor out to .glb bytes and back onto its own skeleton
int roundtrip(x4::GameFs& fs, const std::string& filter) {
    std::size_t files = 0, same = 0, rigid = 0, empty = 0, fitted = 0, faces = 0;
    Comparison worst;
    for (auto& [path, vf] : fs.files()) {
        if (!path.ends_with(".xac") || path.find(filter) == path.npos) continue;
        const auto& f = vf.patches.empty() ? *vf.base : vf.patches.back();
        if (f.size == 0) continue;
        ++files;
        try {
            const auto a = x4::read_xac(fs.read(f));
            const auto source = triangles(a);
            if (source.empty()) { ++empty; continue; }
            const auto g = x4::read_gltf(x4::write_glb(x4::export_character(a, {}, {})));
            x4::CharacterImportOptions o;
            o.id = "x";
            o.game_material = [](const std::string&) { return true; };
            if (g.skins.empty()) ++rigid, o.rigid_bone = a.nodes[0].name;
            o.shapes = x4::game_shapes(a);
            o.lods.clear();
            const auto back = x4::import_character(g, a, o);
            const auto again = x4::write_xac(back.actor);
            if (x4::write_xac(x4::read_xac(again)) != again) throw x4::Error("the written actor does not read back");
            fitted += back.fitted;
            auto c = compare(a, back.actor);
            if (g.skins.empty()) c.weight_off = 0, c.weight = 0;  // (it had none)
            worst.position = std::max(worst.position, c.position), worst.normal = std::max(worst.normal, c.normal);
            worst.uv = std::max(worst.uv, c.uv), worst.weight = std::max(worst.weight, c.weight), worst.tangent = std::max(worst.tangent, c.tangent);
            worst.expected += c.expected, worst.got += c.got, worst.normal_off += c.normal_off, worst.tangent_off += c.tangent_off;
            worst.shapes += c.shapes, worst.shapes_got += c.shapes_got, worst.shape_off += c.shape_off, faces += c.shapes > 0;
            worst.shape = std::max(worst.shape, c.shape), worst.shape_normal = std::max(worst.shape_normal, c.shape_normal);
            if (c.exact() && !back.fitted) ++same;
            else std::cout << "DIFFERS " << path << (back.fitted ? " (moved)" : "") << ": " << describe(c) << "\n";
        } catch (const std::exception& e) {
            std::cout << "FAILED " << path << ": " << e.what() << "\n";
        }
    }
    std::cout << "all together: " << describe(worst) << "\n"
              << files << " actors: " << same << " came back the same through glTF, " << empty << " have no visible mesh, " << rigid << " have no weights, "
              << fitted << " were moved, " << faces << " have face shapes\n";
    return same + empty == files ? 0 : 1;
}

int show(const x4::GameFs& fs, const std::string& name) {
    const auto m = macro(fs, name);
    std::cout << m.name << "  class " << m.cls << ", component " << m.component << ", race " << m.race
              << (m.female ? ", female" : "") << (m.base.empty() ? "" : ", based on " + m.base) << "\n";
    for (auto& x : m.models)
        for (auto& r : x.refs) std::cout << std::format("  {:<10} {}\n", x.slot, r);
    return 0;
}

int find(const x4::GameFs& fs, const std::string& text) {
    std::size_t n = 0;
    for (auto m : fs.merge_xml("libraries/character_macros.xml").doc->document_element().children("macro"))
        if (const std::string name = m.attribute("name").value(); name.find(text) != name.npos)
            std::cout << name << "\t" << m.child("component").attribute("ref").value() << "\n", ++n;
    std::cout << n << " character macros\n";
    return 0;
}

int do_export(const CommandLine& a, const x4::GameFs& fs) {
    if (a.pos.size() < 3 || option(a, "o").empty())
        throw x4::Error("usage: character export <macro|actor.xac> -o out.glb [--slot head] [--no-textures]");
    std::string where;
    auto act = actor(fs, a.pos[2], option(a, "slot"), where);
    if (const auto level = std::atoi(option(a, "lod").c_str()); level > 0) {
        auto it = std::find_if(act.lods.begin(), act.lods.end(), [&](auto& l) { return l.level == static_cast<std::uint32_t>(level); });
        if (it == act.lods.end()) throw x4::Error("this model has no such level of detail");
        act = x4::read_xac(std::vector<std::uint8_t>(it->file));
    }
    const auto g = x4::export_character(act, x4::load_materials(fs),
                                        a.has("no-textures") ? nullptr : x4::texture_reader(fs));
    const auto bytes = x4::write_glb(g);
    const auto out = x4::utf8_path(option(a, "o"));
    if (out.has_parent_path()) std::filesystem::create_directories(out.parent_path());
    std::ofstream f(out, std::ios::binary);
    f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    f.close();
    if (!f) throw x4::Error("cannot write " + option(a, "o"));
    std::size_t triangles = 0;
    for (auto& m : g.meshes)
        for (auto& p : m.primitives) triangles += p.indices.size() / 3;
    std::cout << where << "\nwrote " << option(a, "o") << ": " << g.meshes.size() << " meshes, " << triangles << " triangles, "
              << (g.skins.empty() ? 0 : g.skins[0].joints.size()) << " bones, " << g.materials.size() << " materials, "
              << g.images.size() << " pictures, " << bytes.size() / 1024 << " KB\n";
    for (auto& name : g.notes) std::cout << "note: " << name.str() << "\n";
    return 0;
}

// merged documents of the game with and without the project, each once
x4::CharacterDocuments documents_of(const CommandLine& a, const x4::GameFs& base) {
    std::shared_ptr<const x4::GameFs> with = a.with_project();
    auto known = std::make_shared<std::map<std::pair<std::string, bool>, std::shared_ptr<const pugi::xml_document>>>();
    return [with, known, &base](const std::string& path, bool project) {
        auto& d = (*known)[{path, project}];
        if (!d) d = std::shared_ptr<const pugi::xml_document>((project ? *with : base).merge_xml(path).doc);
        return d;
    };
}

int do_remove(const CommandLine& a, const x4::GameFs& fs) {
    if (a.pos.size() != 3 || a.projects.size() != 1) throw x4::Error("usage: character remove <id> --project <mod>");
    if (!x4::project_character(a.projects[0], a.pos[2])) throw x4::Error("the project has no character " + a.pos[2]);
    const auto mod = x4::parse_extension(a.projects[0]).dir;
    x4::delete_character(fs, a.projects[0], x4::remove_character(documents_of(a, fs), mod, a.pos[2], a.projects[0]), a.pos[2]);
    std::cout << a.pos[2] << " removed\n";
    return 0;
}

int do_import(const CommandLine& a, const x4::GameFs& fs) {
    if (a.pos.size() < 3 || a.projects.size() != 1 || option(a, "as").empty())
        throw x4::Error("usage: character import <model.glb> --project <mod> --as <id> [--like <macro>] [--replace <macro>] "
                        "[--group <name>] [--skeleton <macro|actor.xac>] [--bone <theirs>=<game's>] [--rigid <game bone>] "
                        "[--body-only] [--no-fit] [--two-sided] [--max-texture N] [--dry-run]");
    const std::string like = a.has("like") ? option(a, "like") : "character_argon_male_cau_base_01_macro";
    const auto model = x4::read_gltf(read_disk(a.pos[2]));
    std::string where;
    const auto skeleton = actor(fs, a.has("skeleton") ? option(a, "skeleton") : like, "", where);
    const auto known = x4::egosoft_materials(fs);
    x4::CharacterImportOptions io;
    io.id = option(a, "as");
    io.fit = !a.has("no-fit");
    io.rigid_bone = option(a, "rigid");
    io.game_material = [&](const std::string& n) { return known.contains(n); };
    for (auto& b : values(a, "bone", false)) {
        const auto eq = b.find('=');
        if (eq == b.npos) throw x4::Error("--bone takes <model bone>=<game bone>");
        io.bones[b.substr(0, eq)] = b.substr(eq + 1);
    }
    x4::CharacterFace face = x4::character_face(fs, *fs.merge_xml("libraries/character_macros.xml").doc, like);
    io.shapes = std::move(face.shapes);
    if (face.head) io.head = &*face.head;
    io.drop_head = a.has("game-head");
    if (a.has("no-lods")) io.lods.clear();
    const auto r = x4::import_character(model, skeleton, io);
    std::cout << a.pos[2] << (model.generator.empty() ? "" : " (" + model.generator + ")") << "\nskeleton of " << where << "\n"
              << r.triangles << " triangles, " << r.vertices << " vertices, " << r.materials.size() << " materials, "
              << r.actor.meshes[0].submeshes.size() << " submeshes\n";
    for (auto& b : r.bones)
        std::cout << std::format("  {:<28} -> {:<24} {:<16} {:>7} vertices{}\n", b.source, b.target, x4::to_string(b.how), b.vertices,
                                 !r.fitted && b.moved > 0.1f ? std::format(", {:.1f} cm off", b.moved) : "");
    const auto lost = std::count_if(r.bones.begin(), r.bones.end(), [](auto& b) { return b.how == x4::BoneMatch::How::Root; });
    if (lost) std::cout << lost << " bones match nothing and move with the skeleton's root: give them with --bone\n";
    std::cout << (r.fitted ? std::format("moved into the game's pose, size x{:.2f}\n", r.scale) : std::string("the pose is the game's already\n"));
    if (!r.lod_triangles.empty()) {
        std::cout << "levels of detail:";
        for (auto n : r.lod_triangles) std::cout << " " << n;
        std::cout << " triangles\n";
    }
    if (!r.shapes.empty()) std::cout << r.shapes.size() << " face shapes of the game made of the model's " << r.model_shapes.size() << "\n";
    for (auto& m : r.shapes) {
        if (m.same) continue;
        std::cout << "  " << m.game.name << " <-";
        for (auto& [from, amount] : m.from) std::cout << " " << r.model_shapes[from] << (amount == 1 ? "" : std::format(" x{:.2g}", amount));
        std::cout << "\n";
    }
    for (auto& n : r.unused_shapes) std::cout << "  not used by the game: " << n << "\n";
    for (auto& n : r.notes) std::cout << "note: " << n.str() << "\n";
    if (a.has("dry-run")) return lost ? 1 : 0;
    x4::ProjectCharacter c;
    c.place.id = io.id;
    c.place.title = a.has("title") ? option(a, "title") : io.id;
    c.place.like = like;
    c.place.random_name = !a.has("named");
    c.place.body_only = a.has("body-only") || io.drop_head;
    c.place.replace = values(a, "replace");
    c.place.groups = values(a, "group");
    const auto file = std::filesystem::absolute(x4::utf8_path(a.pos[2]));
    const auto name = file.u8string();
    c.source.assign(name.begin(), name.end());
    c.source_size = std::filesystem::file_size(file);
    c.source_time = std::filesystem::last_write_time(file).time_since_epoch().count();
    c.skeleton = option(a, "skeleton");
    c.bones = io.bones;
    c.rigid_bone = io.rigid_bone;
    c.fit = io.fit;
    c.two_sided = a.has("two-sided");
    c.triangles = r.triangles;
    c.lod_triangles = r.lod_triangles;
    c.game_head = io.drop_head;
    if (a.has("max-texture")) c.max_texture = static_cast<std::uint32_t>(std::clamp(std::atoi(option(a, "max-texture").c_str()), 4, 8192));
    const auto mod = x4::parse_extension(a.projects[0]).dir;
    const auto documents = documents_of(a, fs);
    auto out = x4::place_character(documents, mod, c.place, x4::kEnglish, &r.actor);
    x4::add_character_files(out, documents, mod, r, model, c);
    for (auto& f : x4::write_character(fs, a.projects[0], out, c)) std::cout << "wrote " << f << "\n";
    for (auto& n : out.notes) std::cout << "note: " << n.str() << "\n";
    std::cout << "new character " << x4::character_macro(io.id)
              << (c.place.replace.empty() && c.place.groups.empty() ? "; nobody in the game wears it yet (--replace, --group)" : "") << "\n";
    return lost ? 1 : 0;
}

}  // namespace

const char* const kMacros = "libraries/character_macros.xml";
const char* proof_name(x4::PartOffer::Proof p) {
    return p == x4::PartOffer::Proof::Together ? "worn together" : p == x4::PartOffer::Proof::Alike ? "same people, untested" : "other people, untested";
}
void print_look(const x4::CharacterLook& look) {
    for (auto& s : look)
        for (auto& p : s.parts)
            std::cout << "  " << std::format("{:<10} {:<9}", s.slot, x4::part_kind(s.slot, p.ref)) << p.ref << (p.weight > 0 ? std::format("  ({:g})", p.weight) : "") << "\n";
}
// <slot>=<model>[,<model>...] over a look; <slot>= leaves the slot out
x4::CharacterLook changed_look(const CommandLine& a, std::size_t from, x4::CharacterLook look) {
    for (std::size_t i = from; i < a.pos.size(); ++i) {
        const auto eq = a.pos[i].find('=');
        if (eq == std::string::npos) throw x4::Error("a part is given as <slot>=<model>[,<model>...]");
        x4::CharacterSlot slot{a.pos[i].substr(0, eq), {}};
        for (std::size_t p = eq + 1; p < a.pos[i].size();) {
            const auto c = std::min(a.pos[i].find(',', p), a.pos[i].size());
            slot.parts.push_back({a.pos[i].substr(p, c - p), 0});
            p = c + 1;
        }
        if (slot.parts.size() > 1)
            for (auto& p : slot.parts) p.weight = 1;
        auto it = std::find_if(look.begin(), look.end(), [&](auto& s) { return s.slot == slot.slot; });
        if (slot.parts.empty()) {
            if (it != look.end()) look.erase(it);
        } else if (it != look.end()) {
            *it = std::move(slot);
        } else {
            look.push_back(std::move(slot));
        }
    }
    return look;
}
int do_parts(const CommandLine& a, const x4::GameFs& fs) {
    const auto macros = fs.merge_xml(kMacros);
    const auto look = x4::character_look(*macros.doc, a.pos[1]);
    if (look.empty()) throw x4::Error("no models: " + a.pos[1]);
    print_look(look);
    std::map<std::string, std::vector<x4::PartOffer>> by_kind;
    for (auto& o : x4::part_offers(*macros.doc, *macros.doc, a.pos[1], look)) by_kind[o.kind].push_back(std::move(o));
    for (auto& [kind, list] : by_kind) {
        std::cout << kind << "\n";
        for (auto& o : list) std::cout << std::format("  {:<24} {}  (as {} of {})\n", proof_name(o.proof), o.ref, o.slot, o.like);
    }
    return 0;
}
int do_look(const CommandLine& a, const x4::GameFs& fs) {  // set, reset, duplicate
    if (a.pos.size() < 3 || a.projects.size() != 1) throw x4::Error("usage: character set <macro> <slot>=<model>... | reset <macro> | duplicate <macro> --as <id> [<slot>=<model>...], with --project <mod>");
    const auto documents = documents_of(a, fs);
    const std::string& name = a.pos[2];
    auto look = x4::character_look(*documents(kMacros, true), name);
    if (look.empty()) throw x4::Error("no models: " + name);
    for (auto& s : changed_look(a, 3, {}))  // (only the new ones: some of the game's own are missing)
        for (auto& p : s.parts)
            if (p.ref != "none" && !fs.find(x4::character_model_path(p.ref))) throw x4::Error("no such model: " + p.ref);
    look = changed_look(a, 3, std::move(look));
    if (a.pos[1] == "duplicate") {
        x4::ProjectCharacter c;
        c.place.id = option(a, "as");
        c.place.title = a.has("title") ? option(a, "title") : c.place.id;
        c.place.like = name;
        c.place.random_name = !a.has("named");
        c.place.groups = values(a, "group");
        c.place.look = look;
        const auto out = x4::place_character(documents, x4::parse_extension(a.projects[0]).dir, c.place, x4::kEnglish);
        for (auto& f : x4::write_character(fs, a.projects[0], out, c)) std::cout << "wrote " << f << "\n";
        std::cout << "new character " << x4::character_macro(c.place.id) << "\n";
        return 0;
    }
    if (a.pos[1] == "set" && a.pos.size() < 4) throw x4::Error("what to change? <slot>=<model>");
    for (auto& w : x4::write_project_files(fs, a.projects[0], x4::edit_character_look(documents, name, a.pos[1] == "reset" ? nullptr : &look)))
        std::cout << w.path << "\t" << w.ops << " ops\n";
    return 0;
}

int cmd_character(const CommandLine& a, x4::GameFs& fs) {
    if (a.has("roundtrip")) return roundtrip(fs, a.pos.size() > 1 ? a.pos[1] : "");
    if (a.has("compare") && a.pos.size() == 3) {
        std::string where;
        const auto want = actor(fs, a.pos[1], option(a, "slot"), where), have = actor(fs, a.pos[2], option(a, "slot"), where);
        const auto c = compare(want, have);
        std::cout << describe(c) << "\n";
        return c.exact() ? 0 : 1;
    }
    if (a.has("check")) return check(fs, a.pos.size() > 1 ? a.pos[1] : "");
    if (a.has("find")) return find(fs, option(a, "find"));
    if (a.pos.size() > 1 && a.pos[1] == "export") return do_export(a, fs);
    if (a.pos.size() > 1 && a.pos[1] == "import") return do_import(a, fs);
    if (a.pos.size() > 1 && a.pos[1] == "remove") return do_remove(a, fs);
    if (a.pos.size() > 1 && (a.pos[1] == "set" || a.pos[1] == "reset" || a.pos[1] == "duplicate")) return do_look(a, fs);
    if (a.pos.size() == 2 && a.has("parts")) return do_parts(a, fs);
    if (a.pos.size() == 2) return show(fs, a.pos[1]);
    throw x4::Error("usage: character <macro> | --find <text> | export ... | import ... | remove <id> | <macro> --parts | set ... | reset ... | duplicate ... | --check [text] | --roundtrip [text] | --compare <a> <b>");
}
