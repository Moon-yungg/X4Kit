// x4kit-cli ui: colours, pictures and own menus of the game's interface (docs/formats/ui.md)
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>

#include "commands.h"
#include "x4/catalog.h"
#include "x4/entity.h"
#include "x4/error.h"
#include "x4/ui.h"

namespace {

std::string read_all(const std::string& path) {
    std::ifstream f(x4::utf8_path(path), std::ios::binary);
    if (!f) throw x4::Error("cannot read " + path);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

x4::UiColour colour_of(const std::string& hex, const std::string& glow) {
    if ((hex.size() != 7 && hex.size() != 9) || hex[0] != '#' || hex.find_first_not_of("0123456789abcdefABCDEF", 1) != hex.npos)
        throw x4::Error("a colour is #rrggbb or #rrggbbaa: " + hex);
    auto part = [&](std::size_t at) { return static_cast<int>(std::strtol(hex.substr(at, 2).c_str(), nullptr, 16)); };
    x4::UiColour c{part(1), part(3), part(5), hex.size() == 9 ? part(7) : 255, 0};
    if (!glow.empty()) c.glow = std::strtod(glow.c_str(), nullptr);
    return c;
}

}  // namespace

int cmd_ui(const CommandLine& a, const x4::EntityStore& store, const x4::GameFs& base) {
    const std::string what = a.pos.size() > 1 ? a.pos[1] : "";
    const int lang = a.has("lang") ? std::atoi(a.get("lang").c_str()) : x4::kEnglish;
    auto project = [&] {
        if (a.projects.size() != 1) throw x4::Error("this needs exactly one --project <dir>");
        return a.projects[0];
    };
    if (what == "colour" && a.pos.size() == 4) {
        for (auto& w : x4::write_project_files(base, project(), x4::own_place_colour(store, a.pos[2], colour_of(a.pos[3], a.get("glow")))))
            std::cout << w.path << "\t" << w.ops << " ops\n";
        return 0;
    }
    if (what == "pictures") {
        for (auto& p : x4::ui_pictures(store)) {
            if (p.name.find(a.get("find")) == p.name.npos) continue;
            std::cout << (p.added ? "+" : p.replaced ? "*" : " ") << p.name << "\t" << p.width << "x" << p.height << "\t" << p.file << "\n";
        }
        return 0;
    }
    if (what == "picture" && a.pos.size() == 4) {
        const auto bytes = read_all(a.pos[3]);
        const auto files = x4::replace_picture(store, a.pos[2], x4::decode_image({reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()}), a.get("like"));
        x4::write_picture(base, project(), files);
        std::cout << files.file << "\t" << files.bytes.size() << " bytes\n";
        return 0;
    }
    if (what == "picture" && a.pos.size() == 3 && a.has("reset")) {
        x4::write_picture(base, project(), x4::reset_picture(store, a.pos[2]));
        return 0;
    }
    if (what == "music" && a.pos.size() == 4) {
        const auto bytes = read_all(a.pos[3]);
        const auto files = x4::add_music(store, a.pos[2], a.has("name") ? a.get("name") : a.pos[2], {reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()});
        x4::write_picture(base, project(), files);
        std::cout << files.file << "\t" << files.bytes.size() << " bytes\n";
        return 0;
    }
    if (what == "music" && a.pos.size() == 3 && a.has("reset")) {
        x4::write_picture(base, project(), x4::remove_music(store, a.pos[2]));
        return 0;
    }
    if (what == "menus") {
        for (auto& m : x4::project_menus(project()))
            std::cout << m.id << "\t" << store.readable(m.title, lang) << "\t" << m.rows.size() << " rows\t"
                      << x4::menu_event_name(store.project(), m.id) << "\n";
        return 0;
    }
    if (what == "menu" && a.pos.size() == 3 && a.has("from")) {
        auto m = x4::read_ui_menu(read_all(a.get("from")));
        m.id = a.pos[2];
        x4::save_ui_menu(store, base, project(), m, lang);
        std::cout << "saved " << m.id << "\n";
        return 0;
    }
    if (what == "menu" && a.pos.size() == 3 && a.has("remove")) {
        x4::remove_ui_menu(store, base, project(), a.pos[2]);
        return 0;
    }
    if (what == "menu" && a.pos.size() == 3) {
        for (auto& m : x4::project_menus(project()))
            if (m.id == a.pos[2]) {
                std::cout << x4::write_ui_menu(m);
                return 0;
            }
        throw x4::Error("the mod has no menu " + a.pos[2]);
    }
    if (what == "panels") {
        for (auto& p : x4::project_panels(project())) std::cout << p.id << "\t" << p.title << "\t" << p.items.size() << " parts\n";
        return 0;
    }
    if (what == "panel" && a.pos.size() == 3 && a.has("from")) {
        auto p = x4::read_ui_panel(read_all(a.get("from")));
        p.id = a.pos[2];
        x4::save_ui_panel(store, base, project(), p, lang);
        std::cout << "saved " << p.id << "\n";
        return 0;
    }
    if (what == "panel" && a.pos.size() == 3 && a.has("remove")) {
        x4::remove_ui_panel(store, base, project(), a.pos[2]);
        return 0;
    }
    if (what == "panel" && a.pos.size() == 3) {
        for (auto& p : x4::project_panels(project()))
            if (p.id == a.pos[2]) {
                std::cout << x4::write_ui_panel(p);
                return 0;
            }
        throw x4::Error("the mod has no panel " + a.pos[2]);
    }
    if (what == "values") {
        for (auto& v : x4::ui_panel_values()) std::cout << v.id << "\t" << v.label << (v.percent ? "\t(bar)" : "") << "\n";
        return 0;
    }
    if (what == "hud") {
        if (a.has("from")) x4::save_ui_hud(base, project(), x4::read_ui_hud(read_all(a.get("from"))).parts);
        const auto s = x4::hud_state(base, project());
        for (auto& p : x4::ui_hud_places()) {
            const auto it = std::find_if(s.hud.parts.begin(), s.hud.parts.end(), [&](auto& q) { return q.id == p.id; });
            const auto q = it != s.hud.parts.end() ? *it : x4::UiHudPart{p.id};
            std::cout << p.id << "\tx " << q.x << "\ty " << q.y << "\tscale " << q.scale << "\n";
        }
        if (s.stale) std::cout << "the game's script is another now: write the HUD again (--from)\n";
        if (!s.rival.empty()) std::cout << s.rival << " replaces the same script: only one of the two takes effect\n";
        return 0;
    }
    if (what == "pages") {
        for (auto& p : x4::ui_game_pages()) std::cout << p.id << "\t" << p.label << "\n";
        return 0;
    }
    throw x4::Error("usage: ui colour <place> #rrggbb[aa] [--glow G] | pictures [--find T] | picture <name> <file.png> | picture <name> --reset | "
                    "menus | menu <id> [--from file.json | --remove] | pages | panels | panel <id> [--from file.json | --remove] | values | hud [--from file.json]");
}
