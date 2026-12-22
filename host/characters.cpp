#include "characters.h"

#include "x4/scene.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <set>
#include <span>

#include "x4/catalog.h"
#include "x4/error.h"
#include "x4/gltf.h"
#include "x4/image.h"
#include "x4/xml.h"

namespace x4host {

using nlohmann::json;

namespace {

constexpr const char* kMacros = "libraries/character_macros.xml";
constexpr const char* kGroups = "libraries/charactergroups.xml";
constexpr const char* kMaterials = "libraries/material_library.xml";
constexpr std::uint64_t kMaxModel = 1'000'000'000;
constexpr std::size_t kMaxPreview = 180'000'000;  // of .glb; as base64 in a UTF-16 message it is 2.7 times that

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

std::string utf8(const std::filesystem::path& p) {
    const auto s = p.u8string();
    return {s.begin(), s.end()};
}

json message_json(const x4::Message& m) { return {{"text", m.text}, {"args", m.args}}; }
json messages_json(const std::vector<x4::Message>& list) {
    json out = json::array();
    for (auto& m : list) out.push_back(message_json(m));
    return out;
}

// "argon.marine.male", "character_argon_male_pilot_01_macro": the words the page makes a name of
std::vector<std::string> words(std::string_view s) {
    std::vector<std::string> out{""};
    for (char c : s) {
        if (c == '_' || c == '.' || c == ' ') {
            if (!out.back().empty()) out.emplace_back();
        } else {
            out.back() += c;
        }
    }
    if (out.back().empty()) out.pop_back();
    return out;
}

// readable names of races and factions by id
std::map<std::string, std::string> names_of(const x4::EntityStore& store, int lang) {
    std::map<std::string, std::string> out;
    for (auto kind : {"faction", "race"})
        if (auto* k = x4::find_entity_kind(kind))
            for (auto& s : store.list(*k, lang)) out[s.id] = s.name;
    return out;
}

const x4::Extension& project_of(const CharacterContext& ctx) {
    if (!ctx.project) throw x4::Error("no project is open");
    return *ctx.project;
}

x4::CharacterDocuments documents(const CharacterContext& ctx) {
    return [store = ctx.store](const std::string& path, bool with) { return store->document(path, with); };
}

std::pair<std::uint64_t, std::int64_t> file_stamp(const std::filesystem::path& p) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(p, ec);
    if (ec) return {0, 0};
    const auto time = std::filesystem::last_write_time(p, ec);
    return {size, ec ? 0 : time.time_since_epoch().count()};
}

json look_json(const x4::CharacterLook& look) {
    json out = json::array();
    for (auto& s : look) {
        json parts = json::array();
        for (auto& p : s.parts) parts.push_back({{"ref", p.ref}, {"weight", p.weight}});
        out.push_back({{"slot", s.slot}, {"parts", parts}});
    }
    return out;
}
x4::CharacterLook look_from(const json& j) {
    x4::CharacterLook out;
    for (auto& s : j) {
        x4::CharacterSlot slot{s.at("slot").get<std::string>(), {}};
        for (auto& p : s.at("parts")) slot.parts.push_back({p.at("ref").get<std::string>(), p.value("weight", 0.0)});
        out.push_back(std::move(slot));
    }
    return out;
}

json mine_json(const x4::ProjectCharacter& c) {
    std::string state = "missing";
    if (c.source.empty()) state = "unknown";
    else if (const auto [size, time] = file_stamp(x4::utf8_path(c.source)); size) state = size == c.source_size && time == c.source_time ? "same" : "changed";
    return {{"id", c.place.id}, {"title", c.place.title}, {"macro", x4::character_macro(c.place.id)}, {"like", c.place.like},
            {"randomName", c.place.random_name}, {"bodyOnly", c.place.body_only}, {"replace", c.place.replace}, {"groups", c.place.groups},
            {"source", c.source}, {"state", state}, {"skeleton", c.skeleton}, {"bones", c.bones}, {"rigidBone", c.rigid_bone},
            {"fit", c.fit}, {"twoSided", c.two_sided}, {"maxTexture", c.max_texture}, {"triangles", c.triangles},
            {"levels", c.lod_triangles}, {"gameHead", c.game_head}, {"variant", !c.place.look.empty()}, {"look", look_json(c.place.look)}};
}

void read_place(x4::CharacterPlacement& p, const json& j) {
    p.title = j.value("title", p.title);
    p.like = j.value("like", p.like);
    p.random_name = j.value("randomName", p.random_name);
    p.body_only = j.value("bodyOnly", p.body_only);
    p.replace = j.value("replace", p.replace);
    p.groups = j.value("groups", p.groups);
    if (j.contains("look")) p.look = look_from(j["look"]);
}

x4::ProjectCharacter character_from(const json& j) {
    x4::ProjectCharacter c;
    c.place.id = j.value("id", std::string());
    read_place(c.place, j);
    c.source = j.value("source", std::string());
    c.skeleton = j.value("skeleton", std::string());
    c.bones = j.value("bones", c.bones);
    c.rigid_bone = j.value("rigidBone", std::string());
    c.fit = j.value("fit", true);
    c.two_sided = j.value("twoSided", false);
    c.game_head = c.place.body_only && j.value("gameHead", false);
    c.max_texture = std::clamp<std::uint32_t>(j.value("maxTexture", c.max_texture), 4, 8192);
    return c;
}

json list(const CharacterContext& ctx, int lang) {
    const auto names = names_of(*ctx.store, lang);
    auto name = [&](const std::string& id) {
        auto it = names.find(id);
        return it == names.end() ? std::string() : it->second;
    };
    const auto macros = ctx.store->document(kMacros);
    std::map<std::string, std::string> looks;  // the model of an imported character -> its id
    json mine = json::array();
    std::set<std::string> own;
    if (ctx.project)
        for (auto& c : x4::project_characters(ctx.project->folder)) {
            mine.push_back(mine_json(c));
            own.insert(x4::character_macro(c.place.id));
            looks[x4::normalize_path("extensions/" + ctx.project->dir + "/assets/characters/" + c.place.id + "/" + c.place.id)] = c.place.id;
        }
    // each macro with what it takes from the one it is based on; looked up here, since read_character_macro searches the
    // whole document for every name
    std::map<std::string, pugi::xml_node> by_name;
    for (auto m : macros->document_element().children("macro")) by_name.emplace(m.attribute("name").value(), m);
    json characters = json::array();
    for (auto m : macros->document_element().children("macro")) {
        const std::string id = m.attribute("name").value();
        if (id.empty() || own.contains(id)) continue;
        std::string cls, component, race, image, title;
        bool female = false, models = false, complete = false;
        std::string wears;
        auto at = m;
        for (int depth = 0; at && depth < 8; ++depth) {
            if (cls.empty()) cls = at.attribute("class").value();
            if (component.empty()) component = at.child("component").attribute("ref").value();
            const auto p = at.child("properties");
            if (auto i = p.child("identification")) {
                if (race.empty() && i.attribute("race")) race = i.attribute("race").value(), female = i.attribute("female").as_bool();
                if (image.empty()) image = i.attribute("image").value();
                if (title.empty() && !depth) title = i.attribute("name").value();
            }
            if (!models)
                for (auto x : p.child("models").children("model")) {
                    models = true;
                    const std::string_view slot = x.attribute("type").value();
                    complete |= slot == "torso";
                    if (auto it = looks.find(x4::normalize_path(x.attribute("ref").value())); it != looks.end() && !depth) wears = it->second;
                }
            const auto base = by_name.find(at.attribute("ref").value());
            at = base == by_name.end() ? pugi::xml_node() : base->second;
        }
        if (cls != "npc" && cls != "player") continue;  // station computers, Kha'ak: nobody to look at
        auto w = words(id);
        if (!w.empty() && w.front() == "character") w.erase(w.begin());
        if (!w.empty() && w.back() == "macro") w.pop_back();
        json j = {{"id", id}, {"words", w}, {"race", race}, {"raceName", name(race)}, {"female", female}, {"component", component}};
        if (title.starts_with("{"))
            if (auto text = ctx.store->readable(title, lang); !text.empty() && !text.starts_with("=")) j["name"] = text;
        if (cls == "player") j["player"] = true;
        if (!image.empty()) j["icon"] = image;
        if (models) j["models"] = true;
        if (complete) j["torso"] = true;
        if (!wears.empty()) j["wears"] = wears;
        characters.push_back(std::move(j));
    }
    json groups = json::array();
    for (auto g : ctx.store->document(kGroups)->document_element().children("character")) {
        const std::string id = g.attribute("name").value();
        // the game's own tests ("testcharacter", "benchmark") and single persons are no groups of people
        if (id.find('.') == id.npos || id.ends_with(".allraces")) continue;
        json members = json::array(), parts = json::array();
        for (auto s : g.children("select")) {
            if (auto m = s.attribute("macro")) members.push_back(m.value());
            if (auto c = s.attribute("character")) parts.push_back(c.value());
        }
        auto w = words(id);
        groups.push_back({{"id", id}, {"words", w}, {"owner", w.empty() ? "" : name(w.front())}, {"members", members}, {"groups", parts}});
    }
    return {{"characters", characters}, {"mine", mine}, {"groups", groups}};
}

std::vector<std::string> model_words(const std::string& ref) { return words(ref.substr(std::min(ref.size(), ref.find_last_of("/\\") + 1))); }

// what fits a character by the evidence of the game's own (x4::part_offers), given the look as it stands on the page
json offers(const CharacterContext& ctx, const std::string& id, const x4::CharacterLook& look, int lang) {
    const auto names = names_of(*ctx.store, lang);
    json out = json::array();
    for (auto& o : x4::part_offers(*ctx.store->document(kMacros, false), *ctx.store->document(kMacros), id, look)) {
        const auto path = x4::character_model_path(o.ref);
        if (!ctx.game->find(path) || (path.starts_with("extensions/") && !path.starts_with("extensions/ego_dlc_"))) continue;  // (another mod's: one's own would need it)
        static const char* const proof[] = {"together", "alike", "other"};
        const auto race = names.find(o.race);
        out.push_back({{"ref", o.ref}, {"slot", o.slot}, {"kind", o.kind}, {"proof", proof[static_cast<int>(o.proof)]}, {"words", model_words(o.ref)},
                       {"like", o.like}, {"race", race == names.end() ? o.race : race->second}, {"used", o.used}});
    }
    return out;
}

json details(const CharacterContext& ctx, const std::string& id) {
    const auto macros = ctx.store->document(kMacros);
    const auto m = x4::read_character_macro(*macros, id);
    if (!m) return nullptr;
    json slots = json::array();
    for (auto& s : m->models) {
        json models = json::array();
        for (auto& r : s.refs) {
            const auto path = r == "none" ? std::string() : x4::character_model_path(r);
            models.push_back({{"path", path}, {"words", model_words(r)}, {"exists", !path.empty() && ctx.game->find(path) != nullptr}});
        }
        slots.push_back({{"slot", s.slot}, {"models", models}});
    }
    return {{"id", m->name}, {"base", m->base}, {"slots", slots}, {"look", look_json(x4::character_look(*macros, id))}};
}

// a name in `folder` that is not taken yet
std::filesystem::path free_name(const std::filesystem::path& folder, const std::string& stem, const std::string& ending) {
    auto p = folder / x4::utf8_path(stem + ending);
    std::error_code ec;
    for (int n = 2; std::filesystem::exists(p, ec); ++n) p = folder / x4::utf8_path(std::format("{} {}{}", stem, n, ending));
    return p;
}

}  // namespace

std::shared_ptr<const Characters::Materials> Characters::materials(const std::shared_ptr<const x4::GameFs>& base) {
    std::lock_guard lock(mutex_);
    if (materials_of_ != base || !materials_) {
        materials_ = std::make_shared<const Materials>(Materials{x4::load_materials(*base), x4::egosoft_materials(*base)});
        materials_of_ = base;
    }
    return materials_;
}

std::shared_ptr<const x4::GltfFile> Characters::model(const std::string& path) {
    const auto disk = x4::utf8_path(path);
    const auto [size, time] = file_stamp(disk);
    if (!size) throw x4::MessageError({x4::L("The model file %1 is missing."), {path}});
    if (size > kMaxModel) throw x4::MessageError({x4::L("The model file is larger than 1 GB."), {}});
    const std::string key = std::format("{}|{}|{}", path, size, time);
    std::lock_guard lock(mutex_);
    if (model_key_ == key && model_) return model_;
    model_.reset();
    std::ifstream f(disk, std::ios::binary);
    std::vector<std::uint8_t> bytes(size);
    f.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size));
    if (!f) throw x4::Error("cannot read " + path);
    // .glb as before; .gltf with its files, .fbx and .obj through the scene layer (x4/scene.h)
    if (x4::scene_format(disk, bytes) == x4::SceneFormat::Glb) {
        model_ = std::make_shared<const x4::GltfFile>(x4::read_gltf(bytes));
    } else {
        auto g = x4::read_scene(disk);
        if (x4::scene_format(disk, bytes) == x4::SceneFormat::Obj)
            g.notes.push_back({x4::L("OBJ files have no skeleton: the whole model moves with one bone. For a moving NPC export FBX or glTF with its armature."), {}});
        model_ = std::make_shared<const x4::GltfFile>(std::move(g));
    }
    model_key_ = key;
    return model_;
}

std::shared_ptr<const x4::CharacterFace> Characters::face_of(const CharacterContext& ctx, const std::string& macro) {
    std::lock_guard lock(mutex_);
    if (face_of_ != ctx.base || face_like_ != macro || !face_) {
        face_ = std::make_shared<const x4::CharacterFace>(x4::character_face(*ctx.base, *ctx.store->document(kMacros, false), macro));
        face_of_ = ctx.base;
        face_like_ = macro;
    }
    return face_;
}

json Characters::handle(const CharacterContext& ctx, const std::string& method, const json& params) {
    const int lang = params.value("lang", x4::kEnglish);
    const auto id = params.value("id", std::string());
    if (method == "character.list") return list(ctx, lang);
    if (method == "character.get") return details(ctx, id);
    if (method == "character.offers") return offers(ctx, id, look_from(params.value("look", json::array())), lang);
    if (method == "character.part") {
        // one model for a look that is not written yet; the small pictures do for that
        const auto path = x4::character_model_path(params.value("ref", std::string()));
        if (!path.ends_with(".xac")) throw x4::Error("no model of a character");
        const auto full = x4::texture_reader(*ctx.game);
        std::string where;
        const auto g = x4::export_character(x4::load_actor(*ctx.game, *ctx.store->document(kMacros), path, "", where), materials(ctx.base)->all,
                                            [&](const std::string& t) {
                                                auto small = t;
                                                if (small.ends_with(".gz")) small.resize(small.size() - 3);
                                                if (auto px = full(small + "-small")) return px;
                                                return full(t);
                                            });
        const auto bytes = x4::write_glb(g);
        if (bytes.size() > kMaxPreview) throw x4::Error("the model is too large to show");
        return {{"glb", base64(bytes)}};
    }
    if (method == "character.export") {
        const auto slot = params.value("slot", std::string());
        std::string where;
        const auto actor = x4::load_actor(*ctx.game, *ctx.store->document(kMacros), id, slot, where);
        const auto own = ctx.project ? x4::load_materials(*ctx.game) : materials(ctx.base)->all;  // (with the mod's own materials)
        const auto g = x4::export_character(actor, own, x4::texture_reader(*ctx.game));
        const auto bytes = x4::write_glb(g);
        auto stem = where.substr(where.rfind('/') + 1);
        stem = stem.substr(0, stem.rfind('.'));
        const auto folder = x4::utf8_path(params.value("folder", std::string()));
        const auto file = free_name(folder, stem, ".glb");
        std::ofstream f(file, std::ios::binary);
        f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        f.close();
        if (!f) throw x4::Error("cannot write " + utf8(file));
        return {{"file", utf8(file)}, {"notes", messages_json(g.notes)}};
    }

    // the skeleton comes from the game without this mod, which may have replaced the very character it belongs to
    auto skeleton_of = [&](const x4::ProjectCharacter& c) {
        std::string where;
        return x4::load_actor(*ctx.base, *ctx.store->document(kMacros, false), c.skeleton.empty() ? c.place.like : c.skeleton, "", where);
    };
    auto import_model = [&](const x4::ProjectCharacter& c, const x4::GltfFile& g, const x4::XacActor& skeleton, const Materials& known, bool report) {
        x4::CharacterImportOptions o;
        o.id = c.place.id.empty() ? "preview" : c.place.id;
        o.bones = c.bones;
        o.rigid_bone = c.rigid_bone;
        o.fit = c.fit;
        o.report = report;
        o.drop_head = c.game_head;
        const auto face = face_of(ctx, c.place.like);
        o.shapes = face->shapes;
        if (face->head) o.head = &*face->head;
        o.game_material = [&](const std::string& n) { return known.egosoft.contains(n); };
        return x4::import_character(g, skeleton, o);
    };
    if (method == "character.preview") {
        // what an import would make, without writing: which bone is which, the pictures, the model in the game's pose. What
        // the user can do something about is an answer, not a failure
        const auto c = character_from(params.value("character", json::object()));
        json out = json::object();
        try {
            const auto skeleton = skeleton_of(c);
            json bones = json::array();
            std::set<std::uint32_t> used;
            for (auto& s : skeleton.skins)
                for (auto& w : s.table)
                    if (w.weight > 0) used.insert(w.bone);
            const auto roots = x4::xac_roots(skeleton);
            std::set<std::uint32_t> trees;
            for (auto b : used) trees.insert(roots[b]);
            for (std::uint32_t i = 0; i < skeleton.nodes.size(); ++i)
                if (trees.contains(roots[i])) bones.push_back(skeleton.nodes[i].name);
            out["gameBones"] = bones;
            const auto g = model(c.source);
            const auto known = materials(ctx.base);
            const auto r = import_model(c, *g, skeleton, *known, true);
            json matches = json::array();
            for (auto& b : r.bones) {
                static const char* const how[] = {"given", "same", "known", "parent", "root"};
                matches.push_back({{"source", b.source}, {"target", b.target}, {"how", how[static_cast<int>(b.how)]}, {"vertices", b.vertices}});
            }
            out["bones"] = matches;
            out["notes"] = messages_json(r.notes);
            out["fitted"] = r.fitted;
            out["scale"] = r.scale;
            out["triangles"] = r.triangles;
            out["levels"] = r.lod_triangles;
            out["headClose"] = r.head_close;
            if (!r.model_shapes.empty()) {
                json shapes = json::array();
                for (auto& s : r.shapes) {
                    json from = json::array();
                    for (auto& [n, amount] : s.from) from.push_back(r.model_shapes[n]);
                    shapes.push_back({{"name", s.game.name}, {"from", from}, {"same", s.same}});
                }
                out["shapes"] = {{"all", r.model_shapes.size()}, {"made", shapes}, {"unused", r.unused_shapes}};
            }
            out["vertices"] = r.vertices;
            json mats = json::array();
            for (auto& m : r.materials) {
                json j = {{"name", m.name.substr(m.name.find('.') + 1)}, {"fromGame", m.from_game}};
                if (m.source >= 0 && !m.from_game) {
                    auto& gm = g->materials[static_cast<std::size_t>(m.source)];
                    if (!gm.name.empty()) j["name"] = gm.name;
                    j["color"] = gm.base_color;
                    j["maps"] = {{"color", gm.base_image >= 0}, {"normal", gm.normal_image >= 0}, {"rough", gm.metal_rough_image >= 0},
                                 {"glow", gm.emissive_image >= 0 || gm.emissive[0] + gm.emissive[1] + gm.emissive[2] > 0.001f}};
                    j["twoSided"] = gm.double_sided;
                    if (gm.base_image >= 0) try {
                            const auto px = x4::decode_image(g->images[static_cast<std::size_t>(gm.base_image)].bytes);
                            j["size"] = {px.width, px.height};
                            j["picture"] = base64(x4::write_png(x4::shrink(px, 160)));
                        } catch (const x4::Error&) {
                            j["damaged"] = true;
                        }
                }
                if (m.from_game)
                    if (auto it = known->all.find(m.name); it != known->all.end())
                        if (const auto px = x4::texture_reader(*ctx.base)(it->second.diffuse)) j["picture"] = base64(x4::write_png(x4::shrink(*px, 160)));
                mats.push_back(std::move(j));
            }
            out["materials"] = mats;
            auto bytes = x4::write_glb(x4::preview_character(r, *g, known->all, x4::texture_reader(*ctx.base)));
            if (bytes.size() > kMaxPreview) bytes = x4::write_glb(x4::preview_character(r, *g, {}, {}, 256));
            if (bytes.size() <= kMaxPreview) out["glb"] = base64(bytes);
        } catch (const x4::MessageError& e) {
            out["error"] = message_json(e.message);
            if (e.message.text == x4::kNoWeights) out["needsBone"] = true;
        }
        return out;
    }

    // ---- what writes into the mod ----
    const auto& project = project_of(ctx);
    std::lock_guard one(write_mutex_);
    const auto docs = documents(ctx);
    if (method == "character.import" || method == "character.reimport") {
        x4::ProjectCharacter c;
        if (method == "character.import") {
            c = character_from(params.value("character", json::object()));
            if (!params.value("again", false) && x4::project_character(project.folder, c.place.id))
                throw x4::MessageError({x4::L("Your mod already has an NPC with the id %1."), {c.place.id}});
        } else {
            auto known = x4::project_character(project.folder, id);
            if (!known || known->source.empty()) throw x4::Error("no such character");
            c = std::move(*known);
        }
        auto tell = [&](const char* step, std::size_t done = 0, std::size_t all = 0) {
            if (ctx.progress) ctx.progress({{"step", step}, {"done", done}, {"all", all}});
        };
        tell("read");
        const auto stamp = file_stamp(x4::utf8_path(c.source));
        const auto g = model(c.source);
        const auto skeleton = skeleton_of(c);
        const auto known = materials(ctx.base);
        tell("fit");
        const auto r = import_model(c, *g, skeleton, *known, false);
        c.triangles = r.triangles;
        c.lod_triangles = r.lod_triangles;
        std::tie(c.source_size, c.source_time) = stamp;
        auto out = x4::place_character(docs, project.dir, c.place, lang, &r.actor);
        x4::add_character_files(out, docs, project.dir, r, *g, c, [&](std::size_t done, std::size_t all) { tell("pictures", done, all); });
        tell("write");
        x4::write_character(*ctx.base, project.folder, out, c);
        ctx.reload();
        auto notes = r.notes;
        notes.insert(notes.end(), out.notes.begin(), out.notes.end());
        const auto lost = std::count_if(r.bones.begin(), r.bones.end(), [](auto& b) { return b.how == x4::BoneMatch::How::Root; });
        return {{"id", c.place.id}, {"notes", messages_json(notes)}, {"lost", lost}};
    }
    if (method == "character.update") {  // where it appears and what it is called, without its model
        auto c = x4::project_character(project.folder, id);
        if (!c) throw x4::Error("no such character");
        read_place(c->place, params.value("changes", json::object()));
        auto out = x4::place_character(docs, project.dir, c->place, lang);
        x4::write_character(*ctx.base, project.folder, out, *c);
        ctx.reload();
        return {{"id", id}, {"notes", messages_json(out.notes)}};
    }
    if (method == "character.remove") {
        if (!x4::project_character(project.folder, id)) throw x4::Error("no such character");
        x4::delete_character(*ctx.base, project.folder, x4::remove_character(docs, project.dir, id, project.folder), id);
        ctx.reload();
        return true;
    }
    if (method == "character.duplicate") {  // a character of the game as one's own, with the parts the page shows
        x4::ProjectCharacter c;
        c.place.id = id;
        read_place(c.place, params);
        if (x4::project_character(project.folder, id)) throw x4::MessageError({x4::L("Your mod already has an NPC with the id %1."), {id}});
        if (c.place.look.empty()) c.place.look = x4::character_look(*ctx.store->document(kMacros), c.place.like);
        x4::write_character(*ctx.base, project.folder, x4::place_character(docs, project.dir, c.place, lang), c);
        ctx.reload();
        return {{"id", id}};
    }
    if (method == "character.setLook") {  // of a character of the game; without a look: as the game has it
        const auto look = look_from(params.value("look", json::array()));
        x4::write_project_files(*ctx.base, project.folder, x4::edit_character_look(docs, id, look.empty() ? nullptr : &look));
        ctx.reload();
        return true;
    }
    if (method == "character.setGroups") {  // of a character of the game
        const auto wanted = params.value("groups", std::set<std::string>());
        x4::EditedFiles files;
        auto doc = std::make_unique<pugi::xml_document>();
        doc->reset(*ctx.store->document(kGroups));
        std::set<std::string> found;
        for (auto g : doc->document_element().children("character")) {
            const std::string name = g.attribute("name").value();
            if (name.find('.') == name.npos || name.ends_with(".allraces")) continue;  // (not shown, so not taken away)
            const bool in = static_cast<bool>(g.find_child_by_attribute("select", "macro", id.c_str()));
            if (wanted.contains(name)) {
                found.insert(name);
                if (!in) g.append_child("select").append_attribute("macro") = id.c_str();
            } else {
                while (auto s = g.find_child_by_attribute("select", "macro", id.c_str())) g.remove_child(s);
            }
        }
        if (found != wanted) throw x4::Error("no such group");
        files[kGroups] = std::move(doc);
        x4::write_project_files(*ctx.base, project.folder, files);
        ctx.reload();
        return true;
    }
    throw x4::Error("unknown method " + method);
}

}  // namespace x4host
