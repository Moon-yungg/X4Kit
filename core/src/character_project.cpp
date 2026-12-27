// An imported character in a mod project (x4/character.h): where it appears, its files, and taking it out again.
// Everything is worked out on the merged documents; the patches come from write_project_files as for every other edit.
#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include <set>

#include <nlohmann/json.hpp>

#include "project_text.h"
#include "x4/catalog.h"
#include "x4/files.h"
#include "x4/character.h"
#include "x4/error.h"
#include "x4/extension.h"
#include "x4/gamefs.h"
#include "x4/image.h"

namespace x4 {
namespace {

using json = nlohmann::json;

constexpr const char* kMacros = "libraries/character_macros.xml";
constexpr const char* kComponents = "libraries/character_components.xml";
constexpr const char* kMaterials = "libraries/material_library.xml";
constexpr const char* kGroups = "libraries/charactergroups.xml";
// what a complete character brings no use for: made for the head of the character it replaces
constexpr const char* kHeadParts[] = {"facemods", "bonemods", "eyepositions"};

std::string lower(std::string_view v) {
    std::string s(v);
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

pugi::xml_node find_macro_node(const pugi::xml_node& root, std::string_view name) {
    for (auto m : root.children("macro"))
        if (lower(m.attribute("name").value()) == lower(name)) return m;
    return {};
}

bool simple_id(std::string_view s) {
    return !s.empty() && s.size() <= 60 && s[0] >= 'a' && s[0] <= 'z' &&
           std::all_of(s.begin(), s.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; });
}

void check_ids(const std::string& mod, const std::string& id) {
    if (!simple_id(id)) throw MessageError({L("The id may only have a-z, 0-9 and _, and starts with a letter: %1"), {id}});
    if (mod.empty() || mod.find_first_of("/\\:") != mod.npos) throw Error("the mod's id cannot be part of a path: " + mod);
}

std::string folder_of(const std::string& id) { return "assets/characters/" + id; }

// an extension's own files are addressed through a folder named by its id, which pack and install give it
// (docs/formats/extensions.md)
std::string model_ref(const std::string& mod, const std::string& id) { return "extensions/" + mod + "/" + folder_of(id) + "/" + id; }

// puts a child that `base` has into `now` at the same place among its neighbours
void restore_child(pugi::xml_node now, const pugi::xml_node& base, const char* name) {
    now.remove_child(name);
    const auto from = base.child(name);
    if (!from) return;
    for (auto before = from.previous_sibling(); before; before = before.previous_sibling()) {
        if (before.type() != pugi::node_element) continue;
        if (auto place = now.child(before.name())) {
            now.insert_copy_after(from, place);
            return;
        }
    }
    now.prepend_copy(from);
}

// the documents without anything an earlier placement of `id` put there; only those that had something are touched
void take_back(EditedFiles& files, const CharacterDocuments& documents, const std::string& mod, const std::string& id) {
    const std::string macro = character_macro(id), ref = lower(model_ref(mod, id));
    auto root = editable_document(files, documents, kMacros).document_element();
    const auto game = documents(kMacros, false);
    const auto base = game->document_element();
    if (!find_macro_node(base, macro))
        if (auto own = find_macro_node(root, macro)) root.remove_child(own);
    for (auto m : root.children("macro")) {
        auto properties = m.child("properties");
        bool ours = false;
        for (auto x : properties.child("models").children("model")) ours |= lower(x.attribute("ref").value()) == ref;
        if (!ours) continue;
        const auto was = find_macro_node(base, m.attribute("name").value());
        if (!was) continue;  // (a variant of the project's own: it chose that model itself)
        const auto original = was.child("properties");
        for (auto part : kHeadParts) restore_child(properties, original, part);
        restore_child(properties, original, "models");
    }
    auto groups = editable_document(files, documents, kGroups).document_element();
    for (auto g : groups.children("character"))
        for (auto s = g.child("select"); s;) {
            auto next = s.next_sibling("select");
            if (macro == s.attribute("macro").value()) g.remove_child(s);
            s = next;
        }
}

// a name's text out of the project's files `languages`: the character no longer has it
void take_back_name(EditedFiles& files, const CharacterDocuments& documents, const std::string& reference, const std::vector<std::string>& languages) {
    const auto name = parse_text_ref(reference);
    if (!name) return;
    const std::string page_id = std::to_string(name->page), text_id = std::to_string(name->id);
    for (auto& path : languages) {
        // a page of the game, or a text that was there without the mod, is not the character's
        const auto game = document_or_empty(documents, path, false), now = document_or_empty(documents, path, true);
        if (game->document_element().find_child_by_attribute("page", "id", page_id.c_str())) continue;
        // (a language the text is not in stays as it is)
        if (!now->document_element().find_child_by_attribute("page", "id", page_id.c_str()).find_child_by_attribute("t", "id", text_id.c_str())) continue;
        auto root = editable_document(files, documents, path).document_element();
        auto page = root.find_child_by_attribute("page", "id", page_id.c_str());
        page.remove_child(page.find_child_by_attribute("t", "id", text_id.c_str()));
        if (page && !page.child("t")) root.remove_child(page);
    }
}

void take_back_materials(EditedFiles& files, const CharacterDocuments& documents, const std::string& id) {
    if (documents(kMaterials, false)->document_element().find_child_by_attribute("collection", "name", id.c_str())) return;
    auto root = editable_document(files, documents, kMaterials).document_element();
    while (auto c = root.find_child_by_attribute("collection", "name", id.c_str())) root.remove_child(c);
}

std::filesystem::path notes_folder(const std::filesystem::path& project) { return project / ".x4kit" / "characters"; }

json look_json(const CharacterLook& look) {
    json out = json::array();
    for (auto& s : look) {
        json parts = json::array();
        for (auto& p : s.parts) parts.push_back({{"ref", p.ref}, {"weight", p.weight}});
        out.push_back({{"slot", s.slot}, {"parts", parts}});
    }
    return out;
}

json to_json(const ProjectCharacter& c) {
    return {{"id", c.place.id}, {"title", c.place.title}, {"like", c.place.like}, {"randomName", c.place.random_name},
            {"bodyOnly", c.place.body_only}, {"replace", c.place.replace}, {"groups", c.place.groups}, {"source", c.source},
            {"sourceSize", c.source_size}, {"sourceTime", c.source_time}, {"skeleton", c.skeleton}, {"bones", c.bones},
            {"rigidBone", c.rigid_bone}, {"fit", c.fit}, {"twoSided", c.two_sided}, {"maxTexture", c.max_texture},
            {"triangles", c.triangles}, {"levels", c.lod_triangles}, {"gameHead", c.game_head}, {"look", look_json(c.place.look)}};
}

ProjectCharacter from_json(const json& j) {
    ProjectCharacter c;
    c.place.id = j.at("id").get<std::string>();
    c.place.title = j.value("title", c.place.id);
    c.place.like = j.value("like", std::string());
    c.place.random_name = j.value("randomName", true);
    c.place.body_only = j.value("bodyOnly", false);
    c.place.replace = j.value("replace", c.place.replace);
    c.place.groups = j.value("groups", c.place.groups);
    c.source = j.value("source", std::string());
    c.source_size = j.value("sourceSize", c.source_size);
    c.source_time = j.value("sourceTime", c.source_time);
    c.skeleton = j.value("skeleton", std::string());
    c.bones = j.value("bones", c.bones);
    c.rigid_bone = j.value("rigidBone", std::string());
    c.fit = j.value("fit", true);
    c.two_sided = j.value("twoSided", false);
    c.max_texture = j.value("maxTexture", c.max_texture);
    c.triangles = j.value("triangles", c.triangles);
    c.lod_triangles = j.value("levels", c.lod_triangles);
    c.game_head = j.value("gameHead", false);
    for (auto& s : j.value("look", json::array())) {
        CharacterSlot slot{s.at("slot").get<std::string>(), {}};
        for (auto& p : s.at("parts")) slot.parts.push_back({p.at("ref").get<std::string>(), p.value("weight", 0.0)});
        c.place.look.push_back(std::move(slot));
    }
    return c;
}

std::string file_name(const std::filesystem::path& p) {
    const auto s = p.filename().u8string();
    return {s.begin(), s.end()};
}

std::vector<std::string> text_files(const std::filesystem::path& project) {
    std::vector<std::string> out;
    std::error_code ec;
    for (auto& e : std::filesystem::directory_iterator(project / "t", ec))
        if (const auto name = file_name(e.path()); name.ends_with(".xml")) out.push_back("t/" + name);
    return out;
}

// the files an import of `id` makes, as they stand in the project
std::vector<std::filesystem::path> own_files(const std::filesystem::path& project, const std::string& id) {
    std::vector<std::filesystem::path> out;
    std::error_code ec;
    const auto folder = in_folder(project, utf8_path(folder_of(id)));
    if (std::filesystem::is_regular_file(folder / utf8_path(id + ".xac"), ec)) out.push_back(folder / utf8_path(id + ".xac"));
    for (auto& e : std::filesystem::directory_iterator(folder / "textures", ec)) {
        const auto name = file_name(e.path());
        if (e.is_regular_file() && name.starts_with(id + "_") && name.ends_with(".gz")) out.push_back(e.path());
    }
    return out;
}

}  // namespace

std::string character_macro(std::string_view id) { return "character_" + std::string(id) + "_macro"; }

std::vector<ProjectCharacter> project_characters(const std::filesystem::path& project) {
    std::vector<ProjectCharacter> out;
    std::error_code ec;
    for (auto& e : std::filesystem::directory_iterator(notes_folder(project), ec)) {
        if (e.path().extension() != ".json") continue;
        try {
            std::ifstream f(e.path(), std::ios::binary);
            auto c = from_json(json::parse(f));
            if (simple_id(c.place.id) && file_name(e.path()) == c.place.id + ".json") out.push_back(std::move(c));
        } catch (const json::exception&) {  // (a broken note: the character is found below)
        }
    }
    // without notes: made by an earlier X4Kit, or the dot folder was left out of a copy
    for (auto& e : std::filesystem::directory_iterator(project / "assets" / "characters", ec)) {
        const auto id = file_name(e.path());
        if (!simple_id(id) || !std::filesystem::exists(e.path() / utf8_path(id + ".xac"), ec)) continue;
        if (std::any_of(out.begin(), out.end(), [&](auto& c) { return c.place.id == id; })) continue;
        ProjectCharacter c;
        c.place.id = c.place.title = id;
        out.push_back(std::move(c));
    }
    std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.place.id < b.place.id; });
    return out;
}

std::optional<ProjectCharacter> project_character(const std::filesystem::path& project, std::string_view id) {
    for (auto& c : project_characters(project))
        if (c.place.id == id) return c;
    return std::nullopt;
}

CharacterFiles place_character(const CharacterDocuments& documents, const std::string& mod, const CharacterPlacement& place,
                               int lang, const XacActor* actor, const std::filesystem::path& project) {
    check_ids(mod, place.id);
    CharacterFiles out;
    const std::string macro = character_macro(place.id), ref = model_ref(mod, place.id);
    const auto mine = documents(kMacros, true), game = documents(kMacros, false);
    const auto with = mine->document_element(), without = game->document_element();
    if (find_macro_node(without, macro)) throw MessageError({L("The game or another mod already has an NPC %1: choose another id."), {place.id}});
    std::string name;  // of an earlier placement: its text is written anew, not another one
    if (auto own = find_macro_node(with, macro)) name = own.child("properties").child("identification").attribute("name").value();
    take_back(out.documents, documents, mod, place.id);
    auto root = out.documents[kMacros]->document_element();
    const auto like = read_character_macro(*out.documents[kMacros], place.like);
    if (!like) throw MessageError({L("There is no NPC %1."), {place.like}});
    if (like->component.empty()) throw MessageError({L("%1 has no animations to take over: choose another NPC."), {place.like}});

    if (actor) {
        std::set<std::string> nodes;
        for (auto& n : actor->nodes) nodes.insert(lower(n.name));
        std::string lacks;
        const auto components = documents(kComponents, true);
        for (auto c : components->document_element().children("component")) {
            if (lower(c.attribute("name").value()) != lower(like->component)) continue;
            auto need = [&](const pugi::xml_attribute& n) {
                if (n && !nodes.contains(lower(n.value()))) lacks += (lacks.empty() ? "" : ", ") + std::string(n.value());
            };
            need(c.child("properties").child("boneroot").attribute("name"));
            for (auto b : c.child("properties").child("skeleton").children()) need(b.attribute("name"));
        }
        if (!lacks.empty()) out.notes.push_back({L("The animations look for bones this skeleton lacks: %1"), {lacks}});
    }

    auto complete_models = [&](pugi::xml_node models) {
        // one model for the whole character goes into "head": so do the game's own (character_story_twin1_macro,
        // character_argon_female_pilot_01_macro with ch_ar_f_complete_swat, the Timelines robot)
        auto m = models.append_child("model");
        m.append_attribute("type") = "head";
        m.append_attribute("ref") = ref.c_str();
    };
    auto torso_of = [](pugi::xml_node models) {
        pugi::xml_node torso;
        for (auto x : models.children("model"))
            if (std::string_view(x.attribute("type").value()) == "torso") torso = x;
        return torso;
    };
    auto swap_torso = [&](pugi::xml_node models, const std::string& whose) {
        const auto torso = torso_of(models);
        if (!torso) throw MessageError({L("%1 has no torso of its own to replace: choose another NPC."), {whose}});
        auto fresh = models.insert_child_before("model", torso);
        fresh.append_attribute("type") = "torso";
        fresh.append_attribute("ref") = ref.c_str();
        models.remove_child(torso);
    };

    pugi::xml_document made;
    pugi::xml_node m;
    const auto source = find_macro_node(root, like->name);
    if (!place.look.empty()) {
        if (!place.replace.empty()) throw Error("a variant replaces nobody: exchange that character's parts instead");
        // as the game's own variants are written (character_argon_male_cau_pilot_01_macro): based on the other, with its
        // own list of models. In the document itself, where the other is found
        m = root.append_child("macro");
        m.append_attribute("name") = macro.c_str();
        m.append_attribute("class") = "npc";
        m.append_attribute("ref") = source.attribute("name").value();
        m.append_child("component").append_attribute("ref") = like->component.c_str();
        auto p = m.append_child("properties");
        if (auto id = source.child("properties").child("identification")) p.append_copy(id);
        else p.append_child("identification").append_attribute("name") = "@random";
        set_character_look(m, place.look);
        m = made.append_copy(m);
        root.remove_child(find_macro_node(root, macro));
    } else if (place.body_only) {
        m = made.append_copy(source);
        m.attribute("name") = macro.c_str();
        swap_torso(m.child("properties").child("models"), like->name);
    } else {
        m = made.append_child("macro");
        m.append_attribute("name") = macro.c_str();
        m.append_attribute("class") = "npc";
        m.append_child("component").append_attribute("ref") = like->component.c_str();
        auto p = m.append_child("properties");
        if (auto id = source.child("properties").child("identification")) p.append_copy(id);
        else p.append_child("identification").append_attribute("name") = "@random";
        complete_models(p.append_child("models"));
    }
    auto identification = m.child("properties").child("identification");
    for (auto [key, value] : {std::pair("race", like->race), std::pair("female", std::string(like->female ? "true" : "false"))})
        if (!identification.attribute(key)) identification.append_attribute(key) = value.c_str();
    if (!identification.attribute("name")) identification.prepend_attribute("name");
    identification.attribute("name") = "@random";
    if (!place.random_name)
        identification.attribute("name") =
            write_project_text(out.documents, documents, mod, name, escape_text(place.title.empty() ? place.id : place.title), lang).c_str();

    if (place.random_name) take_back_name(out.documents, documents, name, project.empty() ? std::vector<std::string>{TextDb::path_for(lang), TextDb::path_for(kEnglish)} : text_files(project));

    std::string other_animations;
    for (auto& wanted : place.replace) {
        auto node = find_macro_node(root, wanted);
        if (!node) throw MessageError({L("There is no NPC %1."), {wanted}});
        if (!find_macro_node(without, wanted)) throw MessageError({L("%1 is your mod's own: it cannot be replaced."), {wanted}});
        if (read_character_macro(*out.documents[kMacros], wanted)->component != like->component)
            other_animations += (other_animations.empty() ? "" : ", ") + wanted;
        auto properties = node.child("properties");
        if (!properties) properties = node.append_child("properties");
        if (place.body_only) {
            swap_torso(properties.child("models"), wanted);
            continue;
        }
        for (auto part : kHeadParts) properties.remove_child(part);
        auto models = properties.child("models");
        if (!models) models = properties.append_child("models");
        while (auto c = models.first_child()) models.remove_child(c);
        complete_models(models);
    }
    if (!other_animations.empty())
        out.notes.push_back({L("These NPCs move with other animations than the one your model was made for: %1"), {other_animations}});
    // (before the project's variants of it, as the game's files have a base before what is based on it)
    const auto variant = root.find_child([&](pugi::xml_node x) { return lower(x.attribute("ref").value()) == macro; });
    if (variant) root.insert_copy_before(m, variant);
    else root.append_copy(m);

    auto groups = out.documents[kGroups]->document_element();
    for (auto& wanted : place.groups) {
        auto g = groups.find_child_by_attribute("character", "name", wanted.c_str());
        if (!g) throw MessageError({L("There is no group %1."), {wanted}});
        g.append_child("select").append_attribute("macro") = macro.c_str();
    }
    return out;
}

EditedFiles remove_character(const CharacterDocuments& documents, const std::string& mod, const std::string& id,
                             const std::filesystem::path& project) {
    check_ids(mod, id);
    EditedFiles files;
    const auto macros = documents(kMacros, true);
    const auto own = find_macro_node(macros->document_element(), character_macro(id));
    if (!project.empty()) {
        // (the game's own that wear it get their looks back)
        const auto game = documents(kMacros, false);
        const std::string macro = character_macro(id), ref = lower(model_ref(mod, id));
        std::string users;
        for (auto m : macros->document_element().children("macro")) {
            const std::string user = m.attribute("name").value();
            if (lower(user) == macro || find_macro_node(game->document_element(), user)) continue;
            bool uses = lower(m.attribute("ref").value()) == macro;
            for (auto& x : m.select_nodes("properties/models//@ref")) uses |= lower(x.attribute().value()) == ref;
            if (uses) users += (users.empty() ? "" : ", ") + user;
        }
        if (!users.empty()) throw MessageError({L("The model is still in use: %1. Remove those first."), {users}});
        take_back_name(files, documents, own.child("properties").child("identification").attribute("name").value(), text_files(project));
    }
    take_back(files, documents, mod, id);
    take_back_materials(files, documents, id);
    return files;
}

void add_character_files(CharacterFiles& out, const CharacterDocuments& documents, const std::string& mod,
                         const CharacterImport& import, const GltfFile& model, const ProjectCharacter& character,
                         const std::function<void(std::size_t, std::size_t)>& progress) {
    const std::string& id = character.place.id;
    check_ids(mod, id);
    const bool sides = character.two_sided;
    if (documents(kMaterials, false)->document_element().find_child_by_attribute("collection", "name", id.c_str()))
        throw MessageError({L("The game already has materials called %1: choose another id."), {id}});
    take_back_materials(out.documents, documents, id);

    std::size_t done = 0, all = 0;
    for (auto& im : import.materials) all += im.from_game ? 0 : 5;
    auto step = [&] {
        if (progress) progress(std::min(++done, all), all);
    };
    std::map<int, std::optional<Image>> decoded;
    auto image = [&](int index) -> const Image* {
        if (index < 0) return nullptr;
        auto [it, fresh] = decoded.try_emplace(index);
        if (fresh) {
            const auto& f = model.images[static_cast<std::size_t>(index)];
            try {
                if (!f.bytes.empty()) it->second = decode_image(f.bytes);
            } catch (const Error&) {
                out.notes.push_back({L("The picture %1 cannot be read and is left out."), {f.name}});
            }
        }
        return it->second ? &*it->second : nullptr;
    };
    auto add_texture = [&](const std::string& name, const Image& img, TextureKind kind) {
        const std::string path = folder_of(id) + "/textures/" + id + "_" + name;
        if (std::none_of(out.files.begin(), out.files.end(), [&](auto& t) { return t.first == path + ".gz"; }))
        {
            out.files.push_back({path + ".gz", gzip(write_dds(img, kind, character.max_texture))});
            // beside each larger picture the game keeps a twin of 256 pixels
            if (std::min(std::max(img.width, img.height), character.max_texture) > 256) out.files.push_back({path + "-small.gz", gzip(write_dds(img, kind, 256))});
        }
        std::string value = "extensions/" + mod + "/" + path;  // materials write paths with backslashes
        std::replace(value.begin(), value.end(), '/', '\\');
        return value;
    };
    auto solid = [](std::array<std::uint8_t, 4> c) {
        Image img{4, 4, {}};
        for (int i = 0; i < 16; ++i) img.rgba.insert(img.rgba.end(), c.begin(), c.end());
        return img;
    };
    auto srgb = [](float linear) {  // factors are linear light, pictures are not
        const float v = std::clamp(linear, 0.0f, 1.0f);
        return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1 / 2.4f) - 0.055f;
    };
    auto tinted = [&](const Image* img, std::array<float, 4> factor) {
        const std::array<float, 4> f{srgb(factor[0]), srgb(factor[1]), srgb(factor[2]), std::clamp(factor[3], 0.0f, 1.0f)};
        Image r = img ? *img : solid({255, 255, 255, 255});
        if (f != std::array<float, 4>{1, 1, 1, 1})
            for (std::size_t i = 0; i < r.rgba.size(); ++i) r.rgba[i] = static_cast<std::uint8_t>(std::lround(r.rgba[i] * f[i % 4]));
        return r;
    };
    pugi::xml_node collection;
    std::string front_only, see_through;
    auto name_in = [](std::string& list, const std::string& name) { list += (list.empty() ? "" : ", ") + name; };
    for (auto& im : import.materials) {
        if (im.from_game) continue;
        // before the game's own, as the mods do whose characters are known to work
        if (!collection) {
            collection = editable_document(out.documents, documents, kMaterials).document_element().prepend_child("collection");
            collection.append_attribute("name") = id.c_str();
        }
        const GltfMaterial m = im.source >= 0 ? model.materials[static_cast<std::size_t>(im.source)] : GltfMaterial{"", {1, 1, 1, 1}, 0, 0.5f};
        const std::string name = im.name.substr(im.name.find('.') + 1);
        const Image diffuse = tinted(image(m.base_image), m.base_color);
        bool holes = false;
        if (m.alpha)
            for (std::size_t i = 3; i < diffuse.rgba.size() && !holes; i += 4) holes = diffuse.rgba[i] < 250;
        if (holes) name_in(see_through, name);
        if (m.double_sided && !sides) name_in(front_only, name);
        auto e = collection.append_child("material");
        e.append_attribute("name") = name.c_str();
        e.append_attribute("shader") = "P1_character.fx";
        e.append_attribute("blendmode") = holes ? "ALPHA8_SINGLE" : m.double_sided && sides ? "TWOSIDED" : "NONE";
        e.append_attribute("preview") = "none";
        auto props = e.append_child("properties");
        auto prop = [&](const char* type, const char* key, const std::string& value) {
            auto p = props.append_child("property");
            p.append_attribute("type") = type;
            p.append_attribute("name") = key;
            p.append_attribute("value") = value.c_str();
        };
        prop("BitMap", "diffuse_map", add_texture(name + "_diff", diffuse, holes ? TextureKind::ColorAlpha : TextureKind::Color));
        step();
        // every character material of the game has a normal map; without one a flat one stands in
        const Image* normal = image(m.normal_image);
        prop("BitMap", "normal_map", normal ? add_texture(name + "_normal", *normal, TextureKind::Normal)
                                            : add_texture("flat_normal", solid({128, 128, 255, 255}), TextureKind::Normal));
        step();
        float smoothness = 1 - m.roughness, metalness = m.metallic;
        if (const Image* mr = image(m.metal_rough_image)) {
            Image smooth = *mr, metal = *mr;
            bool any_metal = false;
            for (std::size_t i = 0; i < mr->rgba.size(); i += 4) {
                smooth.rgba[i] = static_cast<std::uint8_t>(255 - std::lround(mr->rgba[i + 1] * m.roughness));
                metal.rgba[i] = static_cast<std::uint8_t>(std::lround(mr->rgba[i + 2] * m.metallic));
                any_metal |= metal.rgba[i] > 3;
            }
            prop("BitMap", "smooth_map", add_texture(name + "_smooth", smooth, TextureKind::Gray));
            step();
            smoothness = 1;
            metalness = 0;
            if (any_metal) prop("BitMap", "metal_map", add_texture(name + "_metal", metal, TextureKind::Gray)), metalness = 1;
            step();
        } else {
            step(), step();
        }
        const bool glows = m.emissive[0] + m.emissive[1] + m.emissive[2] > 0.001f;
        if (glows)
            prop("BitMap", "color_glow_map", add_texture(name + "_glow", tinted(image(m.emissive_image), {m.emissive[0], m.emissive[1], m.emissive[2], 1}), TextureKind::Color));
        step();
        prop("Float", "diffuseStr", "1.0");
        prop("Float", "normalStr", std::format("{:.2f}", std::clamp(m.normal_scale, 0.0f, 10.0f)));
        prop("Float", "specularStr", "1.0");
        prop("Float", "Smoothness", std::format("{:.2f}", smoothness));
        prop("Float", "Metallness", std::format("{:.2f}", metalness));
        prop("Float", "environmentStr", "1.0");
        if (glows) prop("Float", "color_glowStr", "1.0");
    }
    if (!front_only.empty())
        out.notes.push_back({L("Shown from the front only: %1. Blender marks every material as two-sided unless Backface Culling is on."), {front_only}});
    if (!see_through.empty())
        out.notes.push_back({L("See-through, drawn like the game's glass, which is not tried in the game yet: %1"), {see_through}});
    out.files.push_back({folder_of(id) + "/" + id + ".xac", write_xac(import.actor)});
}

std::vector<std::string> write_character(const GameFs& base, const std::filesystem::path& project, const CharacterFiles& out,
                                         const ProjectCharacter& character) {
    // the model stands ready before the first patch names it, and all of it takes effect together
    FileSet set;
    if (!out.files.empty())
        for (auto& old : own_files(project, character.place.id)) {
            const auto rel = old.lexically_relative(project).generic_u8string();
            if (std::none_of(out.files.begin(), out.files.end(), [&](auto& f) { return f.first == std::string(rel.begin(), rel.end()); })) set.remove(old);
        }
    for (auto& [path, bytes] : out.files) set.write(in_folder(project, safe_relative(path)), bytes);
    set.write(notes_folder(project) / utf8_path(character.place.id + ".json"), to_json(character).dump(2) + "\n");
    std::vector<std::string> written;
    for (auto& w : write_project_files(base, project, out.documents, &set))
        if (w.ops) written.push_back(w.path);
    for (auto& [path, bytes] : out.files) written.push_back(path);
    return written;
}

void delete_character(const GameFs& base, const std::filesystem::path& project, const EditedFiles& documents, const std::string& id) {
    if (!simple_id(id)) throw Error("bad id");
    write_project_files(base, project, documents);
    std::error_code ec;
    for (auto& f : own_files(project, id)) std::filesystem::remove(f, ec);
    std::filesystem::remove(notes_folder(project) / utf8_path(id + ".json"), ec);
    // folders that are empty now (remove leaves any other alone)
    for (auto p : {folder_of(id) + "/textures", folder_of(id), std::string("assets/characters"), std::string("assets"),
                   std::string(".x4kit/characters"), std::string(".x4kit"), std::string("libraries"), std::string("t")})
        std::filesystem::remove(in_folder(project, utf8_path(p)), ec);
}

}  // namespace x4
