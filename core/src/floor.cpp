// Own floors on docks and yards (shell.h; docs/MODELS.md, "Own floors"): a room beside the template's own, and what people
// can reach on it, reckoned as the game does
#include <algorithm>
#include <cmath>
#include <format>
#include <set>

#include "shell.h"
#include "x4/entity.h"
#include "x4/error.h"

namespace x4 {
namespace {

using V3 = std::array<float, 3>;
constexpr const char* kConnection = "con_floor_x4kit";
constexpr float kAround = 8;  // metres round the floor that are looked at: farther than any step or gap told of

Mesh floor_mesh(const ShipFit& fit, const char* part) {
    Mesh out;
    out.positions = fit.hull.positions;
    for (std::size_t g = 0; g < fit.hull.groups.size() && g < fit.group_part.size(); ++g)
        if (fit.group_part[g] == part) {
            const auto& group = fit.hull.groups[g];
            out.indices.insert(out.indices.end(), fit.hull.indices.begin() + group.first, fit.hull.indices.begin() + group.first + group.count);
        }
    return out;
}

}  // namespace

bool floor_name(std::string_view node) {
    constexpr std::string_view word = "floor";
    if (node.size() < word.size()) return false;
    for (std::size_t i = 0; i < word.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(node[i])) != word[i]) return false;
    return node.size() == word.size() || !std::isalpha(static_cast<unsigned char>(node[word.size()]));
}

std::vector<Message> floor_checks(const ShipFit& fit, const ShipTemplate& like, const ShipImportOptions& options) {
    std::vector<Message> out;
    if (!like.around || like.kind != OwnKind::Module) return out;
    const Mesh floor = floor_mesh(fit, kFloorPart);
    if (floor.indices.empty()) {
        if (!fit.people.empty()) out.push_back({L("The model has places for people but no floor of its own: choose which piece they walk on, or the places are left out."), {}});
        return out;
    }
    Bounds box;
    for (auto i : floor.indices) box.add(&floor.positions[i * 3]);
    float widest = 0;
    for (std::size_t k = 0; k < 3; ++k) widest = std::max(widest, box.max[k] - box.min[k]);
    if (!(widest <= 2 * kWalkLimit)) {
        out.push_back({L("The own floor is %1 m across: the game lets nobody walk on a room larger than %2 m."), {std::format("{:.0f}", widest), std::format("{:.0f}", 2 * kWalkLimit)}});
        return out;
    }

    const auto o = shell_options(fit, like, options);
    std::set<std::string> gone;
    for (auto& p : like.shell)
        if (shell_fate(p, o) == ShellFate::Drop) gone.insert(p.name);
    std::vector<WalkPiece> pieces{{kFloorPart, floor, {}}};
    // (the hull takes the tags of what it stands for: where that is walked on, the hull is, too)
    const auto* was = stood_for(like, o);
    const bool solid = std::any_of(like.shell.begin(), like.shell.end(), [&](auto& p) { return shell_fate(p, o) == ShellFate::Solid; });
    if (was && !solid && std::any_of(like.walk.begin(), like.walk.end(), [&](auto& p) { return p.name == was->name; })) pieces.push_back({kHullPart, floor_mesh(fit, kHullPart), {}});
    const std::size_t own = pieces.size();
    for (auto& p : like.walk)
        if (!gone.contains(p.name)) pieces.push_back(p);
    Bounds within = box;
    for (std::size_t k = 0; k < 3; ++k) within.min[k] -= kAround, within.max[k] += kAround;
    const auto& rules = like.walk_rules;
    WalkMap map;
    try {
        map = walk_map(pieces, rules, within);
    } catch (const MessageError& e) {  // (an import goes on: only the check is left out)
        out.push_back(e.message);
        return out;
    }

    float all = 0, reached = 0, apart = 0;
    int largest = -1;
    std::set<int> joined;
    for (std::size_t i = 0; i < map.areas.size(); ++i) {
        const auto& a = map.areas[i];
        const auto it = a.pieces.find(0);
        if (it == a.pieces.end()) continue;
        all += it->second;
        // on the station's own ground as well: in one of its rooms or on a landing place, not on a ledge of the skin
        const bool meets = std::any_of(a.pieces.begin(), a.pieces.end(), [&](auto& p) { return p.first >= own && p.second >= 1 && pieces[p.first].name.find('/') != std::string::npos; });
        if (meets) reached += it->second, joined.insert(static_cast<int>(i));
        else if (it->second >= 4) apart += it->second;  // (tops of walls and railings are nobody's way)
        if (largest < 0) largest = static_cast<int>(i);
    }
    const auto figure = [](float v) { return std::format("{:.1f}", v); };
    const std::string step = std::format("{:.2f}", rules.climb), slope = std::format("{:.0f}", rules.slope);
    if (all < 1) {
        out.push_back({L("Nobody can stand on the own floor: its upper side has to face up, be flatter than %1° and leave %2 m of room above."), {slope, figure(rules.tall)}});
    } else if (joined.empty()) {
        std::vector<std::size_t> not_on;
        for (std::size_t i = 0; i < pieces.size(); ++i)
            if (i < own || pieces[i].name.find('/') == std::string::npos) not_on.push_back(i);
        if (const auto gap = map.gap(largest, not_on))
            out.push_back({L("Nobody gets from the landing places onto the own floor: the nearest ground lies %1 m aside and %2 m higher or lower. They have to touch, with no step over %3 m."), {figure(gap->aside), figure(std::abs(gap->up)), step}});
        else
            out.push_back({L("Nobody gets from the landing places onto the own floor: it lies farther than %1 m from where people walk on the template."), {"6"}});
    } else if (apart > 0) {
        out.push_back({L("%1 m² of the own floor cannot be reached on foot: a gap, a step over %2 m, a slope over %3° or a wall lies before it."), {figure(apart), step, slope}});
    }
    float steep = 0;  // between what is walked on and what is a wall
    const float flat = std::cos(rules.slope * 3.14159265f / 180), wall = std::cos(80 * 3.14159265f / 180);
    for (std::size_t t = 0; t + 2 < floor.indices.size(); t += 3) {
        const auto at = [&](std::size_t k) { const float* q = &floor.positions[floor.indices[t + k] * 3]; return V3{q[0], q[1], q[2]}; };
        const V3 a = at(0), b = at(1), c = at(2), e = {c[0] - a[0], c[1] - a[1], c[2] - a[2]}, f = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
        const V3 n = {e[1] * f[2] - e[2] * f[1], e[2] * f[0] - e[0] * f[2], e[0] * f[1] - e[1] * f[0]};
        const float l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (l > 0 && n[1] / l < flat && n[1] / l > wall) steep += l / 2;
    }
    if (steep > 1) out.push_back({L("%1 m² of the own floor are steeper than %2°: nobody walks there."), {figure(steep), slope}});
    for (auto& p : fit.people)
        if (const int at = map.at(p.place.pos); at < 0 || !map.areas[static_cast<std::size_t>(at)].pieces.contains(0))
            out.push_back({L("The place %1 for a person does not stand on the own floor."), {p.name}});
        else if (!joined.empty() && !joined.contains(at))
            out.push_back({L("The place %1 for a person cannot be reached on foot."), {p.name}});
    return out;
}

pugi::xml_node floor_component(pugi::xml_node components, const std::string& name, const std::string& geometry, const std::vector<ShipFit::Person>& people) {
    // as assets/interiors/rooms/room_arg_m_station_01.xml, the floor of the Argon docks
    auto c = components.append_child("component");
    c.append_attribute("name") = name.c_str();
    c.append_attribute("class") = "room";
    c.append_child("source").append_attribute("geometry") = geometry.c_str();
    c.append_child("layers").append_child("layer");
    auto connections = c.append_child("connections");
    const auto connection = [&](const std::string& n, const char* tags, const char* value) {
        auto k = connections.append_child("connection");
        k.append_attribute("name") = n.c_str();
        if (*value) k.append_attribute("value") = value;
        k.append_attribute("tags") = tags;
        return k;
    };
    connection("container", "contents", "0"), connection("position", "position", "1"), connection("space", "room", "");
    auto k = connection("con_part_floor", "part ", "");
    k.append_child("offset");
    auto part = k.append_child("parts").append_child("part");
    std::size_t n = 0;
    for (auto& p : people) {  // (npc_generic: the ones the game fills with passers-by, md/npc_instantiation.xml)
        auto offset = connection(std::format("con_npc_{}_{:03}", p.sits ? "sit" : "stand", ++n), p.sits ? "npc sit npc_generic " : "npc stand npc_generic ", "-1").append_child("offset");
        auto pos = offset.append_child("position");
        pos.append_attribute("x") = p.place.pos[0], pos.append_attribute("y") = p.place.pos[1], pos.append_attribute("z") = p.place.pos[2];
        auto q = offset.append_child("quaternion");
        q.append_attribute("qx") = p.place.rot[0], q.append_attribute("qy") = p.place.rot[1], q.append_attribute("qz") = p.place.rot[2], q.append_attribute("qw") = p.place.rot[3];
    }
    return part;
}

void hang_floor(pugi::xml_node component, pugi::xml_node macro, const std::string& floor) {
    for (auto [node, key] : {std::pair{component, "name"}, {macro, "ref"}})
        while (auto old = node.child("connections").find_child_by_attribute("connection", key, kConnection)) node.child("connections").remove_child(old);
    if (floor.empty()) return;
    auto c = component.child("connections").append_child("connection");
    c.append_attribute("name") = kConnection, c.append_attribute("tags") = "room";
    c.append_child("offset");
    auto connections = macro.child("connections") ? macro.child("connections") : macro.append_child("connections");
    auto m = connections.append_child("connection");
    m.append_attribute("ref") = kConnection;
    auto to = m.append_child("macro");
    to.append_attribute("ref") = (floor + "_macro").c_str(), to.append_attribute("connection") = "position";
}

}  // namespace x4
