#include "sky.h"

#include <cmath>
#include <optional>

#include "json_text.h"
#include "x4/entity.h"
#include "x4/error.h"
#include "x4/material.h"
#include "x4/message.h"
#include "x4/sky.h"
#include "x4/sky_json.h"

namespace x4host {

using nlohmann::json;

json handle_sky(const SkyContext& ctx, const std::string& method, const json& params) {
    const int lang = params.value("lang", x4::kEnglish);
    auto text = [&](const char* key) { return params.value(key, std::string()); };
    if (method == "sky.list") {
        json out = json::array();
        for (auto& s : x4::list_skies(ctx.store)) out.push_back(x4::sky_summary_json(ctx.store, s, lang));
        return out;
    }
    auto materials = [&] { return x4::MaterialLibrary::load(ctx.game); };
    if (method == "sky.read") return x4::sky_json(ctx.store, x4::read_sky(ctx.store, materials(), text("id")), lang);
    if (method == "sky.stars") {
        json out = json::array();
        for (auto& s : x4::sky_stars(ctx.store, text("id")))
            for (std::size_t i = 0; i < 6; ++i) out.push_back(i < 3 ? std::round(s[i] / 1000) : std::round(s[i] * 1000) / 1000);  // (kilometres)
        return out;
    }
    auto write = [&](const x4::SkyFiles& files) {
        if (ctx.store.project_folder().empty()) throw x4::Error("no project is open");
        x4::write_sky(ctx.base, ctx.store.project_folder(), files);
        ctx.reload();
        return json{{"id", files.id}, {"notes", messages_json(files.notes)}};
    };
    if (method == "sky.copy") return write(x4::copy_sky(ctx.store, text("like"), text("id"), text("title")));
    if (method == "sky.remove") return write(x4::remove_sky(ctx.store, text("id")));
    if (method == "sky.preview") {
        const auto changes = params.value("changes", json::object());
        std::optional<x4::SkyFiles> files;
        if (!changes.empty()) {
            const auto lib = materials();
            files = x4::edit_sky(ctx.store, lib, text("id"), x4::sky_changes(changes, x4::read_sky(ctx.store, lib, text("id"))));
        }
        json out = json::array();
        for (auto& w : x4::preview_sky(ctx.store, text("id"), files ? &*files : nullptr)) {
            json f = {{"path", w.path}, {"shown", w.shown}, {"mine", w.mine}, {"added", w.added}, {"taken", w.taken}, {"binary", w.binary}};
            if (!w.diff.empty()) f["diff"] = w.diff;
            out.push_back(std::move(f));
        }
        return out;
    }
    if (method == "sky.save") {
        const auto lib = materials();
        return write(x4::edit_sky(ctx.store, lib, text("id"), x4::sky_changes(params.value("changes", json::object()), x4::read_sky(ctx.store, lib, text("id")))));
    }
    if (method == "sky.add") return write(x4::add_to_sky(ctx.store, materials(), text("id"), x4::sky_addition(params.value("addition", json::object()))));
    throw x4::Error("unknown method " + method);
}

}  // namespace x4host
