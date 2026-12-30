// Panels of the mod's own and the HUD's places (docs/formats/ui.md, "Free layout"). The notes .x4kit/panels/<id>.json and
// .x4kit/hud.json are what the editor edits; ui/x4kit_panels.lua and subst/ui/core/lua/monitors.* are made from them
#include <algorithm>
#include <cmath>
#include <optional>

#include <nlohmann/json.hpp>

#include "ui_files.h"
#include "ui_panel_lua.h"
#include "x4/catalog.h"
#include "x4/entity.h"
#include "x4/icons.h"
#include "x4/ui.h"

namespace x4 {
namespace {

using json = nlohmann::json;

constexpr std::size_t kMaxNote = 1'000'000, kMaxItems = 100, kMaxPanels = 20, kMaxText = 1000;
constexpr double kFar = 10000;

const std::set<std::string_view> kTypes = {"box", "text", "bar", "picture"};
const std::set<std::string_view> kSides = {"left", "centre", "right"};

std::filesystem::path panels_folder(const std::filesystem::path& project) { return project / ".x4kit" / "panels"; }
std::filesystem::path hud_note(const std::filesystem::path& project) { return project / ".x4kit" / "hud.json"; }

const UiPanelValue* panel_value(std::string_view id) {
    for (auto& v : ui_panel_values())
        if (id == v.id) return &v;
    return nullptr;
}
const UiHudPlace* hud_place(std::string_view id) {
    for (auto& p : ui_hud_places())
        if (id == p.id) return &p;
    return nullptr;
}

bool is_colour(std::string_view s) {
    return s.size() == 7 && s[0] == '#' && s.substr(1).find_first_not_of("0123456789abcdefABCDEF") == s.npos;
}
std::string lua_colour(const std::string& s) {
    const auto part = [&](std::size_t at) { return std::to_string(std::stoi(s.substr(at, 2), nullptr, 16)); };
    return "{ " + part(1) + ", " + part(3) + ", " + part(5) + " }";
}

double number_in(const json& o, const char* key, double fallback, double low, double high) {
    const double v = o.value(key, fallback);
    if (!(v >= low && v <= high)) throw Error(std::string("a panel's ") + key + " is out of range");
    return v;
}

template <class Panel, class F>
void each_text(Panel& p, F&& f) {
    for (auto& i : p.items) f(i.id, i.text);
}

}  // namespace

const std::vector<UiPanelValue>& ui_panel_values() {
    static const std::vector<UiPanelValue> values = {
        {"hull", L("Hull of the ship"), true},
        {"shield", L("Shield of the ship"), true},
        {"speed", L("Speed of the ship"), false},
        {"ship", L("Name of the ship"), false},
        {"target", L("Name of the target"), false},
        {"target_hull", L("Hull of the target"), true},
        {"target_shield", L("Shield of the target"), true},
        {"money", L("The player's money"), false},
        {"name", L("The player's name"), false},
        {"sector", L("The sector the player is in"), false},
        {"relation", L("Relation to a faction"), false},
        {"time", L("Time played"), false},
    };
    return values;
}

const std::vector<UiHudPlace>& ui_hud_places() {
    // measured in screenshots of 9.00, 16:9; the radar's shift in the game confirmed its `pixel` (docs/formats/ui.md)
    static const std::vector<UiHudPlace> places = {
        {"ticker", L("Messages and missions"), "ticker", 176, 870, 453, 192, 1040, 0.58},
        {"radar", L("Radar"), "radar", 780, 805, 360, 248, 929, 0.486},
        {"target", L("Target information"), "Monitor", 1310, 716, 452, 341, 886, 0.58},
    };
    return places;
}

// --- the note ------------------------------------------------------------------------------------------------------------

UiPanel read_ui_panel(std::string_view text) {
    if (text.size() > kMaxNote) throw Error("a panel's file is too large");
    try {
        const auto j = json::parse(text);
        auto str = [](const json& o, const char* key, const char* fallback = "") {
            auto s = o.value(key, std::string(fallback));
            if (s.size() > kMaxText) throw Error(std::string("a panel's ") + key + " is too long");
            return s;
        };
        UiPanel p;
        p.id = str(j, "id");
        if (!simple_id(p.id)) throw MessageError({L("The id may only have a-z, 0-9 and _, and starts with a letter: %1"), {p.id}});
        p.title = str(j, "title");
        p.flight = j.value("flight", true), p.foot = j.value("foot", false), p.menus = j.value("menus", false);
        p.side = str(j, "side", "left");
        if (!kSides.contains(p.side)) throw Error("no such side: " + p.side);
        const auto items = j.value("items", json::array());
        if (!items.is_array() || items.size() > kMaxItems) throw MessageError({L("There is room for %1 at most: take one out first."), {"100"}});
        std::set<std::string> ids;
        for (auto& o : items) {
            UiPanelItem i;
            i.id = str(o, "id");
            i.type = str(o, "type");
            if (!simple_id(i.id) || !ids.insert(i.id).second) throw Error("a panel's part needs an id of its own: " + i.id);
            if (!kTypes.contains(i.type)) throw Error("no such part of a panel: " + i.type);
            i.x = number_in(o, "x", 0, -kFar, kFar), i.y = number_in(o, "y", 0, -kFar, kFar);
            i.w = number_in(o, "w", 100, 1, kFar), i.h = number_in(o, "h", 20, 1, kFar);
            i.angle = number_in(o, "angle", 0, -360, 360);
            i.opacity = static_cast<int>(number_in(o, "opacity", 100, 0, 100));
            i.size = static_cast<int>(number_in(o, "size", 18, 6, 200));
            i.colour = str(o, "colour", "#ffffff");
            i.back = str(o, "back");
            if (!is_colour(i.colour) || (!i.back.empty() && !is_colour(i.back))) throw Error("a panel's colour is not #rrggbb");
            i.text = str(o, "text");
            i.align = str(o, "align", "left");
            if (!kSides.contains(i.align)) throw Error("no such alignment: " + i.align);
            i.value = str(o, "value");
            if (!i.value.empty() && !panel_value(i.value)) throw Error("no such value: " + i.value);
            i.faction = str(o, "faction");
            i.picture = str(o, "picture");
            for (auto* s : {&i.faction, &i.picture})
                if (!s->empty() && !word(*s, true)) throw Error("not a name: " + *s);
            p.items.push_back(std::move(i));
        }
        return p;
    } catch (const json::exception& e) {
        throw Error(std::string("a panel's file does not read: ") + e.what());
    }
}

std::string write_ui_panel(const UiPanel& p) {
    json items = json::array();
    for (auto& i : p.items) {
        json o = {{"id", i.id}, {"type", i.type}, {"x", i.x}, {"y", i.y}, {"w", i.w}, {"h", i.h}, {"colour", i.colour}, {"opacity", i.opacity}};
        auto put = [&](const char* key, const std::string& v) {
            if (!v.empty()) o[key] = v;
        };
        if (i.angle != 0) o["angle"] = i.angle;
        if (i.type == "text") o["size"] = i.size, o["align"] = i.align;
        put("text", i.text);
        put("value", i.value);
        put("faction", i.faction);
        put("picture", i.picture);
        put("back", i.back);
        items.push_back(std::move(o));
    }
    return json{{"id", p.id}, {"title", p.title}, {"flight", p.flight}, {"foot", p.foot}, {"menus", p.menus}, {"side", p.side}, {"items", items}}
               .dump(2, ' ', false, json::error_handler_t::replace) + "\n";
}

std::vector<UiPanel> project_panels(const std::filesystem::path& project) {
    std::vector<UiPanel> out;
    std::error_code ec;
    for (auto& e : std::filesystem::directory_iterator(panels_folder(project), ec)) {
        if (e.path().extension() != ".json" || std::filesystem::file_size(e.path(), ec) > kMaxNote) continue;
        try {
            auto p = read_ui_panel(read_file(e.path()));
            if (e.path().stem() == utf8_path(p.id)) out.push_back(std::move(p));
        } catch (const Error&) {  // (a broken note is left alone)
        }
    }
    std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.id < b.id; });
    return out;
}

std::vector<Message> check_ui_panel(const UiPanel& p, const EntityStore& store) {
    std::vector<Message> out;
    if (p.title.empty()) out.push_back({L("The panel needs a name."), {}});
    if (p.items.empty()) out.push_back({L("The panel is empty."), {}});
    if (!p.flight && !p.foot && !p.menus) out.push_back({L("The panel is never shown: choose when it is."), {}});
    std::shared_ptr<const pugi::xml_document> icons;
    std::optional<IconIndex> pictures;
    if (store.exists("libraries/icons.xml")) {
        icons = store.document("libraries/icons.xml");
        pictures = IconIndex::build(*icons, [&](const std::string& f) { return store.exists(f); });
    }
    std::size_t n = 0;
    for (auto& i : p.items) {
        const std::string at = std::to_string(++n);
        const auto* value = panel_value(i.value);
        if (i.type == "text" && i.text.empty() && !value) out.push_back({L("Part %1 has no text."), {at}});
        if (i.type == "bar" && (!value || !value->percent)) out.push_back({L("Part %1 does not say what its bar shows."), {at}});
        if (i.type == "picture" && i.picture.empty()) out.push_back({L("Part %1 has no picture."), {at}});
        if (i.type == "picture" && !i.picture.empty() && pictures && pictures->find(i.picture).file.empty())
            out.push_back({L("There is no picture %1."), {i.picture}});
        if (i.value == "relation" && !(store.read(*find_entity_kind("faction"), i.faction, kEnglish))) out.push_back({L("Part %1 needs a faction."), {at}});
    }
    return out;
}

// --- what the game loads ---------------------------------------------------------------------------------------------------

std::string panels_lua(std::string_view mod, const std::vector<UiPanel>& panels) {
    std::string list = "\tpanels = {\n";
    for (auto& p : panels) {
        const auto yes = [](bool b) { return b ? "true" : "false"; };
        list += std::string("\t\t{ flight = ") + yes(p.flight) + ", foot = " + yes(p.foot) + ", menus = " + yes(p.menus) + ", side = " + lua_quoted(p.side) + ", items = {\n";
        for (auto& i : p.items) {
            const auto part = [&](const std::string& type, const std::string& colour, const std::string& more) {
                // (the game turns the other way round)
                const double turn = i.type == "text" ? 0 : -i.angle;
                list += "\t\t\t{ type = " + lua_quoted(type) + ", x = " + number(i.x) + ", y = " + number(i.y) + ", w = " + number(i.w) + ", h = " + number(i.h) +
                        ", angle = " + number(turn) + ", colour = " + lua_colour(colour) + ", opacity = " + std::to_string(i.opacity) + more + " },\n";
            };
            std::string value = i.value.empty() ? "" : ", value = " + lua_quoted(i.value);
            if (i.value == "relation") value += ", faction = " + lua_quoted(i.faction);
            if (i.type == "bar" && !i.back.empty()) part("box", i.back, i.value.empty() ? "" : ", needs = " + lua_quoted(i.value));
            if (i.type == "text") part("text", i.colour, ", size = " + std::to_string(i.size) + ", align = " + lua_quoted(i.align) + (i.text.empty() ? "" : ", text = " + lua_text(i.text)) + value);
            else if (i.type == "bar") part("bar", i.colour, value);
            else if (i.type == "picture") part("picture", i.colour, ", icon = " + lua_quoted(i.picture));
            else part("box", i.colour, "");
        }
        list += "\t\t} },\n";
    }
    list += "\t},\n";
    // (the version: elements of an older design are hidden when the interface is loaded anew)
    return "local design = {\n\tmod = " + lua_quoted(name_part(mod)) + ", version = " + lua_quoted(md5_of(list + kPanelRuntime).substr(0, 8)) + ",\n" + list + "}\n" + kPanelRuntime;
}

std::string hud_lua(const std::vector<UiHudPart>& parts) {
    std::string out = "\n-- X4Kit: other places and sizes for the monitors of the HUD\ndo\n\tlocal x4kitPlaces = {\n";
    for (auto& p : parts)
        if (const auto* place = hud_place(p.id))
            out += std::string("\t\t[") + lua_quoted(place->child) + "] = { x = " + number(p.x / place->pixel) + ", y = " + number(-p.y / place->pixel) + ", scale = " + number(p.scale) + " },\n";
    return out + "\t}\n" + kHudRuntime;
}

// --- into the project ------------------------------------------------------------------------------------------------------

namespace {

void not_by_hand(const std::filesystem::path& project, const std::filesystem::path& rel) {
    if (const auto disk = project / rel; std::filesystem::exists(disk) && !untouched(read_file(disk)))
        throw MessageError({L("%1 was changed by hand: X4Kit would overwrite that. Rename the file to keep it, then save again."), {rel.generic_string()}});
}

void write_panels(const EntityStore& store, const GameFs& base, const std::filesystem::path& project, const std::vector<UiPanel>& before,
                  const std::vector<UiPanel>& panels, EditedFiles texts) {
    const std::string& mod = store.project();
    if (mod.empty()) throw Error("no project is open");
    not_by_hand(project, kPanelsFile);
    std::set<std::string> ids;
    for (auto& p : before) ids.insert(p.id);
    refuse_unread_notes(project, "panels", ids);
    // (a mod unpacked from its build has the made file, not what it was made from: that would be lost)
    if (before.empty() && std::filesystem::exists(project / kPanelsFile))
        throw MessageError({L("%1 has panels of this mod, but %2, from which they were made, is missing: X4Kit would lose them. Copy that folder from the mod's project, or remove the file."), {kPanelsFile, ".x4kit/panels"}});
    const std::string addon = addon_file(project, mod, kPanelsFile, !panels.empty());
    std::set<std::string> gone;
    for (auto& p : before) each_text(p, [&](const std::string&, const std::string& s) { gone.insert(s); });
    for (auto& p : panels) each_text(p, [&](const std::string&, const std::string& s) { gone.erase(s); });
    drop_texts(texts, store, project, gone, "panels");
    FileSet set;  // everything takes effect together, or nothing does
    if (panels.empty()) set.remove(project / kPanelsFile);
    else set.write(project / kPanelsFile, marked(panels_lua(mod, panels), "-- ", ""));
    if (!addon.empty()) set.write(project / "ui.xml", addon);
    else set.remove(project / "ui.xml");
    for (auto& p : panels) set.write(panels_folder(project) / (p.id + ".json"), write_ui_panel(p));
    for (auto& p : before)
        if (std::none_of(panels.begin(), panels.end(), [&](auto& n) { return n.id == p.id; })) set.remove(panels_folder(project) / (p.id + ".json"));
    write_project_files(base, project, texts, &set);
    std::error_code ec;
    for (auto p : {"ui", ".x4kit/panels", ".x4kit"}) std::filesystem::remove(project / p, ec);  // (only when empty)
}

// The game's own script, whatever another mod has put in its place
std::string game_script(const GameFs& base) {
    std::vector<std::uint8_t> bytes;
    if (const auto* f = base.find(kHudSource); f && f->base && f->base->source == Source::GameCatalog) bytes = base.read(*f->base);
    else {
        auto catalogs = list_catalogs(base.game_folder(), "");
        for (auto it = catalogs.rbegin(); it != catalogs.rend() && bytes.empty(); ++it) {
            const auto cat = Catalog::open(*it);
            for (auto& e : cat.entries())
                if (e.key == kHudSource && e.size > 0) bytes = cat.read(e);
        }
    }
    std::string s(bytes.begin(), bytes.end());
    if (s.starts_with("\xEF\xBB\xBF")) s.erase(0, 3);
    // what the appended part hangs on; a game that has it another way would show no HUD at all
    for (std::string_view part : {"\nlocal initScale", "\nfunction initScale(", "\nlocal private = ", "monitorExtents"})
        if (s.find(part) == s.npos) return {};
    return s;
}

}  // namespace

void save_ui_panel(const EntityStore& store, const GameFs& base, const std::filesystem::path& project, UiPanel panel, int lang) {
    panel = read_ui_panel(write_ui_panel(panel));  // the same limits as for a note from disk
    const auto before = project_panels(project);
    auto now = before;
    const auto old = std::find_if(now.begin(), now.end(), [&](auto& p) { return p.id == panel.id; });
    if (now.size() >= kMaxPanels && old == now.end()) throw MessageError({L("There is room for %1 at most: take one out first."), {"20"}});
    if (const auto problems = check_ui_panel(panel, store); !problems.empty()) throw MessageError(problems[0]);
    auto texts = words_to_texts(store, panel, old != now.end() ? &*old : nullptr, lang, [](auto& p, auto f) { each_text(p, f); });
    if (old != now.end()) *old = panel;
    else now.push_back(panel);
    write_panels(store, base, project, before, now, std::move(texts));
}

void remove_ui_panel(const EntityStore& store, const GameFs& base, const std::filesystem::path& project, std::string_view id) {
    const auto before = project_panels(project);
    auto now = before;
    if (!std::erase_if(now, [&](auto& p) { return p.id == id; })) throw MessageError({L("The mod has no panel %1."), {std::string(id)}});
    write_panels(store, base, project, before, now, {});
}

UiHud read_ui_hud(std::string_view text) {
    if (text.size() > kMaxNote) throw Error("the HUD's file is too large");
    try {
        const auto j = json::parse(text);
        UiHud h;
        h.made_from = j.value("made_from", std::string());
        const auto parts = j.value("parts", json::array());
        if (!parts.is_array() || parts.size() > ui_hud_places().size()) throw Error("the HUD has fewer parts");
        for (auto& o : parts) {
            UiHudPart p;
            p.id = o.value("id", std::string());
            if (!hud_place(p.id) || std::any_of(h.parts.begin(), h.parts.end(), [&](auto& q) { return q.id == p.id; })) throw Error("no such part of the HUD: " + p.id);
            p.x = number_in(o, "x", 0, -4000, 4000), p.y = number_in(o, "y", 0, -4000, 4000);
            p.scale = number_in(o, "scale", 1, 0.2, 3);
            if (p.x != 0 || p.y != 0 || p.scale != 1) h.parts.push_back(std::move(p));
        }
        return h;
    } catch (const json::exception& e) {
        throw Error(std::string("the HUD's file does not read: ") + e.what());
    }
}

namespace {
std::string write_ui_hud(const UiHud& h) {
    json parts = json::array();
    for (auto& p : h.parts) parts.push_back({{"id", p.id}, {"x", p.x}, {"y", p.y}, {"scale", p.scale}});
    return json{{"parts", parts}, {"made_from", h.made_from}}.dump(2, ' ', false, json::error_handler_t::replace) + "\n";
}
}  // namespace

UiHud project_hud(const std::filesystem::path& project) {
    std::error_code ec;
    if (const auto size = std::filesystem::file_size(hud_note(project), ec); ec || size > kMaxNote) return {};
    try {
        return read_ui_hud(read_file(hud_note(project)));
    } catch (const Error&) {  // (a broken note is left alone)
        return {};
    }
}

UiHudState hud_state(const GameFs& base, const std::filesystem::path& project) {
    UiHudState s;
    s.hud = project_hud(project);
    if (const auto* f = base.find(kHudFile); f && f->base) s.rival = f->base->owner;
    if (!s.hud.parts.empty()) s.stale = md5_of(game_script(base)) != s.hud.made_from || !std::filesystem::exists(project / "subst" / kHudFile);
    return s;
}

void save_ui_hud(const GameFs& base, const std::filesystem::path& project, std::vector<UiHudPart> parts) {
    auto hud = read_ui_hud(write_ui_hud({std::move(parts), {}}));
    const std::filesystem::path files[] = {std::filesystem::path("subst") / kHudFile, std::filesystem::path("subst") / kHudSource};
    for (auto& f : files) not_by_hand(project, f);
    FileSet set;
    if (hud.parts.empty()) {
        for (auto& f : files) set.remove(project / f);
        set.remove(hud_note(project));
    } else {
        const auto script = game_script(base);
        if (script.empty()) throw MessageError({L("This version of the game places its HUD in another way: X4Kit cannot move it."), {}});
        hud.made_from = md5_of(script);
        for (auto& f : files) set.write(project / f, marked(script + hud_lua(hud.parts), "-- ", ""));
        set.write(hud_note(project), write_ui_hud(hud));
    }
    set.commit();
    std::error_code ec;
    for (auto p : {"subst/ui/core/lua", "subst/ui/core", "subst/ui", "subst", ".x4kit"}) std::filesystem::remove(project / p, ec);  // (only when empty)
}

}  // namespace x4
