// Component -> placed part meshes (docs/formats/xmf.md, "Models")
#include "x4/model.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>

#include "x4/catalog.h"
#include "x4/error.h"
#include "x4/gamefs.h"
#include "x4/index.h"
#include "x4/material.h"
#include "x4/ship_motion.h"
#include "x4/xmf.h"
#include "x4/ani.h"
#include "weapon_parts.h"

namespace x4 {
namespace {

float attr_f(const pugi::xml_node& n, const char* a, float def) { return n.attribute(a).as_float(def); }

}  // namespace

Transform read_offset(const pugi::xml_node& holder) {
    Transform t;
    auto off = holder.child("offset");
    if (auto p = off.child("position")) t.pos = {attr_f(p, "x", 0), attr_f(p, "y", 0), attr_f(p, "z", 0)};
    if (auto q = off.child("quaternion")) {
        t.rot = {attr_f(q, "qx", 0), attr_f(q, "qy", 0), attr_f(q, "qz", 0), attr_f(q, "qw", 1)};
        float len2 = t.rot[0] * t.rot[0] + t.rot[1] * t.rot[1] + t.rot[2] * t.rot[2] + t.rot[3] * t.rot[3];
        if (len2 > 1e-12f) {  // the files write 7 digits: renormalize so long chains do not drift
            float inv = 1.0f / std::sqrt(len2);
            for (auto& c : t.rot) c *= inv;
        } else {
            t.rot = {0, 0, 0, 1};
        }
    }
    return t;
}

std::map<std::string, Transform> ready_places(const GameFs& fs, const pugi::xml_node& component) {
    std::map<std::string, Transform> out;
    const auto connections = component.child("connections");
    if (!connections.find_child([](const pugi::xml_node& con) {
            return static_cast<bool>(con.child("animations").find_child([](const pugi::xml_node& a) { return ready_pose(a.attribute("name").value()); }));
        }))
        return out;
    const auto* vf = fs.find(normalize_path(component.child("source").attribute("geometry").value()) + ".ani");
    if (!vf) return out;
    try {
        for (auto& a : read_ani(fs.read(vf->base ? *vf->base : vf->patches.back())))
            if (ready_pose(a.animation)) out.try_emplace(normalize_path(a.part), ani_pose(a));
    } catch (const Error&) {  // (a mod's broken file: the turret then stands as its component says)
    }
    return out;
}

namespace {

struct ComponentDoc {
    XmlDoc doc;
    pugi::xml_node node;
    std::string file, geometry;

    struct Connection {
        pugi::xml_node node;
        Transform world;    // in the component's space
        std::string error;  // unresolved parent
    };
    std::vector<Connection> connections;  // file order
    std::map<std::string, Transform> ready;  // of a turret: how its parts stand when it may fire (normalized names)
    std::shared_ptr<pugi::xml_document> own;  // of the places that are in no file (use_places)

    // where a part stands in its connection. A key of an animation takes the place of what the part itself says (X4.exe 9.00), and
    // what a folding turret says is its place inside the hull: turret_arg_m_shotgun_01_mk1 is shown as it fires
    Transform within(const pugi::xml_node& part) const {
        const auto it = ready.find(normalize_path(part.attribute("name").as_string()));
        return it != ready.end() ? it->second : read_offset(part);
    }

    const Connection* find(std::string_view name) const {
        const auto key = normalize_path(name);
        for (auto& c : connections)
            if (normalize_path(c.node.attribute("name").as_string()) == key) return &c;
        return nullptr;
    }
};

// `parent` names a part; the connection holding that part carries this one. Walked as a chain, not recursively: a
// hostile file could nest as deep as it likes.
void place_connections(ComponentDoc& c) {
    std::map<std::string, std::pair<std::size_t, Transform>> by_part;  // part name (normalized) -> its connection, its own offset in it
    for (auto con : c.node.child("connections").children("connection")) {
        for (auto part : con.child("parts").children("part"))
            by_part[normalize_path(part.attribute("name").as_string())] = {c.connections.size(), c.within(part)};
        c.connections.push_back({con, read_offset(con), {}});
    }
    std::vector<int> state(c.connections.size(), 0);  // 0 todo, 1 on the chain, 2 placed
    for (std::size_t i = 0; i < c.connections.size(); ++i) {
        std::vector<std::size_t> chain;
        std::vector<Transform> below;  // for each of the chain: the offset of the part it hangs on
        std::optional<std::size_t> at = i;
        while (at && state[*at] == 0) {
            state[*at] = 1;
            chain.push_back(*at);
            below.emplace_back();
            const std::string parent = c.connections[*at].node.attribute("parent").as_string();
            at.reset();
            if (parent.empty()) break;
            if (auto it = by_part.find(normalize_path(parent)); it != by_part.end()) at = it->second.first, below.back() = it->second.second;
            else c.connections[chain.back()].error = "parent part not found: " + parent;
        }
        if (at && state[*at] == 1) {  // back onto this chain
            c.connections[chain.back()].error = "parent cycle";
            at.reset();
        }
        for (std::size_t k = chain.size(); k-- > 0;) {
            auto& own = c.connections[chain[k]];
            if (at) own.world = c.connections[*at].world * below[k] * own.world;
            state[chain[k]] = 2;
            at = chain[k];
        }
    }
}

ComponentDoc open_component(const GameFs& fs, const AssetIndex& ix, std::string_view name, bool folded = false) {
    auto m = ix.components.resolve(name);
    if (!m) throw Error(std::format("component {} is not in index/components.xml", name));
    if (!m->exists) throw Error(std::format("component {}: its file {} does not exist", name, m->path));
    ComponentDoc c;
    c.file = m->path;
    c.doc = read_index_file(fs, m->path);
    c.node = find_component(*c.doc, name);
    if (!c.node) throw Error(std::format("component {} is not in {}", name, m->path));
    c.geometry = normalize_path(c.node.child("source").attribute("geometry").as_string());
    if (!folded) c.ready = ready_places(fs, c.node);
    place_connections(c);
    return c;
}

// the file a binary path loads. An extension's file at the same path does not replace it: the game keeps that under
// extensions/<folder>/ and only merges XML; replacing is what subst_ catalogs do (docs/formats/extensions.md)
std::vector<std::uint8_t> read_vfs(const GameFs& fs, const std::string& path) {
    auto* vf = fs.find(path);
    if (!vf) throw Error("not in the game files: " + path);
    if (!vf->base) throw Error("no base file: " + path);
    return fs.read(*vf->base);
}

std::set<std::string> words(std::string_view s) {
    std::set<std::string> out;
    std::string w;
    for (char c : s) {
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            if (!w.empty()) out.insert(std::move(w));
            w.clear();
        } else {
            w += c;
        }
    }
    if (!w.empty()) out.insert(std::move(w));
    return out;
}

const char* tags_of(const ComponentDoc::Connection& c) { return c.node.attribute("tags").as_string(); }

bool fits(const ComponentDoc::Connection& slot, const ComponentDoc::Connection& equipment) {
    return equipment_fits(tags_of(slot), tags_of(equipment));
}

std::string slot_kind(const std::set<std::string>& tags) {
    if (tags.contains("part")) return {};  // geometry
    for (auto k : {"engine", "weapon", "turret", "shield"})  // a thruster has no slot: <virtualmacros>, no model
        if (tags.contains(k)) return k;
    return {};
}

// what is mounted into a slot, by the class of its macro or component; the kind of slot it goes into
std::string_view mounted_kind(std::string_view cls) {
    static const std::map<std::string_view, std::string_view> kinds{
        {"engine", "engine"}, {"weapon", "weapon"}, {"missilelauncher", "weapon"}, {"bomblauncher", "weapon"},
        {"turret", "turret"}, {"missileturret", "turret"}, {"shieldgenerator", "shield"}};
    const auto it = kinds.find(cls);
    return it == kinds.end() ? std::string_view() : it->second;
}

// a component's own side of the joint. Equipment's is, as in the game (code, docs/formats/xmf.md), the first connection with the tag
// of its kind: the game drops the word "component" when it reads the tags, and mods leave it out. Everything else, thrusters among
// it, has one tagged "component"
const ComponentDoc::Connection* component_connection(const ComponentDoc& c) {
    if (const auto kind = mounted_kind(c.node.attribute("class").as_string()); !kind.empty())
        for (auto& con : c.connections)
            if (words(tags_of(con)).contains(std::string(kind))) return &con;
    for (auto& con : c.connections)
        if (words(tags_of(con)).contains("component")) return &con;
    return nullptr;
}

constexpr int kMaxDepth = 8;               // attached macros inside attached macros; the game's L/XL ships nest 2 deep
constexpr std::size_t kMaxAttached = 4096; // a macro that contains itself several times would grow without end

struct Loader {
    const GameFs& fs;
    const AssetIndex& ix;
    const ModelOptions& opt;
    Model model;

    // each file is opened once, however often a turret or a shared part repeats
    std::map<std::string, std::pair<std::unique_ptr<ComponentDoc>, std::string>> components;  // or the error
    std::map<std::string, std::pair<Mesh, std::string>> meshes;
    std::map<std::string, std::vector<AniTrack>> opening;     // by geometry: the tracks that open something
    std::map<const ComponentDoc*, std::map<std::string, std::vector<ModelMove>>> moving;  // by part, likewise
    std::map<const ComponentDoc*, std::map<std::string, ModelDoor>> doors;  // by part, in the component's space
    struct Macro {
        std::optional<ResolvedMacro> found;
        std::string error;
        XmlDoc doc;
        pugi::xml_node loadout;  // its own <loadout id="default">
    };
    std::map<std::string, Macro> macros;
    XmlDoc library;  // libraries/loadouts.xml
    bool meshes_wanted = true;  // false: only what is attached where
    std::map<std::string, std::string> equip = {};  // ModelOptions::equip, normalized slot names
    std::set<std::string> only = {};

    const ComponentDoc* component(const std::string& name, std::string* error = nullptr) {
        auto [it, fresh] = components.try_emplace(normalize_path(name));
        if (fresh) {
            try {
                it->second.first = std::make_unique<ComponentDoc>(open_component(fs, ix, name, opt.folded));
            } catch (const Error& e) {
                it->second.second = e.what();
            }
        }
        if (error) *error = it->second.second;
        return it->second.first.get();
    }

    static bool own_place(std::string_view name) {
        const auto n = normalize_path(name);
        return n.starts_with(kOwnPlace) || n.starts_with(kOwnPad);
    }

    // X4Kit's own places of the model are those asked for, instead of those in its file. Before anything points at its
    // connections
    void use_places(const std::string& name) {
        auto it = components.find(normalize_path(name));
        if (!opt.places || it == components.end() || !it->second.first) return;
        if (opt.places->size() > 1000) throw Error("too many places");
        auto& c = *it->second.first;
        std::erase_if(c.connections, [](auto& con) { return own_place(con.node.attribute("name").as_string()); });
        c.own = std::make_shared<pugi::xml_document>();
        for (auto& p : *opt.places) {
            if (!own_place(p.name) || c.find(p.name)) throw Error("not a place of X4Kit's own, or there twice: " + p.name);
            Transform t{p.at, p.turn};
            float size = 0;
            for (float v : t.pos) if (!std::isfinite(v)) throw Error("bad position: " + p.name);
            for (float v : t.rot) size += v * v;
            if (!std::isfinite(size) || size < 1e-6f) throw Error("bad rotation: " + p.name);
            for (float& v : t.rot) v /= std::sqrt(size);
            auto n = c.own->append_child("connection");
            n.append_attribute("name") = p.name.c_str();
            n.append_attribute("tags") = p.tags.c_str();
            n.append_attribute("group") = p.group.c_str();
            c.connections.push_back({n, t, {}});
        }
    }

    Macro& macro(const std::string& name) {
        auto [it, fresh] = macros.try_emplace(normalize_path(name));
        if (fresh) it->second.found = find_macro(fs, ix, name, &it->second.error);
        return it->second;
    }

    pugi::xml_node own_loadout(Macro& m, std::string_view id) {
        if (!m.found) return {};
        if (!m.doc) m.doc = read_index_file(fs, m.found->match.path);
        for (auto n : m.doc->document_element().children("macro")) {
            if (normalize_path(n.attribute("name").as_string()) != normalize_path(m.found->info.name)) continue;
            for (auto l : n.child("properties").child("loadouts").children("loadout"))
                if (l.attribute("id").as_string() == id) return l;
        }
        return {};
    }

    pugi::xml_node root_loadout(Macro& m) {
        if (opt.loadout == "none") return {};
        const std::string id = opt.loadout.empty() ? "default" : opt.loadout;
        if (auto l = own_loadout(m, id)) {
            model.loadout = id + " (macro)";
            return l;
        }
        if (fs.find("libraries/loadouts.xml")) library = std::move(fs.merge_xml("libraries/loadouts.xml").doc);
        if (library)
            for (auto l : library->document_element().children("loadout")) {
                if (opt.loadout.empty() ? normalize_path(l.attribute("macro").as_string()) != normalize_path(m.found->info.name)
                                        : l.attribute("id").as_string() != id)
                    continue;
                model.loadout = std::string(l.attribute("id").as_string()) + " (libraries/loadouts.xml)";
                return l;
            }
        if (!opt.loadout.empty()) throw Error(std::format("no loadout {} for {}", id, m.found->info.name));
        return {};
    }

    // <uv_animation mapchannel="1"><uv_property name="u_offset"><key frame value>: between keys straight lines, also for
    // bezier ones (their handles are not read)
    static std::vector<UvAnimation> read_uv_animations(const pugi::xml_node& connection, const pugi::xml_node& part) {
        std::vector<UvAnimation> out;
        pugi::xml_node loop;
        for (auto a : connection.child("animations").children("animation"))
            if (std::string_view(a.attribute("name").as_string()).starts_with("loop")) {
                loop = a;
                break;
            }
        const float start = attr_f(loop, "start", 0), end = attr_f(loop, "end", 0);
        if (!loop || !std::isfinite(start) || !std::isfinite(end) || end <= start) return out;
        for (auto a : part.child("uv_animations").children("uv_animation")) {
            UvAnimation anim;
            anim.set = a.attribute("mapchannel").as_int(1) - 1;
            if (anim.set < 0 || anim.set > 3 || out.size() >= 8) continue;
            anim.start = start, anim.end = end;
            bool moves = false;
            for (auto p : a.children("uv_property")) {
                const std::string_view name = p.attribute("name").as_string();
                auto* keys = name == "u_offset" ? &anim.u_offset : name == "v_offset" ? &anim.v_offset
                           : name == "rotation_angle" ? &anim.rotation : name == "u_tile" ? &anim.u_tile
                           : name == "v_tile" ? &anim.v_tile : nullptr;
                if (!keys) continue;
                for (auto k : p.children("key"))
                    if (const float f = attr_f(k, "frame", 0), v = attr_f(k, "value", 0);
                        std::isfinite(f) && std::isfinite(v) && keys->size() < 1000)
                        keys->push_back({f, keys == &anim.rotation ? v * 0.01745329252f : v});  // written in degrees
                std::stable_sort(keys->begin(), keys->end(), [](auto& x, auto& y) { return x.frame < y.frame; });
                for (auto& k : *keys) moves |= k.value != keys->front().value;
            }
            if (moves) out.push_back(std::move(anim));
        }
        return out;
    }

    // what opens a door, in the order it is looked for. "activating" is any switch's word and counts where somebody sets it off
    static constexpr std::array<std::string_view, 4> kOpening = {"activating", "doors_opening", "cockpit_opening", "dockingbay_opening"};

    const std::vector<AniTrack>& opening_of(const std::string& geometry) {
        auto [it, fresh] = opening.try_emplace(geometry);
        const auto* vf = fresh ? fs.find(geometry + ".ani") : nullptr;
        if (!vf) return it->second;
        try {
            it->second = read_ani(fs.read(vf->base ? *vf->base : vf->patches.back()));
            std::erase_if(it->second, [](auto& a) { return std::ranges::find(kOpening, normalize_path(a.animation)) == kOpening.end(); });
        } catch (const Error&) {  // (a mod's broken file: its doors stay shut)
            it->second.clear();
        }
        return it->second;
    }

    // The doors of a component. What sets one off stands on it, on the part it is taken from (<part ref>: every ship's lift
    // doors are interiors_arg_airlock_01_body), or on another part of its connection group, which moves together.
    const std::map<std::string, ModelDoor>& doors_of(const ComponentDoc& c) {
        auto [it, fresh] = doors.try_emplace(&c);
        auto& out = it->second;
        if (!fresh) return out;
        struct Leaf {
            const ComponentDoc::Connection* con;
            pugi::xml_node part;
            const AniTrack* track = nullptr;
            std::set<std::string> tags;
            std::string group, id;
        };
        std::map<std::string, Leaf> leaves;  // by part
        std::map<std::string, std::pair<bool, bool>> groups;  // -> whoever is near, whoever uses it
        for (auto& con : c.connections)
            for (auto part : con.node.child("parts").children("part")) {
                Leaf leaf{&con, part};
                const std::string name = normalize_path(part.attribute("name").as_string());
                auto take = [&](const ComponentDoc& from, const pugi::xml_node& node, const std::string& as) {
                    for (auto& t : words(node.attribute("tags").as_string())) leaf.tags.insert(t);
                    if (const auto g = words(node.attribute("group").as_string()); leaf.group.empty() && !g.empty()) leaf.group = *g.begin();
                    if (leaf.track || from.geometry.empty()) return;
                    for (auto state : kOpening)
                        for (auto& a : opening_of(from.geometry))
                            if (!leaf.track && normalize_path(a.part) == as && normalize_path(a.animation) == state) leaf.track = &a;
                };
                take(c, con.node, name);
                const std::string ref = part.attribute("ref").as_string();
                if (const auto dot = ref.find('.'); dot != std::string::npos)
                    if (auto* rc = component(ref.substr(0, dot)))
                        for (auto& rcon : rc->connections)
                            for (auto rpart : rcon.node.child("parts").children("part"))
                                if (normalize_path(rpart.attribute("name").as_string()) == normalize_path(ref.substr(dot + 1)))
                                    take(*rc, rcon.node, normalize_path(ref.substr(dot + 1)));
                if (!leaf.group.empty()) {
                    auto& g = groups[leaf.group];
                    g.first |= leaf.tags.contains("trigger_nearby"), g.second |= leaf.tags.contains("trigger_interact");
                }
                leaves.try_emplace(name, std::move(leaf));
            }
        std::map<std::string, ModelDoor> kinds;  // by id: all but the way
        for (auto& [name, leaf] : leaves) {
            if (!leaf.track || !std::isfinite(leaf.track->duration) || leaf.track->duration <= 0) continue;
            const std::string state = normalize_path(leaf.track->animation);
            bool near = leaf.tags.contains("trigger_nearby"), use = leaf.tags.contains("trigger_interact");
            if (!near && !use && !leaf.group.empty()) near = groups[leaf.group].first, use = groups[leaf.group].second;
            if (state != kOpening[0]) near |= state == kOpening[1] && !use, use = !near;  // (the game's code opens these)
            if (!near && !use) continue;
            leaf.id = (near ? "near " : "use ") + (!leaf.group.empty() ? leaf.group : state != kOpening[0] ? state : name);
            auto& kind = kinds[leaf.id];
            kind.id = leaf.id, kind.nearby = near;
            // (a track that only stands still is there for its sound, and may last longer: the lift doors' does)
            const bool stirs = std::ranges::any_of(std::span(leaf.track->keys).first(2), [](auto& keys) {
                return std::ranges::any_of(keys, [&](auto& k) { return k.value != keys.front().value; });
            });
            if (stirs) kind.seconds = std::max(kind.seconds, std::min(leaf.track->duration, 60.0f));
            if (leaf.tags.contains("range_near")) kind.range = 1;
            if (leaf.tags.contains("range_far")) kind.range = 5;
        }
        if (kinds.empty()) return out;
        constexpr int kSteps = 24;
        for (auto& [name, leaf] : leaves) {
            // from the part up to what it hangs on; what hangs on a door goes with it, and opens nothing of its own
            std::vector<const Leaf*> chain;
            for (const Leaf* at = &leaf; at && chain.size() < 64;) {
                chain.push_back(at);
                const auto up = leaves.find(normalize_path(at->con->node.attribute("parent").as_string()));
                at = up == leaves.end() ? nullptr : &up->second;
            }
            std::string id;
            for (auto at : chain) if (!at->id.empty()) id = at->id;
            if (id.empty() || !leaf.con->error.empty()) continue;
            ModelDoor door = kinds[id];
            bool moves = false;
            for (int k = 0; k <= kSteps; ++k) {
                Transform to;
                for (auto at : chain) {
                    if (at->id != id) continue;
                    const Transform rest = c.within(at->part);
                    Transform pose = ani_pose(*at->track, std::min(at->track->duration, door.seconds * static_cast<float>(k) / kSteps));
                    if (at->track->keys[0].empty()) pose.pos = rest.pos;
                    if (at->track->keys[1].empty()) pose.rot = rest.rot;
                    to = at->con->world * pose * rest.inverse() * at->con->world.inverse() * to;
                }
                for (float v : to.pos) if (!std::isfinite(v)) to = {};
                if (!door.way.empty())
                    for (std::size_t n = 0; n < 4; ++n)
                        moves |= std::abs(to.rot[n] - door.way[0].rot[n]) > 1e-4f || (n < 3 && std::abs(to.pos[n] - door.way[0].pos[n]) > 1e-3f);
                door.way.push_back(to);
            }
            door.handle = leaf.tags.contains("trigger_interact") && leaf.id == id;
            if (!moves) door.way.clear();
            if (moves || door.handle) out.emplace(name, std::move(door));
        }
        std::set<std::string> opens;  // (a light's switch opens nothing)
        for (auto& [name, door] : out) if (!door.way.empty()) opens.insert(door.id);
        std::erase_if(out, [&](auto& o) { return !opens.contains(o.second.id); });
        return out;
    }

    // The movements of a component's parts: what hangs on a part goes with it
    const std::map<std::string, std::vector<ModelMove>>& moves_of(const ComponentDoc& c) {
        auto [it, fresh] = moving.try_emplace(&c);
        auto& out = it->second;
        if (!fresh || c.geometry.empty()) return out;
        const auto given = opt.tracks.find(c.geometry);
        const auto tracks = given != opt.tracks.end() ? given->second : component_tracks(fs, c.geometry);
        struct Movement {
            float seconds = 0, back = 0;
            std::map<std::string, const AniTrack*> parts;
        };
        std::map<std::string, Movement> all;
        for (auto& t : tracks) {
            const auto s = motion_state(t.animation);
            if (!s || !std::isfinite(t.duration) || t.duration <= 0 || s->piece == MotionState::Held) continue;
            const bool stirs = std::ranges::any_of(std::span(t.keys).first(2), [](auto& keys) {
                return std::ranges::any_of(keys, [&](auto& k) { return k.value != keys.front().value; });
            });
            if (!stirs) continue;
            auto& m = all[s->id];
            const float seconds = std::min(t.duration, 60.0f);
            if (s->piece == MotionState::Back) m.back = std::max(m.back, seconds);
            else m.seconds = std::max(m.seconds, seconds), m.parts.try_emplace(normalize_path(t.part), &t);
        }
        std::erase_if(all, [](auto& m) { return m.second.parts.empty(); });
        if (all.empty()) return out;
        std::map<std::string, std::pair<const ComponentDoc::Connection*, pugi::xml_node>> parts;
        for (auto& con : c.connections)
            for (auto part : con.node.child("parts").children("part")) parts.try_emplace(normalize_path(part.attribute("name").as_string()), &con, part);
        for (auto& [name, part] : parts) {
            if (!part.first->error.empty()) continue;
            std::vector<std::pair<const std::string*, const std::pair<const ComponentDoc::Connection*, pugi::xml_node>*>> chain;  // from the part up
            for (auto at = parts.find(name); at != parts.end() && chain.size() < 64; at = parts.find(normalize_path(at->second.first->node.attribute("parent").as_string())))
                chain.emplace_back(&at->first, &at->second);
            for (auto& [id, m] : all) {
                ModelMove move{id, m.seconds, m.back > 0 ? m.back : m.seconds, {}};
                const int steps = id == "loop" ? 60 : 30;
                bool stirs = false;
                if (std::ranges::none_of(chain, [&](auto& link) { return m.parts.contains(*link.first); })) continue;
                for (int k = 0; k <= steps; ++k) {
                    Transform to;
                    for (auto& [part_name, link] : chain) {
                        const auto t = m.parts.find(*part_name);
                        if (t == m.parts.end()) continue;
                        const Transform rest = c.within(link->second);
                        Transform pose = ani_pose(*t->second, std::min(t->second->duration, m.seconds * static_cast<float>(k) / static_cast<float>(steps)));
                        if (t->second->keys[0].empty()) pose.pos = rest.pos;
                        if (t->second->keys[1].empty()) pose.rot = rest.rot;
                        to = link->first->world * pose * rest.inverse() * link->first->world.inverse() * to;
                    }
                    for (float v : to.pos) if (!std::isfinite(v)) to = {};
                    if (!move.way.empty())
                        for (std::size_t n = 0; n < 4; ++n)
                            stirs |= std::abs(to.rot[n] - move.way[0].rot[n]) > 1e-4f || (n < 3 && std::abs(to.pos[n] - move.way[0].pos[n]) > 1e-3f);
                    move.way.push_back(to);
                }
                if (stirs) out[name].push_back(std::move(move));
            }
        }
        return out;
    }

    void add_parts(const ComponentDoc& c, const Transform& base, const std::string& slot) {
        if (!meshes_wanted) return;
        for (auto& con : c.connections)
            for (auto part : con.node.child("parts").children("part")) add_part(c, con, part, base, slot);
    }

    void add_part(const ComponentDoc& c, const ComponentDoc::Connection& con, const pugi::xml_node& part,
                  const Transform& base, const std::string& slot) {
        ModelPart p;
        p.name = part.attribute("name").as_string();
        p.connection = con.node.attribute("name").as_string();
        p.parent = con.node.attribute("parent").as_string();
        p.ref = part.attribute("ref").as_string();
        p.slot = slot;
        // a part may be turned or moved once more within its connection, and its mesh about a pivot (X4.exe 9.00, 8806d0, 889dd0):
        // the arms of turret_arg_m_shotgun_01_mk1 hang on turned connections and turn themselves back
        p.within = c.within(part);
        p.local = read_offset(con.node) * p.within;
        p.pivot = read_offset(part.child("pivot"));
        p.world = base * con.world * p.within * p.pivot;
        p.tags = tags_of(con);
        const auto tags = words(p.tags);
        // ("geometryinvisible": 127 parts of game 8.00, bounding boxes, dummies and triggers)
        p.invisible = tags.contains("collisiononly") || tags.contains("geometryinvisible") || normalize_path(p.name).starts_with("triggerpart") ||
                      normalize_path(p.name).starts_with("damagearea");
        for (auto shadow : {"shadow_box", "shadowbox", "shadowcaster", "shadwocaster", "shadow_catcher", "shadowcatcher"})
            if (normalize_path(p.name).find(shadow) != std::string::npos) p.invisible = true;
        p.uv_animations = read_uv_animations(con.node, part);
        if (opt.doors)
            if (auto& all = doors_of(c); all.contains(normalize_path(p.name))) {
                p.door = all.at(normalize_path(p.name));
                for (auto& t : p.door->way) t = base * t * base.inverse();
            }
        if (opt.moves && slot.empty())  // (docks and rooms of a large ship have their own, which it does not start)
            if (auto& all = moves_of(c); all.contains(normalize_path(p.name))) p.moves = all.at(normalize_path(p.name));
        pugi::xml_node lods = part.child("lods");
        std::string geometry = c.geometry, file_part = p.name;
        if (!p.ref.empty()) {
            auto dot = p.ref.find('.');
            if (dot == std::string::npos) {
                p.error = "ref without a part name: " + p.ref;
            } else if (auto* rc = component(p.ref.substr(0, dot))) {
                geometry = rc->geometry;
                file_part = p.ref.substr(dot + 1);
                for (auto& rcon : rc->connections)
                    for (auto rpart : rcon.node.child("parts").children("part"))
                        if (normalize_path(rpart.attribute("name").as_string()) == normalize_path(file_part)) {
                            lods = rpart.child("lods");
                            if (p.uv_animations.empty()) p.uv_animations = read_uv_animations(rcon.node, rpart);
                        }
            } else {
                p.error = "ref component not found: " + p.ref.substr(0, dot);
            }
        }
        p.has_lods = static_cast<bool>(lods);
        if (p.error.empty()) {
            const std::string path = geometry + "/" + normalize_path(file_part);
            if (opt.collision) {
                if (fs.find(path + "-collision.xmf")) p.file = path + "-collision.xmf";
                else p.error = "no -collision.xmf";
            } else {
                // the wanted LOD, else the nearest lower one; a part without <lods> may still have LOD files
                // (DLC xref parts such as thruster_ship_s_02 list none but ship -lod0.xmf)
                for (int i = opt.lod; i >= 0 && p.file.empty(); --i) {
                    bool listed = !lods;
                    for (auto l : lods.children("lod"))
                        if (l.attribute("index").as_int(-1) == i) listed = true;
                    std::string f = std::format("{}-lod{}.xmf", path, i);
                    if (listed && fs.find(f)) p.file = f;
                }
                if (p.file.empty())
                    p.error = p.has_lods ? std::format("no LOD file <= {}", opt.lod) : "no <lods> and no LOD file";
            }
        }
        if (p.error.empty()) p.error = con.error;
        model.meshes.emplace_back();
        if (!p.file.empty() && opt.meshes) {
            auto [it, fresh] = meshes.try_emplace(p.file);
            if (fresh) {
                try {
                    it->second.first = xmf_mesh(read_xmf(read_vfs(fs, p.file)));
                } catch (const Error& e) {
                    it->second.second = e.what();
                }
            }
            if (!it->second.second.empty()) p.error = it->second.second;
            model.meshes.back() = it->second.first;
            p.vertices = model.meshes.back().vertex_count();
            p.triangles = model.meshes.back().indices.size() / 3;
        }
        model.parts.push_back(std::move(p));
    }

    // attaches `name` to `slot`: the two connections meet, so the child's origin is slot * (its connection)^-1
    void attach(const ComponentDoc::Connection* slot, const Transform& base, const std::string& where,
                const std::string& name, const std::string& child_connection, bool equipment, int depth) {
        ModelAttachment a;
        a.slot = where;
        a.macro = name;
        a.equipment = equipment;
        auto fail = [&](std::string why) {
            a.error = std::move(why);
            model.attachments.push_back(std::move(a));
        };
        if (model.attachments.size() >= kMaxAttached) return;
        if (depth == 0 && !only.empty() && !only.contains(normalize_path(where))) return;
        if (!slot) return fail("the component has no such connection");
        if (depth > kMaxDepth) return fail("nested too deep");
        auto& m = macro(name);
        if (!m.found) return fail(m.error);
        a.component = m.found->info.component;
        std::string error;
        auto* c = component(a.component, &error);
        if (!c) return fail(a.component.empty() ? "the macro has no component" : error);
        // the tagged connection wins over the one the macro names: launch tubes are attached by the name of a part's
        // connection, which would move them 13 m out of their opening in the hull (docs/formats/xmf.md)
        auto* mate = component_connection(*c);
        if (!mate && !child_connection.empty()) mate = c->find(child_connection);
        a.world = base * slot->world;
        if (mate) a.world = a.world * mate->world.inverse();
        const std::size_t index = model.attachments.size(), before = model.parts.size();
        const Transform world = a.world;
        model.attachments.push_back(std::move(a));
        add_parts(*c, world, where);
        model.attachments[index].parts = model.parts.size() - before;
        connect(m, *c, world, where, own_loadout(m, opt.loadout == "none" ? "" : "default"), depth + 1);
        if (depth == 0)
            for (std::size_t i = before; i < model.parts.size(); ++i) {
                model.parts[i].slot_at = slot->world.pos, model.parts[i].slot_turn = slot->world.rot;
                if (const auto with = model.slot_moves.find(slot->node.attribute("name").as_string()); with != model.slot_moves.end()) model.parts[i].moves = with->second;
            }
    }

    // a ship on the pad `place` is part of: its "dockpos" meets the bay's
    void land(const Transform& place, const std::string& name) {
        auto& m = macro(name);
        if (!m.found) throw Error(m.error);
        std::string error;
        auto* c = component(m.found->info.component, &error);
        if (!m.found->info.cls.starts_with("ship_")) throw Error(name + " is no ship");
        if (!c) throw Error(error);
        const auto dock = std::ranges::find_if(c->connections, [](auto& con) { return words(tags_of(con)).contains("dockpos"); });
        ModelAttachment a;
        a.slot = kLandedShip, a.macro = name, a.component = m.found->info.component;
        a.world = dock == c->connections.end() ? place : place * dock->world.inverse();
        const Transform world = a.world;
        const std::size_t before = model.parts.size();
        model.attachments.push_back(a);
        add_parts(*c, world, a.slot);
        const auto gear = moves_of(*c);
        for (std::size_t i = before; i < model.parts.size(); ++i)
            if (const auto it = gear.find(normalize_path(model.parts[i].name)); it != gear.end())
                for (auto& move : it->second)
                    if (move.id == "landinggears" && !move.way.empty()) model.parts[i].world = world * move.way.back() * world.inverse() * model.parts[i].world;
        model.attachments.back().parts = model.parts.size() - before;
        connect(m, *c, world, a.slot, own_loadout(m, "default"), 1);
    }

    void check_choices(const ComponentDoc& c) {
        for (auto& [con, name] : equip) {
            auto* s = c.find(con);
            if (s && con.starts_with(kOwnPad)) {
                auto& pad = macro(name);
                if (!pad.found) throw Error(pad.error);
                if (pad.found->info.cls != "dockarea") throw Error(name + " is no landing pad");
                continue;
            }
            if (!s || slot_kind(words(tags_of(*s))).empty())
                throw Error(std::format("{} has no equipment slot {}", model.macro, con));
            if (name.empty()) continue;
            auto& em = macro(name);
            if (!em.found) throw Error(em.error);
            std::string error;
            auto* ec = component(em.found->info.component, &error);
            if (!ec) throw Error(error);
            auto* mate = component_connection(*ec);
            if (!mate || slot_kind(words(tags_of(*mate))).empty()) throw Error(name + " is not equipment");
            if (!fits(*s, *mate))
                throw Error(std::format("{} (\"{}\") does not fit slot {} (\"{}\")", name, tags_of(*mate), con, tags_of(*s)));
        }
    }

    // everything attached to one macro: its <connections>, then its equipment into the slots still free
    void connect(Macro& m, const ComponentDoc& c, const Transform& base, const std::string& slot,
                 const pugi::xml_node& loadout, int depth) {
        std::set<const ComponentDoc::Connection*> used;
        auto where = [&](const std::string& con) { return slot.empty() ? con : slot + "/" + con; };
        if (depth == 0)
            for (auto& [con, name] : equip) {  // chosen by hand (checked by check_choices)
                auto* s = c.find(con);
                used.insert(s);
                if (!name.empty()) attach(s, base, where(s->node.attribute("name").as_string()), name, {}, true, depth);
            }
        for (auto& con : m.found->info.connections) {
            if (con.macro.empty()) continue;
            auto* s = c.find(con.ref);
            if (depth == 0 && (equip.contains(normalize_path(con.ref)) || (opt.places && normalize_path(con.ref).starts_with(kOwnPad)))) continue;
            used.insert(s);
            attach(s, base, where(con.ref), con.macro, con.connection, false, depth);
        }
        for (auto e : loadout.child("macros").children()) {  // <engine macro path="../con_engine_01"/>
            const std::string path = e.attribute("path").as_string();
            const std::string con = path.substr(path.rfind('/') + 1);
            const std::string name = e.attribute("macro").as_string();
            if (name.empty()) continue;
            auto* s = c.find(con);
            if (s && !used.insert(s).second) continue;  // one slot, one item: the first stays
            attach(s, base, where(con), name, {}, true, depth);
        }
        for (auto e : loadout.child("groups").children()) {  // <turrets macro group="group_mid_top" exact="2"/>
            const std::string name = e.attribute("macro").as_string();
            const std::string group = normalize_path(e.attribute("group").as_string());
            if (name.empty()) continue;
            auto& em = macro(name);
            auto* ec = em.found ? component(em.found->info.component) : nullptr;
            auto* mate = ec ? component_connection(*ec) : nullptr;
            // without a count it is one (5abd40 presets 1 to 1 before the entry is read); a range takes its upper end
            unsigned left = e.attribute("exact").as_uint(e.attribute("max").as_uint(1));
            for (auto& s : c.connections) {
                if (!left || !mate) break;
                const auto groups = words(s.node.attribute("group").as_string());
                if (!std::any_of(groups.begin(), groups.end(), [&](auto& g) { return normalize_path(g) == group; })) continue;
                if (used.contains(&s) || !fits(s, *mate)) continue;
                used.insert(&s);
                --left;
                attach(&s, base, where(s.node.attribute("name").as_string()), name, {}, true, depth);
            }
        }
    }
};

}  // namespace

bool equipment_fits(std::string_view slot_tags, std::string_view equipment_tags) {
    const auto offered = words(slot_tags);
    bool any = false;  // a connection without tags asks for nothing, but is no equipment either
    for (auto& t : words(equipment_tags)) {
        if (t == "component") continue;
        if (!offered.contains(t)) return false;
        any = true;
    }
    return any;
}

Model load_model(const GameFs& fs, const AssetIndex& ix, std::string_view name, const ModelOptions& opt) {
    Loader l{fs, ix, opt};
    for (auto& [slot, macro] : opt.equip) l.equip[normalize_path(slot)] = macro;
    for (auto& slot : opt.only) l.only.insert(normalize_path(slot));
    std::string component(name);
    auto& mac = l.macro(component);
    if (mac.found && !mac.found->info.component.empty()) {
        l.model.macro = mac.found->info.name;
        component = mac.found->info.component;
    }
    std::string error;
    auto* c = l.component(component, &error);
    if (!c) throw Error(error);
    l.use_places(component);
    l.model.component = c->node.attribute("name").as_string();
    l.model.component_file = c->file;
    l.model.geometry = c->geometry;
    if (opt.moves)
        for (auto& con : c->connections)
            if (const std::string parent = normalize_path(con.node.attribute("parent").as_string()); !parent.empty())
                if (auto& all = l.moves_of(*c); all.contains(parent)) l.model.slot_moves[con.node.attribute("name").as_string()] = all.at(parent);
    if (l.only.empty()) l.add_parts(*c, {}, {});
    if (!opt.connected || l.model.macro.empty()) {
        if (!opt.equip.empty()) throw Error(std::format("{} takes no equipment: only a macro with its connected parts does", name));
        return std::move(l.model);
    }
    std::string ship;
    if (const auto it = l.equip.find(std::string(kLandedShip)); it != l.equip.end() && mac.found->info.cls == "dockarea") ship = it->second, l.equip.erase(it);
    l.check_choices(*c);
    l.connect(mac, *c, {}, {}, l.root_loadout(mac), 0);
    if (!ship.empty() && (l.only.empty() || l.only.contains(std::string(kLandedShip)))) {
        const auto pad = load_pad(fs, ix, name);
        const std::string size = l.macro(ship).found ? "dock" + l.macro(ship).found->info.cls.substr(std::min<std::size_t>(4, l.macro(ship).found->info.cls.size())) : "";
        bool any = false;
        for (auto& bay : pad.bays)
            if (bay.dock && words(bay.size).contains(size)) l.land(pad.joint * Transform{bay.at} * *bay.dock, ship), any = true;
        if (!any) throw Error(std::format("{} has no landing place for {}", name, ship));
    }
    return std::move(l.model);
}

std::optional<std::array<float, 3>> inside_view(const GameFs& fs, const pugi::xml_node& component) {
    const std::string_view cls = component.attribute("class").value();
    const bool room = cls == "room";
    if (!room && cls != "cockpit" && !cls.starts_with("ship_")) return std::nullopt;
    ComponentDoc c;
    c.node = component;
    c.ready = ready_places(fs, component);
    place_connections(c);
    const ComponentDoc::Connection *seat = nullptr, *stand = nullptr, *head = nullptr;
    for (auto& con : c.connections) {
        const auto tags = words(con.node.attribute("tags").as_string());
        // the game hangs the cockpit where the pilot's eyes are. Some bridges have it at their origin, under the floor: there it is
        // the one who stands at the controls
        if (!room && !seat && tags.contains("cockpit") && con.world.pos != std::array<float, 3>{}) seat = &con;
        if (!room && !head && tags.contains("player")) head = &con;  // (behind the seat, on a bridge under the ceiling: better than nothing)
        if (tags.contains("npc") && (room || tags.contains("pilot")) && (!stand || (!words(stand->node.attribute("tags").as_string()).contains("stand") && tags.contains("stand")))) stand = &con;
    }
    if (seat) return seat->world.pos;
    if (!stand) return head ? std::optional(head->world.pos) : std::nullopt;
    auto at = stand->world.pos;
    at[1] += 1.7f;  // (the place is the floor under the feet)
    return at;
}

EquipmentSlots equipment_slots(const GameFs& fs, const AssetIndex& ix, std::string_view name, const std::string& loadout,
                               std::optional<std::vector<ModelPlace>> places) {
    ModelOptions opt;
    opt.loadout = loadout;
    opt.places = std::move(places);
    Loader l{fs, ix, opt};
    l.meshes_wanted = false;
    auto& mac = l.macro(std::string(name));
    if (!mac.found) throw Error(mac.error);
    std::string error;
    auto* c = l.component(mac.found->info.component, &error);
    if (!c) throw Error(mac.found->info.component.empty() ? std::format("{} has no component", name) : error);
    l.use_places(mac.found->info.component);
    EquipmentSlots out;
    out.macro = mac.found->info.name;
    // "component" marks an equipment's own side of the joint; the Star Wars mod writes it on its ships' slots too
    const auto* own_side = mounted_kind(mac.found->info.cls).empty() ? nullptr : component_connection(*c);
    for (auto& con : c->connections) {
        const auto tags = words(tags_of(con));
        EquipmentSlot s;
        s.kind = slot_kind(tags);
        if (s.kind.empty() || &con == own_side) continue;
        s.name = con.node.attribute("name").as_string();
        s.tags = tags_of(con);
        for (auto size : {"extrasmall", "small", "medium", "large", "extralarge"})
            if (tags.contains(size)) s.size = size;
        for (auto& g : words(con.node.attribute("group").as_string())) s.group += (s.group.empty() ? "" : " ") + g;
        l.only.insert(normalize_path(s.name));
        out.slots.push_back(std::move(s));
    }
    if (out.slots.empty()) return out;
    l.connect(mac, *c, {}, {}, l.root_loadout(mac), 0);
    out.loadout = l.model.loadout;
    for (auto& a : l.model.attachments)
        for (auto& s : out.slots)
            if (a.error.empty() && normalize_path(s.name) == normalize_path(a.slot)) s.macro = a.macro;
    return out;
}

TurningRange turning_range(const pugi::xml_node& component, const std::map<std::string, Transform>& ready) {
    TurningRange r;
    auto connections = component.child("connections");
    pugi::xml_node pivots[2];  // it turns about the one and tilts about the other, which the first carries round
    for (auto c : connections.children("connection"))
        for (auto x : c.child("restrictions").children("restriction")) {
            const std::string_view type = x.attribute("type").value();
            if (type != "rotation_x" && type != "rotation_y") continue;
            const bool tilt = type == "rotation_x";
            (tilt ? r.tilts : r.turns) = true;
            if (!pivots[tilt]) pivots[tilt] = c;
            auto low = x.child("limits").child("min").attribute("value"), high = x.child("limits").child("max").attribute("value");
            if (low && high) (tilt ? r.tilt : r.yaw) = std::array<float, 2>{low.as_float(), high.as_float()};
        }
    // its place: along the parts it hangs on
    auto place = [&](pugi::xml_node pivot) {
        Transform at;
        for (int depth = 0; pivot && depth < 32; ++depth) {
            Transform key;
            for (auto part : pivot.child("parts").children("part"))
                if (auto it = ready.find(normalize_path(part.attribute("name").value())); it != ready.end()) key = it->second;
            at = read_offset(pivot) * key * at;
            const std::string parent = pivot.attribute("parent").value();
            pivot = parent.empty() ? pugi::xml_node() : connections.find_child([&](pugi::xml_node c) {
                return static_cast<bool>(c.child("parts").find_child_by_attribute("part", "name", parent.c_str()));
            });
        }
        return at.pos;
    };
    r.at = place(pivots[0] ? pivots[0] : pivots[1]);
    r.tilt_at = pivots[1] ? place(pivots[1]) : r.at;
    r.at[1] = r.tilt_at[1];
    for (auto c : connections.children("connection")) {
        const auto tags = words(c.attribute("tags").value());
        if (r.muzzles.size() < 64 && (tags.contains("laser") || tags.contains("rocket") || tags.contains("bomb"))) r.muzzles.push_back(place(c));
    }
    return r;
}

std::vector<MacroInfo> thrusters_fitting(const GameFs& fs, const AssetIndex& ix, std::string_view sizes) {
    const auto asked = words(std::string(sizes));
    std::vector<MacroInfo> out;
    if (asked.empty()) return out;
    ModelOptions opt;
    opt.meshes = false;
    Loader l{fs, ix, opt};
    std::set<std::string> seen;
    for (auto& e : ix.macros.entries()) {
        const auto key = normalize_path(e.name);
        if (out.size() >= 100) break;
        if (e.wildcard || (!key.starts_with("thruster_") && !of_a_mod(fs, e.path)) || !seen.insert(key).second) continue;
        auto& m = l.macro(e.name);
        if (!m.found || m.found->info.cls != "engine") continue;
        auto* c = l.component(m.found->info.component);
        auto* mate = c ? component_connection(*c) : nullptr;
        const auto tags = mate ? words(tags_of(*mate)) : std::set<std::string>();
        if (tags.contains("thruster") && std::any_of(asked.begin(), asked.end(), [&](auto& s) { return tags.contains(s); })) out.push_back(m.found->info);
    }
    return out;
}

std::vector<Equipment> load_equipment(const GameFs& fs, const AssetIndex& ix) {
    std::map<std::string, std::string> wares;  // macro (normalized) -> ware
    if (fs.find("libraries/wares.xml")) {
        auto doc = std::move(fs.merge_xml("libraries/wares.xml").doc);
        if (doc)
            for (auto w : doc->document_element().children("ware")) {
                if (!words(w.attribute("tags").as_string()).contains("equipment") &&
                    std::string_view(w.attribute("transport").as_string()) != "equipment")
                    continue;
                const auto macro = normalize_path(w.child("component").attribute("ref").as_string());
                if (!macro.empty()) wares.try_emplace(macro, w.attribute("id").as_string());
            }
    }
    ModelOptions opt;
    Loader l{fs, ix, opt};
    std::vector<Equipment> out;
    std::set<std::string> seen;
    for (auto& e : ix.macros.entries()) {
        const auto key = normalize_path(e.name);
        auto ware = wares.find(key);
        if (e.wildcard || (ware == wares.end() && e.path.find("assets/props/") == std::string::npos && !of_a_mod(fs, e.path))) continue;
        if (!seen.insert(key).second) continue;
        auto& m = l.macro(e.name);
        if (!m.found || mounted_kind(m.found->info.cls).empty()) continue;
        auto* c = l.component(m.found->info.component);
        auto* mate = c ? component_connection(*c) : nullptr;
        // without the tag of its kind the game finds no joint, so it fits nowhere: thrusters, and a "weapon" with a turret's tags
        if (!mate || !words(tags_of(*mate)).contains(std::string(mounted_kind(m.found->info.cls)))) continue;
        auto range = turning_range(c->node, c->ready);  // about where it is fixed
        for (std::size_t k = 0; k < 3; ++k) {
            range.at[k] -= mate->world.pos[k], range.tilt_at[k] -= mate->world.pos[k];
            for (auto& m : range.muzzles) m[k] -= mate->world.pos[k];
        }
        out.push_back({m.found->info.name, m.found->info.cls, m.found->info.ident_name.empty() ? m.found->info.ident_basename
                                                                                               : m.found->info.ident_name,
                       ware == wares.end() ? std::string() : ware->second, tags_of(*mate), range});
    }
    return out;
}

std::string dockarea_joint(const GameFs& fs, const AssetIndex& ix, std::string_view macro) {
    ModelOptions opt;
    Loader l{fs, ix, opt};
    auto& m = l.macro(std::string(macro));
    if (!m.found || m.found->info.cls != "dockarea") return {};
    auto* c = l.component(m.found->info.component);
    auto* mate = c ? component_connection(*c) : nullptr;
    return mate ? mate->node.attribute("name").as_string() : "";
}

std::string pad_original(std::string_view macro) {
    const auto at = macro.find(kPadCopy);
    return at == macro.npos || at == 0 ? std::string(macro) : std::string(macro.substr(0, at)) + "_macro";
}

// Whether a component draws anything one can make out; ends at the first such part, so most cost one small file
static bool pad_drawn(Loader& l, const ComponentDoc& c) {
    l.model = {};
    l.add_parts(c, {}, {});
    for (auto& p : l.model.parts) {
        if (p.invisible || p.file.empty()) continue;
        try {
            const auto b = bounds(xmf_mesh(read_xmf(read_vfs(l.fs, p.file))));
            for (int k = 0; k < 3; ++k)
                if (!b.empty && b.max[k] - b.min[k] > 1) return true;
        } catch (const Error&) {}  // (not readable: not drawn either)
    }
    return false;
}

std::vector<std::vector<pugi::xml_node>> dock_paths(const pugi::xml_node& component) {
    std::vector<std::vector<pugi::xml_node>> out;
    std::map<std::string, pugi::xml_node> all;
    std::vector<pugi::xml_node> starts;
    for (auto layer : component.child("layers").children("layer"))
        for (auto w : layer.child("waypoints").children("waypoint")) {
            const auto tags = words(w.attribute("tags").as_string());
            if (!tags.contains("dockpath")) continue;
            all.emplace(w.attribute("name").as_string(), w);
            if (tags.contains("start")) starts.push_back(w);
        }
    for (auto w : starts) {
        std::vector<pugi::xml_node> path;
        for (std::set<std::string> been; w && path.size() < 200 && been.insert(w.attribute("name").as_string()).second;) {
            path.push_back(w);
            const auto next = all.find(w.child("links").child("link").attribute("ref").as_string());
            w = next == all.end() ? pugi::xml_node() : next->second;
        }
        out.push_back(std::move(path));
    }
    return out;
}

std::vector<std::array<float, 3>> path_points(const std::vector<pugi::xml_node>& path) {
    std::vector<std::array<float, 3>> out;
    for (auto& w : path) out.push_back({w.attribute("x").as_float(), w.attribute("y").as_float(), w.attribute("z").as_float()});
    return out;
}

static LandingPad read_pad(Loader& l, const std::string& macro, bool look) {
    LandingPad p;
    auto& m = l.macro(macro);
    if (!m.found || m.found->info.cls != "dockarea") return p;
    auto* c = l.component(m.found->info.component.substr(0, m.found->info.component.find(kPadCopy)));
    auto* mate = c ? component_connection(*c) : nullptr;
    if (!mate) return p;
    p.seen = !look || pad_drawn(l, *c);
    p.joint = mate->world;
    for (auto& path : dock_paths(c->node)) {
        p.groups.push_back(path[0].attribute("group").as_string());
        for (auto& at : p.paths.emplace_back(path_points(path))) at = p.joint.inverse().apply(at);
    }
    for (auto& b : m.found->info.connections) {
        auto& bay = l.macro(pad_original(b.macro));  // (one with other points: those stand in the ship's rows)
        auto* at = c->find(b.ref);
        if (!at || !bay.found || bay.found->info.cls != "dockingbay") continue;
        const Transform stands = mate->world.inverse() * at->world;
        LandingPad::Bay made;
        made.at = stands.pos;
        made.macro = bay.found->info.name;
        made.ref = b.ref;
        made.group = at->node.attribute("group").as_string();
        made.frame = {{0, 0, 0}, stands.rot};
        if (auto* inner = l.component(bay.found->info.component)) {
            p.seen = p.seen || pad_drawn(l, *inner);
            if (auto* joint = component_connection(*inner)) made.frame = made.frame * joint->world.inverse();
            bool line = false, leave = false;
            for (auto& con : inner->connections) {
                const auto tags = words(tags_of(con));
                if (!line && tags.contains("todock")) made.from = made.frame.apply(con.world.pos), line = true;
                if (!made.dock && tags.contains("dockpos")) made.dock = made.frame * con.world;
                if (!leave && tags.contains("launchpos")) made.leave = made.frame.apply(con.world.pos), leave = true;
            }
            made.points = line && leave;
        }
        auto doc = read_index_file(l.fs, bay.found->match.path);
        for (auto n : doc->document_element().children("macro"))
            if (normalize_path(n.attribute("name").as_string()) == normalize_path(bay.found->info.name)) {
                made.size = n.child("properties").child("docksize").attribute("tags").as_string();
                p.bays.push_back(made);
            }
    }
    for (auto& b : p.bays)
        if (std::ranges::find(p.groups, b.group) == p.groups.end()) p.groups.push_back(b.group);
    if (!p.bays.empty()) p.macro = m.found->info.name;
    p.own = normalize_path(m.found->info.name).starts_with(kOwnPads);
    if (p.own) p.title = m.found->info.ident_name, p.bare = normalize_path(p.bays.empty() ? "" : p.bays[0].macro).starts_with(kOwnPads);
    return p;
}
LandingPad load_pad(const GameFs& fs, const AssetIndex& ix, std::string_view macro) {
    ModelOptions opt;
    opt.meshes = false;
    Loader l{fs, ix, opt};
    return read_pad(l, std::string(macro), false);
}
std::optional<SnapModule> load_snaps(const GameFs& fs, const AssetIndex& ix, std::string_view macro) {
    ModelOptions opt;
    opt.meshes = false;
    Loader l{fs, ix, opt};
    auto& m = l.macro(std::string(macro));
    if (!m.found) return {};
    SnapModule out{m.found->info.cls, m.found->info.ident_name, {}};
    if (auto* c = l.component(m.found->info.component))
        for (auto& con : c->connections)
            if (words(tags_of(con)).contains("snap")) out.points.push_back({con.node.attribute("name").as_string(), tags_of(con), con.world});
    return out;
}
std::vector<LandingPad> load_pads(const GameFs& fs, const AssetIndex& ix) {
    ModelOptions opt;
    opt.meshes = false;
    Loader l{fs, ix, opt};
    std::map<std::string, LandingPad> found;
    std::set<std::string> seen;
    for (auto& e : ix.macros.entries()) {
        const auto key = normalize_path(e.name);
        if (e.wildcard || (e.path.find("/units/") == std::string::npos && !of_a_mod(fs, e.path)) || !seen.insert(key).second) continue;
        auto& ship = l.macro(e.name);
        if (!ship.found || !ship.found->info.cls.starts_with("ship_")) continue;
        std::set<std::string> on_it;
        for (auto& con : ship.found->info.connections) {
            const auto pad = normalize_path(pad_original(con.macro));
            if (pad.empty() || !on_it.insert(pad).second) continue;
            auto [it, fresh] = found.try_emplace(pad);
            auto& p = it->second;
            if (fresh) {
                p = read_pad(l, pad_original(con.macro), true);
                p.ship = ship.found->info.name;
                p.name = ship.found->info.ident_basename.empty() ? ship.found->info.ident_name : ship.found->info.ident_basename;
            }
            ++p.ships;
        }
    }
    for (auto& e : ix.macros.entries()) {  // (own ones no ship has yet)
        const auto key = normalize_path(e.name);
        if (e.wildcard || !key.starts_with(kOwnPads) || key.find(kPadCopy) != key.npos || found.contains(key)) continue;
        found.emplace(key, read_pad(l, e.name, true));
    }
    std::vector<LandingPad> out;
    for (auto& [_, p] : found)
        if (!p.macro.empty()) out.push_back(std::move(p));
    std::stable_sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.own != b.own ? a.own : a.ships > b.ships; });
    return out;
}

std::set<std::string> effect_materials(const GameFs& fs) { return MaterialLibrary::load(fs).effects(); }

bool is_effect(const MeshGroup& group, const std::set<std::string>& effects) {
    return effects.contains(normalize_path(group.material));
}

bool is_effect(const Mesh& mesh, const std::set<std::string>& effects) {
    bool any = false;
    for (auto& g : mesh.groups) {
        if (!g.count) continue;
        if (!is_effect(g, effects)) return false;
        any = true;
    }
    return any;
}

void add_model(ObjWriter& out, const Model& m) {
    for (std::size_t i = 0; i < m.parts.size(); ++i)
        if (m.meshes[i].vertex_count())
            out.add(m.meshes[i], m.parts[i].slot.empty() ? m.parts[i].name : m.parts[i].slot + "." + m.parts[i].name,
                    m.parts[i].world);
}

}  // namespace x4
