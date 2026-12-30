#include "x4/sky_json.h"

#include <cmath>
#include <format>
#include <fstream>
#include <iterator>

#include <nlohmann/json.hpp>

#include "sky_places.h"
#include "x4/entity.h"
#include "x4/error.h"
#include "x4/files.h"
#include "x4/gamefs.h"
#include "x4/message.h"
#include "x4/scene.h"

namespace x4 {
namespace {

using json = nlohmann::json;

std::string hex(const std::array<int, 3>& c) { return std::format("#{:02x}{:02x}{:02x}", c[0], c[1], c[2]); }
std::array<int, 3> color(const json& j) {
    const auto s = j.get<std::string>();
    if (s.size() != 7 || s[0] != '#' || s.find_first_not_of("0123456789abcdefABCDEF", 1) != s.npos) throw Error("a colour is #rrggbb: " + s);
    return {std::stoi(s.substr(1, 2), nullptr, 16), std::stoi(s.substr(3, 2), nullptr, 16), std::stoi(s.substr(5, 2), nullptr, 16)};
}
Transform place(const json& j) {
    Transform t;
    if (j.contains("at")) t.pos = j.at("at").get<std::array<float, 3>>();
    if (j.contains("turn")) t.rot = j.at("turn").get<std::array<float, 4>>();
    float n = 0;
    for (float v : t.rot) n += v * v;
    if (!(n > 1e-6f) || !std::isfinite(n)) throw Error("a turn that is none");
    for (float& v : t.rot) v /= std::sqrt(n);
    return t;
}
std::vector<std::uint8_t> file(const json& j, const char* key) {
    const auto path = j.value(key, "");
    if (path.empty()) return {};
    const auto at = utf8_path(path);
    std::error_code ec;
    if (const auto size = std::filesystem::file_size(at, ec); !ec && size > 512u << 20) throw MessageError({L("The file is too large: %1"), {path}});
    std::ifstream in(at, std::ios::binary);
    if (!in) throw MessageError({L("The file cannot be opened: %1"), {path}});
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
template <class F>
auto checked(F f) {
    try {
        return f();
    } catch (const json::exception& e) {
        throw Error(std::string("the sky's changes: ") + e.what());
    }
}

}  // namespace

json sky_summary_json(const EntityStore& store, const SkySummary& s, int lang) {
    auto named = [&](const std::vector<std::string>& list) {
        auto out = json::array();
        for (auto& c : list) out.push_back({{"id", c}, {"name", store.readable(cluster_name(store, c), lang)}});
        return out;
    };
    return {{"id", s.id}, {"title", s.title}, {"own", s.own}, {"changed", s.changed}, {"like", s.like}, {"of", named(s.of)}, {"clusters", named(s.clusters)}};
}

json sky_json(const EntityStore& store, const Sky& s, int lang) {
    auto j = sky_summary_json(store, s, lang);
    j["file"] = s.file, j["stars"] = s.stars;
    auto parts = json::array();
    for (auto& p : s.parts) {
        json look = json::object();
        if (p.look.hue) look["hue"] = *p.look.hue;
        if (p.look.saturation) look["saturation"] = *p.look.saturation;
        if (p.look.brightness) look["brightness"] = *p.look.brightness;
        if (p.look.color) look["color"] = hex(*p.look.color);
        parts.push_back({{"id", p.id}, {"name", p.name}, {"parent", p.parent}, {"group", p.group}, {"kind", to_string(p.kind)}, {"materials", p.materials}, {"at", p.place.pos},
                         {"turn", p.place.rot}, {"middle", p.middle}, {"radius", p.radius}, {"moves", p.moves}, {"picture", p.picture}, {"look", std::move(look)}});
    }
    auto lights = json::array();
    for (auto& l : s.lights) lights.push_back({{"name", l.name}, {"sun", l.sun}, {"color", hex(l.color)}, {"intensity", l.intensity}, {"at", l.at}, {"lens", l.lens}});
    j["parts"] = std::move(parts), j["lights"] = std::move(lights);
    return j;
}

SkyChanges sky_changes(const json& j, const Sky& now) {
    return checked([&] {
        SkyChanges c;
        if (j.contains("title")) c.title = j.at("title").get<std::string>();
        const json none = json::object();
        auto each = [&](const char* key) -> const json& { return j.contains(key) ? j.at(key) : none; };
        for (auto& [id, p] : each("places").items()) c.places[id] = {place(p), p.value("scale", 1.0f)};
        for (auto& id : j.value("removed", std::vector<std::string>{})) c.removed.insert(id);
        for (auto& [id, l] : each("looks").items()) {
            SkyLook look;
            for (auto [name, to] : {std::pair("hue", &look.hue), {"saturation", &look.saturation}, {"brightness", &look.brightness}})
                if (l.contains(name)) {
                    *to = l.at(name).get<float>();
                    if (!std::isfinite(**to) || std::abs(**to) > 1000) throw Error("a look out of range");
                }
            if (l.contains("color")) look.color = color(l.at("color"));
            c.looks[id] = look;
        }
        for (auto& [id, path] : each("pictures").items()) c.pictures[id] = file({{"file", path}}, "file");
        for (auto& [name, l] : each("lights").items()) {
            SkyLight light;
            for (auto& x : now.lights)
                if (x.name == name) light = x;
            if (light.name.empty()) throw Error("the sky has no light " + name);
            if (l.contains("color")) light.color = color(l.at("color"));
            light.intensity = l.value("intensity", light.intensity), light.lens = l.value("lens", light.lens);
            if (l.contains("at")) light.at = l.at("at").get<std::array<float, 3>>();
            c.lights[name] = light;
        }
        c.no_stars = j.value("no_stars", false);
        return c;
    });
}

SkyAddition sky_addition(const json& j) {
    return checked([&] {
        using Kind = SkyAddition::Kind;
        SkyAddition a;
        const auto kind = j.value("kind", "");
        bool known = false;
        for (auto [name, k] : {std::pair("parts", Kind::Parts), {"planet", Kind::Planet}, {"picture", Kind::Picture}, {"backdrop", Kind::Backdrop}, {"model", Kind::Model}})
            if (kind == name) a.kind = k, known = true;
        if (!known) throw Error("what is added is parts, planet, picture, backdrop or model: " + kind);
        a.from = j.value("from", ""), a.parts = j.value("parts", std::vector<std::string>{}), a.name = j.value("name", kind), a.radius = j.value("radius", 0.0f);
        if (j.contains("at")) a.place = place(j);
        if (j.contains("atmosphere") && j.at("atmosphere").is_string() && !j.at("atmosphere").get<std::string>().empty()) a.atmosphere = color(j.at("atmosphere"));
        a.picture = file(j, "picture"), a.glow = file(j, "glow"), a.relief = file(j, "relief");
        if (a.kind == Kind::Model) a.model = std::make_shared<const GltfFile>(read_scene(utf8_path(j.at("model").get<std::string>())));
        else if (a.kind != Kind::Parts && a.picture.empty()) throw MessageError({L("Choose a picture first."), {}});
        return a;
    });
}

}  // namespace x4
