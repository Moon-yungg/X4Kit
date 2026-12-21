// The game's animations by use, and one's own in a mod (x4/animation.h). An own file stands under the mod's folder and the
// components' <animation ref> points there, as Egosoft's DLCs do it: nothing of the game's is overwritten. docs/ANIMATIONS.md
#include "x4/animation.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include <set>

#include <nlohmann/json.hpp>

#include "project_text.h"
#include "x4/catalog.h"
#include "x4/error.h"
#include "x4/extension.h"
#include "x4/gamefs.h"
#include "x4/xml.h"

namespace x4 {
namespace {

using json = nlohmann::json;

constexpr const char* kComponents = "libraries/character_components.xml";

std::string lower(std::string_view v) {
    std::string s(v);
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool simple_id(std::string_view s) {
    return !s.empty() && s.size() <= 60 && s[0] >= 'a' && s[0] <= 'z' &&
           std::all_of(s.begin(), s.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; });
}

// <animation> and <emotion> elements of a component
std::vector<pugi::xml_node> named(const pugi::xml_node& component) {
    std::vector<pugi::xml_node> out;
    for (auto [list, item] : {std::pair("animations", "animation"), std::pair("emotions", "emotion")})
        for (auto e : component.child("properties").child(list).children(item)) out.push_back(e);
    return out;
}

std::string group_of(const GameAnimation& a) {
    bool emotion = false, seated = false;
    std::string names;
    for (auto& u : a.uses) {
        emotion |= u.emotion;
        names += lower(u.name) + " ";
        for (auto& [type, behavior] : u.sequences) seated |= behavior.starts_with("sit");
    }
    auto has = [&](std::initializer_list<const char*> words) {
        return std::any_of(words.begin(), words.end(), [&](auto* w) { return names.find(w) != names.npos; });
    };
    if (a.face) return "face";
    if (emotion || has({"crossarms", "disapproval", "facepalm", "gesticulate", "lookdown", "lookup", "_nod", "punchfist", "rolleyes", "scratchhead", "shrug", "thinking"})) return "gesture";
    if (has({"walking", "running", "turnleft", "turnright", "climb", "entership", "leaveship"})) return "walk";
    // (one file serves many: the plain idle of a kind of character is also its stand-by at work)
    if (has({"stand_idle", "standing_idle"})) return "stand";
    if (has({"sit_idle"})) return "sit";
    if (has({"marshal", "tool", "locker", "busy", "vend", "coffee", "terminal", "pilot", "carry", "pick", "b_eve", "captain", "pda"})) return "work";
    if (has({"tran_"})) return "change";
    // (the same file often is both: idle in one place, conversation in another)
    if (!has({"idle"}) && has({"conversation", "_act", "talking"})) return "talk";
    if (has({"anim_sit", "bbar", "b_bar", "b_table", "b_boss", "btable", "bboss", "sitting"}) || (seated && !has({"stand"}))) return "sit";
    if (has({"stand", "idlea", "idlem", "aleanrail", "aleanwall", "alookat", "anw"})) return "stand";
    return "other";
}

std::filesystem::path notes_folder(const std::filesystem::path& project) { return project / ".x4kit" / "animations"; }

json clip_json(const MotionClip& c) {
    json bones = json::array(), morphs = json::array();
    for (auto& b : c.bones) {
        json j{{"bone", b.bone}};
        if (!b.rotation_times.empty()) j["rotation"] = {{"times", b.rotation_times}, {"values", b.rotations}};
        if (!b.position_times.empty()) j["position"] = {{"times", b.position_times}, {"values", b.positions}};
        bones.push_back(std::move(j));
    }
    for (auto& m : c.morphs) morphs.push_back({{"morph", m.morph}, {"times", m.times}, {"weights", m.weights}});
    return {{"name", c.name}, {"fps", c.fps}, {"duration", c.duration}, {"bones", bones}, {"morphs", morphs}};
}

MotionClip clip_from(const json& j) {
    using List = std::vector<float>;
    MotionClip c;
    c.name = j.value("name", std::string());
    c.fps = j.value("fps", 30.0f);
    c.duration = j.value("duration", 0.0f);
    for (auto& b : j.value("bones", json::array())) {
        MotionClip::Bone t;
        t.bone = b.at("bone").get<std::string>();
        if (b.contains("rotation")) t.rotation_times = b["rotation"].at("times").get<List>(), t.rotations = b["rotation"].at("values").get<List>();
        if (b.contains("position")) t.position_times = b["position"].at("times").get<List>(), t.positions = b["position"].at("values").get<List>();
        c.bones.push_back(std::move(t));
    }
    for (auto& m : j.value("morphs", json::array())) c.morphs.push_back({m.at("morph").get<std::string>(), m.at("times").get<List>(), m.at("weights").get<List>()});
    return c;
}

json to_json(const ProjectAnimation& a) {
    json j{{"id", a.id}, {"title", a.title}, {"like", a.like}, {"source", a.source}, {"sourceSize", a.source_size}, {"sourceTime", a.source_time},
           {"clip", a.clip}, {"bones", a.bones}, {"face", a.face}, {"from", a.from}, {"to", a.to}, {"speed", a.speed}, {"loop", a.loop},
           {"way", to_string(a.way)}, {"replace", a.replace}, {"name", a.name}, {"gesture", a.gesture}};
    if (a.recorded) j["recorded"] = clip_json(*a.recorded);
    return j;
}

ProjectAnimation from_json(const json& j) {
    ProjectAnimation a;
    a.id = j.at("id").get<std::string>();
    a.title = j.value("title", a.id);
    a.like = j.value("like", std::string());
    a.source = j.value("source", std::string());
    a.source_size = j.value("sourceSize", a.source_size);
    a.source_time = j.value("sourceTime", a.source_time);
    a.clip = j.value("clip", a.clip);
    a.bones = j.value("bones", a.bones);
    a.face = j.value("face", false);
    a.from = j.value("from", 0.0f), a.to = j.value("to", 0.0f), a.speed = j.value("speed", 1.0f), a.loop = j.value("loop", 0.0f);
    a.way = animation_way(j.value("way", std::string("keep")));
    a.replace = j.value("replace", a.replace);
    a.name = j.value("name", std::string());
    a.gesture = j.value("gesture", false);
    if (j.contains("recorded")) a.recorded = clip_from(j["recorded"]);
    return a;
}

// takes out everything that points to `ref`: replaced animations get the game's file again, names of one's own go with
// their sequence
void take_back(pugi::xml_node root, const pugi::xml_node& base, const std::string& ref) {
    std::map<std::string, pugi::xml_node> game;
    for (auto c : base.children("component")) game.emplace(c.attribute("name").value(), c);
    for (auto c : root.children("component")) {
        const auto was = game.find(c.attribute("name").value());
        std::map<std::string, std::vector<pugi::xml_node>> before;  // several elements may share a name: by turn
        if (was != game.end())
            for (auto e : named(was->second)) before[std::string(e.name()) + "|" + e.attribute("name").value()].push_back(e);
        std::map<std::string, std::size_t> turn;
        for (auto e : named(c)) {
            const std::string name = e.attribute("name").value(), key = std::string(e.name()) + "|" + name;
            const std::size_t at = turn[key]++;
            if (lower(normalize_path(e.attribute("ref").value())) != ref) continue;
            if (auto it = before.find(key); it != before.end() && at < it->second.size()) {
                e.attribute("ref") = it->second[at].attribute("ref").value();
                continue;
            }
            auto sequences = c.child("properties").child("sequences");
            for (auto s = sequences.child("sequence"); s;) {
                auto next = s.next_sibling("sequence");
                if (name == s.attribute("type").value() && s.child("transitions").find_child_by_attribute("transition", "animation", name.c_str())) sequences.remove_child(s);
                s = next;
            }
            auto list = e.parent();
            list.remove_child(e);
            // (a list that only stood there for it)
            if (!list.first_child() && was != game.end() && !was->second.child("properties").child(list.name())) list.parent().remove_child(list);
        }
    }
}

void check_ids(const std::string& mod, const std::string& id) {
    if (!simple_id(id)) throw MessageError({L("The id may only have a-z, 0-9 and _, and starts with a letter: %1"), {id}});
    if (mod.empty() || mod.find_first_of("/\\:") != mod.npos) throw Error("the mod's id cannot be part of a path: " + mod);
}

// for a gesture: what moves without the parts one stands on
std::set<std::string> upper_body(const MotionClip& c) {
    static constexpr const char* legs[] = {"pelvis", "thigh", "calf", "foot", "toe"};
    std::set<std::string> out;
    for (auto& b : c.bones) {
        const std::string n = lower(b.bone);
        const bool lower_body = n == "bip01" || std::any_of(std::begin(legs), std::end(legs), [&](auto* w) { return n.find(w) != n.npos; });
        if (b.rotation_times.size() > 1 && !lower_body) out.insert(n);
    }
    return out;
}

std::set<std::string> bones_to_write(const ProjectAnimation& a, const MotionClip& clip, const Motion* game, bool game_mix) {
    std::set<std::string> only;
    if (game && game_mix)
        for (auto& b : game->bones) only.insert(lower(b.name));
    else if (!game && a.gesture) only = upper_body(clip);
    return only;
}

}  // namespace

std::string animation_to_json(const ProjectAnimation& a) { return to_json(a).dump(-1, ' ', false, json::error_handler_t::replace); }
ProjectAnimation animation_from_json(std::string_view text) {
    try {
        return from_json(json::parse(text));
    } catch (const json::exception& e) {
        throw Error(std::string("the animation's description is damaged: ") + e.what());
    }
}

bool GameAnimation::mix() const {
    return !uses.empty() && std::all_of(uses.begin(), uses.end(), [](auto& u) { return u.mix; });
}

const char* to_string(ProjectAnimation::Way w) { return w == ProjectAnimation::Way::Stay ? "stay" : w == ProjectAnimation::Way::Game ? "game" : "keep"; }
ProjectAnimation::Way animation_way(std::string_view s) {
    return s == "stay" ? ProjectAnimation::Way::Stay : s == "game" ? ProjectAnimation::Way::Game : ProjectAnimation::Way::Keep;
}

std::vector<GameAnimation> game_animations(const pugi::xml_document& components, const std::function<bool(const std::string&)>& exists) {
    std::map<std::string, GameAnimation> by_path;
    for (auto c : components.document_element().children("component")) {
        const std::string component = c.attribute("name").value();
        std::map<std::string, std::vector<std::pair<std::string, std::string>>> played;
        for (auto s : c.child("properties").child("sequences").children("sequence"))
            for (auto t : s.child("transitions").children("transition")) {
                auto& list = played[t.attribute("animation").value()];
                std::pair<std::string, std::string> x{s.attribute("type").value(), s.attribute("behavior").value()};
                if (std::find(list.begin(), list.end(), x) == list.end()) list.push_back(std::move(x));
            }
        for (auto e : named(c)) {
            const std::string stem = lower(normalize_path(e.attribute("ref").value()));
            const bool body = !stem.empty() && exists(stem + ".xsm"), face = !body && !stem.empty() && exists(stem + ".xpm");
            if (!body && !face) continue;
            auto& a = by_path[stem + (face ? ".xpm" : ".xsm")];
            a.path = stem + (face ? ".xpm" : ".xsm");
            a.face = face;
            AnimationUse u{component, e.attribute("name").value(), std::string_view(e.name()) == "emotion", e.attribute("mix").as_bool(), {}};
            if (!u.emotion) u.sequences = played[u.name];
            a.uses.push_back(std::move(u));
        }
    }
    std::vector<GameAnimation> out;
    for (auto& [path, a] : by_path) {
        a.group = group_of(a);
        out.push_back(std::move(a));
    }
    return out;
}

AnimationMade make_animation(const ProjectAnimation& a, const GltfFile* file, const XacActor& skeleton, const CharacterFace& face, const Motion* game, bool game_mix) {
    AnimationMade out;
    if (a.recorded) {
        out.import.clip = *a.recorded;
        for (auto& b : out.import.clip.bones) out.import.bones.push_back({b.bone, b.bone, BoneMatch::How::Same});
    } else {
        if (!file) throw Error("no file to read the animation from");
        ClipOptions o;
        o.clip = a.clip;
        o.bones = a.bones;
        o.shapes = face.shapes;
        out.import = import_clip(*file, skeleton, o);
    }
    out.notes = out.import.notes;
    out.clip = out.import.clip;
    MotionClip& c = out.clip;
    out.whole = c.duration;
    if (a.face) {
        c.bones.clear();
        out.notes.clear();  // (they are about bones)
        if (c.morphs.empty()) throw MessageError({L("The animation moves no face shape the game's heads have."), {}});
    } else {
        c.morphs.clear();
        if (c.bones.empty()) throw MessageError({L("The animation only moves the face: it can replace an animation of the face."), {}});
    }
    trim_clip(c, a.from, a.to > 0 ? a.to : c.duration, a.speed);
    const bool whole_body = game && game->skeletal && !game_mix;
    if (!a.face) {
        MotionClip like;
        if (whole_body) like = clip_of(*game), out.game_travel = clip_travel(like, skeleton);
        if (out.import.fitted && whole_body) align_start(c, like);
        if (a.way == ProjectAnimation::Way::Stay) set_travel(c, skeleton, 0);
        if (a.way == ProjectAnimation::Way::Game && whole_body) {
            const float before = clip_travel(c, skeleton).speed, wanted = out.game_travel.speed;
            set_travel(c, skeleton, wanted * c.duration);
            if (wanted > 0.2f && before > 0.2f && std::abs(before / wanted - 1) > 0.1f)
                out.notes.push_back({L("It walks %1 m a second, the game's %2. At a speed of %3 % the feet would not slide."),
                                     {std::format("{:.1f}", before), std::format("{:.1f}", wanted), std::format("{:.0f}", 100 * a.speed * wanted / before)}});
        }
    }
    if (a.loop > 0) loop_clip(c, a.loop);
    reduce_clip(c);
    if (a.face) return out;
    out.travel = clip_travel(c, skeleton);
    if (game && game->skeletal && game_mix) {
        std::set<std::string> moves;
        for (auto& b : c.bones)
            if (b.rotation_times.size() > 1) moves.insert(lower(b.bone));
        if (std::none_of(game->bones.begin(), game->bones.end(), [&](auto& b) { return moves.contains(lower(b.name)); }))
            out.notes.push_back({L("The game's animation moves only a part of the body, and the new one rests exactly there: nothing would be seen."), {}});
    }
    if (const float length = game ? game->duration() : 0; length > 0.05f && (c.duration > length * 1.5f || c.duration < length / 1.5f))
        out.notes.push_back({L("It lasts %1 s, the game's %2 s: what the game times by it, such as steps or a door, may not fit."), {std::format("{:.1f}", c.duration), std::format("{:.1f}", length)}});
    return out;
}

std::vector<std::uint8_t> animation_file(const ProjectAnimation& a, const AnimationMade& made, const XacActor& skeleton, const Motion* game, bool game_mix) {
    if (a.face) return write_motion(morph_motion(made.clip));
    auto m = skeletal_motion(made.clip, skeleton, bones_to_write(a, made.clip, game, game_mix));
    if (!game || !game->skeletal) return write_motion(m);
    std::set<std::string> have, known;
    for (auto& b : made.clip.bones) have.insert(lower(b.bone));
    for (auto& n : skeleton.nodes) known.insert(lower(n.name));
    const float length = game->duration(), stretch = length > 0 ? made.clip.duration / length : 1;
    for (auto b : game->bones) {
        const std::string name = lower(b.name);
        const bool moves = !b.rotations.empty() || !b.positions.empty() || !b.scales.empty();
        // held things and helpers. A part of the body that the new animation leaves out rests: the game's would not fit it
        if (have.contains(name) || !moves || (name.starts_with("bip01") && known.contains(name) && name.find("nub") == name.npos)) continue;
        for (auto* keys : {&b.positions, &b.scales})
            for (auto& k : *keys) k.time *= stretch;
        for (auto* keys : {&b.rotations, &b.scale_rotations})
            for (auto& k : *keys) k.time *= stretch;
        auto old = std::find_if(m.bones.begin(), m.bones.end(), [&](auto& x) { return lower(x.name) == name; });
        if (old == m.bones.end()) m.bones.push_back(std::move(b));
        else *old = std::move(b);
    }
    set_motion_chunks(m);
    return write_motion(m);
}

// (a folder of its own: a file beside the game's could take the name of one of them)
std::string animation_file_path(const std::string& id, bool face) { return "assets/characters/animations/own/" + id + (face ? ".xpm" : ".xsm"); }
std::string animation_ref(const std::string& mod, const std::string& id) { return "extensions/" + mod + "/assets/characters/animations/own/" + id; }

EditedFiles place_animation(const CharacterDocuments& documents, const std::string& mod, const ProjectAnimation& a, const std::vector<ProjectAnimation>& others) {
    check_ids(mod, a.id);
    EditedFiles files;
    const std::string ref = animation_ref(mod, a.id);
    const auto game = documents(kComponents, false);
    auto root = editable_document(files, documents, kComponents).document_element();
    take_back(root, game->document_element(), lower(normalize_path(ref)));
    if (a.replace.empty() && a.name.empty()) throw MessageError({L("Choose what the animation replaces, or give it a name for scripts."), {}});
    for (auto& path : a.replace) {
        for (auto& o : others)
            if (o.id != a.id && std::find(o.replace.begin(), o.replace.end(), path) != o.replace.end())
                throw MessageError({L("%1 already replaces this animation of the game."), {o.title}});
        const std::string stem = path.substr(0, path.rfind('.'));
        std::size_t n = 0;
        for (auto c : root.children("component"))
            for (auto e : named(c))
                if (lower(normalize_path(e.attribute("ref").value())) == stem) e.attribute("ref") = ref.c_str(), ++n;
        if (!n) throw MessageError({L("Nothing in the game uses the animation %1 any more."), {path}});
    }
    if (a.name.empty()) return files;
    if (!simple_id(a.name)) throw MessageError({L("The name for scripts may only have a-z, 0-9 and _, and starts with a letter: %1"), {a.name}});
    const auto like = read_character_macro(*documents("libraries/character_macros.xml", true), a.like);
    if (!like) throw MessageError({L("There is no NPC %1."), {a.like}});
    const bool emotion = a.face || a.gesture;
    bool found = false;
    for (auto c : root.children("component")) {
        if (lower(c.attribute("name").value()) != lower(like->component)) continue;
        found = true;
        auto properties = c.child("properties");
        for (auto e : named(c))
            if (lower(e.attribute("name").value()) == a.name) throw MessageError({L("The name %1 is taken already: choose another one."), {a.name}});
        for (auto s : properties.child("sequences").children("sequence"))
            if (!emotion && lower(s.attribute("type").value()) == a.name) throw MessageError({L("The name %1 is taken already: choose another one."), {a.name}});
        auto child = [&](const char* name) {
            auto n = properties.child(name);
            return n ? n : properties.append_child(name);
        };
        auto e = child(emotion ? "emotions" : "animations").append_child(emotion ? "emotion" : "animation");
        e.append_attribute("name") = a.name.c_str();
        e.append_attribute("ref") = ref.c_str();
        if (emotion) {  // as the game's gestures and moods have it
            if (!a.face) e.append_attribute("mix") = "1";
            e.append_attribute("blendintime") = a.face ? "0.3" : "0.5";
            e.append_attribute("blendouttime") = a.face ? "0.3" : "0.5";
            continue;
        }
        auto s = child("sequences").append_child("sequence");
        s.append_attribute("type") = a.name.c_str();
        s.append_attribute("behavior") = "generic";
        auto t = s.append_child("transitions").append_child("transition");
        t.append_attribute("start") = "standing";
        t.append_attribute("end") = "standing";
        t.append_attribute("animation") = a.name.c_str();
    }
    if (!found) throw MessageError({L("%1 has no animations to take over: choose another NPC."), {a.like}});
    return files;
}

EditedFiles remove_animation(const CharacterDocuments& documents, const std::string& mod, const std::string& id) {
    check_ids(mod, id);
    EditedFiles files;
    const auto game = documents(kComponents, false);
    take_back(editable_document(files, documents, kComponents).document_element(), game->document_element(), lower(normalize_path(animation_ref(mod, id))));
    return files;
}

std::vector<ProjectAnimation> project_animations(const std::filesystem::path& project) {
    std::vector<ProjectAnimation> out;
    std::error_code ec;
    for (auto& e : std::filesystem::directory_iterator(notes_folder(project), ec)) {
        if (e.path().extension() != ".json") continue;
        try {
            std::ifstream f(e.path(), std::ios::binary);
            auto a = from_json(json::parse(f));
            if (simple_id(a.id) && e.path().stem() == utf8_path(a.id)) out.push_back(std::move(a));
        } catch (const json::exception&) {  // (a broken note: found below by its file)
        }
    }
    for (auto& e : std::filesystem::directory_iterator(project / "assets" / "characters" / "animations" / "own", ec)) {
        const auto s = e.path().stem().u8string();
        const std::string id(s.begin(), s.end());
        if (!simple_id(id) || std::any_of(out.begin(), out.end(), [&](auto& a) { return a.id == id; })) continue;
        ProjectAnimation a;
        a.id = a.title = id;
        a.face = e.path().extension() == ".xpm";
        out.push_back(std::move(a));
    }
    std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.id < b.id; });
    return out;
}

std::vector<std::string> write_animation(const GameFs& base, const std::filesystem::path& project, const EditedFiles& documents, const ProjectAnimation& a, const std::vector<std::uint8_t>& file) {
    if (!simple_id(a.id)) throw Error("bad id");
    std::vector<std::string> written;
    for (auto& w : write_project_files(base, project, documents))
        if (w.ops) written.push_back(w.path);
    const std::string path = animation_file_path(a.id, a.face);
    std::error_code ec;
    std::filesystem::remove(project / utf8_path(animation_file_path(a.id, !a.face)), ec);
    const auto disk = project / utf8_path(path);
    std::filesystem::create_directories(disk.parent_path());
    std::ofstream f(disk, std::ios::binary);
    f.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
    f.close();
    if (!f) throw Error("cannot write " + path);
    written.push_back(path);
    std::filesystem::create_directories(notes_folder(project));
    std::ofstream(notes_folder(project) / utf8_path(a.id + ".json"), std::ios::binary) << to_json(a).dump(a.recorded ? -1 : 2) << "\n";
    return written;
}

void delete_animation(const GameFs& base, const std::filesystem::path& project, const EditedFiles& documents, const std::string& id) {
    if (!simple_id(id)) throw Error("bad id");
    write_project_files(base, project, documents);
    std::error_code ec;
    for (bool face : {false, true}) std::filesystem::remove(project / utf8_path(animation_file_path(id, face)), ec);
    std::filesystem::remove(notes_folder(project) / utf8_path(id + ".json"), ec);
    for (auto p : {"assets/characters/animations/own", "assets/characters/animations", "assets/characters", "assets", ".x4kit/animations", ".x4kit", "libraries"})
        std::filesystem::remove(project / p, ec);  // (only empty folders go)
}

std::vector<ProjectChange> with_animation_changes(const EntityStore& store, const std::filesystem::path& project, const std::string& mod,
                                                  std::vector<ProjectChange> changes) {
    const auto mine = project_animations(project);
    if (mine.empty()) return changes;
    // the components without every animation of the mod: if that is the game's, the patch says nothing else
    EditedFiles rest;
    for (auto& a : mine) {
        auto left = remove_animation([&](const std::string& path, bool with) -> std::shared_ptr<const pugi::xml_document> {
            if (auto it = rest.find(path); with && it != rest.end()) return {it->second.get(), [](auto*) {}};
            return store.document(path, with);
        }, mod, a.id);
        for (auto& [path, doc] : left) rest[path] = std::move(doc);
    }
    const bool covered = rest.contains(kComponents) && xml_equal(rest[kComponents]->document_element(), store.document(kComponents, false)->document_element());
    const std::string folder = normalize_path("extensions/" + mod + "/assets/characters/animations/own") + "/";
    std::erase_if(changes, [&](auto& c) { return c.kind.empty() && ((covered && c.path == kComponents) || c.path.starts_with(folder)); });
    for (auto& a : mine) {
        ProjectChange row;
        row.kind = "animation";
        row.id = a.id;
        row.name = a.title;
        row.path = animation_file_path(a.id, a.face);
        row.action = "added";
        changes.push_back(row);
        if (!a.replace.empty()) {
            row.field = "replace", row.label = L("Replaces");
            for (auto& p : a.replace) row.after += (row.after.empty() ? "" : ",") + p;
            changes.push_back(row);
        }
        if (!a.name.empty()) {
            row.field = "name", row.label = L("Name for scripts"), row.after = a.name;
            changes.push_back(row);
        }
    }
    return changes;
}

std::string animation_script(const ProjectAnimation& a) {
    if (a.name.empty()) return {};
    if (a.face || a.gesture) return std::format("<set_actor_emotion actor=\"$NPC\" emotion=\"'{}'\"/>", a.name);
    return std::format("<start_actor_sequence actor=\"$NPC\" type=\"'{}'\" behavior=\"'generic'\" immediate=\"true\"/>", a.name);
}

}  // namespace x4
