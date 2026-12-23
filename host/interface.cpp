// ui.*: runs in the backend's workers
#include "interface.h"

#include <filesystem>
#include <fstream>
#include <mutex>

#include "x4/catalog.h"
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

std::vector<std::uint8_t> picture_file(const std::string& path) {
    const auto p = x4::utf8_path(path);
    std::error_code ec;
    const auto size = std::filesystem::file_size(p, ec);
    if (ec || size > 64'000'000) throw x4::Error("cannot read " + path);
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

    if (!ctx.project) throw x4::Error("no project is open");
    if (x4::is_packed_extension(ctx.project->folder)) throw x4::Error("This mod is packed: unpack it in \"My mod\" to change it.");
    const auto& folder = ctx.project->folder;
    std::lock_guard lock(write_mutex);
    if (method == "ui.placeColour") {
        x4::UiColour c;
        c.r = params.value("r", 255), c.g = params.value("g", 255), c.b = params.value("b", 255), c.a = params.value("a", 255);
        c.glow = params.value("glow", 0.0);
        x4::write_project_files(*ctx.base, folder, x4::own_place_colour(store, params.value("place", std::string()), c));
    } else if (method == "ui.setPicture") {
        const auto picture = x4::decode_image(picture_file(params.value("path", std::string())));
        x4::write_picture(*ctx.base, folder, x4::replace_picture(store, params.value("name", std::string()), picture));
    } else if (method == "ui.resetPicture") {
        x4::write_picture(*ctx.base, folder, x4::reset_picture(store, params.value("name", std::string())));
    } else if (method == "ui.saveMenu") {
        x4::save_ui_menu(store, *ctx.base, folder, x4::read_ui_menu(params.at("menu").dump()), lang);
    } else if (method == "ui.removeMenu") {
        x4::remove_ui_menu(store, *ctx.base, folder, params.value("id", std::string()));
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
        return {{"error", {{"text", e.message.text}, {"args", e.message.args}}}};
    }
}

}  // namespace x4host
