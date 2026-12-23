// Menus of the mod's own (docs/formats/ui.md, "Own menus"): the note in .x4kit/menus/<id>.json is what the editor edits;
// ui/x4kit_menus.lua, md/x4kit_menus.xml and the line in ui.xml are made from all of them anew at every save
#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <sstream>

#include <nlohmann/json.hpp>

#include "project_text.h"
#include "ui_menu_lua.h"
#include "x4/catalog.h"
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

bool word(std::string_view s, bool upper) {
    return !s.empty() && s.size() <= 100 && std::all_of(s.begin(), s.end(), [&](char c) {
        return (c >= 'a' && c <= 'z') || (upper && c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
    });
}
bool simple_id(std::string_view s) { return word(s, false) && s.size() <= 40 && s[0] >= 'a' && s[0] <= 'z'; }

// a mod's id as part of a Lua or script name: published ids hold spaces and more
std::string name_part(std::string_view s) {
    std::string out;
    for (char c : s) out += (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ? c : '_';
    return out;
}

std::string number(double v) {
    if (v == std::floor(v) && std::abs(v) < 1e15) return std::to_string(static_cast<long long>(v));
    std::ostringstream s;
    s.imbue(std::locale::classic());
    s.precision(6);
    s << v;
    return s.str();
}

std::filesystem::path notes_folder(const std::filesystem::path& project) { return project / ".x4kit" / "menus"; }

std::string read_file(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}
void write_file(const std::filesystem::path& p, const std::string& text) {
    std::filesystem::create_directories(p.parent_path());
    std::ofstream f(p, std::ios::binary);
    f << text;
    f.close();
    if (!f) throw Error("cannot write " + p.string());
}

std::string md5_of(std::string_view s) { return md5_hex({reinterpret_cast<const std::uint8_t*>(s.data()), s.size()}); }

// The first line says who made the file and what is in it, so that a hand's change is never overwritten
constexpr std::string_view kMark = "Made by X4Kit from the menus of this mod; a change here is refused at the next save. md5 ";
std::string marked(const std::string& body, std::string_view open, std::string_view close) {
    return std::string(open) + std::string(kMark) + md5_of(body) + std::string(close) + "\n" + body;
}
bool untouched(const std::string& file) {
    const auto end = file.find('\n'), at = file.find(kMark);
    return end != file.npos && at < end && file.substr(at + kMark.size(), 32) == md5_of(std::string_view(file).substr(end + 1));
}

// every text of a menu with its place in it, to be given one among the mod's texts
template <class Menu, class F>
void each_text(Menu& m, F&& f) {
    f(std::string(), m.title);
    for (auto& r : m.rows) {
        f(r.id, r.text);
        for (std::size_t i = 0; i < r.effects.size(); ++i) f(r.id + "/" + std::to_string(i), r.effects[i].text);
    }
}

std::string lua_quoted(std::string_view s) {
    std::string out = "\"";
    for (unsigned char c : s) {
        if (c < 32 || c == '"' || c == '\\' || c == 127) {
            char esc[8];
            std::snprintf(esc, sizeof esc, "\\%03d", c);
            out += esc;
        } else out += static_cast<char>(c);
    }
    return out + "\"";
}
std::string lua_text(const std::string& raw) {
    const auto key = parse_text_ref(raw);
    return key ? "{ " + std::to_string(key->page) + ", " + std::to_string(key->id) + " }" : lua_quoted(raw);
}
std::string once_key(std::string_view mod, std::string_view menu, std::string_view row) {
    return "$x4kit_" + name_part(mod) + "_" + std::string(menu) + "_" + std::string(row);
}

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
        if (!rows.is_array() || rows.size() > kMaxRows) throw Error("a menu has at most 200 rows");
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
            if (!effects.is_array() || effects.size() > kMaxEffects) throw Error("a button has at most 20 effects");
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
                if (r.action == "effects" && r.once) out += ", once = " + lua_quoted(once_key(mod, m.id, r.id));
            }
            out += " },\n";
        }
        out += "\t} },\n";
    }
    return out + "}\n" + kMenuRuntime;
}

std::string menus_script(std::string_view mod, const std::vector<UiMenu>& menus) {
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
            cue.append_attribute("name") = ("Menu_" + m.id + "_" + r.id).c_str();
            cue.append_attribute("instantiate") = "true";
            auto conditions = cue.append_child("conditions");
            auto event = conditions.append_child("event_ui_triggered");
            event.append_attribute("screen") = ("'" + menu_event_name(mod, m.id) + "'").c_str();
            event.append_attribute("control") = ("'" + r.id + "'").c_str();
            const std::string done = "player.entity." + once_key(mod, m.id, r.id);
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

// ui.xml with our file in it, or without; empty: nothing is left, the file goes
std::string addon_file(const std::filesystem::path& project, std::string_view mod, bool with) {
    const auto disk = project / "ui.xml";
    pugi::xml_document doc;
    if (std::filesystem::exists(disk)) {
        doc.reset(*load_xml_file(disk));
        if (std::string_view(doc.document_element().name()) != "addon")
            throw MessageError({L("The mod's %1 is not what the game expects there: put it right first."), {"ui.xml"}});
    } else if (with) {
        auto addon = doc.append_child("addon");
        std::string name = name_part(mod);
        if (name.starts_with("ego_")) name = "x4kit_" + name;  // (that beginning is Egosoft's, the loader refuses it)
        addon.append_attribute("name") = name.c_str();
        addon.append_attribute("xmlns:xsi") = "http://www.w3.org/2001/XMLSchema-instance";
        addon.append_attribute("xsi:noNamespaceSchemaLocation") = "../../ui/core/addon.xsd";
    } else return {};
    auto addon = doc.document_element();
    auto env = addon.find_child_by_attribute("environment", "type", "menus");
    const auto ours = [](const pugi::xml_node& n) {
        return std::string_view(n.name()) == "file" && normalize_path(n.attribute("name").value()) == kLuaFile;
    };
    const char* helper = "ego_detailmonitorhelper";  // `Helper` and the widgets come from there: loaded before us
    if (!with) {
        while (auto n = env.find_child(ours)) env.remove_child(n);
        if (!env.child("file")) addon.remove_child(env);
        return addon.child("environment") ? to_string(doc) : std::string();
    }
    if (!env) {
        env = addon.append_child("environment");
        env.append_attribute("type") = "menus";
    }
    if (!env.find_child(ours)) env.append_child("file").append_attribute("name") = kLuaFile;
    bool needs = true;
    for (auto d : env.children("dependency")) needs &= normalize_path(d.attribute("name").value()) != helper;
    if (needs) env.append_child("dependency").append_attribute("name") = "ego_detailmonitorHelper";
    return to_string(doc);
}

// texts no menu names any more leave the mod's page, in every language
void drop_texts(EditedFiles& files, const DocumentSource& documents, const std::filesystem::path& project, const std::set<std::string>& gone) {
    std::error_code ec;
    if (gone.empty()) return;
    for (auto& e : std::filesystem::directory_iterator(project / "t", ec)) {
        if (e.path().extension() != ".xml") continue;
        const std::string path = "t/" + normalize_path(e.path().filename().string());
        const auto now = documents(path, true), game = documents(path, false);
        for (auto& ref : gone) {
            const auto key = parse_text_ref(ref);
            if (!key) continue;
            const auto page = std::to_string(key->page), id = std::to_string(key->id);
            auto text_in = [&](const pugi::xml_document& d) {
                return d.document_element().find_child_by_attribute("page", "id", page.c_str()).find_child_by_attribute("t", "id", id.c_str());
            };
            if (!text_in(*now) || text_in(*game)) continue;
            auto t = text_in(editable_document(files, documents, path));
            auto p = t.parent();
            p.remove_child(t);
            if (!p.first_child()) p.parent().remove_child(p);
        }
    }
}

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
    // (a mod unpacked from its build has the made files, not what they were made from: they would be lost)
    if (before.empty() && std::filesystem::exists(project / kLuaFile))
        throw MessageError({L("%1 has menus of this mod, but %2, from which they were made, is missing: X4Kit would lose them. Copy that folder from the mod's project, or remove the file."), {kLuaFile, ".x4kit/menus"}});
    const std::string addon = addon_file(project, mod, !menus.empty());
    const std::string script = menus_script(mod, menus);
    if (!script.empty() && base.find("libraries/md.xsd")) {
        const auto parsed = parse_xml(std::string_view(script), kScriptFile);
        if (const auto problems = Schema::load(base, "libraries/md.xsd")->validate(parsed->document_element(), 1); !problems.empty())
            throw Error("the menus' mission script would not load: " + problems[0].path + ": " + problems[0].message);
    }
    const DocumentSource documents = [&](const std::string& path, bool with) { return store.document(path, with); };
    auto gone = texts_of(before);
    for (auto& t : texts_of(menus)) gone.erase(t);
    drop_texts(texts, documents, project, gone);
    write_project_files(base, project, texts);

    std::error_code ec;
    auto put = [&](const std::filesystem::path& rel, const std::string& text) {
        if (!text.empty()) return write_file(project / rel, text);
        std::filesystem::remove(project / rel, ec);
        if (rel.has_parent_path()) std::filesystem::remove((project / rel).parent_path(), ec);  // (only when empty)
    };
    put(kLuaFile, menus.empty() ? "" : marked(menus_lua(mod, menus), "-- ", ""));
    put(kScriptFile, script.empty() ? "" : marked(script, "<!-- ", " -->"));
    if (std::filesystem::exists(project / "ui.xml") || !addon.empty()) put("ui.xml", addon);
    std::set<std::string> ids;
    for (auto& m : menus) {
        ids.insert(m.id);
        write_file(notes_folder(project) / (m.id + ".json"), write_ui_menu(m));
    }
    for (auto& m : before)
        if (!ids.contains(m.id)) std::filesystem::remove(notes_folder(project) / (m.id + ".json"), ec);
    for (auto p : {".x4kit/menus", ".x4kit"}) std::filesystem::remove(project / p, ec);
}

}  // namespace

void save_ui_menu(const EntityStore& store, const GameFs& base, const std::filesystem::path& project, UiMenu menu, int lang) {
    menu = read_ui_menu(write_ui_menu(menu));  // the same limits as for a note from disk
    const auto before = project_menus(project);
    auto now = before;
    const auto old = std::find_if(now.begin(), now.end(), [&](auto& m) { return m.id == menu.id; });
    if (now.size() >= 50 && old == now.end()) throw Error("a mod has at most 50 menus");
    std::vector<std::string> ids;
    for (auto& m : now) ids.push_back(m.id);
    if (const auto problems = check_ui_menu(menu, store, ids); !problems.empty()) throw MessageError(problems[0]);

    // plain words become texts of the mod; one that had its place there keeps it, so translations stay
    std::map<std::string, std::string> had;
    std::set<std::string> used;
    if (old != now.end()) each_text(*old, [&](const std::string& at, const std::string& s) { if (parse_text_ref(s)) had.emplace(at, s); });
    each_text(menu, [&](const std::string&, const std::string& s) { if (parse_text_ref(s)) used.insert(s); });
    EditedFiles texts;
    const DocumentSource documents = [&](const std::string& path, bool with) { return store.document(path, with); };
    each_text(menu, [&](const std::string& at, std::string& s) {
        if (s.empty() || parse_text_ref(s)) return;
        const auto it = had.find(at);
        const std::string ref = it != had.end() && !used.contains(it->second) ? it->second : std::string();
        s = !ref.empty() && store.readable(ref, lang, true) == s ? ref : write_project_text(texts, documents, store.project(), ref, escape_text(s), lang);
        used.insert(s);
    });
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
    const std::string own = "extensions/" + normalize_path(store.project_dir()) + "/";
    if (!menus.empty())
        std::erase_if(changes, [&](auto& c) {
            return c.path == own + kLuaFile || c.path == own + kScriptFile || c.path == own + "ui.xml" || (c.kind == "mission" && c.id.ends_with(kScriptFile));
        });
    for (auto& m : menus) {
        ProjectChange c;
        c.kind = "uimenu";
        c.id = m.id;
        c.name = store.readable(m.title, lang);
        c.action = "added";
        changes.push_back(std::move(c));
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
