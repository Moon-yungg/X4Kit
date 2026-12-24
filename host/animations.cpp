#include "animations.h"

#include "x4/scene.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include <set>
#include <span>

#include "json_text.h"
#include "x4/catalog.h"
#include "x4/error.h"
#include "x4/files.h"
#include "x4/icons.h"

namespace x4host {

using nlohmann::json;

namespace {

constexpr const char* kMacros = "libraries/character_macros.xml";
constexpr const char* kComponents = "libraries/character_components.xml";
constexpr std::uint64_t kMaxFile = 1'000'000'000;

std::string base64(std::span<const std::uint8_t> d) {
    static const char* abc = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((d.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < d.size(); i += 3) {
        const std::size_t n = std::min<std::size_t>(3, d.size() - i);
        const std::uint32_t v = std::uint32_t(d[i]) << 16 | (n > 1 ? std::uint32_t(d[i + 1]) << 8 : 0) | (n > 2 ? d[i + 2] : 0);
        out += abc[v >> 18];
        out += abc[v >> 12 & 63];
        out += n > 1 ? abc[v >> 6 & 63] : '=';
        out += n > 2 ? abc[v & 63] : '=';
    }
    return out;
}
std::string floats(const std::vector<float>& v) {
    return base64({reinterpret_cast<const std::uint8_t*>(v.data()), v.size() * sizeof(float)});
}

std::string utf8(const std::filesystem::path& p) {
    const auto s = p.u8string();
    return {s.begin(), s.end()};
}

json messages_json(const std::vector<x4::Message>& list) {
    json out = json::array();
    for (auto& m : list) out.push_back({{"text", m.text}, {"args", m.args}});
    return out;
}

// the page's MotionClip (frontend/src/animation/clip.ts), numbers as Float32 in base64
json packed(const x4::MotionClip& c) {
    json bones = json::array(), morphs = json::array();
    for (auto& b : c.bones) {
        json j{{"bone", b.bone}};
        if (!b.rotation_times.empty()) j["rotationTimes"] = floats(b.rotation_times), j["rotations"] = floats(b.rotations);
        if (!b.position_times.empty()) j["positionTimes"] = floats(b.position_times), j["positions"] = floats(b.positions);
        bones.push_back(std::move(j));
    }
    for (auto& m : c.morphs) morphs.push_back({{"morph", m.morph}, {"times", floats(m.times)}, {"weights", floats(m.weights)}});
    return {{"name", c.name}, {"duration", c.duration}, {"fps", c.fps}, {"bones", bones}, {"morphs", morphs}};
}

std::pair<std::uint64_t, std::int64_t> file_stamp(const std::filesystem::path& p) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(p, ec);
    if (ec) return {0, 0};
    const auto time = std::filesystem::last_write_time(p, ec);
    return {size, ec ? 0 : time.time_since_epoch().count()};
}

x4::CharacterDocuments documents(const AnimationContext& ctx) {
    return [store = ctx.store](const std::string& path, bool with) { return store->document(path, with); };
}

const x4::Extension& project_of(const AnimationContext& ctx) {
    if (!ctx.project) throw x4::Error("no project is open");
    return *ctx.project;
}

// a free name in `folder`
std::filesystem::path free_name(const std::filesystem::path& folder, const std::string& stem, const std::string& ending) {
    auto p = folder / x4::utf8_path(stem + ending);
    std::error_code ec;
    for (int n = 2; std::filesystem::exists(p, ec); ++n) p = folder / x4::utf8_path(std::format("{} {}{}", stem, n, ending));
    return p;
}

}  // namespace

std::shared_ptr<const Animations::Person> Animations::person(const AnimationContext& ctx, const std::string& macro) {
    {
        std::lock_guard lock(mutex_);
        if (people_of_ != ctx.base) people_.clear(), people_of_ = ctx.base;
        if (auto it = people_.find(macro); it != people_.end()) return it->second;
    }
    // the skeleton from the game without the mod, which may have changed that very character
    const auto macros = ctx.store->document(kMacros, false);
    const auto m = x4::read_character_macro(*macros, macro);
    if (!m) throw x4::MessageError({x4::L("There is no NPC %1."), {macro}});
    auto p = std::make_shared<Person>();
    p->skeleton = x4::load_skeleton(*ctx.base, *macros, macro);
    p->face = x4::character_face(*ctx.base, *macros, macro);
    p->component = m->component;
    std::lock_guard lock(mutex_);
    if (people_.size() > 8) people_.clear();
    return people_[macro] = std::move(p);
}

std::shared_ptr<const x4::GltfFile> Animations::file(const std::string& path) {
    const auto disk = x4::utf8_path(path);
    const auto [size, time] = file_stamp(disk);
    if (!size) throw x4::MessageError({x4::L("The model file %1 is missing."), {path}});
    if (size > kMaxFile) throw x4::MessageError({x4::L("The model file is larger than 1 GB."), {}});
    const std::string key = std::format("{}|{}|{}", path, size, time);
    std::lock_guard lock(mutex_);
    if (file_key_ == key && file_) return file_;
    file_.reset();
    std::ifstream f(disk, std::ios::binary);
    std::vector<std::uint8_t> bytes(size);
    f.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size));
    if (!f) throw x4::Error("cannot read " + path);
    // .glb as before; .gltf with its files and .fbx (Mixamo's animations) through the scene layer (x4/scene.h)
    if (x4::scene_format(disk, bytes) == x4::SceneFormat::Glb) {
        file_ = std::make_shared<const x4::GltfFile>(x4::read_gltf(bytes, true));
    } else {
        x4::SceneOptions o;
        o.clips = true;
        o.find_textures = false;
        file_ = std::make_shared<const x4::GltfFile>(x4::read_scene(disk, o));
    }
    file_key_ = key;
    return file_;
}

std::shared_ptr<const std::vector<x4::GameAnimation>> Animations::game(const AnimationContext& ctx) {
    {
        std::lock_guard lock(mutex_);
        if (game_of_ == ctx.base && game_) return game_;
    }
    // (the game's own, without what the mod points elsewhere)
    auto all = std::make_shared<const std::vector<x4::GameAnimation>>(
        x4::game_animations(*ctx.store->document(kComponents, false), [fs = ctx.base](const std::string& p) { return fs->find(p) != nullptr; }));
    std::lock_guard lock(mutex_);
    game_of_ = ctx.base;
    return game_ = std::move(all);
}

bool Animations::fitted(const AnimationContext& ctx, const std::string& path, const std::string& component) {
    const auto all = game(ctx);
    const auto it = std::find_if(all->begin(), all->end(), [&](auto& a) { return a.path == path; });
    return it == all->end() || it->fitted(component);
}

json Animations::handle(const AnimationContext& ctx, const std::string& method, const json& params) {
    if (method == "animation.list") {
        json list = json::array();
        for (auto& g : *game(ctx)) {
            json names = json::array(), asked = json::array(), components = json::array();
            std::set<std::string> seen;
            bool emotion = false;
            for (auto& u : g.uses) {
                emotion |= u.emotion;
                if (seen.insert("n" + u.name).second) names.push_back(u.name);
                if (seen.insert("c" + u.component).second) components.push_back(u.component);
                for (auto& [type, behavior] : u.sequences)
                    if (seen.insert("s" + type + "/" + behavior).second) asked.push_back(type + "/" + behavior);
            }
            list.push_back({{"path", g.path}, {"face", g.face}, {"group", g.group}, {"mix", g.mix()}, {"emotion", emotion},
                            {"names", names}, {"asked", asked}, {"components", components}});
        }
        json mine = json::array();
        if (ctx.project)
            for (auto& a : x4::project_animations(ctx.project->folder)) {
                json j = json::parse(x4::animation_to_json(a));
                j.erase("recorded");
                j["recorded"] = a.recorded.has_value();
                std::string state = a.recorded ? "recorded" : "missing";
                if (!a.source.empty())
                    if (const auto [size, time] = file_stamp(x4::utf8_path(a.source)); size) state = size == a.source_size && time == a.source_time ? "same" : "changed";
                j["state"] = state;
                j["script"] = x4::animation_script(a);
                j["path"] = x4::normalize_path("extensions/" + ctx.project->dir + "/" + x4::animation_file_path(a.id, a.face));
                mine.push_back(std::move(j));
            }
        return {{"animations", list}, {"mine", mine}};
    }
    if (method == "animation.clip") {
        // a motion of the game or of the mod as the player plays it; the sounds of speech need the head they move
        const auto path = x4::normalize_path(params.value("path", std::string()));
        if (!path.ends_with(".xsm") && !path.ends_with(".xpm")) throw x4::Error("not a motion: " + path);
        if (!ctx.game->find(path)) throw x4::MessageError({x4::L("The file %1 is missing."), {path}});
        const auto m = x4::read_motion(x4::read_whole(*ctx.game, path));
        const auto character = params.value("character", std::string());
        std::shared_ptr<const Person> who;
        if (!character.empty() && !character.ends_with(".xac")) who = person(ctx, character);
        return packed(x4::clip_of(m, who && who->face.head ? &*who->face.head : nullptr, who && fitted(ctx, path, who->component) ? &who->skeleton : nullptr));
    }
    if (method == "animation.export") {
        // the whole NPC with it, for Blender and other programs
        const auto character = params.value("character", std::string());
        const auto macros = ctx.store->document(kMacros);
        const auto materials = x4::load_materials(*ctx.game);
        std::vector<x4::GltfFile> parts;
        const x4::XacActor* head = nullptr;
        std::vector<x4::XacActor> actors;
        for (auto& s : x4::character_look(*macros, character)) {
            const auto part = std::find_if(s.parts.begin(), s.parts.end(), [](auto& p) { return p.ref != "none"; });
            if (part == s.parts.end()) continue;
            std::string where;
            actors.push_back(x4::load_actor(*ctx.game, *macros, x4::character_model_path(part->ref), "", where));
        }
        if (actors.empty()) throw x4::MessageError({x4::L("%1 has no model of its own there."), {character}});
        for (auto& a : actors) {
            parts.push_back(x4::export_character(a, materials, x4::texture_reader(*ctx.game)));
            if (!head && !a.morphs.empty()) head = &a;
        }
        auto g = x4::join_characters(std::move(parts));
        const auto who = person(ctx, character);
        x4::MotionClip whole;
        std::string stem;
        for (auto& p : params.value("paths", json::array())) {
            const auto path = x4::normalize_path(p.get<std::string>());
            if (!ctx.game->find(path)) throw x4::MessageError({x4::L("The file %1 is missing."), {path}});
            auto c = x4::clip_of(x4::read_motion(x4::read_whole(*ctx.game, path)), head, fitted(ctx, path, who->component) ? &who->skeleton : nullptr);
            const auto name = path.substr(path.rfind('/') + 1);
            stem += (stem.empty() ? "" : " + ") + name.substr(0, name.rfind('.'));
            whole.duration = std::max(whole.duration, c.duration);
            whole.bones.insert(whole.bones.end(), c.bones.begin(), c.bones.end());
            whole.morphs.insert(whole.morphs.end(), c.morphs.begin(), c.morphs.end());
        }
        whole.name = stem;
        x4::add_clip(g, whole);
        const auto bytes = x4::write_glb(g);
        const auto file = free_name(x4::utf8_path(params.value("folder", std::string())), stem.empty() ? character : stem, ".glb");
        x4::write_file(file, bytes);
        return {{"file", utf8(file)}};
    }

    // what is made of a description as the page has it (the notes' JSON): for a preview and for saving
    auto describe = [&](const json& j) {
        auto a = x4::animation_from_json(j.dump());
        // a recorded one comes back without its clip when it is changed: the mod's notes have it
        if (!a.recorded && a.source.empty() && ctx.project)
            for (auto& o : x4::project_animations(ctx.project->folder))
                if (o.id == a.id) a.recorded = o.recorded;
        return a;
    };
    struct Made {
        x4::AnimationMade made;
        std::optional<x4::Motion> game;
        bool mix = false;
        std::shared_ptr<const x4::GltfFile> source;
        std::shared_ptr<const Person> who;
    };
    auto make = [&](x4::ProjectAnimation& a) {
        Made m;
        if (a.like.empty()) throw x4::MessageError({x4::L("Choose the NPC it is made for."), {}});
        m.who = person(ctx, a.like);
        if (!a.recorded) {
            if (a.source.empty()) throw x4::MessageError({x4::L("Choose a file with the animation."), {}});
            m.source = file(a.source);
        }
        if (!a.replace.empty()) {
            const auto& path = a.replace[0];
            if (!ctx.base->find(path)) throw x4::MessageError({x4::L("The file %1 is missing."), {path}});
            m.game = x4::read_motion(x4::read_whole(*ctx.base, path));
            if (!m.game->skeletal) a.face = true;
            for (auto& g : *game(ctx))
                if (g.path == path) m.mix = g.mix();
        }
        m.made = x4::make_animation(a, m.source.get(), m.who->skeleton, m.who->face, m.game ? &*m.game : nullptr, m.mix);
        return m;
    };
    if (method == "animation.preview") {
        // nothing written; what the user can put right is an answer, not a failure
        json out = json::object();
        try {
            auto a = describe(params.value("animation", json::object()));
            if (!a.recorded && !a.source.empty()) {
                const auto f = file(a.source);
                json clips = json::array();
                for (auto& c : f->clips) clips.push_back(c.name);
                out["clips"] = clips;
            }
            const auto m = make(a);
            out["face"] = a.face;
            out["clip"] = packed(m.made.clip);
            out["whole"] = m.made.whole;
            out["fitted"] = m.made.import.fitted;
            out["scale"] = m.made.import.scale;
            out["slide"] = m.made.import.slide;
            out["travel"] = std::hypot(m.made.travel.total[0], m.made.travel.total[1]);
            out["gameTravel"] = std::hypot(m.made.game_travel.total[0], m.made.game_travel.total[1]);
            out["gameDuration"] = m.game ? m.game->duration() : 0.0f;
            out["hasFace"] = !m.made.import.clip.morphs.empty();
            out["hasBody"] = std::any_of(m.made.import.clip.bones.begin(), m.made.import.clip.bones.end(), [](auto& b) { return b.rotation_times.size() > 1; });
            json lost = json::array();  // only the problems: what moves and has no counterpart
            for (auto& b : m.made.import.bones)
                if (b.target.empty()) lost.push_back(b.source);
            out["lost"] = lost;
            json used = json::array();
            for (auto& b : m.made.import.bones)
                if (!b.target.empty()) used.push_back({{"source", b.source}, {"target", b.target}});
            out["bones"] = used;
            out["unusedShapes"] = m.made.import.unused_shapes;
            out["notes"] = messages_json(m.made.notes);
            out["script"] = x4::animation_script(a);
            json game_bones = json::array();
            for (auto& n : m.who->skeleton.nodes) game_bones.push_back(n.name);
            out["gameBones"] = game_bones;
        } catch (const x4::MessageError& e) {
            out["error"] = error_json(e);
        }
        return out;
    }

    // ---- what writes into the mod ----
    const auto& project = project_of(ctx);
    std::lock_guard one(write_mutex_);
    const auto docs = documents(ctx);
    if (method == "animation.save") {
        auto a = describe(params.value("animation", json::object()));
        const auto all = x4::project_animations(project.folder);
        if (!params.value("again", false) && std::any_of(all.begin(), all.end(), [&](auto& x) { return x.id == a.id; }))
            throw x4::MessageError({x4::L("Your mod already has an animation with the id %1."), {a.id}});
        if (a.title.empty()) a.title = a.id;
        if (!a.recorded) std::tie(a.source_size, a.source_time) = file_stamp(x4::utf8_path(a.source));
        const auto m = make(a);
        const auto bytes = x4::animation_file(a, m.made, m.who->skeleton, m.game ? &*m.game : nullptr, m.mix);
        x4::write_animation(*ctx.base, project.folder, x4::place_animation(docs, project.dir, a, all), a, bytes);
        ctx.reload();
        return {{"id", a.id}, {"notes", messages_json(m.made.notes)}, {"script", x4::animation_script(a)}};
    }
    if (method == "animation.remove") {
        const auto id = params.value("id", std::string());
        const auto all = x4::project_animations(project.folder);
        if (std::none_of(all.begin(), all.end(), [&](auto& x) { return x.id == id; })) throw x4::Error("no such animation");
        x4::delete_animation(*ctx.base, project.folder, x4::remove_animation(docs, project.dir, id), id);
        ctx.reload();
        return true;
    }
    throw x4::Error("unknown method " + method);
}

}  // namespace x4host
