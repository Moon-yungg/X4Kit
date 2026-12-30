// Menus of the mod's own (docs/formats/ui.md, "Own menus"): the note in .x4kit/menus/<id>.json is what the editor edits;
// ui/x4kit_menus.lua, md/x4kit_menus.xml and the line in ui.xml are made from all of them anew at every save
#include <algorithm>
#include <iterator>
#include <cmath>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <sstream>

#include <nlohmann/json.hpp>

#include "ui_files.h"
#include "ui_menu_lua.h"
#include "x4/catalog.h"
#include "x4/entity.h"
#include "x4/extension.h"
#include "x4/icons.h"
#include "x4/md5.h"
#include "x4/schema.h"
#include "x4/ui.h"

namespace x4 {
namespace {

using json = nlohmann::json;

constexpr std::size_t kMaxNote = 1'000'000, kMaxRows = 200, kMaxEffects = 20, kMaxText = 5000;
constexpr const char* kLuaFile = "ui/x4kit_menus.lua";
constexpr const char* kScriptFile = "md/x4kit_menus.xml";

const std::set<std::string_view> kRowTypes = {"heading", "text", "picture", "space", "value", "button"};
const std::set<std::string_view> kValues = {"money", "name", "sector", "relation"};
const std::set<std::string_view> kActions = {"effects", "game", "menu", "close"};
const std::set<std::string_view> kEffects = {"credits", "item", "relation", "message"};

std::filesystem::path notes_folder(const std::filesystem::path& project) { return project / ".x4kit" / "menus"; }

// every text of a menu with its place in it, to be given one among the mod's texts
template <class Menu, class F>
void each_text(Menu& m, F&& f) {
    f(std::string(), m.title);
    for (auto& r : m.rows) {
        f(r.id, r.text);
        for (std::size_t i = 0; i < r.effects.size(); ++i) f(r.id + "/" + std::to_string(i), r.effects[i].text);
    }
}

// What a button's cue and its "once" are named by: <menu>_<row>, as saved games know them. Where that is said twice (menu a, row
// b_c; menu a_b, row c) the later one gets a number
std::map<std::pair<std::string, std::string>, std::string> button_names(const std::vector<UiMenu>& menus) {
    std::map<std::pair<std::string, std::string>, std::string> out;
    std::set<std::string> plain, taken;
    for (auto& m : menus)
        for (auto& r : m.rows) plain.insert(m.id + "_" + r.id);
    for (auto& m : menus)
        for (auto& r : m.rows) {
            if (r.type != "button" || r.action != "effects") continue;
            std::string name = m.id + "_" + r.id;
            for (int n = 2; taken.contains(name) || (n > 2 && plain.contains(name)); ++n) name = m.id + "_" + r.id + "_" + std::to_string(n);
            taken.insert(name);
            out[{m.id, r.id}] = name;
        }
    return out;
}
std::string once_key(std::string_view mod, const std::string& button) { return "$x4kit_" + name_part(mod) + "_" + button; }

const UiGamePage* game_page(std::string_view id) {
    for (auto& p : ui_game_pages())
        if (id == p.id) return &p;
    return nullptr;
}

}  // namespace

const std::vector<UiGamePage>& ui_game_pages() {
    static const std::vector<UiGamePage> pages = {
        {"map", L("Map"), "MapMenu", "{ 0, 0, true }"},
        {"empire", L("Empire"), "PlayerInfoMenu", "{ 0, 0, \"empire\" }"},
        {"inventory", L("Inventory"), "PlayerInfoMenu", "{ 0, 0, \"inventory\" }"},
        {"messages", L("Messages"), "PlayerInfoMenu", "{ 0, 0, \"messages\" }"},
        {"logbook", L("Logbook"), "PlayerInfoMenu", "{ 0, 0, \"logbook\" }"},
        {"transactions", L("Transactions"), "PlayerInfoMenu", "{ 0, 0, \"transactionlog\" }"},
        {"accounts", L("Accounts"), "PlayerInfoMenu", "{ 0, 0, \"accounts\" }"},
        {"encyclopedia", L("Encyclopedia"), "EncyclopediaMenu", "{ 0, 0 }"},
        {"help", L("Help"), "HelpMenu", "{ 0, 0 }"},
        {"options", L("Options"), "OptionsMenu", "\"toplevel\""},
    };
    return pages;
}

// --- the note ------------------------------------------------------------------------------------------------------------

UiMenu read_ui_menu(std::string_view text) {
    if (text.size() > kMaxNote) throw Error("a menu's file is too large");
    try {
        const auto j = json::parse(text);
        UiMenu m;
        auto str = [](const json& o, const char* key) {
            auto s = o.value(key, std::string());
            if (s.size() > kMaxText) throw Error(std::string("a menu's ") + key + " is too long");
            return s;
        };
        auto num = [](const json& o, const char* key, double fallback, double low, double high) {
            const double v = o.value(key, fallback);
            if (!(v >= low && v <= high)) throw Error(std::string("a menu's ") + key + " is out of range");
            return v;
        };
        m.id = str(j, "id");
        if (!simple_id(m.id)) throw MessageError({L("The id may only have a-z, 0-9 and _, and starts with a letter: %1"), {m.id}});
        m.title = str(j, "title");
        m.picture = str(j, "picture");
        m.width = static_cast<int>(num(j, "width", 600, 200, 1900));
        m.bar = j.value("bar", true);
        const auto rows = j.value("rows", json::array());
        if (!rows.is_array() || rows.size() > kMaxRows) throw MessageError({L("There is room for %1 at most: take one out first."), {"200"}});
        std::set<std::string> ids;
        for (auto& o : rows) {
            UiMenuRow r;
            r.id = str(o, "id");
            r.type = str(o, "type");
            if (!simple_id(r.id) || !ids.insert(r.id).second) throw Error("a menu's row needs an id of its own: " + r.id);
            if (!kRowTypes.contains(r.type)) throw Error("no such menu row: " + r.type);
            r.text = str(o, "text");
            r.colour = str(o, "colour");
            r.picture = str(o, "picture");
            r.size = static_cast<int>(num(o, "size", 64, 1, 1000));
            r.value = str(o, "value");
            r.faction = str(o, "faction");
            r.action = str(o, "action");
            r.target = str(o, "target");
            r.cost = std::floor(num(o, "cost", 0, 0, 1e12));
            r.once = o.value("once", false);
            for (auto& [name, s] : {std::pair{"colour", &r.colour}, {"picture", &r.picture}, {"faction", &r.faction}, {"target", &r.target}})
                if (!s->empty() && !word(*s, true)) throw Error(std::string("a menu's ") + name + " is no name: " + *s);
            if (!r.value.empty() && !kValues.contains(r.value)) throw Error("no such value: " + r.value);
            if (!r.action.empty() && !kActions.contains(r.action)) throw Error("no such action: " + r.action);
            const auto effects = o.value("effects", json::array());
            if (!effects.is_array() || effects.size() > kMaxEffects) throw MessageError({L("There is room for %1 at most: take one out first."), {"20"}});
            for (auto& e : effects) {
                UiEffect x;
                x.type = str(e, "type");
                if (!kEffects.contains(x.type)) throw Error("no such effect: " + x.type);
                x.target = str(e, "target");
                if (!x.target.empty() && !word(x.target, true)) throw Error("an effect's target is no name: " + x.target);
                x.amount = num(e, "amount", 0, -1e12, 1e12);
                x.text = str(e, "text");
                r.effects.push_back(std::move(x));
            }
            m.rows.push_back(std::move(r));
        }
        if (!m.picture.empty() && !word(m.picture, true)) throw Error("a menu's picture is no name: " + m.picture);
        return m;
    } catch (const json::exception& e) {
        throw Error(std::string("a menu's file does not read: ") + e.what());
    }
}

std::string write_ui_menu(const UiMenu& m) {
    json rows = json::array();
    for (auto& r : m.rows) {
        json o = {{"id", r.id}, {"type", r.type}};
        auto put = [&](const char* key, const std::string& v) {
            if (!v.empty()) o[key] = v;
        };
        put("text", r.text);
        put("colour", r.colour);
        put("picture", r.picture);
        put("value", r.value);
        put("faction", r.faction);
        put("action", r.action);
        put("target", r.target);
        if (r.type == "picture" || r.type == "space") o["size"] = r.size;
        if (r.cost > 0) o["cost"] = r.cost;
        if (r.once) o["once"] = true;
        for (auto& e : r.effects) {
            json x = {{"type", e.type}};
            if (!e.target.empty()) x["target"] = e.target;
            if (e.type != "message") x["amount"] = e.amount;
            if (!e.text.empty()) x["text"] = e.text;
            o["effects"].push_back(std::move(x));
        }
        rows.push_back(std::move(o));
    }
    // (what is not UTF-8 becomes a replacement character, never an exception)
    return json{{"id", m.id}, {"title", m.title}, {"picture", m.picture}, {"width", m.width}, {"bar", m.bar}, {"rows", rows}}
               .dump(2, ' ', false, json::error_handler_t::replace) + "\n";
}

std::vector<UiMenu> project_menus(const std::filesystem::path& project) {
    std::vector<UiMenu> out;
    std::error_code ec;
    for (auto& e : std::filesystem::directory_iterator(notes_folder(project), ec)) {
        if (e.path().extension() != ".json" || std::filesystem::file_size(e.path(), ec) > kMaxNote) continue;
        try {
            auto m = read_ui_menu(read_file(e.path()));
            if (e.path().stem() == utf8_path(m.id)) out.push_back(std::move(m));
        } catch (const Error&) {  // (a broken note is left alone)
        }
    }
    std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.id < b.id; });
    return out;
}

std::vector<Message> check_ui_menu(const UiMenu& m, const EntityStore& store, const std::vector<std::string>& others) {
    std::vector<Message> out;
    const auto known = [&](const char* kind, const std::string& id) {
        const auto* k = find_entity_kind(kind);
        return !id.empty() && k && store.read(*k, id, kEnglish).has_value();
    };
    std::shared_ptr<const pugi::xml_document> icons;
    std::optional<IconIndex> pictures;
    if (store.exists("libraries/icons.xml")) {
        icons = store.document("libraries/icons.xml");
        pictures = IconIndex::build(*icons, [&](const std::string& p) { return store.exists(p); });
    }
    const auto shown = [&](const std::string& name) { return name.empty() || !pictures || !pictures->find(name).file.empty(); };
    if (m.title.empty()) out.push_back({L("The menu needs a title."), {}});
    if (!shown(m.picture)) out.push_back({L("There is no picture %1."), {m.picture}});
    std::size_t n = 0;
    for (auto& r : m.rows) {
        const std::string at = std::to_string(++n);
        if ((r.type == "heading" || r.type == "text" || r.type == "button" || r.type == "value") && r.text.empty())
            out.push_back({L("Row %1 has no text."), {at}});
        if (r.type == "picture" && r.picture.empty()) out.push_back({L("Row %1 has no picture."), {at}});
        if (!shown(r.picture)) out.push_back({L("There is no picture %1."), {r.picture}});
        if (r.type == "text" && !r.colour.empty() && !known("uiplace", r.colour)) out.push_back({L("Row %1: there is no colour %2."), {at, r.colour}});
        if (r.type == "value") {
            if (r.value.empty()) out.push_back({L("Row %1 does not say which value to show."), {at}});
            if (r.value == "relation" && !known("faction", r.faction)) out.push_back({L("Row %1 needs a faction."), {at}});
        }
        if (r.type != "button") continue;
        if (r.action.empty() || (r.action == "effects" && r.effects.empty())) out.push_back({L("The button in row %1 does nothing yet."), {at}});
        if (r.action == "game" && !game_page(r.target)) out.push_back({L("The button in row %1 does not say what to open."), {at}});
        if (r.action == "menu" && std::find(others.begin(), others.end(), r.target) == others.end())
            out.push_back({L("The button in row %1 opens a menu that is not there."), {at}});
        if (r.action != "effects") continue;
        for (auto& e : r.effects) {
            if (e.type == "message" && e.text.empty()) out.push_back({L("Row %1: the message has no text."), {at}});
            if (e.type == "item" && !known("item", e.target)) out.push_back({L("Row %1 needs an inventory item."), {at}});
            if (e.type == "relation" && !known("faction", e.target)) out.push_back({L("Row %1 needs a faction."), {at}});
            if (e.type == "relation" && std::abs(e.amount) > 1) out.push_back({L("Row %1: a relation changes by at most 1."), {at}});
            if (e.type == "item" && (e.amount != std::floor(e.amount) || std::abs(e.amount) > 1e6)) out.push_back({L("Row %1: items come in whole numbers."), {at}});
            if (e.type != "message" && e.amount == 0) out.push_back({L("Row %1: an amount of 0 changes nothing."), {at}});
        }
    }
    return out;
}

// --- what the game loads ---------------------------------------------------------------------------------------------------

std::string menu_event_name(std::string_view mod, std::string_view menu) { return "X4Kit_" + name_part(mod) + "_" + std::string(menu); }

std::string menus_lua(std::string_view mod, const std::vector<UiMenu>& menus) {
    const auto names = button_names(menus);
    std::string out = "local menus = {\n";
    for (auto& m : menus) {
        out += "\t{ name = " + lua_quoted(menu_event_name(mod, m.id)) + ", title = " + lua_text(m.title) + ", width = " + std::to_string(m.width) +
               ", bar = " + (m.bar ? "true" : "false") + (m.picture.empty() ? "" : ", icon = " + lua_quoted(m.picture)) + ", rows = {\n";
        for (auto& r : m.rows) {
            out += "\t\t{ type = " + lua_quoted(r.type) + ", id = " + lua_quoted(r.id);
            if (!r.text.empty()) out += ", text = " + lua_text(r.text);
            if (r.type == "text" && !r.colour.empty()) out += ", color = " + lua_quoted(r.colour);
            if (!r.picture.empty() && (r.type == "picture" || r.type == "button")) out += ", icon = " + lua_quoted(r.picture);
            if (r.type == "picture" || r.type == "space") out += ", size = " + std::to_string(r.size);
            if (r.type == "value") {
                out += ", value = " + lua_quoted(r.value);
                if (r.value == "relation") out += ", faction = " + lua_quoted(r.faction);
            }
            if (r.type == "button") {
                const auto* page = r.action == "game" ? game_page(r.target) : nullptr;
                if (page) out += std::string(", action = \"open\", menu = \"") + page->menu + "\", param = " + page->param;
                else if (r.action == "menu") out += ", action = \"open\", menu = " + lua_quoted(menu_event_name(mod, r.target)) + ", param = { 0, 0 }";
                else out += ", action = " + lua_quoted(r.action);
                if (r.action == "effects" && r.cost > 0) out += ", cost = " + number(r.cost);
                if (r.action == "effects" && r.once) out += ", once = " + lua_quoted(once_key(mod, names.at({m.id, r.id})));
            }
            out += " },\n";
        }
        out += "\t} },\n";
    }
    return out + "}\n" + kMenuRuntime;
}

std::string menus_script(std::string_view mod, const std::vector<UiMenu>& menus) {
    const auto names = button_names(menus);
    pugi::xml_document doc;
    auto script = doc.append_child("mdscript");
    script.append_attribute("name") = ("X4Kit_Menus_" + name_part(mod)).c_str();
    script.append_attribute("xmlns:xsi") = "http://www.w3.org/2001/XMLSchema-instance";
    script.append_attribute("xsi:noNamespaceSchemaLocation") = "md.xsd";
    auto cues = script.append_child("cues");
    for (auto& m : menus)
        for (auto& r : m.rows) {
            if (r.type != "button" || r.action != "effects" || r.effects.empty()) continue;
            auto cue = cues.append_child("cue");
            cue.append_attribute("name") = ("Menu_" + names.at({m.id, r.id})).c_str();
            cue.append_attribute("instantiate") = "true";
            auto conditions = cue.append_child("conditions");
            auto event = conditions.append_child("event_ui_triggered");
            event.append_attribute("screen") = ("'" + menu_event_name(mod, m.id) + "'").c_str();
            event.append_attribute("control") = ("'" + r.id + "'").c_str();
            const std::string done = "player.entity." + once_key(mod, names.at({m.id, r.id}));
            // (the page greys such a button out, but two clicks may come before it does)
            if (r.once) conditions.append_child("check_value").append_attribute("value") = ("not " + done + "?").c_str();
            if (r.cost > 0) conditions.append_child("check_value").append_attribute("value") = ("player.money ge " + number(r.cost) + "Cr").c_str();
            auto actions = cue.append_child("actions");
            if (r.once) {
                auto set = actions.append_child("set_value");
                set.append_attribute("name") = done.c_str();
                set.append_attribute("exact") = "1";
            }
            if (r.cost > 0) actions.append_child("reward_player").append_attribute("money") = ("-" + number(r.cost) + "Cr").c_str();
            for (auto& e : r.effects) {
                if (e.type == "credits") actions.append_child("reward_player").append_attribute("money") = (number(e.amount) + "Cr").c_str();
                if (e.type == "item") {
                    auto a = actions.append_child(e.amount < 0 ? "remove_inventory" : "add_inventory");
                    a.append_attribute("entity") = "player.entity";
                    a.append_attribute("ware") = ("ware." + e.target).c_str();
                    a.append_attribute("exact") = number(std::abs(e.amount)).c_str();
                }
                if (e.type == "relation") {
                    auto a = actions.append_child("add_faction_relation");
                    a.append_attribute("faction") = "faction.player";
                    a.append_attribute("otherfaction") = ("faction." + e.target).c_str();
                    a.append_attribute("value") = number(e.amount).c_str();
                    a.append_attribute("reason") = e.amount < 0 ? "relationchangereason.missionfailed" : "relationchangereason.missioncompleted";
                }
                if (e.type == "message") actions.append_child("show_notification").append_attribute("text") = e.text.c_str();
            }
        }
    return cues.first_child() ? to_string(script) + "\n" : std::string();
}

// --- into the project ------------------------------------------------------------------------------------------------------

namespace {

std::set<std::string> texts_of(const std::vector<UiMenu>& menus) {
    std::set<std::string> out;
    for (auto& m : menus) each_text(m, [&](const std::string&, const std::string& s) { if (!s.empty()) out.insert(s); });
    return out;
}

// everything the game loads for `menus`; all of it is made and checked before the first file is written
void write_menus(const EntityStore& store, const GameFs& base, const std::filesystem::path& project, const std::vector<UiMenu>& before,
                 const std::vector<UiMenu>& menus, EditedFiles texts) {
    const std::string& mod = store.project();
    if (mod.empty()) throw Error("no project is open");
    for (auto* rel : {kLuaFile, kScriptFile})
        if (const auto disk = project / rel; std::filesystem::exists(disk) && !untouched(read_file(disk)))
            throw MessageError({L("%1 was changed by hand: X4Kit would overwrite that. Rename the file to keep it, then save again."), {rel}});
    std::set<std::string> read;
    for (auto& m : before) read.insert(m.id);
    refuse_unread_notes(project, "menus", read);
    // (a mod unpacked from its build has the made files, not what they were made from: they would be lost)
    if (before.empty() && std::filesystem::exists(project / kLuaFile))
        throw MessageError({L("%1 has menus of this mod, but %2, from which they were made, is missing: X4Kit would lose them. Copy that folder from the mod's project, or remove the file."), {kLuaFile, ".x4kit/menus"}});
    const std::string addon = addon_file(project, mod, kLuaFile, !menus.empty());
    const std::string script = menus_script(mod, menus);
    if (!script.empty() && base.find("libraries/md.xsd")) {
        const auto parsed = parse_xml(std::string_view(script), kScriptFile);
        if (const auto problems = Schema::load(base, "libraries/md.xsd")->validate(parsed->document_element(), 1); !problems.empty())
            throw Error("the menus' mission script would not load: " + problems[0].path + ": " + problems[0].message);
    }
    auto gone = texts_of(before);
    for (auto& t : texts_of(menus)) gone.erase(t);
    drop_texts(texts, store, project, gone, "menus");
    FileSet set;  // everything takes effect together, or nothing does
    std::vector<std::filesystem::path> emptied;
    auto put = [&](const std::filesystem::path& rel, const std::string& text) {
        if (!text.empty()) return set.write(project / rel, text);
        set.remove(project / rel);
        if (rel.has_parent_path()) emptied.push_back((project / rel).parent_path());
    };
    put(kLuaFile, menus.empty() ? "" : marked(menus_lua(mod, menus), "-- ", ""));
    put(kScriptFile, script.empty() ? "" : marked(script, "<!-- ", " -->"));
    if (std::filesystem::exists(project / "ui.xml") || !addon.empty()) put("ui.xml", addon);
    std::set<std::string> ids;
    for (auto& m : menus) {
        ids.insert(m.id);
        set.write(notes_folder(project) / (m.id + ".json"), write_ui_menu(m));
    }
    for (auto& m : before)
        if (!ids.contains(m.id)) set.remove(notes_folder(project) / (m.id + ".json"));
    write_project_files(base, project, texts, &set);
    std::error_code ec;
    for (auto& p : emptied) std::filesystem::remove(p, ec);  // (only when empty)
    for (auto p : {".x4kit/menus", ".x4kit"}) std::filesystem::remove(project / p, ec);
}

}  // namespace

void save_ui_menu(const EntityStore& store, const GameFs& base, const std::filesystem::path& project, UiMenu menu, int lang) {
    menu = read_ui_menu(write_ui_menu(menu));  // the same limits as for a note from disk
    const auto before = project_menus(project);
    auto now = before;
    const auto old = std::find_if(now.begin(), now.end(), [&](auto& m) { return m.id == menu.id; });
    if (now.size() >= 50 && old == now.end()) throw MessageError({L("There is room for %1 at most: take one out first."), {"50"}});
    std::vector<std::string> ids;
    for (auto& m : now) ids.push_back(m.id);
    if (const auto problems = check_ui_menu(menu, store, ids); !problems.empty()) throw MessageError(problems[0]);

    auto texts = words_to_texts(store, menu, old != now.end() ? &*old : nullptr, lang, [](auto& m, auto f) { each_text(m, f); });
    if (old != now.end()) *old = menu;
    else now.push_back(menu);
    write_menus(store, base, project, before, now, std::move(texts));
}

void remove_ui_menu(const EntityStore& store, const GameFs& base, const std::filesystem::path& project, std::string_view id) {
    const auto before = project_menus(project);
    auto now = before;
    if (!std::erase_if(now, [&](auto& m) { return m.id == id; })) throw MessageError({L("The mod has no menu %1."), {std::string(id)}});
    for (auto& m : now)
        for (auto& r : m.rows)
            if (r.type == "button" && r.action == "menu" && r.target == id)
                throw MessageError({L("%1 still has a button that opens this menu."), {store.readable(m.title, kEnglish)}});
    write_menus(store, base, project, before, now, {});
}

// --- "My mod" --------------------------------------------------------------------------------------------------------------

std::vector<ProjectChange> with_ui_changes(const EntityStore& store, const std::filesystem::path& project, std::vector<ProjectChange> changes, int lang) {
    const auto menus = project_menus(project);
    const auto panels = project_panels(project);
    const auto hud = project_hud(project);
    const std::string own = "extensions/" + normalize_path(store.project_dir()) + "/";
    if (!menus.empty())
        std::erase_if(changes, [&](auto& c) {
            return c.path == own + kLuaFile || c.path == own + kScriptFile || c.path == own + "ui.xml" || (c.kind == "mission" && c.id.ends_with(kScriptFile));
        });
    if (!panels.empty()) std::erase_if(changes, [&](auto& c) { return c.path == own + kPanelsFile || c.path == own + "ui.xml"; });
    for (auto& p : panels) {
        ProjectChange c;
        c.kind = "uipanel";
        c.id = p.id;
        c.name = p.title;
        c.action = "added";
        changes.push_back(std::move(c));
    }
    if (!hud.parts.empty()) {
        std::erase_if(changes, [&](auto& c) { return c.path.ends_with(kHudFile) || c.path.ends_with(kHudSource); });
        ProjectChange c;
        c.kind = "uihud";
        c.id = "hud";
        c.name = "HUD";
        c.action = "changed";
        changes.push_back(std::move(c));
    }
    for (auto& m : menus) {
        ProjectChange c;
        c.kind = "uimenu";
        c.id = m.id;
        c.name = store.readable(m.title, lang);
        c.action = "added";
        changes.push_back(std::move(c));
    }
    if (const auto music = own_music(store); !music.empty()) {
        for (auto& m : music) {
            ProjectChange c;
            c.kind = "ownmusic";
            c.id = m.id;
            c.name = m.name.empty() ? m.id : m.name;
            c.path = own + m.file;
            c.action = "added";
            changes.push_back(std::move(c));
        }
        // the library stays listed where it holds something else of the mod's
        const auto sounds = [&](bool with) {
            std::multiset<std::string> out;
            for (auto n : store.document("libraries/sound_library.xml", with)->document_element().children()) out.insert(to_string(n));
            return out;
        };
        const auto now = sounds(true), before = sounds(false);
        std::vector<std::string> differ;
        std::set_symmetric_difference(now.begin(), now.end(), before.begin(), before.end(), std::back_inserter(differ));
        std::erase_if(changes, [&](auto& c) {
            return c.kind.empty() && (c.path.starts_with(own + "music/x4kit/") || (c.path == "libraries/sound_library.xml" && differ.size() <= music.size()));
        });
    }
    const std::string pictures_at = own + "assets/textures/ui/x4kit/";
    if (std::error_code ec; !std::filesystem::is_directory(project / "assets/textures/ui/x4kit", ec)) return changes;
    std::size_t told = 0;
    for (auto& p : ui_pictures(store)) {
        if (!p.added && !p.replaced) continue;
        ProjectChange c;
        c.kind = "uipicture";
        c.id = c.name = p.name;
        c.action = p.added ? "added" : "changed";
        changes.push_back(std::move(c));
        ++told;
    }
    // entries of icons.xml that are not these stay listed as the file
    std::size_t differ = 0;
    const auto now = store.document("libraries/icons.xml"), before = store.document("libraries/icons.xml", false);
    std::multiset<std::string> had;  // (the game's file holds some names twice)
    for (auto n : before->document_element().children("icon")) had.insert(to_string(n));
    for (auto n : now->document_element().children("icon")) {
        const auto it = had.find(to_string(n));
        if (it == had.end()) ++differ;
        else had.erase(it);
    }
    std::erase_if(changes, [&](auto& c) {
        return c.kind.empty() && (c.path.starts_with(pictures_at) || (c.path == "libraries/icons.xml" && differ <= told));
    });
    return changes;
}

}  // namespace x4
