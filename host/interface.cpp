// ui.*: runs in the backend's workers
#include "interface.h"

#include <filesystem>
#include <fstream>
#include <mutex>

#include "json_text.h"
#include "x4/base64.h"
#include "x4/catalog.h"
#include "x4/entity.h"
#include "x4/film.h"
#include "x4/project.h"
#include "x4/ui.h"

namespace x4host {
namespace {

using json = nlohmann::json;

std::mutex write_mutex;  // one save at a time: each makes the generated files from all menus

json menu_json(const x4::UiMenu& m, const x4::EntityStore& store, int lang) {
    auto j = json::parse(x4::write_ui_menu(m));
    // the page shows and edits the words; the host finds a text's place again by its row
    auto words = [&](json& o, const char* key) {
        if (o.contains(key)) o[key] = store.readable(o[key].get<std::string>(), lang, true);
    };
    words(j, "title");
    for (auto& r : j["rows"]) {
        words(r, "text");
        if (r.contains("effects"))
            for (auto& e : r["effects"]) words(e, "text");
    }
    return j;
}

std::vector<std::uint8_t> picture_file(const std::string& path, std::uint64_t most = 64'000'000) {
    const auto p = x4::utf8_path(path);
    std::error_code ec;
    const auto size = std::filesystem::file_size(p, ec);
    if (ec || size > most) throw x4::Error("cannot read " + path);
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

}  // namespace

static json handle(const InterfaceContext& ctx, const std::string& method, const json& params) {
    const int lang = params.value("lang", x4::kEnglish);
    auto& store = *ctx.store;
    if (method == "ui.pictures") {
        json out = json::array();
        for (auto& p : x4::ui_pictures(store))
            out.push_back({{"name", p.name}, {"width", p.width}, {"height", p.height}, {"state", p.added ? "added" : p.replaced ? "changed" : ""}});
        return out;
    }
    if (method == "ui.menus") {
        json menus = json::array(), pages = json::array();
        if (ctx.project)
            for (auto& m : x4::project_menus(ctx.project->folder)) {
                auto j = menu_json(m, store, lang);
                j["event"] = x4::menu_event_name(ctx.project->id, m.id);
                menus.push_back(std::move(j));
            }
        for (auto& p : x4::ui_game_pages()) pages.push_back({{"id", p.id}, {"label", p.label}});
        return {{"menus", menus}, {"pages", pages}};
    }
    if (method == "ui.panels") {
        json panels = json::array(), values = json::array(), places = json::array(), parts = json::array();
        x4::UiHudState hud;
        if (ctx.project) {
            for (auto& p : x4::project_panels(ctx.project->folder)) {
                auto j = json::parse(x4::write_ui_panel(p));
                for (auto& i : j["items"])
                    if (i.contains("text")) i["text"] = store.readable(i["text"].get<std::string>(), lang, true);
                panels.push_back(std::move(j));
            }
            hud = x4::hud_state(*ctx.base, ctx.project->folder);
        }
        for (auto& v : x4::ui_panel_values()) values.push_back({{"id", v.id}, {"label", v.label}, {"percent", v.percent}});
        for (auto& p : x4::ui_hud_places())
            places.push_back({{"id", p.id}, {"label", p.label}, {"x", p.x}, {"y", p.y}, {"w", p.w}, {"h", p.h}, {"middle", p.middle}});
        for (auto& p : hud.hud.parts) parts.push_back({{"id", p.id}, {"x", p.x}, {"y", p.y}, {"scale", p.scale}});
        return {{"panels", panels}, {"values", values}, {"hud", {{"places", places}, {"parts", parts}, {"stale", hud.stale}, {"rival", hud.rival}}}};
    }

    if (!ctx.project) throw x4::Error("no project is open");
    const auto& folder = ctx.project->folder;
    std::lock_guard lock(write_mutex);
    if (method == "ui.placeColour") {
        x4::UiColour c;
        c.r = params.value("r", 255), c.g = params.value("g", 255), c.b = params.value("b", 255), c.a = params.value("a", 255);
        c.glow = params.value("glow", 0.0);
        x4::write_project_files(*ctx.base, folder, x4::own_place_colour(store, params.value("place", std::string()), c));
    } else if (method == "ui.setPicture") {
        // (`data`: a file dropped on the page, which knows its bytes but not where it lies)
        const auto data = params.value("data", std::string());
        const auto picture = x4::decode_image(data.empty() ? picture_file(params.value("path", std::string())) : x4::from_base64(data));
        x4::write_picture(*ctx.base, folder, x4::replace_picture(store, params.value("name", std::string()), picture, params.value("like", std::string())));
    } else if (method == "ui.resetPicture") {
        x4::write_picture(*ctx.base, folder, x4::reset_picture(store, params.value("name", std::string())));
    } else if (method == "ui.addMusic") {
        x4::write_picture(*ctx.base, folder, x4::add_music(store, params.value("id", std::string()), params.value("name", std::string()), picture_file(params.value("path", std::string()))));
    } else if (method == "ui.addFilm") {
        x4::write_picture(*ctx.base, folder, x4::add_film(store, params.value("id", std::string()), picture_file(params.value("path", std::string()), x4::kLargestFilm)));
    } else if (method == "ui.removeMusic") {
        x4::write_picture(*ctx.base, folder, x4::remove_music(store, params.value("id", std::string())));
    } else if (method == "ui.saveMenu") {
        x4::save_ui_menu(store, *ctx.base, folder, x4::read_ui_menu(params.at("menu").dump()), lang);
    } else if (method == "ui.removeMenu") {
        x4::remove_ui_menu(store, *ctx.base, folder, params.value("id", std::string()));
    } else if (method == "ui.savePanel") {
        x4::save_ui_panel(store, *ctx.base, folder, x4::read_ui_panel(params.at("panel").dump()), lang);
    } else if (method == "ui.removePanel") {
        x4::remove_ui_panel(store, *ctx.base, folder, params.value("id", std::string()));
    } else if (method == "ui.saveHud") {
        x4::save_ui_hud(*ctx.base, folder, x4::read_ui_hud(json{{"parts", params.at("parts")}}.dump()).parts);
    } else {
        throw x4::Error("unknown request " + method);
    }
    ctx.reload();
    return true;
}

json handle_interface(const InterfaceContext& ctx, const std::string& method, const json& params) {
    try {
        return handle(ctx, method, params);
    } catch (const x4::MessageError& e) {  // (said in the page's language)
        return {{"error", error_json(e)}};
    }
}

}  // namespace x4host
