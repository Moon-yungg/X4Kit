// Templates that keep their working parts (shell.h; docs/MODELS.md, "Docks, shipyards and interiors")
#include "shell.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <functional>
#include <optional>

#include "pad.h"
#include "x4/edited.h"
#include "x4/error.h"
#include "x4/gamefs.h"
#include "x4/index.h"

namespace x4 {
namespace {

using V3 = std::array<float, 3>;
V3 sub(V3 a, V3 b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
V3 add(V3 a, V3 b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
V3 mul(V3 a, float s) { return {a[0] * s, a[1] * s, a[2] * s}; }
float dot(V3 a, V3 b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V3 cross(V3 a, V3 b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::set<std::string> words(const pugi::xml_node& connection) {
    std::set<std::string> out;
    std::string w;
    for (const char* p = connection.attribute("tags").value();; ++p) {
        if (*p && *p != ' ' && *p != '\t') w += *p;
        else if (!w.empty()) out.insert(std::move(w)), w.clear();
        if (!*p) return out;
    }
}
bool any(const std::set<std::string>& tags, std::initializer_list<const char*> of) {
    return std::any_of(of.begin(), of.end(), [&](auto t) { return tags.contains(t); });
}
void add_tags(pugi::xml_node connection, std::initializer_list<const char*> more) {
    const auto has = words(connection);
    std::string t = connection.attribute("tags").value();
    for (auto m : more)
        if (!has.contains(m)) t += (t.empty() || t.back() == ' ' ? "" : " ") + std::string(m);
    connection.attribute("tags").set_value(t.c_str());
}

using Holders = std::map<std::string, pugi::xml_node>;  // part -> the connection that holds it
Holders holders(const pugi::xml_node& component) {
    Holders out;
    for (auto c : component.child("connections").children("connection"))
        for (auto p : c.child("parts").children("part")) out.emplace(p.attribute("name").value(), c);
    return out;
}
Transform place_in(const Holders& at, pugi::xml_node c) {
    Transform t = read_offset(c);
    for (int depth = 0; depth < 64; ++depth) {
        const auto it = at.find(c.attribute("parent").value());
        if (it == at.end()) break;
        t = read_offset(c = it->second) * read_offset(c.child("parts").find_child_by_attribute("part", "name", it->first.c_str())) * t;
    }
    return t;
}

bool interior(const std::string& cls) { return cls == "cockpit" || cls == "room" || cls.starts_with("ship_"); }

// ---- triangles against boxes and rays ----

struct Hit {
    float at;
    bool front;  // it shows its face to where the ray comes from
};
std::optional<Hit> first_hit(const Mesh& m, V3 p, V3 d, float far) {
    std::optional<Hit> best;
    for (std::size_t t = 0; t + 2 < m.indices.size(); t += 3) {  // Moeller, Trumbore
        auto v = [&](std::size_t k) { const float* q = &m.positions[m.indices[t + k] * 3]; return V3{q[0], q[1], q[2]}; };
        const V3 a = v(0), e1 = sub(v(1), a), e2 = sub(v(2), a), h = cross(d, e2);
        const float det = dot(e1, h);
        if (std::abs(det) < 1e-12f) continue;
        const V3 s = sub(p, a), q = cross(s, e1);
        const float u = dot(s, h) / det, w = dot(d, q) / det, x = dot(e2, q) / det;
        if (u < 0 || w < 0 || u + w > 1 || x < 1e-3f || x > far) continue;
        if (!best || x < best->at) best = Hit{x, dot(cross(e1, e2), d) > 0};  // (the game's corners run so that this product looks into the wall)
    }
    return best;
}

bool overlaps(const Bounds& b, const V3 (&tri)[3]) {  // Akenine-Moeller: 3 box faces, the triangle's own, 9 edge pairs
    const V3 mid = mul(add(b.min, b.max), 0.5f), half = mul(sub(b.max, b.min), 0.5f);
    const V3 v[3] = {sub(tri[0], mid), sub(tri[1], mid), sub(tri[2], mid)};
    auto apart = [&](V3 axis) {
        const float r = half[0] * std::abs(axis[0]) + half[1] * std::abs(axis[1]) + half[2] * std::abs(axis[2]);
        const float p0 = dot(v[0], axis), p1 = dot(v[1], axis), p2 = dot(v[2], axis);
        return std::min({p0, p1, p2}) > r || std::max({p0, p1, p2}) < -r;
    };
    for (std::size_t k = 0; k < 3; ++k) {
        V3 axis{};
        axis[k] = 1;
        if (apart(axis)) return false;
    }
    const V3 e[3] = {sub(v[1], v[0]), sub(v[2], v[1]), sub(v[0], v[2])};
    if (apart(cross(e[0], e[1]))) return false;
    for (std::size_t k = 0; k < 3; ++k)
        for (auto& edge : e) {
            V3 axis{};
            axis[k] = 1;
            if (apart(cross(axis, edge))) return false;
        }
    return true;
}

// the hull seen from a box's own place, near it only
std::vector<std::array<V3, 3>> triangles_near(const Mesh& m, const Transform& place, const Bounds& box) {
    std::vector<std::array<V3, 3>> out;
    const Transform to = place.inverse();
    for (std::size_t t = 0; t + 2 < m.indices.size(); t += 3) {
        std::array<V3, 3> tri;
        for (std::size_t k = 0; k < 3; ++k) {
            const float* q = &m.positions[m.indices[t + k] * 3];
            tri[k] = to.apply({q[0], q[1], q[2]});
        }
        bool away = false;
        for (std::size_t k = 0; k < 3; ++k)
            away |= std::min({tri[0][k], tri[1][k], tri[2][k]}) > box.max[k] || std::max({tri[0][k], tri[1][k], tri[2][k]}) < box.min[k];
        if (!away) out.push_back(tri);
    }
    return out;
}
bool reaches_into(const std::vector<std::array<V3, 3>>& near, const Bounds& box) {
    return std::any_of(near.begin(), near.end(), [&](auto& t) { return overlaps(box, {t[0], t[1], t[2]}); });
}
bool reaches_into(const Mesh& hull, const ShellZone& z, float smaller = 0.95f) {
    Bounds b = z.box;
    for (std::size_t k = 0; k < 3; ++k) {
        const float mid = (b.min[k] + b.max[k]) / 2, half = (b.max[k] - b.min[k]) / 2 * smaller;
        b.min[k] = mid - half, b.max[k] = mid + half;
    }
    return reaches_into(triangles_near(hull, z.place, b), b);
}

Bounds box_of(V3 lo, V3 hi) {
    Bounds b;
    b.min = lo, b.max = hi, b.empty = false;
    return b;
}

}  // namespace

V3 ship_room(const std::set<std::string>& sizes) {
    if (sizes.contains("dock_xl")) return {500, 300, 900};
    if (sizes.contains("dock_l")) return {200, 150, 400};
    if (sizes.contains("dock_m")) return {40, 20, 70};
    return {15, 8, 17};
}

bool zone_reached(const Mesh& hull, const ShellZone& zone) { return reaches_into(hull, zone); }
std::set<std::string> tags_of_connection(const pugi::xml_node& c) { return words(c); }
Transform place_of_connection(const pugi::xml_node& component, const pugi::xml_node& c) { return place_in(holders(component), c); }

const char* to_string(ShellFate f) {
    static const char* n[] = {"keep", "solid", "drop"};
    return n[static_cast<int>(f)];
}
ShellFate parse_shell_fate(std::string_view s) {
    for (auto f : {ShellFate::Keep, ShellFate::Solid, ShellFate::Drop})
        if (s == to_string(f)) return f;
    throw Error("a part of the template is keep, solid or drop: " + std::string(s));
}
const char* to_string(ShellPart::What w) {
    static const char* n[] = {"skin", "paint", "glass", "screen", "light", "moving", "works"};
    return n[static_cast<int>(w)];
}
const char* to_string(ShellZone::Kind k) {
    static const char* n[] = {"pad", "approach", "bay", "person", "eye", "opening"};
    return n[static_cast<int>(k)];
}

std::string bridge_connection(const GameFs& fs, const AssetIndex& index, std::string_view macro) {
    const auto m = find_macro(fs, index, macro);
    if (!m || m->info.cls != "cockpit" || !m->component || !m->component->exists) return {};
    const auto doc = read_index_file(fs, m->component->path);
    for (auto c : find_component(*doc, m->info.component).child("connections").children("connection"))
        if (words(c).contains("component")) return c.attribute("name").value();
    return {};
}

ShellFate shell_fate(const ShellPart& p, const ShipImportOptions& o) {
    const auto it = o.shell.find(p.name);
    if (p.what == ShellPart::What::Works || it == o.shell.end()) return p.fate;
    return it->second == ShellFate::Solid && !p.collides ? ShellFate::Drop : it->second;
}

std::map<std::string, bool> cockpit_parts(const pugi::xml_node& component) {
    std::map<std::string, bool> out;
    const auto at = holders(component);
    for (auto& [name, c] : at) {
        const auto tags = words(c);
        std::string ref;
        for (auto p : c.child("parts").children("part"))
            if (name == p.attribute("name").value()) ref = p.attribute("ref").value();
        if (any(tags, {"envmap_cockpit", "anim_cockpit", "location_cockpit", "location_exit"}) || lower(name).find("cockpit") != name.npos ||
            ref.find("chair") != ref.npos || std::string_view(c.attribute("group").value()).starts_with("pilotcontrol"))
            out[name] = true;
    }
    for (auto c : component.child("connections").children("connection"))  // (where the pilot sits and looks from)
        if (any(words(c), {"pilot", "player"}) && at.contains(c.attribute("parent").value())) out[c.attribute("parent").value()] = true;
    for (bool more = true; more;) {  // what hangs on them
        more = false;
        for (auto& [name, c] : at)
            if (!out.contains(name) && out.contains(c.attribute("parent").value())) out[name] = more = true;
    }
    for (bool more = true; more;) {  // and what they hang on, unseen
        more = false;
        for (auto& [name, seen] : std::map(out))
            if (const std::string parent = at.at(name).attribute("parent").value(); at.contains(parent) && !out.contains(parent)) out[parent] = false, more = true;
    }
    return out;
}

std::vector<ShellPart> shell_parts(const pugi::xml_node& component, const Model& model, const std::set<std::string>& effects, const std::string& cls,
                                   const std::set<std::string>& moved) {
    using What = ShellPart::What;
    std::vector<ShellPart> out;
    const bool ship = cls.starts_with("ship_"), inside = interior(cls);
    const auto seat = ship ? cockpit_parts(component) : std::map<std::string, bool>();
    std::map<std::string, std::size_t> loaded;
    for (std::size_t i = 0; i < model.parts.size(); ++i)
        if (model.parts[i].slot.empty()) loaded.emplace(model.parts[i].name, i);
    for (auto c : component.child("connections").children("connection")) {
        const auto tags = words(c);
        for (auto part : c.child("parts").children("part")) {
            if (part.attribute("ref")) continue;
            ShellPart p;
            p.name = part.attribute("name").value(), p.connection = c.attribute("name").value();
            p.collides = !tags.contains("nocollision");
            const std::string name = lower(p.name);
            bool unseen = any(tags, {"collisiononly", "geometryinvisible"}) || name.find("shadow") != name.npos;
            if (auto it = loaded.find(p.name); it != loaded.end()) {
                const auto& m = model.meshes[it->second];
                p.triangles = m.indices.size() / 3;
                for (std::size_t v = 0; v < m.vertex_count(); ++v) {
                    const auto w = model.parts[it->second].world.apply({m.positions[v * 3], m.positions[v * 3 + 1], m.positions[v * 3 + 2]});
                    p.bounds.add(w.data());
                }
                unseen |= model.parts[it->second].invisible;
            }
            // glass and screens by their share of the triangles: many a cockpit's body has a lit label or two on it
            std::size_t glazed = 0, lit = 0;
            auto is_glass = [](const std::string& mat) { return mat.find("glass") != mat.npos; };
            auto is_screen = [](const std::string& mat) {
                for (auto s : {"_ui", "holo", "modes", "monitor", "display", "screen"})
                    if (mat.find(s) != mat.npos) return true;
                return false;
            };
            if (auto it = loaded.find(p.name); it != loaded.end())
                for (auto& g : model.meshes[it->second].groups) glazed += is_glass(lower(g.material)) * g.count, lit += is_screen(lower(g.material)) * g.count;
            const bool glass = glazed * 4 > p.triangles * 3, screen = lit * 4 > p.triangles * 3;
            bool light = false, paint = true, first = true;
            for (auto x : part.select_nodes("lods/lod/materials/material")) {
                const std::string mat = lower(x.node().attribute("ref").value());
                light = (first || light) && effects.contains(mat);
                paint &= mat.starts_with("p1paint.") || mat.find("decal") != mat.npos;
                first = false;
            }
            paint &= !first;
            // (the scrap works' main hull is "animated" without a key in its .ani; molten metal, too, but its picture runs)
            bool loops = tags.contains("animation") && (moved.contains(p.name) || !c.child("animations") || !p.collides), named = false;
            for (auto a : c.child("animations").children("animation")) named |= std::string_view(a.attribute("name").value()) != "loop";
            named &= moved.contains(p.name);
            const bool shape = any(tags, {"collisionbox", "collisionsphere"}) ||  // (stand-ins for the skin: a box round a tower)
                               std::any_of(tags.begin(), tags.end(), [](auto& t) { return t.starts_with("collisioncylinder"); });
            const bool works = named || any(tags, {"inside", "ui", "walk_conveyor", "walk_stairway", "walk_dockingbay", "navmesh_blocking", "anim_dockdoor", "anim_floor"}) ||
                               std::any_of(tags.begin(), tags.end(), [](auto& t) { return t.starts_with("trigger"); }) || name.starts_with("damagearea") ||
                               (unseen && !shape && (inside || name.find("shadow") == name.npos)) || c.child("restrictions");
            const auto sits = seat.find(p.name);
            if (works || (ship && (sits == seat.end() || !sits->second || (!tags.contains("envmap_cockpit") && name.find("cockpit") == name.npos)))) p.what = What::Works;
            else if (name.find("poslight") != name.npos) p.what = What::Paint;  // (position lights on the old skin)
            else if (loops) p.what = What::Moving;
            else if (glass) p.what = What::Glass;
            else if (screen) p.what = What::Screen;
            else if (paint) p.what = What::Paint;
            else if (light) p.what = What::Light;
            else p.what = What::Skin;
            // indoors the old floor and walls stay to walk on: the game makes its walking map from collision meshes
            if (p.what == What::Skin) p.fate = inside && p.collides ? ShellFate::Solid : ShellFate::Drop;
            if (p.what == What::Paint) p.fate = ShellFate::Drop;
            if (cls == "adsignobject" && name.find("lightcone") != name.npos) p.fate = ShellFate::Drop;  // (beams of the old lamps)
            if (cls == "gate" && p.what == What::Light && name.find("lights") != name.npos) p.fate = ShellFate::Drop;  // (signal lights on the old frame)
            out.push_back(std::move(p));
        }
    }
    return out;
}

std::vector<ShellZone> shell_zones(const GameFs& fs, const AssetIndex& index, const pugi::xml_node& component, const std::string& macro, const ShipTemplate& like) {
    std::vector<ShellZone> out;
    const auto at = holders(component);
    // as large as the template leaves it, from the largest ship down; none when it leaves nothing
    auto free = [&](ShellZone z, const std::function<Bounds(float)>& box) {
        const auto near = triangles_near(like.hull, z.place, box(1));
        for (float s : {1.0f, 0.85f, 0.7f, 0.55f, 0.4f, 0.28f, 0.18f, 0.1f}) {
            z.box = box(s);
            if (reaches_into(near, z.box)) continue;
            out.push_back(z);
            return;
        }
    };
    if (like.kind == OwnKind::Module || like.kind == OwnKind::Pad) {
        const auto m = find_macro(fs, index, macro);
        const auto doc = read_index_file(fs, m->match.path);
        std::map<std::string, std::string> held;  // the module's connection -> the macro on it
        for (auto x : doc->document_element().children("macro"))
            if (lower(x.attribute("name").value()) == lower(macro))
                for (auto c : x.child("connections").children("connection")) held.emplace(c.attribute("ref").value(), c.child("macro").attribute("ref").value());
        for (auto c : component.child("connections").children("connection")) {
            const auto tags = words(c);
            const std::string name = c.attribute("name").value();
            const Transform place = place_in(at, c);
            const auto h = held.find(name);
            const auto bay = h == held.end() ? std::nullopt : find_macro(fs, index, h->second);
            if (!bay || bay->info.cls != "dockingbay" || !bay->component || !bay->component->exists) {
                // a yard's place for a ship that is built without a landing place of its own
                if (h == held.end() && like.cls == "buildmodule" && any(tags, {"dock_s", "dock_m", "dock_l", "dock_xl"})) {
                    const V3 r = ship_room(tags);
                    free({ShellZone::Kind::Bay, name, place, {}}, [&](float s) { return box_of(mul(r, -s), mul(r, s)); });
                }
                continue;
            }
            const auto bay_doc = read_index_file(fs, bay->component->path);
            const auto comp = find_component(*bay_doc, bay->info.component);
            const auto bay_at = holders(comp);
            std::map<std::string, Transform> points;  // "todock" (ships line up there), "dockpos", "launchpos"; its own frame
            std::set<std::string> sizes = tags;
            for (auto b : comp.child("connections").children("connection")) {
                const auto t = words(b);
                sizes.insert(t.begin(), t.end());
                for (auto w : {"todock", "dockpos", "dockpos_pivot", "launchpos"})
                    if (t.contains(w)) points.emplace(w, place_in(bay_at, b));
            }
            const auto bay_macro = read_index_file(fs, bay->match.path);
            for (auto d : bay_macro->select_nodes("//docksize")) {
                pugi::xml_document like_connection;
                auto n = like_connection.append_child("c");
                n.append_attribute("tags") = d.node().attribute("tags").value();
                const auto t = words(n);
                sizes.insert(t.begin(), t.end());
            }
            if (!points.contains("dockpos")) continue;
            const V3 stand = points.contains("dockpos_pivot") ? points["dockpos_pivot"].pos : points["dockpos"].pos;
            const bool floor = std::any_of(bay_at.begin(), bay_at.end(), [](auto& p) { return p.first == "anim_floor"; });
            const V3 r = ship_room(sizes);
            const auto ship = [&](V3 where, float s) {
                return box_of({where[0] - r[0] * s, where[1] + (floor ? 1.0f : -r[1] * s), where[2] - r[2] * s}, {where[0] + r[0] * s, where[1] + r[1] * s * (floor ? 2 : 1), where[2] + r[2] * s});
            };
            const bool big = any(sizes, {"dock_l", "dock_xl"});
            free({big && like.cls == "buildmodule" ? ShellZone::Kind::Bay : ShellZone::Kind::Pad, name, place, {}}, [&](float s) { return ship(stand, s); });
            for (auto way : {"todock", "launchpos"})
                if (points.contains(way)) {
                    if (way[0] == 'l' && !big) continue;  // (small ships leave the way they came)
                    free({ShellZone::Kind::Approach, name, place, {}}, [&](float s) {
                        Bounds b = ship(stand, s);
                        // (the way's far end lies above or before the landing place, on its line)
                        V3 far = points[way].pos;
                        if (floor) far[2] = stand[2];
                        const Bounds e = ship(far, s);
                        for (std::size_t k = 0; k < 3; ++k) b.min[k] = std::min(b.min[k], e.min[k]), b.max[k] = std::max(b.max[k], e.max[k]);
                        return b;
                    });
                }
        }
        return out;
    }
    if (like.kind == OwnKind::Gate) {  // the sheet that takes ships to the other end stays; a square within it has to be free
        for (auto& p : like.shell) {
            if (!lower(p.name).starts_with("triggerpart") || p.bounds.empty) continue;
            const Bounds& b = p.bounds;
            const float r = 0.3f * std::min(b.max[0] - b.min[0], b.max[1] - b.min[1]);
            free({ShellZone::Kind::Opening, p.name, {{(b.min[0] + b.max[0]) / 2, (b.min[1] + b.max[1]) / 2, (b.min[2] + b.max[2]) / 2}, {0, 0, 0, 1}}, {}},
                 [&](float s) { return box_of({-r * s, -r * s, -0.5f * r * s}, {r * s, r * s, 0.5f * r * s}); });
        }
        if (like.cls != "gate")  // the road runs through the object's own middle (docs/MAP.md: 200 m to each side)
            free({ShellZone::Kind::Opening, "road", {}, {}}, [&](float s) {
                return box_of({-200 * s, -200 * s, std::min(-50.0f, like.bounds.min[2])}, {200 * s, 200 * s, std::max(50.0f, like.bounds.max[2])});
            });
        return out;
    }
    // indoors: people's places and the pilot's eye
    std::optional<Transform> eye;
    for (auto c : component.child("connections").children("connection")) {
        const auto tags = words(c);
        const Transform place = place_in(at, c);
        const bool pilot = tags.contains("pilot");
        const bool stands = std::any_of(tags.begin(), tags.end(), [](auto& t) { return t.starts_with("stand"); });
        if (like.cls.starts_with("ship_") && tags.contains("player") && !eye) eye = Transform{place.pos, {0, 0, 0, 1}};
        if (pilot && (!eye || !like.cls.starts_with("ship_"))) eye = Transform{add(place.pos, {0, stands ? 1.65f : 1.1f, 0}), {0, 0, 0, 1}};
        if (like.kind != OwnKind::Cockpit || !tags.contains("npc")) continue;
        const ShellZone z{ShellZone::Kind::Person, c.attribute("name").value(), place, box_of({-0.25f, 0.2f, -0.25f}, {0.25f, stands ? 1.7f : 1.2f, 0.25f})};
        if (!reaches_into(like.hull, z)) out.push_back(z);
    }
    if (eye) out.push_back({ShellZone::Kind::Eye, "eye", *eye, box_of({-0.1f, -0.1f, -0.1f}, {0.1f, 0.1f, 0.1f})});
    return out;
}

std::vector<Message> shell_checks(const ShipFit& fit, const ShipTemplate& like, const ShipImportOptions& o) {
    if (bare_pad(like, o)) return pad_checks(fit, like);
    std::vector<Message> out;
    const float far = 4 * std::max({1.0f, like.bounds.max[0] - like.bounds.min[0], like.bounds.max[1] - like.bounds.min[1], like.bounds.max[2] - like.bounds.min[2],
                                    fit.bounds.max[0] - fit.bounds.min[0], fit.bounds.max[1] - fit.bounds.min[1], fit.bounds.max[2] - fit.bounds.min[2]});
    std::set<std::string> pads, covered, blocked, bays, reached;
    std::size_t people = 0, struck = 0;
    for (auto& z : like.zones) {
        switch (z.kind) {
        case ShellZone::Kind::Pad:
            pads.insert(z.name);
            if (reaches_into(fit.hull, z)) covered.insert(z.name);
            break;
        case ShellZone::Kind::Approach:
            if (reaches_into(fit.hull, z)) blocked.insert(z.name);
            break;
        case ShellZone::Kind::Bay:
            bays.insert(z.name);
            if (reaches_into(fit.hull, z)) reached.insert(z.name);
            break;
        case ShellZone::Kind::Person:
            ++people, struck += reaches_into(fit.hull, z);
            break;
        case ShellZone::Kind::Opening:
        {
            // something in it, or a wall before or behind it, as round a closed body
            std::array<int, 2> closed{};
            for (int k = 0; k < 18; ++k) {
                const V3 from = z.place.apply({static_cast<float>(k % 3 - 1) * z.box.max[0] * 0.8f, static_cast<float>(k / 3 % 3 - 1) * z.box.max[1] * 0.8f, 0});
                closed[static_cast<std::size_t>(k / 9)] += first_hit(fit.hull, from, {0, 0, k < 9 ? 1.0f : -1.0f}, far).has_value();
            }
            if (reaches_into(fit.hull, z) || std::max(closed[0], closed[1]) > 4) out.push_back({L("The model reaches into the opening: ships could not fly through."), {}});
            break;
        }
        case ShellZone::Kind::Eye: break;
        }
    }
    // from the end of a landing place's own way out into space: a way the template leaves open has to stay open
    for (auto& z : like.zones) {
        if (z.kind != ShellZone::Kind::Approach || blocked.contains(z.name) || !pads.contains(z.name)) continue;
        const V3 from = z.place.apply({(z.box.min[0] + z.box.max[0]) / 2, z.box.max[1], (z.box.min[2] + z.box.max[2]) / 2});
        std::size_t open = 0, still = 0;
        for (int x = -1; x <= 1; ++x)
            for (int y = -1; y <= 1; ++y)
                for (int w = -1; w <= 1; ++w) {
                    if (!x && !y && !w) continue;
                    const V3 d = mul({static_cast<float>(x), static_cast<float>(y), static_cast<float>(w)}, 1 / std::sqrt(static_cast<float>(x * x + y * y + w * w)));
                    if (first_hit(like.hull, from, d, far)) continue;
                    ++open, still += !first_hit(fit.hull, from, d, far);
                }
        if (open && !still) blocked.insert(z.name);
    }
    if (!covered.empty()) out.push_back({L("The model lies over %1 of the %2 landing places: ships could not land there."), {std::to_string(covered.size()), std::to_string(pads.size())}});
    std::erase_if(blocked, [&](auto& b) { return covered.contains(b) || reached.contains(b); });
    if (!blocked.empty())
        out.push_back({L("The model closes the way to %1 of the %2 landing places or building places: ships could not reach or leave them."),
                       {std::to_string(blocked.size()), std::to_string(pads.size() + bays.size())}});
    if (!reached.empty()) out.push_back({L("The model reaches into %1 of the %2 places where ships are built."), {std::to_string(reached.size()), std::to_string(bays.size())}});
    if (struck) out.push_back({L("The model runs through %1 of the %2 places where people stand or sit."), {std::to_string(struck), std::to_string(people)}});

    if (like.around && like.kind == OwnKind::Module)
        for (auto& p : fit.points) {  // the points stay, so the model has to reach them
            if (p.kind != ShipPointKind::Snap) continue;
            const V3 way = p.place.rotate({0, 0, 1});
            auto end = [&](const Mesh& m) {
                float reach = -1e30f;
                for (std::size_t v = 0; v < m.vertex_count(); ++v)
                    reach = std::max(reach, dot(sub({m.positions[v * 3], m.positions[v * 3 + 1], m.positions[v * 3 + 2]}, p.place.pos), way));
                return reach;
            };
            // (measured by the template: some points lie far off their module's skin)
            const float size = far / 4, theirs = end(like.hull), ours = end(fit.hull), reach = ours > 0 ? ours - std::max(theirs, 0.0f) : std::min(ours - std::min(theirs, 0.0f), 0.0f);
            if (reach < -0.1f * size && !fit.only_floors) out.push_back({L("The model ends %1 m before the connection point %2: the next module would hang beside it."), {std::format("{:.0f}", -reach), p.name}});
            if (reach > 0.02f * size) out.push_back({L("The model stands out %1 m past the connection point %2: it would reach into the next module."), {std::format("{:.0f}", reach), p.name}});
        }
    const bool small = like.cls.starts_with("ship_");
    for (auto& z : like.zones) {
        if (z.kind != ShellZone::Kind::Eye || (like.kind == OwnKind::Ship && !o.cockpit)) continue;
        // forwards, as wide as a window: what the template's walls leave open must not be closed
        const V3 from = z.place.pos;
        std::size_t open = 0, closed = 0;
        for (int x = -4; x <= 4; ++x)
            for (int y = -2; y <= 2; ++y) {
                const float ax = static_cast<float>(x) * 0.12f, ay = static_cast<float>(y) * 0.12f;
                const V3 d = mul({std::tan(ax), std::tan(ay), 1}, 1 / std::sqrt(std::tan(ax) * std::tan(ax) + std::tan(ay) * std::tan(ay) + 1));
                if (like.kind != OwnKind::Ship && first_hit(like.hull, from, d, far)) continue;
                ++open;
                const auto hit = first_hit(fit.hull, from, d, far);
                closed += hit && hit->front;
            }
        if (open && closed * 2 > open)
            out.push_back({small ? L("The model closes the pilot's view: %1 % of what is open ahead at the template's seat.") : L("The model closes the view from the helm: %1 % of what the template's window leaves open."),
                           {std::to_string(closed * 100 / open)}});
        if (like.kind != OwnKind::Cockpit) continue;
        std::size_t back = 0, hits = 0;
        for (int k = 0; k < 64; ++k) {  // a room has to show its inside: directions spread over a sphere
            const float y = 1 - 2 * (static_cast<float>(k) + 0.5f) / 64, r = std::sqrt(1 - y * y), a = static_cast<float>(k) * 2.399963f;
            if (const auto hit = first_hit(fit.hull, from, {r * std::cos(a), y, r * std::sin(a)}, far)) ++hits, back += !hit->front;
        }
        if (hits > 8 && back * 2 > hits) out.push_back({L("The model shows its outside to those within: from the pilot's place most walls would be unseen. Flip the normals in your 3D program."), {}});
    }
    if (like.kind == OwnKind::Cockpit && std::none_of(like.shell.begin(), like.shell.end(), [&](auto& p) {
            return p.collides && shell_fate(p, o) != ShellFate::Drop && (p.what == ShellPart::What::Skin || p.what == ShellPart::What::Works);
        }))
        out.push_back({L("Nothing of the template's floor stays: people walk on your model then, which has to have a floor where theirs was."), {}});
    return out;
}

pugi::xml_node hull_component(pugi::xml_node components, const std::string& name, const std::string& geometry) {
    // as the game's own parts for others are: class "positional", referenceable
    auto c = components.append_child("component");
    c.append_attribute("name") = name.c_str();
    c.append_attribute("class") = "positional";
    c.append_attribute("referenceable") = "1";
    c.append_child("source").append_attribute("geometry") = geometry.c_str();
    auto connections = c.append_child("connections");
    for (auto [n, tags, value] : {std::tuple{"container", "contents", "0"}, {"position", "position", "1"}, {"space", "positional", ""}}) {
        auto k = connections.append_child("connection");
        k.append_attribute("name") = n, k.append_attribute("tags") = tags;
        if (*value) k.append_attribute("value") = value;
    }
    auto k = connections.append_child("connection");
    k.append_attribute("name") = "con_hull_x4kit", k.append_attribute("tags") = "part ";
    k.append_child("offset");
    auto part = k.append_child("parts").append_child("part");
    part.append_attribute("name") = "part_main";
    return part;
}

void add_hull(pugi::xml_node connections, const std::string& hull, const std::string& tags) {
    auto k = connections.insert_child_before("connection", connections.find_child_by_attribute("connection", "name", "space").next_sibling());
    if (!k) k = connections.append_child("connection");
    k.append_attribute("name") = "con_hull_x4kit";
    k.append_attribute("tags") = tags.c_str();
    k.append_child("offset");
    auto part = k.append_child("parts").append_child("part");
    part.append_attribute("ref") = (hull + ".part_main").c_str();
    part.append_attribute("name") = "part_hull_x4kit";
}

namespace {

// takes parts out; one that something staying hangs on stays unseen and untouchable
void take_out(pugi::xml_node connections, std::set<std::string> gone) {
    auto holds = [&](pugi::xml_node c) {
        for (auto p : c.child("parts").children("part"))
            if (gone.contains(p.attribute("name").value())) return true;
        return false;
    };
    for (bool more = true; more;) {
        more = false;
        std::set<std::string> needed;
        for (auto c : connections.children("connection")) needed.insert(c.attribute("parent").value());
        for (auto c : connections.children("connection"))  // (a ship's landing pad hangs on the ship by its skin's connection)
            if (holds(c) && words(c).contains("component") && std::none_of(c.child("parts").begin(), c.child("parts").end(), [&](auto p) { return needed.contains(p.attribute("name").value()); })) c.remove_child("parts");
        for (auto c = connections.first_child(); c;) {
            const auto next = c.next_sibling();
            if (holds(c) && std::none_of(c.child("parts").begin(), c.child("parts").end(), [&](auto p) { return needed.contains(p.attribute("name").value()); }))
                connections.remove_child(c), more = true;
            c = next;
        }
    }
    for (auto c : connections.children("connection"))
        if (holds(c)) add_tags(c, {"geometryinvisible", "nocollision"});
}

}  // namespace

void build_shell(pugi::xml_node comp, const ShipTemplate& like, const ShipImportOptions& o, const std::string& name, const std::string& hull) {
    comp.attribute("name").set_value(name.c_str());
    auto connections = comp.child("connections");
    std::set<std::string> gone, solid;
    for (auto& p : like.shell)
        if (const auto fate = shell_fate(p, o); fate != ShellFate::Keep) (fate == ShellFate::Solid ? solid : gone).insert(p.name);
    const ShellPart* largest = stood_for(like, o);
    std::string tags = "part ";
    if (largest) {
        const auto of = words(connections.find_child_by_attribute("connection", "name", largest->connection.c_str()));
        for (auto t : {"walk_exclude", "walk_forbidden", "envmap_cockpit", "visible_inside", "platformcollision", "location_cockpit", "location_exit"}) {
            const std::string_view tag = t;
            if (!of.contains(t) || (!solid.empty() && (tag.starts_with("walk") || tag.starts_with("location") || tag == "platformcollision"))) continue;
            tags += std::string(t) + " ";
        }
    }
    if (!solid.empty() || (like.kind == OwnKind::Gate && largest && !largest->collides)) tags += "nocollision ";  // (people and things meet the old walls, which stand unseen where they were)
    for (auto c : connections.children("connection"))
        for (auto p : c.child("parts").children("part"))
            if (solid.contains(p.attribute("name").value())) add_tags(c, {"collisiononly", "noshadowcaster"});
    take_out(connections, gone);
    if (like.kind == OwnKind::Gate && largest)  // the lamps on the old frame go with it, what lights the opening stays
        for (auto& z : like.zones) {
            const float r = z.kind == ShellZone::Kind::Opening ? 1.5f * z.box.max[0] : 0;
            for (auto lights : comp.select_nodes("layers/layer/lights"))
                for (auto l = lights.node().first_child(); l;) {
                    const auto next = l.next_sibling();
                    const auto at = read_offset(l).pos;
                    if (r > 0 && std::hypot(at[0] - z.place.pos[0], at[1] - z.place.pos[1]) > r) lights.node().remove_child(l);
                    l = next;
                }
        }
    if (!hull.empty()) add_hull(connections, hull, tags);
}

const ShellPart* stood_for(const ShipTemplate& like, const ShipImportOptions& o) {
    const ShellPart* largest = nullptr;
    auto volume = [](const ShellPart& p) { return (p.bounds.max[0] - p.bounds.min[0]) * (p.bounds.max[1] - p.bounds.min[1]) * (p.bounds.max[2] - p.bounds.min[2]); };
    for (auto& p : like.shell)
        if (p.what == ShellPart::What::Skin && p.collides && shell_fate(p, o) != ShellFate::Keep && (!largest || volume(p) > volume(*largest))) largest = &p;
    return largest;
}

ShipImportOptions shell_options(const ShipFit& fit, const ShipTemplate& like, const ShipImportOptions& o) {
    auto out = o;
    if (fit.only_floors)
        for (auto& p : like.shell) out.shell.try_emplace(p.name, ShellFate::Keep);
    return out;
}

void place_connection(pugi::xml_node n, const Transform& t) {
    n.remove_child("offset");
    auto o = n.prepend_child("offset");
    auto pos = o.append_child("position");
    pos.append_attribute("x") = t.pos[0], pos.append_attribute("y") = t.pos[1], pos.append_attribute("z") = t.pos[2];
    if (t.rot != std::array<float, 4>{0, 0, 0, 1}) {
        auto q = o.append_child("quaternion");
        q.append_attribute("qx") = t.rot[0], q.append_attribute("qy") = t.rot[1], q.append_attribute("qz") = t.rot[2], q.append_attribute("qw") = t.rot[3];
    }
}

bool on_ladder(std::string_view tags) { return tags.find("ladder_top") != tags.npos || tags.find("ladder_bottom") != tags.npos; }

std::vector<Bounds> cockpit_room(const pugi::xml_node& component, const ShipTemplate& like, const ShipFit& fit) {
    V3 moved{};
    for (auto& p : fit.points)
        if (p.kind == ShipPointKind::Cockpit)
            for (auto& q : like.points)
                if (q.name == p.name) moved = sub(p.place.pos, q.place.pos);
    const auto seat = cockpit_parts(component);
    Bounds room;
    const auto large = [&](const Bounds& b) {  // (ship_arg_s_trans_container_01: the skin round the cockpit is tagged as it is)
        float share = 1;
        for (std::size_t k = 0; k < 3; ++k) share *= (b.max[k] - b.min[k]) / std::max(0.1f, like.bounds.max[k] - like.bounds.min[k]);
        return share > 0.1f;
    };
    for (auto& p : like.shell)  // (a ladder folds out far beyond the cockpit, a ship's hatch hangs on it)
        if (const auto it = seat.find(p.name); it != seat.end() && it->second && !p.bounds.empty && p.collides && !large(p.bounds) && lower(p.name).find("ladder") == std::string::npos)
            room.add(p.bounds.min.data()), room.add(p.bounds.max.data());
    if (room.empty) return {};
    for (std::size_t k = 0; k < 3; ++k) room.min[k] += moved[k], room.max[k] += moved[k];
    std::vector<Bounds> out = {room};
    Bounds way;
    for (auto& p : fit.points)
        if (on_ladder(p.tags)) way.add(p.place.pos.data());
    if (!way.empty) {
        constexpr float kPerson = 0.7f, kTall = 2;  // half as wide as a person with some room, and standing up
        way.min[0] -= kPerson, way.max[0] += kPerson, way.min[2] -= kPerson, way.max[2] += kPerson, way.max[1] += kTall;
        out.push_back(way);
    }
    return out;
}

void build_with_cockpit(pugi::xml_node comp, const ShipTemplate& like, const ShipFit& fit, const std::string& name, const std::string& hull) {
    comp.attribute("name").set_value(name.c_str());
    auto connections = comp.child("connections");
    const auto seat = cockpit_parts(comp);
    std::map<std::string, Transform> placed;
    V3 moved{};
    for (auto& p : fit.points) {
        placed[p.name] = p.place;
        if (p.kind == ShipPointKind::Cockpit)
            for (auto& q : like.points)
                if (q.name == p.name) moved = sub(p.place.pos, q.place.pos);
    }
    std::set<std::string> gone;
    for (auto c : connections.children("connection"))
        for (auto p : c.child("parts").children("part"))
            if (const auto it = seat.find(p.attribute("name").value()); it == seat.end() || !it->second) gone.insert(p.attribute("name").value());
    // what hung on the old hull stands on its own, as in build_component; what hangs on the cockpit stays with it
    for (auto c : connections.children("connection")) {
        const std::string parent = c.attribute("parent").value(), cname = c.attribute("name").value();
        const bool with_seat = seat.contains(parent);
        if (c.child("parts")) {
            bool ours = false;
            for (auto p : c.child("parts").children("part")) ours |= seat.contains(p.attribute("name").value());
            if (!ours || with_seat) continue;
            auto t = read_offset(c);
            t.pos = add(t.pos, moved);
            place_connection(c, t);
        } else if (!with_seat) {
            if (!parent.empty()) c.remove_attribute("parent");
            c.remove_child("animations");
            if (auto it = placed.find(cname); it != placed.end()) place_connection(c, it->second);
        }
    }
    for (bool more = true; more;) {  // (no point hangs on them any more: only the cockpit's own chain stays)
        more = false;
        for (auto c = connections.first_child(); c;) {
            const auto next = c.next_sibling();
            bool other = static_cast<bool>(c.child("parts"));
            for (auto p : c.child("parts").children("part")) other &= !seat.contains(p.attribute("name").value());
            if (other) connections.remove_child(c), more = true;
            c = next;
        }
    }
    std::set<std::string> chain;
    for (auto& g : gone)
        if (seat.contains(g)) chain.insert(g);
    take_out(connections, chain);
    add_hull(connections, hull, "part ");
    // the lights in and at the cockpit go with it, the hull's go
    Bounds room;
    for (auto& p : like.shell)
        if (const auto it = seat.find(p.name); it != seat.end() && it->second && !p.bounds.empty) room.add(p.bounds.min.data()), room.add(p.bounds.max.data());
    std::size_t trail = 0;
    for (auto layer : comp.child("layers").children("layer")) {
        auto lights = layer.child("lights");
        for (auto l = lights.first_child(); l;) {
            const auto next = l.next_sibling();
            auto t = read_offset(l);
            bool near = !room.empty && static_cast<bool>(l.child("offset"));
            for (std::size_t k = 0; k < 3; ++k) near &= t.pos[k] > room.min[k] - 0.5f && t.pos[k] < room.max[k] + 0.5f;
            if (near) {
                if (auto p = l.child("offset").child("position"))
                    for (std::size_t k = 0; k < 3; ++k) {
                        const char* axis[] = {"x", "y", "z"};
                        p.attribute(axis[k]).set_value(t.pos[k] + moved[k]);
                    }
            } else {
                lights.remove_child(l);
            }
            l = next;
        }
        for (auto e : layer.child("trailemitters").children("emitter"))
            if (const auto it = placed.find(std::format("trail:{}", trail++)); it != placed.end()) place_connection(e, Transform{it->second.pos, {0, 0, 0, 1}});
    }
}

GltfFile shell_view(const GameFs& fs, const AssetIndex& index, const ShipTemplate& like) {
    ModelOptions with;
    with.connected = like.kind == OwnKind::Module || like.kind == OwnKind::Pad;
    with.loadout = "none";
    const Model model = load_model(fs, index, like.macro, with);
    const auto effects = effect_materials(fs);
    const auto comp_doc = fs.merge_xml(like.component_file);
    const auto seat = like.cls.starts_with("ship_") ? cockpit_parts(find_component(*comp_doc.doc, like.component)) : std::map<std::string, bool>();
    std::map<std::string, std::string> bays;  // slot -> what stands there: a yard's 25 landing places are two shapes
    for (auto& a : model.attachments)
        if (const auto m = find_macro(fs, index, a.macro); m && m->info.cls == "dockingbay") bays[a.slot] = a.component;
    GltfFile g;
    g.generator = "X4Kit";
    auto colour = [&](const char* name, std::array<float, 4> c) {
        GltfMaterial m;
        m.name = name, m.base_color = c, m.metallic = 0, m.roughness = 0.7f, m.blend = m.alpha = c[3] < 1, m.double_sided = false;
        g.materials.push_back(m);
        return static_cast<int>(g.materials.size() - 1);
    };
    const int kept = colour("kept", {0.42f, 0.5f, 0.6f, 1}), glass = colour("glass", {0.5f, 0.75f, 0.9f, 0.25f}), skin = colour("template", {0.62f, 0.62f, 0.64f, 1});
    std::map<std::string, const ShellPart*> own;
    for (auto& p : like.shell) own[p.name] = &p;
    std::map<std::string, std::size_t> meshes;
    GltfNode placed;
    for (std::size_t i = 0; i < model.parts.size(); ++i) {
        const auto& p = model.parts[i];
        const Mesh& m = model.meshes[i];
        if (p.invisible || m.indices.empty() || (!p.slot.empty() && !bays.contains(p.slot))) continue;
        if (!seat.empty()) {
            const auto it = seat.find(p.name);
            if (it == seat.end() || !it->second) continue;
        }
        const auto it = p.slot.empty() && p.ref.empty() ? own.find(p.name) : own.end();
        const bool choice = it != own.end() && it->second->what != ShellPart::What::Works;
        const auto bay = bays.find(p.slot);
        const Transform at = bay == bays.end() ? p.world : Transform{};
        const std::string node = choice ? "part:" + p.name : bay == bays.end() ? "kept" : "bay:" + bay->second + "." + p.name;
        if (bay != bays.end()) {
            GltfNode n;
            n.name = "kept", n.mesh = static_cast<int>(meshes.contains(node) ? meshes.at(node) : g.meshes.size());
            n.translation = {-p.world.pos[0], p.world.pos[1], p.world.pos[2]};
            n.rotation = {p.world.rot[0], -p.world.rot[1], -p.world.rot[2], p.world.rot[3]};
            if (meshes.contains(node)) {
                g.nodes.push_back(n);
                continue;
            }
            placed = n;
        }
        GltfPrimitive prim;
        std::map<std::uint32_t, std::uint32_t> used;
        auto groups = m.groups;
        if (groups.empty()) groups.push_back({"", 0, static_cast<std::uint32_t>(m.indices.size())});
        for (auto& grp : groups) {
            if (is_effect(grp, effects)) continue;
            for (std::uint32_t k = grp.first; k < grp.first + grp.count && k < m.indices.size(); ++k) {
                const auto v = m.indices[k];
                auto [slot, fresh] = used.try_emplace(v, static_cast<std::uint32_t>(prim.vertex_count()));
                if (fresh) {
                    const auto w = at.apply({m.positions[v * 3], m.positions[v * 3 + 1], m.positions[v * 3 + 2]});
                    prim.positions.insert(prim.positions.end(), {-w[0], w[1], w[2]});
                    const auto n = m.normals.size() == m.positions.size() ? at.rotate({m.normals[v * 3], m.normals[v * 3 + 1], m.normals[v * 3 + 2]}) : V3{0, 1, 0};
                    prim.normals.insert(prim.normals.end(), {-n[0], n[1], n[2]});
                }
                prim.indices.push_back(slot->second);
            }
        }
        if (prim.indices.empty()) continue;
        prim.material = !choice ? kept : it->second->what == ShellPart::What::Glass ? glass : it->second->fate == ShellFate::Keep ? kept : skin;
        auto [slot, fresh] = meshes.try_emplace(node, g.meshes.size());
        if (fresh) {
            GltfNode n;
            if (bay != bays.end()) n = placed;
            else n.name = node, n.mesh = static_cast<int>(g.meshes.size());
            g.nodes.push_back(n);
            g.meshes.push_back({node, {}, {}});
        }
        g.meshes[slot->second].primitives.push_back(std::move(prim));
    }
    return g;
}

}  // namespace x4
