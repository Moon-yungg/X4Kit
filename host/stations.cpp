// see stations.h
#include "stations.h"

#include <cmath>
#include <map>
#include <mutex>

#include "x4/error.h"
#include "x4/index.h"
#include "x4/catalog.h"
#include "x4/station.h"
#include "x4/station_check.h"

namespace x4host {

using nlohmann::json;

namespace {

// read once per load of the game: a check runs after every change of a plan
struct Known {
    std::mutex mutex;
    std::shared_ptr<const pugi::xml_document> wares;
    std::unique_ptr<x4::WareBook> book;
    std::map<std::string, x4::ModuleFacts> facts;
    std::map<std::string, x4::Solid> solids;
};
std::shared_ptr<Known> known_of(const std::shared_ptr<const x4::GameFs>& game) {
    static std::mutex mutex;
    static std::weak_ptr<const x4::GameFs> owner;
    static std::shared_ptr<Known> kept;
    std::lock_guard lock(mutex);
    if (owner.lock() != game || !kept) owner = game, kept = std::make_shared<Known>();
    return kept;
}

std::string utf8(const std::filesystem::path& p) {
    const auto u = p.u8string();
    return {u.begin(), u.end()};
}

json amounts(const std::vector<x4::WareAmount>& list) {
    json r = json::array();
    for (auto& w : list) r.push_back({{"ware", w.ware}, {"amount", w.amount}});
    return r;
}

json check(const ModelContext& ctx, const json& params) {
    const auto& asked = params.at("modules");
    if (!asked.is_array() || asked.size() > 2000) throw x4::Error("too many modules at once");
    auto known = known_of(ctx.game);
    std::lock_guard lock(known->mutex);
    if (!known->book) {
        known->wares = ctx.game->merge_xml("libraries/wares.xml").doc;
        known->book = std::make_unique<x4::WareBook>(known->wares->document_element());
    }
    std::vector<const x4::ModuleFacts*> modules;
    std::vector<const x4::Solid*> solids;
    std::vector<x4::Transform> places;
    for (auto& m : asked) {
        const auto macro = x4::normalize_path(m.value("macro", std::string()));
        auto [facts, fresh] = known->facts.try_emplace(macro);
        auto& solid = known->solids[macro];
        if (fresh) {
            try {
                facts->second = known->book->module(*ctx.game, *ctx.index, macro);
                solid = x4::load_solid(*ctx.game, *ctx.index, macro);
            } catch (const x4::Error&) {  // (a module of a mod that is gone: it counts for nothing)
            }
        }
        modules.push_back(&facts->second);
        solids.push_back(solid.cubes.empty() ? nullptr : &solid);
        x4::Transform t{m.value("at", std::array<float, 3>{}), m.value("turn", std::array<float, 4>{0, 0, 0, 1})};
        for (auto& v : t.pos) if (!std::isfinite(v)) v = 0;
        places.push_back(t);
    }
    std::vector<std::pair<std::string, double>> equipment;
    for (auto& e : params.value("equipment", json::array())) equipment.emplace_back(e.value("macro", std::string()), std::clamp(e.value("count", 1.0), 0.0, 1e4));
    const auto s = x4::station_sums(*known->book, modules, equipment);
    json flows = json::array(), homes = json::array(), storage = json::array(), clashes = json::array();
    for (auto& f : s.flows) flows.push_back({{"ware", f.ware}, {"made", f.made}, {"used", f.used}, {"eaten", f.eaten}, {"sunlight", f.sunlight}});
    for (auto& [race, places_there] : s.homes) homes.push_back({{"race", race}, {"places", places_there}});
    for (auto& [kind, volume] : s.storage) storage.push_back({{"kind", kind}, {"volume", volume}});
    for (auto& c : x4::find_clashes(solids, places)) clashes.push_back({c.a, c.b});
    return {{"cost", amounts(s.cost)}, {"credits", s.cost_credits}, {"seconds", s.build_seconds}, {"flows", std::move(flows)}, {"workers", s.workers},
            {"housing", s.housing}, {"homes", std::move(homes)}, {"storage", std::move(storage)}, {"clashes", std::move(clashes)}};
}

json saved(const ModelContext& ctx, const json& params) {
    json r = json::array();
    std::vector<std::filesystem::path> files;
    const auto asked = params.value("file", std::string());
    if (asked.empty()) files = x4::saved_plan_files();
    else files.push_back(x4::utf8_path(asked));
    for (auto& file : files) {
        json plans = json::array();
        std::string error;
        try {
            for (auto& p : x4::read_saved_plans(file, [&](std::string_view m) { return ctx.index->macros.resolve(m).has_value(); })) plans.push_back({{"id", p.id}, {"name", p.name}, {"modules", p.modules}, {"missing", p.missing}, {"extensions", p.extensions}});
        } catch (const x4::Error& e) {
            error = e.what();
        }
        r.push_back({{"file", utf8(file)}, {"plans", std::move(plans)}, {"error", error}});
    }
    return r;
}

}  // namespace

json handle_station(const ModelContext& ctx, const std::string& method, const json& params) {
    if (method == "station.check") return check(ctx, params);
    if (method == "station.saved") return saved(ctx, params);
    throw x4::Error("unknown method " + method);
}

}  // namespace x4host
