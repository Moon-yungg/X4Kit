// The moving parts of weapons: read from a template, written for a new one (weapon_parts.h, docs/MODELS.md)
#include "weapon_parts.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <functional>
#include <set>

#include "own_motion.h"
#include "x4/error.h"
#include "x4/gamefs.h"

namespace x4 {
namespace {

std::string lower(std::string_view s) {
    std::string out(s);
    for (auto& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}
std::vector<std::string> words(std::string_view s) {
    std::vector<std::string> out;
    for (std::size_t at = 0; at < s.size();) {
        const auto end = std::min(s.find(' ', at), s.size());
        if (end > at) out.emplace_back(s.substr(at, end - at));
        at = end + 1;
    }
    return out;
}
bool has_word(std::string_view s, std::string_view word) {
    const auto w = words(s);
    return std::find(w.begin(), w.end(), word) != w.end();
}
bool firing(std::string_view animation) { return animation.find("firing") != std::string_view::npos; }

void set_offset(pugi::xml_node connection, const Transform& t) {
    connection.remove_child("offset");
    auto o = connection.prepend_child("offset");
    if (t.pos != std::array<float, 3>{}) {
        auto p = o.append_child("position");
        p.append_attribute("x") = t.pos[0], p.append_attribute("y") = t.pos[1], p.append_attribute("z") = t.pos[2];
    }
    if (std::abs(t.rot[3]) < 0.999999f) {
        auto q = o.append_child("quaternion");
        q.append_attribute("qx") = t.rot[0], q.append_attribute("qy") = t.rot[1], q.append_attribute("qz") = t.rot[2], q.append_attribute("qw") = t.rot[3];
    }
}

}  // namespace

bool ready_pose(std::string_view animation) { return animation == "turret_active" || animation == "turretloop_active"; }

const char* to_string(WeaponPart::Role r) {
    static const char* n[] = {"still", "turns", "tilts", "recoils", "moves"};
    return n[static_cast<int>(r)];
}

std::vector<AniTrack> weapon_animations(const GameFs& fs, const Model& model) {
    const auto* vf = fs.find(model.geometry + ".ani");
    if (!vf) return {};
    try {
        return read_ani(fs.read(vf->base ? *vf->base : vf->patches.back()));
    } catch (const Error&) {  // (a mod's broken file: the weapon then stands as its component says)
        return {};
    }
}

std::map<std::string, Transform> weapon_pose(const Model& model, const std::vector<AniTrack>& animations, bool (*stands)(std::string_view)) {
    std::map<std::string, const ModelPart*> by_name;
    for (auto& p : model.parts)
        if (p.slot.empty()) by_name.try_emplace(p.name, &p);
    std::map<std::string, Transform> moves;
    for (auto& a : animations)
        if (stands(a.animation)) moves.try_emplace(a.part, ani_pose(a));
    std::map<std::string, Transform> out;
    std::function<Transform(const ModelPart&, int)> world = [&](const ModelPart& p, int depth) -> Transform {
        if (auto it = out.find(p.name); it != out.end()) return it->second;
        Transform own = p.local;
        // (the key is turned by the connection's offset, place and all, and stands in for the part's own: X4.exe 9.00, 74c890, 746910)
        if (auto m = moves.find(p.name); m != moves.end()) own = own * p.within.inverse() * m->second;
        const auto parent = by_name.find(p.parent);
        if (parent != by_name.end() && depth < 32) own = world(*parent->second, depth + 1) * own;
        return out[p.name] = own;
    };
    for (auto& [name, p] : by_name) world(*p, 0);
    return out;
}

std::vector<WeaponPart> weapon_parts(const pugi::xml_node& component, const Model& model, const std::map<std::string, Transform>& pose) {
    struct Known {
        std::string connection, parent;
        bool turns = false, tilts = false;
        std::size_t triangles = 0;
    };
    std::map<std::string, Known> known;
    std::vector<std::string> order;
    std::vector<std::string> muzzles;  // the parts they hang on
    for (auto c : component.child("connections").children("connection")) {
        const std::string parent = c.attribute("parent").value();
        for (auto p : c.child("parts").children("part")) {
            Known k{c.attribute("name").value(), parent};
            for (auto r : c.child("restrictions").children("restriction")) {
                const std::string type = r.attribute("type").value();
                k.turns |= type == "rotation_y";
                k.tilts |= type == "rotation_x";
            }
            const std::string name = p.attribute("name").value();
            if (known.try_emplace(name, k).second) order.push_back(name);
        }
        if ((has_word(c.attribute("tags").value(), "laser") || has_word(c.attribute("tags").value(), "rocket")) && !parent.empty()) muzzles.push_back(parent);
    }
    for (std::size_t i = 0; i < model.parts.size(); ++i)
        if (auto it = known.find(model.parts[i].name); it != known.end() && model.parts[i].slot.empty() && !model.parts[i].invisible) it->second.triangles = model.parts[i].triangles;
    auto ancestors = [&](std::string name) {  // nearest first
        std::vector<std::string> out;
        for (auto it = known.find(name); it != known.end() && out.size() < 32; it = known.find(it->second.parent)) {
            if (it->second.parent.empty() || !known.contains(it->second.parent)) break;
            out.push_back(it->second.parent);
        }
        return out;
    };
    std::set<std::string> wanted;
    for (auto& [name, k] : known)
        if (k.turns || k.tilts) wanted.insert(name);
    const std::set<std::string> jointed = wanted;
    for (auto& m : muzzles)
        if (known.contains(m)) wanted.insert(m);
    // the still part: what the first moving one stands on, else the largest of those that hang on nothing
    std::string still;
    for (auto& name : order) {
        if (!jointed.contains(name)) continue;
        const auto up = ancestors(name);
        if (!up.empty() && !jointed.contains(up.back())) still = up.back();
        break;
    }
    if (still.empty()) {
        std::size_t most = 0;
        for (auto& name : order) {
            const auto& k = known.at(name);
            if (!k.parent.empty() || jointed.contains(name)) continue;
            // (decals and lights are parts, too: "part_..." and "detail_xl_..." are the solid ones)
            const std::size_t weight = k.triangles + (name.starts_with("part_") ? 1'000'000'000 : 1);
            if (weight > most) most = weight, still = name;
        }
    }
    std::vector<WeaponPart> out;
    WeaponPart base;
    base.name = still.empty() ? "part_main" : still;
    if (still.empty() && wanted.contains(base.name)) base.name = "part_x4kit_base";
    if (!still.empty()) base.connection = known.at(still).connection;
    out.push_back(base);
    wanted.erase(still);
    std::vector<std::string> rest(wanted.begin(), wanted.end());
    std::stable_sort(rest.begin(), rest.end(), [&](auto& a, auto& b) { return ancestors(a).size() < ancestors(b).size(); });
    for (auto& name : rest) {
        const auto& k = known.at(name);
        WeaponPart p;
        p.name = name, p.connection = k.connection;
        p.role = k.turns ? WeaponPart::Role::Turns : k.tilts ? WeaponPart::Role::Tilts : WeaponPart::Role::Recoils;
        for (auto& up : ancestors(name))
            if (up == still || wanted.contains(up)) {
                p.parent = up;
                break;
            }
        if (auto at = pose.find(name); at != pose.end()) p.place = at->second;
        out.push_back(std::move(p));
    }
    return out;
}

std::string weapon_part_named(const std::vector<WeaponPart>& parts, std::string_view name) {
    auto n = lower(name);
    if (n.size() > 4 && n[n.size() - 4] == '.' && std::all_of(n.end() - 3, n.end(), [](char c) { return c >= '0' && c <= '9'; })) n.resize(n.size() - 4);
    for (auto& p : parts)
        if (lower(p.name) == n) return p.name;
    return {};
}

std::vector<WeaponPart> build_weapon_connections(pugi::xml_node component, const ShipTemplate& like, const ShipFit& fit,
                                                 const std::map<std::string, bool>& filled) {
    auto connections = component.child("connections");
    auto has_mesh = [&](const std::string& name) {
        const auto it = filled.find(name);
        return it != filled.end() && it->second;
    };
    std::vector<WeaponPart> kept;
    for (auto& p : fit.parts) {
        if (!has_mesh(p.name) && (p.role == WeaponPart::Role::Still || p.role == WeaponPart::Role::Recoils)) continue;
        kept.push_back(p);
    }
    auto is_kept = [&](const std::string& name) { return std::any_of(kept.begin(), kept.end(), [&](auto& p) { return p.name == name; }); };
    auto nearest = [&](std::string name) {  // the part itself or the nearest one above it that stays
        for (int depth = 0; depth < 32 && !name.empty() && !is_kept(name); ++depth) {
            const auto it = std::find_if(like.parts.begin(), like.parts.end(), [&](auto& p) { return p.name == name; });
            name = it == like.parts.end() ? std::string() : it->parent;
        }
        return name;
    };
    for (auto& p : kept) p.parent = nearest(p.parent);
    auto place_of = [&](const std::string& name) {
        for (auto& p : kept)
            if (p.name == name) return p.place;
        return Transform{};
    };
    // the element that says which frames an animation has; it moves with the parts when its own one goes
    pugi::xml_document kept_animations;
    std::string animated;
    for (auto c : connections.children("connection"))
        if (auto a = c.child("animations"); a.child("animation") && !kept_animations.first_child())
            if (const std::string first = a.child("animation").attribute("name").value(); first.starts_with("turret") || firing(first)) {
                kept_animations.append_copy(a);
                for (auto& p : kept)
                    if (p.connection == c.attribute("name").value()) animated = p.name;
            }
    if (animated.empty() && kept_animations.first_child() && !kept.empty()) animated = kept.front().name;

    std::map<std::string, Transform> points;
    for (auto& p : fit.points) points[p.name] = p.place;
    for (auto c = connections.first_child(); c;) {
        auto next = c.next_sibling();
        const std::string name = c.attribute("name").value();
        const auto mine = std::find_if(kept.begin(), kept.end(), [&](auto& p) { return !p.connection.empty() && p.connection == name; });
        if (mine != kept.end()) {
            for (auto child : {"parts", "animations", "waypoints"}) c.remove_child(child);
        } else if (c.child("parts")) {
            connections.remove_child(c);
        } else {
            const std::string parent = nearest(c.attribute("parent").value());
            c.remove_child("animations");
            if (auto it = points.find(name); it != points.end()) set_offset(c, parent.empty() ? it->second : place_of(parent).inverse() * it->second);
            if (parent.empty()) c.remove_attribute("parent");
            else c.attribute("parent").set_value(parent.c_str());
        }
        c = next;
    }
    for (auto& p : kept) {
        auto c = p.connection.empty() ? pugi::xml_node() : connections.find_child_by_attribute("connection", "name", p.connection.c_str());
        if (!c) {
            c = connections.append_child("connection");
            c.append_attribute("name") = "con_base_x4kit";
            c.append_attribute("tags") = "part ";
        }
        // tags: no moving pictures any more, and drawn from afar like the hull it now is
        std::string tags;
        for (auto& w : words(c.attribute("tags").value()))
            if (w != "textureanimation" && !w.starts_with("detail_") && w != "animation") tags += w + " ";
        if (p.name == animated) tags += "animation ";
        if (!c.attribute("tags")) c.append_attribute("tags");
        c.attribute("tags").set_value(tags.c_str());
        c.remove_attribute("hidden");
        if (!has_mesh(p.name)) c.append_attribute("hidden") = "true";
        c.remove_attribute("parent");
        if (!p.parent.empty()) c.append_attribute("parent") = p.parent.c_str();
        set_offset(c, p.parent.empty() ? p.place : place_of(p.parent).inverse() * p.place);
        if (p.name == animated) c.append_copy(kept_animations.first_child());
        c.append_child("parts").append_child("part").append_attribute("name") = p.name.c_str();
    }
    return kept;
}

std::vector<AniTrack> build_weapon_animations(const ShipTemplate& like, const std::vector<WeaponPart>& parts, const pugi::xml_node& component, float scale) {
    std::vector<AniTrack> out;
    std::vector<std::pair<std::string, float>> named;  // the animations the component lists, with their seconds
    std::set<std::string> animated;                     // the part that lists them and what hangs on it (parents first)
    for (auto c : component.child("connections").children("connection"))
        for (auto a : c.child("animations").children("animation")) {
            named.push_back({a.attribute("name").value(), std::max(1.0f, a.attribute("end").as_float() - a.attribute("start").as_float()) / 30});
            animated.insert(c.child("parts").child("part").attribute("name").value());
        }
    for (auto& p : parts)
        if (animated.contains(p.parent)) animated.insert(p.name);
    for (auto& p : parts)
        for (auto& [animation, seconds] : named) {
            if (!animated.contains(p.name)) continue;
            const auto old = std::find_if(like.animations.begin(), like.animations.end(), [&](auto& t) { return t.part == p.name && t.animation == animation; });
            auto t = ani_track(p.name, animation, old == like.animations.end() ? seconds : old->duration);
            if (old != like.animations.end() && firing(animation) && old->keys[0].size() > 1) {
                std::array<float, 3> far{};
                float most = 0;
                for (auto& k : old->keys[0]) {
                    std::array<float, 3> d{};
                    float l = 0;
                    for (std::size_t i = 0; i < 3; ++i) d[i] = (k.value[i] - old->keys[0][0].value[i]) * scale, l += d[i] * d[i];
                    if (std::isfinite(l) && l > most) most = l, far = d;
                }
                if (most > 1e-6f) {  // back at once, forward again until the end, in straight lines as the game's lasers do
                    auto key = [](std::array<float, 3> v, float time, std::uint32_t how) {
                        AniKey k;
                        k.value = v, k.time = time, k.interpolation = {how, how, how};
                        return k;
                    };
                    t.keys[0] = {key({}, 0, 2), key(far, std::min(1.0f / 30, t.duration / 2), 2), key({}, t.duration, 1)};
                }
            }
            out.push_back(std::move(t));
        }
    return out;
}

// ---- ships ----

bool rest_pose(std::string_view animation) { return animation.ends_with("_inactive") || animation.ends_with("_closed") || animation == "deactivated"; }

namespace {

bool moves(const AniTrack& t) {
    if (t.animation.starts_with("loop") || t.animation.starts_with("flaps")) return false;  // (pictures that run; what the pilot's stick steers)
    for (auto& keys : t.keys)
        for (auto& k : keys)
            for (std::size_t i = 0; i < 3; ++i)
                if (std::abs(k.value[i] - keys[0].value[i]) > 1e-4f) return true;
    return false;
}

constexpr std::array<const char*, 7> kInside = {"door", "elevator", "elevator_button", "trigger_interact", "ui", "fx", "engineeffect"};

struct Holder {
    pugi::xml_node connection;
    std::string parent;
};
std::map<std::string, Holder> holders(const pugi::xml_node& component) {  // own parts -> their connections
    std::map<std::string, Holder> out;
    for (auto c : component.child("connections").children("connection"))
        for (auto p : c.child("parts").children("part"))
            if (!p.attribute("ref")) out.try_emplace(p.attribute("name").value(), Holder{c, c.attribute("parent").value()});
    return out;
}

}  // namespace

std::vector<WeaponPart> moving_parts(const pugi::xml_node& component, const std::map<std::string, Transform>& pose, const std::vector<AniTrack>& animations,
                                     const std::set<std::string>& seen) {
    const auto held = holders(component);
    std::map<std::string, std::string> motion;  // part -> what moves it
    for (auto& t : animations) {
        const auto it = held.find(t.part);
        if (it == held.end() || motion.contains(t.part) || !moves(t)) continue;
        const std::string tags = it->second.connection.attribute("tags").value();
        // (what belongs to the inside, which a new hull does not bring)
        if (std::any_of(kInside.begin(), kInside.end(), [&](auto w) { return has_word(tags, w); })) continue;
        const auto end = t.animation.rfind('_');
        motion[t.part] = end == t.animation.npos ? std::string() : t.animation.substr(0, end);
    }
    auto up = [&](const std::string& name) {
        const auto it = held.find(name);
        return it == held.end() ? std::string() : it->second.parent;
    };
    std::set<std::string> wanted;
    for (auto& name : seen) {
        std::string at = name;
        for (int depth = 0; depth < 32 && !at.empty(); ++depth, at = up(at))
            if (motion.contains(at)) wanted.insert(at);
    }
    if (wanted.empty()) return {};
    std::vector<std::pair<std::size_t, WeaponPart>> found;
    for (auto& name : wanted) {
        WeaponPart p;
        p.name = name, p.role = WeaponPart::Role::Moves, p.motion = motion.at(name);
        p.connection = held.at(name).connection.attribute("name").value();
        std::size_t depth = 0;
        for (auto at = up(name); depth < 32 && !at.empty(); ++depth, at = up(at))
            if (p.parent.empty() && wanted.contains(at)) p.parent = at;
        if (auto at = pose.find(name); at != pose.end()) p.place = at->second;
        found.push_back({depth, std::move(p)});
    }
    std::stable_sort(found.begin(), found.end(), [](auto& a, auto& b) { return a.first < b.first; });
    std::vector<WeaponPart> out(1);
    out[0].name = wanted.contains("part_main") ? "part_hull_x4kit" : "part_main";
    for (auto& [depth, p] : found) out.push_back(std::move(p));
    return out;
}

std::vector<WeaponPart> kept_moving_parts(const ShipFit& fit) {
    std::set<std::string> kept;
    for (auto& g : fit.group_part)
        for (std::string at = g; !at.empty() && at != fit.parts.front().name && kept.insert(at).second;) {
            const auto p = std::find_if(fit.parts.begin(), fit.parts.end(), [&](auto& x) { return x.name == at; });
            at = p == fit.parts.end() ? std::string() : p->parent;
        }
    std::vector<WeaponPart> out;
    for (auto& p : fit.parts)
        if (kept.contains(p.name)) out.push_back(p);
    return out;
}

std::map<std::string, std::string> moving_carriers(const pugi::xml_node& component, const std::vector<WeaponPart>& kept) {
    const auto held = holders(component);
    std::map<std::string, std::string> out;
    for (auto& [name, h] : held) {
        std::string at = name;
        for (int depth = 0; depth < 32 && !at.empty(); ++depth) {
            if (std::any_of(kept.begin(), kept.end(), [&](auto& p) { return p.name == at; })) {
                out[name] = at;
                break;
            }
            const auto it = held.find(at);
            at = it == held.end() ? std::string() : it->second.parent;
        }
    }
    return out;
}

void build_moving_connections(pugi::xml_node component, const pugi::xml_node& from, const std::vector<WeaponPart>& kept, const std::vector<AniTrack>& animations,
                              const std::set<std::string>& filled) {
    const auto held = holders(from);
    auto connections = component.child("connections");
    for (auto& p : kept) {
        if (!held.contains(p.name)) continue;  // (the modder's own: build_own_connections)
        auto c = connections.append_copy(held.at(p.name).connection);
        for (auto child : {"parts", "animations", "waypoints"}) c.remove_child(child);
        std::string tags;  // drawn from afar like the hull it now is part of
        for (auto& w : words(c.attribute("tags").value()))
            if (w != "textureanimation" && w != "animation" && !w.starts_with("detail_")) tags += w + " ";
        if (!c.attribute("tags")) c.append_attribute("tags");
        c.attribute("tags").set_value((tags + "animation ").c_str());
        c.remove_attribute("hidden");
        if (!filled.contains(p.name)) c.append_attribute("hidden") = "true";
        c.remove_attribute("parent");
        const auto above = std::find_if(kept.begin(), kept.end(), [&](auto& x) { return x.name == p.parent; });
        if (above != kept.end()) c.append_attribute("parent") = p.parent.c_str();
        set_offset(c, above == kept.end() ? p.place : above->place.inverse() * p.place);
        // An animation is named where the template names it, at the part or at one above it (landing gears: "anim_main"). What
        // was named at one that is gone is named here
        auto list = c.append_child("animations");
        std::string at = p.name;
        for (int depth = 0; depth < 32 && held.contains(at) && (at == p.name || above == kept.end() || at != p.parent); ++depth, at = held.at(at).parent)
            for (auto a : held.at(at).connection.child("animations").children("animation")) {
                const std::string name = a.attribute("name").value();
                if (list.find_child_by_attribute("animation", "name", name.c_str())) continue;
                if (std::any_of(animations.begin(), animations.end(), [&](auto& t) { return t.part == p.name && lower(t.animation) == lower(name); })) list.append_copy(a);
            }
        if (!list.first_child()) c.remove_child(list);
        c.append_child("parts").append_child("part").append_attribute("name") = p.name.c_str();
    }
}

void build_own_connections(pugi::xml_node component, const std::vector<WeaponPart>& kept, const std::vector<ShipFit::OwnPart>& own, const std::set<std::string>& filled) {
    auto connections = component.child("connections");
    for (auto& p : kept) {
        const auto mine = std::find_if(own.begin(), own.end(), [&](auto& x) { return x.part == p.name; });
        if (mine == own.end()) continue;
        auto c = connections.append_child("connection");
        c.append_attribute("name") = p.connection.c_str();
        c.append_attribute("tags") = "part animation ";
        if (const auto group = move_group(mine->when); !group.empty()) c.append_attribute("group") = group.c_str();
        if (!filled.contains(p.name)) c.append_attribute("hidden") = "true";
        const auto above = std::find_if(kept.begin(), kept.end(), [&](auto& x) { return x.name == p.parent; });
        if (above != kept.end()) c.append_attribute("parent") = p.parent.c_str();
        set_offset(c, above == kept.end() ? p.place : above->place.inverse() * p.place);
        // the frames in a row as the game's files have them (1-2, 3-62, 63-64, 65-125): their number is the track's length at 30 a
        // second. The state named first is the one it starts in (X4.exe 9.00, 1169300)
        auto list = c.append_child("animations");
        int at = mine->tracks.size() == 1 ? 0 : 1;
        for (auto& t : mine->tracks) {
            const int frames = std::max(1, static_cast<int>(std::lround(t.duration * 30)));
            auto a = list.append_child("animation");
            a.append_attribute("name") = t.animation.c_str();
            a.append_attribute("start") = at;
            a.append_attribute("end") = at + frames;
            at += frames + 1;
        }
        c.append_child("parts").append_child("part").append_attribute("name") = p.name.c_str();
    }
}

std::vector<AniTrack> build_moving_animations(const std::vector<AniTrack>& animations, const std::vector<WeaponPart>& kept, float scale) {
    std::vector<AniTrack> out;
    for (auto& t : animations) {
        if (std::none_of(kept.begin(), kept.end(), [&](auto& p) { return p.name == t.part; })) continue;
        out.push_back(t);
        for (auto& k : out.back().keys[0]) {
            for (auto& v : k.value) v *= scale;
            for (std::size_t axis = 0; axis < 3; ++axis)
                for (const std::size_t at : {axis * 16 + 4, axis * 16 + 12}) {  // the handles' values (docs/formats/ani.md; `rest` begins at byte 28)
                    float v;
                    std::memcpy(&v, k.rest.data() + at, 4);
                    v *= scale;
                    std::memcpy(k.rest.data() + at, &v, 4);
                }
        }
    }
    return out;
}

}  // namespace x4
