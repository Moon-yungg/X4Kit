// x4kit-cli motion: the game's animations and one's own (docs/ANIMATIONS.md)
#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <utility>

#include "commands.h"
#include "x4/animation.h"
#include "x4/error.h"
#include "x4/extension.h"
#include "x4/icons.h"
#include "x4/motion.h"

namespace {

// every motion the game has, read and written again: the writer's proof (docs/formats/xsm.md)
int check(const x4::GameFs& fs, const std::string& filter) {
    struct Kind { std::size_t files = 0, same = 0; std::uint64_t bytes = 0; };
    std::map<std::string, Kind> kinds;
    std::map<std::string, std::size_t> facts;
    std::map<std::string, std::string> example;
    auto fact = [&](const std::string& f, const std::string& path) { ++facts[f], example.emplace(f, path); };
    std::size_t deleted = 0;
    const auto t0 = std::chrono::steady_clock::now();
    for (auto& [path, vf] : fs.files()) {
        const bool xsm = path.ends_with(".xsm"), xpm = path.ends_with(".xpm");
        if ((!xsm && !xpm) || path.find(filter) == path.npos) continue;
        std::vector<const x4::FileRef*> all;  // each extension's version, too
        if (vf.base) all.push_back(&*vf.base);
        for (auto& p : vf.patches) all.push_back(&p);
        for (auto* f : all) {
            if (!f->size) { ++deleted; continue; }
            auto& kind = kinds[xsm ? "xsm" : path.find("/lipsync/") != path.npos ? "xpm, lip sync" : "xpm"];
            ++kind.files;
            const auto b = fs.read(*f);
            kind.bytes += b.size();
            try {
                const auto m = x4::read_motion(b);
                const auto w = x4::write_motion(m);
                if (w == b) ++kind.same;
                else std::cout << "DIFFERS " << path << " (" << f->origin() << ")\n";
                if (m.skeletal != xsm) fact("the ending does not fit the content", path);
                std::string chunks = xsm ? "xsm chunks" : "xpm chunks", last;
                for (auto& c : m.chunks) {
                    auto t = std::format(" {} v{}", c.type, c.version);
                    if (t != last) chunks += t;
                    last = t;
                    if (!c.raw.empty()) fact(std::format("bytes left over in chunk {}", c.type), path);
                    if (c.type == x4::kXsmSubMotions) {
                        auto made = m;
                        x4::set_motion_chunks(made);
                        fact(std::format("bone chunk v{} {}", c.version, made.chunks[1].length == c.length ? "length as X4Kit works it out" : "declares another length"), path);
                    }
                }
                fact(chunks, path);
                fact(std::format("{} {} frames a second", xsm ? "xsm" : "xpm", m.fps), path);
                fact(std::format("{} multiply order {}, exporter {}.{}", xsm ? "xsm" : "xpm", m.multiply_order, m.exporter[0], m.exporter[1]), path);
                bool scale = false, scale_keys = false, unsorted = false, first = false, pose = false, bind = true, unit = true, grid = true;
                auto times = [&](auto& keys) {
                    for (std::size_t i = 0; i < keys.size(); ++i) {
                        unsorted |= i && keys[i].time < keys[i - 1].time;
                        const double at = keys[i].time * m.fps;
                        grid &= std::abs(at - std::round(at)) < 0.02;
                    }
                    if (!keys.empty()) first |= keys[0].time != 0;
                };
                for (auto& x : m.bones) {
                    for (auto& s : {x.pose_scale, x.bind_scale}) for (float v : s) scale |= std::abs(v - 1) > 0.01f;
                    scale_keys |= !x.scales.empty();
                    times(x.positions), times(x.rotations), times(x.scales), times(x.scale_rotations);
                    if (!x.scale_rotations.empty()) fact("a file with scale rotation keys", path);
                    pose |= !x.positions.empty() && std::hypot(x.positions[0].value[0] - x.pose_position[0], x.positions[0].value[1] - x.pose_position[1], x.positions[0].value[2] - x.pose_position[2]) > 0.01f;
                    bind &= x.pose_position == x.bind_position && x.pose_rotation == x.bind_rotation;
                    if (x.positions.size() == 1 || x.rotations.size() == 1) fact("a track with one key", path);
                    for (auto& k : x.rotations) {
                        const auto& q = k.value;
                        unit &= std::abs(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3] - 1) < 0.002f;
                    }
                }
                bool range = false, padding = false;
                for (auto& x : m.morphs) {
                    times(x.keys);
                    range |= !(x.min == 0 && x.max == 1);
                    for (auto& k : x.keys) padding |= k.padding != 0;
                    if (x.phonemes) fact("xpm with sounds of speech", path);
                    if (x.phonemes && !x.name.empty()) fact("sounds of speech with a name", path);
                    for (auto& k : x.keys) if (k.value != 0 && x.min == x.max) { fact("keys over an empty range", path); break; }
                }
                const std::string z = xsm ? "xsm: " : "xpm: ";
                if (scale) fact(z + "a bone scale other than 1", path);
                if (scale_keys) fact(z + "scale keys", path);
                if (unsorted) fact(z + "keys out of order", path);
                if (first) fact(z + "a track that starts after 0", path);
                if (pose) fact(z + "first key differs from the pose", path);
                if (xsm && bind) fact(z + "pose equals bind pose for every bone", path);
                if (!unit) fact(z + "rotation keys that are not unit length", path);
                if (!grid) fact(z + "keys off the frames", path);
                if (range) fact(z + "shape range other than 0 to 1", path);
                if (padding) fact(z + "unset bytes after a key", path);
                if (m.duration() == 0) fact(z + "no movement", path);
            } catch (const std::exception& e) {
                std::cout << "FAILED " << path << " (" << f->origin() << "): " << e.what() << "\n";
            }
        }
    }
    for (auto& [f, n] : facts) std::cout << std::format("{:7}  {}  ({})\n", n, f, example[f]);
    bool good = true;
    for (auto& [name, k] : kinds) {
        std::cout << std::format("{}: {} of {} files written byte for byte, {:.1f} MB\n", name, k.same, k.files, k.bytes / 1e6);
        good &= k.same == k.files;
    }
    std::cout << std::format("{} empty entries (deleted files) passed over; {:.1f} s\n", deleted, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    return good ? 0 : 1;
}

std::string option(const CommandLine& a, const std::string& name) {
    auto v = a.get(name);
    while (!v.empty() && v.back() == '\n') v.pop_back();
    return v;
}
std::vector<std::string> values(const CommandLine& a, const std::string& name) {
    std::vector<std::string> out;
    std::string at;
    for (char c : a.get(name) + "\n") {
        if (c != '\n') at += c;
        else if (!at.empty()) out.push_back(std::exchange(at, {}));
    }
    return out;
}
float number(const CommandLine& a, const std::string& name, float def) { return a.has(name) ? static_cast<float>(std::atof(option(a, name).c_str())) : def; }

std::vector<std::uint8_t> read_disk(const std::string& path) {
    std::ifstream f(x4::utf8_path(path), std::ios::binary);
    if (!f) throw x4::Error("cannot open " + path);
    return {std::istreambuf_iterator<char>(f), {}};
}
void write_disk(const std::string& path, const std::vector<std::uint8_t>& bytes) {
    const auto out = x4::utf8_path(path);
    if (out.has_parent_path()) std::filesystem::create_directories(out.parent_path());
    std::ofstream f(out, std::ios::binary);
    f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    f.close();
    if (!f) throw x4::Error("cannot write " + path);
}

constexpr const char* kLike = "character_argon_male_cau_base_01_macro";

std::vector<x4::GameAnimation> animations(const x4::GameFs& fs) {
    return x4::game_animations(*fs.merge_xml("libraries/character_components.xml").doc, [&](const std::string& p) { return fs.find(p) != nullptr; });
}
std::string file_name(const std::string& path) { return path.substr(path.rfind('/') + 1); }

// a file on disk, a virtual path, a file name, or a name the character's component gives an animation
std::vector<std::uint8_t> motion_bytes(const x4::GameFs& fs, const std::string& spec, const std::string& component, std::string& where) {
    std::error_code ec;
    if (std::filesystem::is_regular_file(x4::utf8_path(spec), ec)) return where = spec, read_disk(spec);
    const std::string low = x4::normalize_path(spec);
    if (!fs.find(where = low)) {
        where.clear();
        for (auto& g : animations(fs)) {
            bool hit = file_name(g.path) == low || file_name(g.path).substr(0, file_name(g.path).rfind('.')) == low;
            for (auto& u : g.uses) hit |= u.component == component && x4::normalize_path(u.name) == low;
            if (hit && where.empty()) where = g.path;
        }
        if (where.empty()) throw x4::Error("no animation " + spec + " (motion list --find <text> shows them)");
    }
    return x4::read_whole(fs, where);
}

struct Person {
    std::string macro, component;
    x4::XacActor skeleton;
};
Person person(const x4::GameFs& fs, const std::string& name) {
    const auto macros = fs.merge_xml("libraries/character_macros.xml");
    const auto m = x4::read_character_macro(*macros.doc, name);
    if (!m) throw x4::Error("no character macro " + name + " (character --find <text> lists them)");
    std::string where;
    return {m->name, m->component, x4::load_actor(fs, *macros.doc, name, "", where)};
}

int list(const CommandLine& a, const x4::GameFs& fs) {
    const auto find = option(a, "find");
    const std::string component = a.has("like") ? person(fs, option(a, "like")).component : "";
    std::map<std::string, std::size_t> groups;
    std::size_t n = 0;
    for (auto& g : animations(fs)) {
        std::string names, used;
        std::set<std::string> seen;
        std::size_t components = 0;
        std::string last;
        for (auto& u : g.uses) {
            if (!component.empty() && u.component != component) continue;
            components += u.component != last, last = u.component;
            if (seen.insert(u.name).second) names += (names.empty() ? "" : ", ") + std::string(u.emotion ? "emotion " : "") + u.name;
            for (auto& [type, behavior] : u.sequences)
                if (seen.insert(type + "/" + behavior).second) used += (used.empty() ? "" : ", ") + type + "/" + behavior;
        }
        if (names.empty() || (g.path + " " + names + " " + used + " " + g.group).find(find) == std::string::npos) continue;
        std::cout << std::format("{}\t{}\t{}\t{}\t{} kinds of character\n", g.group, g.path, names, used, components);
        ++groups[g.group], ++n;
    }
    std::cout << n << " animations";
    for (auto& [g, k] : groups) std::cout << ", " << k << " " << g;
    std::cout << "\n";
    return 0;
}

int show(const CommandLine& a, const x4::GameFs& fs) {
    if (a.pos.size() != 3) throw x4::Error("usage: motion show <file | path | name> [--like <macro>]");
    const auto who = person(fs, a.has("like") ? option(a, "like") : kLike);
    std::string where;
    const auto m = x4::read_motion(motion_bytes(fs, a.pos[2], who.component, where));
    std::cout << where << "\n" << std::format("{}, {:.3f} s, {} frames a second, {} bones, {} face shapes or sounds\n", m.skeletal ? "bones" : "face", m.duration(), m.fps, m.bones.size(), m.morphs.size())
              << "made with " << m.source_app << ", " << m.original_file << ", " << m.export_date << "\n";
    for (auto& b : m.bones)
        if (!b.rotations.empty() || !b.positions.empty() || !b.scales.empty())
            std::cout << std::format("  {:<26} {:>4} turns {:>4} places {:>4} scales\n", b.name, b.rotations.size(), b.positions.size(), b.scales.size());
    for (auto& x : m.morphs) {
        float top = 0;
        for (auto& k : x.keys) top = std::max(top, x.weight(k));
        std::cout << std::format("  {:<40} {:>4} keys, at most {:.2f}\n", x.phonemes ? std::format("sound {:#x}", x.phonemes) : x.name, x.keys.size(), top);
    }
    if (m.skeletal) {
        const auto t = x4::clip_travel(x4::clip_of(m), who.skeleton);
        std::cout << std::format("goes {:.2f} m aside, {:.2f} m forward, {:.2f} m a second\n", t.total[0], t.total[1], t.speed);
    }
    for (auto& g : animations(fs))
        if (g.path == where)
            for (auto& u : g.uses) {
                std::cout << "used by " << u.component << " as " << (u.emotion ? "emotion " : "") << u.name << (u.mix ? " (mixed in)" : "");
                for (auto& [type, behavior] : u.sequences) std::cout << " " << type << "/" << behavior;
                std::cout << "\n";
            }
    return 0;
}

int do_export(const CommandLine& a, const x4::GameFs& fs) {
    if (a.pos.size() < 3 || option(a, "o").empty())
        throw x4::Error("usage: motion export <file | path | name>... -o out.glb [--like <macro>] [--slot torso] [--no-textures]  (several are laid over each other, such as a body and a face)");
    const std::string like = a.has("like") ? option(a, "like") : kLike;
    const auto macros = fs.merge_xml("libraries/character_macros.xml");
    const auto who = person(fs, like);
    const auto look = x4::character_look(*macros.doc, like);
    const auto materials = x4::load_materials(fs);
    std::vector<x4::GltfFile> parts;
    std::optional<x4::XacActor> head;
    for (auto& s : look) {
        if (a.has("slot") && s.slot != option(a, "slot")) continue;
        const auto part = std::find_if(s.parts.begin(), s.parts.end(), [](auto& p) { return p.ref != "none"; });
        if (part == s.parts.end()) continue;
        std::string where;
        auto actor = x4::load_actor(fs, *macros.doc, x4::character_model_path(part->ref), "", where);
        parts.push_back(x4::export_character(actor, materials, a.has("no-textures") ? nullptr : x4::texture_reader(fs)));
        if (!actor.morphs.empty() && !head) head = std::move(actor);
    }
    auto g = x4::join_characters(std::move(parts));
    x4::MotionClip whole;
    for (std::size_t i = 2; i < a.pos.size(); ++i) {
        std::string where;
        auto c = x4::clip_of(x4::read_motion(motion_bytes(fs, a.pos[i], who.component, where)), head ? &*head : nullptr);
        whole.name += (whole.name.empty() ? "" : " + ") + file_name(where).substr(0, file_name(where).rfind('.'));
        whole.duration = std::max(whole.duration, c.duration);
        whole.bones.insert(whole.bones.end(), c.bones.begin(), c.bones.end());
        whole.morphs.insert(whole.morphs.end(), c.morphs.begin(), c.morphs.end());
        std::cout << where << std::format(": {:.2f} s, {} bones, {} face shapes, {} mirrored or scaled helpers left out\n", c.duration, c.bones.size(), c.morphs.size(), c.skipped);
    }
    const auto left = x4::add_clip(g, whole);
    const auto bytes = x4::write_glb(g);
    write_disk(option(a, "o"), bytes);
    std::cout << "wrote " << option(a, "o") << ": " << g.meshes.size() << " meshes, " << g.nodes.size() - g.meshes.size() << " bones, " << (g.clips.empty() ? 0 : g.clips[0].channels.size()) << " tracks, " << left
              << " tracks this character has nothing for, " << bytes.size() / 1024 << " KB\n";
    return 0;
}

// out to .glb bytes and back onto the same skeleton, for every animation some character uses
int roundtrip(const x4::GameFs& fs, const std::string& filter) {
    const auto macros = fs.merge_xml("libraries/character_macros.xml");
    std::map<std::string, std::string> like;  // component -> a macro with a body of its own
    for (auto m : macros.doc->document_element().children("macro"))
        if (auto x = x4::read_character_macro(*macros.doc, m.attribute("name").value()); x && !x->component.empty() && !x->models.empty()) like.emplace(x->component, x->name);
    struct Someone { x4::XacActor skeleton; x4::GltfFile scene; x4::CharacterFace face; std::vector<x4::XacActor> heads; };
    std::map<std::string, std::unique_ptr<Someone>> people;
    x4::MotionDifference worst;
    std::string worst_turn, worst_place, worst_weight;
    std::size_t files = 0, same = 0, none = 0, moved = 0;
    double before = 0, after = 0;
    for (auto& g : animations(fs)) {
        if (g.path.find(filter) == std::string::npos) continue;
        ++files;
        try {
            std::string component;
            for (auto& u : g.uses) if (component.empty() && like.contains(u.component)) component = u.component;
            auto& who = people[component];
            if (!who) {
                if (component.empty()) { ++none; std::cout << "nobody with a body plays " << g.path << "\n"; continue; }
                who = std::make_unique<Someone>();
                std::string where;
                who->skeleton = x4::load_actor(fs, *macros.doc, like[component], "", where);
                who->scene = x4::export_character(who->skeleton, {}, {});
                who->face = x4::character_face(fs, *macros.doc, like[component]);
                std::set<std::string> seen;
                for (auto m : macros.doc->document_element().children("macro")) {
                    const auto x = x4::read_character_macro(*macros.doc, m.attribute("name").value());
                    if (!x || x->component != component) continue;
                    for (auto& s : x->models)
                        for (auto& ref : s.refs)
                            if (const auto path = x4::character_model_path(ref); s.slot == "head" && ref != "none" && fs.find(path) && seen.insert(path).second)
                                if (auto head = x4::read_xac(x4::read_whole(fs, path)); !head.morphs.empty()) who->heads.push_back(std::move(head));
                }
            }
            const auto bytes = x4::read_whole(fs, g.path);
            const auto m = x4::read_motion(bytes);
            const auto c = x4::clip_of(m);
            x4::GltfFile scene;
            if (g.face) {
                // (heads differ in the names of their shapes: one that has any this animation moves)
                const x4::XacActor* head = nullptr;
                for (auto& h : who->heads)
                    for (auto& set : h.morphs)
                        for (auto& t : set.targets)
                            if (!head && std::any_of(c.morphs.begin(), c.morphs.end(), [&](auto& x) { return x.morph == t.name; })) head = &h;
                if (!head) { ++none; std::cout << "no head has a shape of " << g.path << "\n"; continue; }
                scene = x4::export_character(*head, {}, {});
            } else {
                scene = who->scene;
                for (auto& mesh : scene.meshes) mesh.primitives.resize(1), mesh.primitives[0].targets.clear(), mesh.targets.clear();  // (only the bones count here)
            }
            const auto left = x4::add_clip(scene, c);
            if (scene.clips.empty()) { ++none; std::cout << "nothing of it on this character: " << g.path << "\n"; continue; }
            const auto back = x4::read_gltf(x4::write_glb(scene), true);
            x4::ClipOptions o;
            o.shapes = who->face.shapes;
            auto r = x4::import_clip(back, who->skeleton, o);
            if (!g.face) x4::reduce_clip(r.clip);
            const auto again = x4::write_motion(g.face ? x4::morph_motion(r.clip) : x4::skeletal_motion(r.clip, who->skeleton));
            auto written = x4::read_motion(again);
            for (auto& b : written.bones) b.pose_scale = {1, 1, 1};  // (this body scales a helper that the animation does not: its track counts)
            const auto n = x4::clip_of(written);
            auto have = c;  // what this character has bones for
            std::set<std::string> known;
            for (auto& x : who->skeleton.nodes) known.insert(x4::normalize_path(x.name));
            std::erase_if(have.bones, [&](auto& b) {
                return !known.contains(x4::normalize_path(b.bone)) || std::none_of(scene.nodes.begin(), scene.nodes.end(), [&](auto& x) { return x4::normalize_path(x.name) == x4::normalize_path(b.bone) && x.mesh < 0; });
            });
            if (left) std::erase_if(have.morphs, [&](auto& b) { return std::none_of(n.morphs.begin(), n.morphs.end(), [&](auto& x) { return x.morph == b.morph; }); });
            const auto d = x4::compare_clips(have, n);
            before += static_cast<double>(bytes.size()), after += static_cast<double>(again.size());
            moved += r.fitted;
            if (d.turn > worst.turn) worst.turn = d.turn, worst_turn = g.path;
            if (d.place > worst.place) worst.place = d.place, worst_place = g.path;
            if (d.weight > worst.weight) worst.weight = d.weight, worst_weight = g.path;
            if (d.turn < 0.05 && d.place < 0.05 && d.weight < 0.002 && !d.missing && !r.fitted) ++same;
            else std::cout << std::format("DIFFERS {}: {:.4f} degrees, {:.4f} cm, weight {:.4f}, {} tracks missing ({}){}\n", g.path, d.turn, d.place, d.weight, d.missing, d.example, r.fitted ? ", taken for another rig" : "");
        } catch (const std::exception& e) {
            std::cout << "FAILED " << g.path << ": " << e.what() << "\n";
        }
    }
    std::cout << std::format("largest differences: {:.4f} degrees ({}), {:.4f} cm ({}), weight {:.5f} ({})\n", worst.turn, worst_turn, worst.place, worst_place, worst.weight, worst_weight)
              << std::format("{} animations: {} came back the same through glTF (within 0.05 degrees, 0.05 cm, 0.002 of a shape), {} for characters without a body or face here, {} taken for another rig; {:.0f} MB became {:.0f} MB\n",
                             files, same, none, moved, before / 1e6, after / 1e6);
    return same + none == files ? 0 : 1;
}

x4::CharacterDocuments documents_of(const CommandLine& a, const x4::GameFs& base) {
    std::shared_ptr<const x4::GameFs> with = a.with_project();
    auto known = std::make_shared<std::map<std::pair<std::string, bool>, std::shared_ptr<const pugi::xml_document>>>();
    return [with, known, &base](const std::string& path, bool project) {
        auto& d = (*known)[{path, project}];
        if (!d) d = std::shared_ptr<const pugi::xml_document>((project ? *with : base).merge_xml(path).doc);
        return d;
    };
}

int do_import(const CommandLine& a, const x4::GameFs& fs) {
    const bool dry = a.has("dry-run") || a.has("o");
    if (a.pos.size() != 3 || (!dry && (a.projects.size() != 1 || option(a, "as").empty())))
        throw x4::Error("usage: motion import <file.glb> --project <mod> --as <id> [--like <macro>] [--replace <path | name>]... [--name <for scripts> [--gesture]] [--clip <number | name>] "
                        "[--face] [--from S] [--to S] [--speed 1.0] [--loop S] [--way keep|stay|game] [--bone <theirs>=<game's>]... [--title T] [--dry-run] [-o out.glb]");
    x4::ProjectAnimation p;
    p.id = a.has("as") ? option(a, "as") : "x";
    p.title = a.has("title") ? option(a, "title") : p.id;
    p.like = a.has("like") ? option(a, "like") : kLike;
    p.face = a.has("face");
    p.from = number(a, "from", 0), p.to = number(a, "to", 0), p.speed = number(a, "speed", 1), p.loop = number(a, "loop", 0);
    p.name = option(a, "name"), p.gesture = a.has("gesture");
    for (auto& b : values(a, "bone")) {
        const auto eq = b.find('=');
        if (eq == b.npos) throw x4::Error("--bone takes <their bone>=<game bone>");
        p.bones[b.substr(0, eq)] = b.substr(eq + 1);
    }
    const auto g = x4::read_gltf(read_disk(a.pos[2]), true);
    std::cout << a.pos[2] << (g.generator.empty() ? "" : " (" + g.generator + ")") << "\n";
    for (std::size_t i = 0; i < g.clips.size(); ++i) {
        std::cout << "  animation " << i << ": " << g.clips[i].name << "\n";
        if (a.has("clip") && (option(a, "clip") == g.clips[i].name || option(a, "clip") == std::to_string(i))) p.clip = i;
    }
    const auto who = person(fs, p.like);
    const auto face = x4::character_face(fs, *fs.merge_xml("libraries/character_macros.xml").doc, p.like);
    std::optional<x4::Motion> game;
    bool mix = false;
    const auto all = animations(fs);
    for (auto& r : values(a, "replace")) {
        std::string where;
        auto m = x4::read_motion(motion_bytes(fs, r, who.component, where));
        p.replace.push_back(where);
        if (game) continue;
        game = std::move(m);
        for (auto& x : all) if (x.path == where) mix = x.mix();
        if (!game->skeletal) p.face = true;
    }
    p.way = a.has("way") ? x4::animation_way(option(a, "way")) : game && !p.face && !mix ? x4::ProjectAnimation::Way::Game : x4::ProjectAnimation::Way::Keep;
    const auto made = x4::make_animation(p, &g, who.skeleton, face, game ? &*game : nullptr, mix);
    std::size_t lost = 0;
    for (auto& b : made.import.bones) {
        if (b.target.empty()) ++lost;
        std::cout << std::format("  {:<32} -> {}\n", b.source, b.target.empty() ? "nothing" : std::format("{:<24} {}", b.target, x4::to_string(b.how)));
    }
    std::cout << std::format("{}: {:.2f} s of {:.2f} s; {}; {} bones and {} face shapes; goes {:.2f} m, the game's {:.2f} m\n", made.clip.name, made.clip.duration, made.whole,
                             made.import.fitted ? std::format("another rig, size x{:.3f}, planted feet slide {:.2f} cm a second", made.import.scale, made.import.slide) : std::string("the game's own skeleton"),
                             made.clip.bones.size(), made.clip.morphs.size(), std::hypot(made.travel.total[0], made.travel.total[1]), std::hypot(made.game_travel.total[0], made.game_travel.total[1]));
    if (lost) std::cout << lost << " bones move and have no counterpart: name them with --bone if they matter\n";
    for (auto& s : made.import.unused_shapes) std::cout << "  not used by the game: " << s << "\n";
    for (auto& n : made.notes) std::cout << "note: " << n.str() << "\n";
    const auto file = x4::animation_file(p, made, who.skeleton, game ? &*game : nullptr, mix);
    if (a.has("o")) {  // to look at: the character with it
        auto scene = x4::export_character(p.face && face.head ? *face.head : who.skeleton, x4::load_materials(fs), x4::texture_reader(fs));
        x4::add_clip(scene, x4::clip_of(x4::read_motion(file)));
        write_disk(option(a, "o"), x4::write_glb(scene));
        std::cout << "wrote " << option(a, "o") << "\n";
    }
    if (dry) return 0;
    const auto source = std::filesystem::absolute(x4::utf8_path(a.pos[2]));
    const auto text = source.u8string();
    p.source.assign(text.begin(), text.end());
    p.source_size = std::filesystem::file_size(source);
    p.source_time = std::filesystem::last_write_time(source).time_since_epoch().count();
    const auto mod = x4::parse_extension(a.projects[0]).dir;
    for (auto& w : x4::write_animation(fs, a.projects[0], x4::place_animation(documents_of(a, fs), mod, p, x4::project_animations(a.projects[0])), p, file)) std::cout << "wrote " << w << "\n";
    if (const auto s = x4::animation_script(p); !s.empty()) std::cout << "a script starts it with: " << s << "\n";
    return 0;
}

int do_remove(const CommandLine& a, const x4::GameFs& fs) {
    if (a.pos.size() != 3 || a.projects.size() != 1) throw x4::Error("usage: motion remove <id> --project <mod>");
    const auto all = x4::project_animations(a.projects[0]);
    if (std::none_of(all.begin(), all.end(), [&](auto& x) { return x.id == a.pos[2]; })) throw x4::Error("the project has no animation " + a.pos[2]);
    x4::delete_animation(fs, a.projects[0], x4::remove_animation(documents_of(a, fs), x4::parse_extension(a.projects[0]).dir, a.pos[2]), a.pos[2]);
    std::cout << a.pos[2] << " removed\n";
    return 0;
}

}  // namespace

int cmd_motion(const CommandLine& a, x4::GameFs& fs) {
    const std::string what = a.pos.size() > 1 ? a.pos[1] : "", text = a.pos.size() > 2 ? a.pos[2] : "";
    if (what == "list") return list(a, fs);
    if (what == "show") return show(a, fs);
    if (what == "export") return do_export(a, fs);
    if (what == "import") return do_import(a, fs);
    if (what == "remove") return do_remove(a, fs);
    if (what == "check") return a.has("roundtrip") ? roundtrip(fs, text) : check(fs, text);
    throw x4::Error("usage: motion list [--find <text>] [--like <macro>] | show <animation> | export <animation>... -o out.glb | import <file.glb> ... | remove <id> | check [--roundtrip] [text]");
}
