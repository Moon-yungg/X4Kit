// Own landing pads for ships (pad.h)
#include "pad.h"

#include <algorithm>
#include <cmath>
#include <set>

#include "shell.h"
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

const ShipPoint* point(const std::vector<ShipPoint>& points, const std::string& name) {
    for (auto& p : points)
        if (p.name == name) return &p;
    return nullptr;
}

// the heights at which a plumb line meets the model
std::vector<float> levels(const Mesh& m, float x, float z) {
    std::vector<float> out;
    for (std::size_t t = 0; t + 2 < m.indices.size(); t += 3) {
        const float *a = &m.positions[m.indices[t] * 3], *b = &m.positions[m.indices[t + 1] * 3], *c = &m.positions[m.indices[t + 2] * 3];
        const float area = (b[0] - a[0]) * (c[2] - a[2]) - (c[0] - a[0]) * (b[2] - a[2]);
        if (std::abs(area) < 1e-9f) continue;
        const float v = ((x - a[0]) * (c[2] - a[2]) - (c[0] - a[0]) * (z - a[2])) / area, w = ((b[0] - a[0]) * (z - a[2]) - (x - a[0]) * (b[2] - a[2])) / area;
        if (v < 0 || w < 0 || v + w > 1) continue;
        out.push_back(a[1] + v * (b[1] - a[1]) + w * (c[1] - a[1]));
    }
    std::sort(out.begin(), out.end());
    return out;
}

Transform turned_to(V3 at, V3 d) {
    const float w = 1 + d[2];
    if (w < 1e-4f) return {at, {0, 1, 0, 0}};
    const float n = 1 / std::sqrt(d[0] * d[0] + d[1] * d[1] + w * w);  // (+z crossed with d)
    return {at, {-d[1] * n, d[0] * n, 0, w * n}};
}

void strip(pugi::xml_node component, const std::set<std::string>& names) {
    auto connections = component.child("connections");
    for (auto c = connections.first_child(); c;) {
        const auto next = c.next_sibling();
        const auto tags = tags_of_connection(c);
        const bool frame = tags.contains("contents") || tags.contains("position") || tags.contains("component") || std::string_view(c.attribute("name").value()) == "space";
        if (!frame && !names.contains(c.attribute("name").value())) {
            connections.remove_child(c);
        } else {
            c.remove_attribute("parent");  // (it hung on a part that goes; no such one is moved from where it is)
            for (auto x = c.first_child(); x;) {
                const auto after = x.next_sibling();
                if (std::string_view(x.name()) != "offset") c.remove_child(x);
                x = after;
            }
        }
        c = next;
    }
    for (auto layer : component.child("layers").children("layer")) layer.remove_children();
}

// what can be moved of the single landing place
void name_points(ShipTemplate& like) {
    const auto& b = like.bays[0];
    if (!b.whole()) return;
    for (auto [name, tag] : {std::pair(b.stand, "dockpos"), {b.line, "todock"}, {b.leave, "launchpos"}}) {
        ShipPoint p;
        p.name = name, p.tags = tag, p.kind = ShipPointKind::Dock, p.place = b.places.at(name);
        like.points.push_back(std::move(p));
    }
}

}  // namespace

bool bare_pad(const ShipTemplate& like, const ShipImportOptions& o) { return like.kind == OwnKind::Pad && (o.bare || o.invisible); }

void read_pad_bays(const GameFs& fs, const AssetIndex& index, const pugi::xml_node& component, ShipTemplate& like) {
    const auto pad = find_macro(fs, index, like.macro);
    for (auto& c : pad->info.connections) {
        const auto bay = find_macro(fs, index, c.macro);
        const auto at = component.child("connections").find_child_by_attribute("connection", "name", c.ref.c_str());
        if (!at || !bay || bay->info.cls != "dockingbay" || !bay->component || !bay->component->exists) continue;
        ShipTemplate::PadBay b;
        b.connection = c.ref, b.macro = bay->info.name, b.macro_file = bay->match.path;
        b.component = bay->info.component, b.component_file = bay->component->path;
        const auto doc = read_index_file(fs, b.component_file);
        const auto comp = find_component(*doc, b.component);
        Transform joint;
        for (auto x : comp.child("connections").children("connection"))
            if (tags_of_connection(x).contains("component")) joint = place_of_connection(comp, x);
        b.base = place_of_connection(component, at) * joint.inverse();
        const auto macros = read_index_file(fs, b.macro_file);
        for (auto d : macros->select_nodes("//docksize")) {
            const auto t = tags_of_connection(d.node());
            b.sizes.insert(t.begin(), t.end());
        }
        for (auto x : comp.child("connections").children("connection")) {
            const auto tags = tags_of_connection(x);
            for (auto [tag, name] : {std::pair("dockpos_pivot", &b.stand), {"dockpos", &b.dock}, {"todock", &b.line}, {"launchpos", &b.leave}}) {
                if (!tags.contains(tag) || !name->empty()) continue;
                *name = x.attribute("name").value();
                b.places[*name] = b.base * place_of_connection(comp, x);
            }
        }
        if (b.stand.empty()) b.stand = b.dock;
        like.bays.push_back(std::move(b));
    }
    if (like.bays.size() == 1) name_points(like);
}

std::set<std::string> pad_sizes(const ShipTemplate& like) {
    std::set<std::string> out;
    for (auto& b : like.bays)
        for (auto s : {"s", "m"})
            if (b.whole() && b.sizes.contains(std::string("dock_") + s)) out.insert(s);
    return out;
}

ShipTemplate pad_template(ShipTemplate like, const ShipImportOptions& o) {
    if (!bare_pad(like, o)) return like;
    const auto sizes = pad_sizes(like);
    const std::string size = !o.size.empty() ? o.size : sizes.contains("s") ? "s" : "m";
    if (!sizes.contains(size)) throw MessageError({size == "m" ? L("%1 has no landing place for ships of size M.") : L("%1 has no landing place for ships of size S."), {like.macro}});
    like.size = size;
    if (like.bays.size() == 1) return like;
    auto b = *std::find_if(like.bays.begin(), like.bays.end(), [&](auto& x) { return x.whole() && x.sizes.contains("dock_" + size); });
    b.turned = b.places.at(b.stand).inverse();
    b.base = b.turned * b.base;
    for (auto& [name, place] : b.places) place = b.turned * place;
    like.bays = {std::move(b)}, like.points.clear();
    name_points(like);
    const V3 r = ship_room(like.bays[0].sizes);  // (as large as the largest ship that lands: the platforms round it are not its own)
    like.whole = {};
    for (const V3 corner : {V3{-r[0], 0, -r[2]}, V3{r[0], 2 * r[1], r[2]}}) like.whole.add(corner.data());
    return like;
}


std::optional<float> pad_ground(const Mesh& model, const ShipTemplate& like, float scale, const std::array<float, 3>& move) {
    if (like.bays.size() != 1 || like.points.size() != 3) return std::nullopt;
    const auto& stand = like.points[0].place.pos;
    const float free = 2 * ship_room(like.bays[0].sizes)[1];  // (the floor of a hangar, not its roof)
    const auto at = levels(model, (stand[0] - move[0]) / scale, (stand[2] - move[2]) / scale);
    for (std::size_t i = 0; i < at.size(); ++i)
        if (i + 1 == at.size() || (at[i + 1] - at[i]) * scale > free) return at[i] * scale + move[1];
    return std::nullopt;
}

void settle_pad(ShipFit& fit, const ShipTemplate& like, const ShipImportOptions& o) {
    if (like.bays.size() != 1 || like.points.size() != 3)
        throw MessageError({L("%1 has several landing places or none that could be moved: only its own platforms can stay."), {like.macro}});
    fit.points = like.points;
    auto& stand = fit.points[0];
    V3 moved{};
    if (!o.points.contains(stand.name))
        if (const auto ground = pad_ground(fit.hull, like)) moved[1] = *ground - stand.place.pos[1];
    for (auto& p : fit.points) {
        if (const auto it = o.points.find(p.name); it != o.points.end()) {
            const auto rot = p.place.rot;
            if (&p == &stand) moved = sub(it->second.pos, p.place.pos);  // (the ways to it follow, unless they have places of their own)
            p.place = it->second;
            if (p.place.rot == std::array<float, 4>{0, 0, 0, 1}) p.place.rot = rot;
        } else {
            p.place.pos = add(p.place.pos, moved);
        }
    }
}

std::vector<ShellZone> pad_zones(const ShipFit& fit, const ShipTemplate& like) {
    std::vector<ShellZone> out;
    if (fit.points.size() != 3 || like.bays.size() != 1) return out;
    const V3 r = ship_room(like.bays[0].sizes);
    const Transform& stand = fit.points[0].place;
    ShellZone pad;
    pad.name = fit.points[0].name, pad.place = stand;
    pad.box.min = {-r[0], 1, -r[2]}, pad.box.max = {r[0], 2 * r[1], r[2]}, pad.box.empty = false;
    out.push_back(pad);
    const V3 middle = stand.apply({0, r[1] + 1, 0});
    const auto& b = like.bays[0];
    const V3 front = (stand * b.places.at(b.stand).inverse() * b.places.at(b.dock)).pos;  // what the ways lead to
    for (std::size_t i = 1; i < 3; ++i) {
        const V3 to = sub(fit.points[i].place.pos, front);
        const float far = std::sqrt(dot(to, to));
        if (far < 1) continue;
        ShellZone way;
        way.kind = ShellZone::Kind::Approach, way.name = fit.points[i].name, way.place = turned_to(middle, mul(to, 1 / far));
        // the ship keeps lying as it will stand: how wide it is across its way
        V3 half{};
        for (std::size_t k = 0; k < 2; ++k) {
            const V3 axis = way.place.rotate({k == 0 ? 1.0f : 0.0f, k == 1 ? 1.0f : 0.0f, 0});
            for (std::size_t j = 0; j < 3; ++j) half[k] += std::abs(dot(axis, stand.rotate({j == 0 ? 1.0f : 0.0f, j == 1 ? 1.0f : 0.0f, j == 2 ? 1.0f : 0.0f}))) * r[j];
        }
        way.box.min = {-half[0], -half[1], 0}, way.box.max = {half[0], half[1], far}, way.box.empty = false;
        out.push_back(way);
    }
    return out;
}

std::vector<Message> pad_checks(const ShipFit& fit, const ShipTemplate& like) {
    std::vector<Message> out;
    if (fit.hull.indices.empty() || fit.points.empty()) return out;
    const V3 at = fit.points[0].place.pos;
    const auto ground = levels(fit.hull, at[0], at[2]);
    if (std::none_of(ground.begin(), ground.end(), [&](float y) { return std::abs(y - at[1]) < 0.5f; }))
        out.push_back({L("There is no ground of the model at the landing place: ships would stand in the air or in the floor."), {}});
    bool covered = false, closed = false;
    for (auto& z : pad_zones(fit, like)) (z.kind == ShellZone::Kind::Pad ? covered : closed) |= zone_reached(fit.hull, z);
    if (covered) out.push_back({L("The model leaves too little room for the largest ships of this size at the landing place."), {}});
    else if (closed) out.push_back({L("The model stands in the way between the landing place and its approach or departure point. Move the points, or leave an opening there."), {}});
    return out;
}

void build_bare_pad(pugi::xml_node comp, const ShipTemplate& like, const std::string& name, const std::string& hull) {
    comp.attribute("name").set_value(name.c_str());
    const auto at = like.bays[0].turned * place_of_connection(comp, comp.child("connections").find_child_by_attribute("connection", "name", like.bays[0].connection.c_str()));
    strip(comp, {like.bays[0].connection});
    place_connection(comp.child("connections").find_child_by_attribute("connection", "name", like.bays[0].connection.c_str()), at);
    if (!hull.empty()) add_hull(comp.child("connections"), hull, "part platformcollision ");
}

pugi::xml_node build_bare_bay(pugi::xml_node comp, const ShipTemplate& like, const ShipFit& fit, const std::string& name, const std::string& geometry) {
    const auto& b = like.bays[0];
    comp.attribute("name").set_value(name.c_str());
    auto source = comp.child("source") ? comp.child("source") : comp.prepend_child("source");
    if (!source.attribute("geometry")) source.append_attribute("geometry");
    source.attribute("geometry").set_value(geometry.c_str());
    strip(comp, {b.stand, b.dock, b.line, b.leave});
    auto connections = comp.child("connections");
    const Transform inside = b.base.inverse(), stand = point(fit.points, b.stand)->place;
    for (auto& [of, was] : b.places) {
        const auto* p = point(fit.points, of);
        // (the front of the ship, where the game's bays have a second point, goes along with its middle)
        const Transform to = p ? p->place : stand * b.places.at(b.stand).inverse() * was;
        place_connection(connections.find_child_by_attribute("connection", "name", of.c_str()), inside * to);
    }
    // a bay without any part was not seen in the game or a mod: one of a few centimetres, which nobody sees
    auto c = connections.append_child("connection");
    c.append_attribute("name") = "con_plate_x4kit", c.append_attribute("tags") = "part nocollision geometryinvisible ";
    c.append_child("offset");
    auto part = c.append_child("parts").append_child("part");
    part.append_attribute("name") = "part_bay";
    return part;
}

void build_bare_bay_macro(pugi::xml_node macro, const std::string& name, const std::string& component, bool hovering) {
    macro.attribute("name").set_value(name.c_str());
    macro.child("component").attribute("ref").set_value(component.c_str());
    macro.remove_child("connections");  // (they hung on what is gone)
    auto p = macro.child("properties");
    p.child("effects").remove_child("cargotube");  // (sounds of a part the bay does not have)
    if (!p.child("effects").first_child()) p.remove_child("effects");
    auto put = [&](const char* element, const char* key) {
        auto e = p.child(element) ? p.child(element) : p.append_child(element);
        if (!e.attribute(key)) e.append_attribute(key);
        e.attribute(key).set_value("0");
    };
    put("room", "walkable");  // nobody can get out: there is no floor of a bay to stand on
    if (hovering) put("dock", "uselandinggear");
}

}  // namespace x4
