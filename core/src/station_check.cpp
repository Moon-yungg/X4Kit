// see x4/station_check.h
#include "x4/station_check.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <sstream>

#include "x4/error.h"
#include "x4/index.h"

namespace x4 {

namespace {

constexpr float kCell = 20;         // metres
constexpr int kMostAcross = 160;    // cubes along one side: a larger module gets larger cubes
constexpr std::size_t kMostCubes = 3'000'000;
constexpr std::size_t kMostSamples = 40'000'000;
constexpr double kUsualShare = 0.2;  // docs/MODELS.md, "Station plans": what the game's own stations stay below
constexpr double kDeep = 0.25;       // so much less is enough behind the other's outermost cubes: neighbours only touch

std::string lower(std::string_view s) {
    std::string out(s);
    for (auto& c : out)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return out;
}
std::vector<std::string> words(const char* text) {
    std::istringstream in(text);
    std::vector<std::string> out;
    for (std::string w; in >> w;) out.push_back(w);
    return out;
}
double number(const pugi::xml_attribute& a, double otherwise = 0) {
    const double v = a.as_double(otherwise);
    return std::isfinite(v) ? v : otherwise;
}
void add(std::vector<WareAmount>& to, const std::string& ware, double amount) {
    for (auto& w : to)
        if (w.ware == ware) return void(w.amount += amount);
    to.push_back({ware, amount});
}

}  // namespace

int Solid::at(const std::array<float, 3>& p) const {
    std::size_t at = 0, step = 1;
    for (std::size_t k = 0; k < 3; ++k) {
        const float c = std::floor((p[k] - from[k]) / cell);
        if (!(c >= 0 && c < static_cast<float>(size[k]))) return 0;
        at += static_cast<std::size_t>(c) * step;
        step *= static_cast<std::size_t>(size[k]);
    }
    return filled[at];
}

Solid make_solid(std::span<const Mesh> meshes, std::span<const Transform> places) {
    Solid s;
    Bounds all;
    std::vector<std::vector<std::array<float, 3>>> points(meshes.size());
    for (std::size_t i = 0; i < meshes.size(); ++i) {
        auto& m = meshes[i];
        for (std::size_t v = 0; v < m.vertex_count(); ++v) {
            auto p = places[i].apply({m.positions[3 * v], m.positions[3 * v + 1], m.positions[3 * v + 2]});
            if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2])) p = {0, 0, 0};
            all.add(p.data());
            points[i].push_back(p);
        }
    }
    if (all.empty) return s;
    float across = 0;
    for (std::size_t k = 0; k < 3; ++k) across = std::max(across, all.max[k] - all.min[k]);
    if (!(across < 1e6f)) return s;
    s.cell = std::max(kCell, across / kMostAcross);
    std::size_t cubes = 1;
    for (std::size_t k = 0; k < 3; ++k) {
        s.from[k] = all.min[k] - s.cell;  // (a rim of empty ones: from there the outside is filled)
        s.size[k] = static_cast<int>((all.max[k] - all.min[k]) / s.cell) + 3;
        cubes *= static_cast<std::size_t>(s.size[k]);
    }
    if (cubes > kMostCubes * 2) return Solid{};
    s.filled.assign(cubes, 0);
    auto cube = [&](const std::array<float, 3>& p) -> std::uint8_t& {
        std::size_t at = 0, step = 1;
        for (std::size_t k = 0; k < 3; ++k) {
            at += static_cast<std::size_t>(std::clamp(static_cast<int>((p[k] - s.from[k]) / s.cell), 1, s.size[k] - 2)) * step;  // (never the rim, where rounding may put the outermost points: below, neighbours are read without a check)
            step *= static_cast<std::size_t>(s.size[k]);
        }
        return s.filled[at];
    };
    std::size_t left = kMostSamples;
    for (std::size_t i = 0; i < meshes.size(); ++i) {
        auto& ix = meshes[i].indices;
        for (std::size_t t = 0; t + 2 < ix.size(); t += 3) {
            const auto &a = points[i][ix[t]], &b = points[i][ix[t + 1]], &c = points[i][ix[t + 2]];
            float longest = 0;
            for (std::size_t k = 0; k < 3; ++k) longest = std::max({longest, std::abs(a[k] - b[k]), std::abs(a[k] - c[k]), std::abs(b[k] - c[k])});
            int n = std::max(1, static_cast<int>(std::ceil(longest * 1.8f / s.cell)));
            const auto samples = static_cast<std::size_t>(n + 1) * static_cast<std::size_t>(n + 2) / 2;
            if (samples > left) n = 1;  // (a model of thousands of triangles all across it is no module)
            else left -= samples;
            for (int u = 0; u <= n; ++u)
                for (int v = 0; v <= n - u; ++v) {
                    const float x = static_cast<float>(u) / n, y = static_cast<float>(v) / n;
                    cube({a[0] + (b[0] - a[0]) * x + (c[0] - a[0]) * y, a[1] + (b[1] - a[1]) * x + (c[1] - a[1]) * y, a[2] + (b[2] - a[2]) * x + (c[2] - a[2]) * y}) = 1;
                }
        }
    }
    // what cannot be reached from outside is inside
    const std::size_t sx = static_cast<std::size_t>(s.size[0]), sy = static_cast<std::size_t>(s.size[1]), sz = static_cast<std::size_t>(s.size[2]);
    std::vector<std::size_t> todo{0};
    s.filled[0] = 2;
    while (!todo.empty()) {
        const auto at = todo.back();
        todo.pop_back();
        const std::size_t x = at % sx, y = at / sx % sy, z = at / (sx * sy);
        auto go = [&](bool there, std::size_t to) {
            if (there && s.filled[to] == 0) s.filled[to] = 2, todo.push_back(to);
        };
        go(x > 0, at - 1), go(x + 1 < sx, at + 1), go(y > 0, at - sx), go(y + 1 < sy, at + sx), go(z > 0, at - sx * sy), go(z + 1 < sz, at + sx * sy);
    }
    for (std::size_t i = 0; i < cubes; ++i) {
        s.filled[i] = s.filled[i] != 2;
        if (!s.filled[i]) continue;
        s.cubes.push_back({s.from[0] + (static_cast<float>(i % sx) + 0.5f) * s.cell, s.from[1] + (static_cast<float>(i / sx % sy) + 0.5f) * s.cell, s.from[2] + (static_cast<float>(i / (sx * sy)) + 0.5f) * s.cell});
    }
    // (the rim is empty: every filled one has all its neighbours)
    for (std::size_t i = 0; i < cubes; ++i)
        if (s.filled[i] && s.filled[i - 1] && s.filled[i + 1] && s.filled[i - sx] && s.filled[i + sx] && s.filled[i - sx * sy] && s.filled[i + sx * sy]) s.filled[i] = 2;
    return s;
}

Solid load_solid(const GameFs& fs, const AssetIndex& index, std::string_view macro) {
    for (const bool collision : {true, false}) {
        ModelOptions opt;
        opt.collision = collision;
        opt.lod = 3;
        const auto m = load_model(fs, index, macro, opt);
        std::vector<Mesh> meshes;
        std::vector<Transform> places;
        for (std::size_t i = 0; i < m.parts.size(); ++i) {
            auto& p = m.parts[i];
            if (!p.error.empty() || !m.meshes[i].vertex_count() || p.invisible || lower(p.name).starts_with("fx_") || lower(p.name).starts_with("anim_")) continue;  // (a pier's "bounding_box" is the 6 km its ships come in by)
            meshes.push_back(m.meshes[i]);
            places.push_back(p.world);
        }
        if (!meshes.empty()) return make_solid(meshes, places);
    }
    return {};
}

std::vector<Clash> find_clashes(std::span<const Solid* const> solids, std::span<const Transform> places, double least_share) {
    const double least = least_share < 0 ? kUsualShare : least_share;
    const std::size_t n = std::min(solids.size(), places.size());
    std::vector<Bounds> around(n);
    for (std::size_t i = 0; i < n; ++i) {
        if (!solids[i] || solids[i]->cubes.empty()) continue;
        auto& s = *solids[i];
        for (int corner = 0; corner < 8; ++corner) {
            std::array<float, 3> p{};
            for (std::size_t k = 0; k < 3; ++k) p[k] = s.from[k] + s.cell + (corner >> k & 1 ? static_cast<float>(s.size[k] - 2) * s.cell : 0);
            p = places[i].apply(p);
            around[i].add(p.data());
        }
    }
    std::vector<Clash> out;
    for (std::size_t a = 0; a < n; ++a)
        for (std::size_t b = a + 1; b < n; ++b) {
            if (around[a].empty || around[b].empty) continue;
            bool apart = false;
            for (std::size_t k = 0; k < 3; ++k) apart |= around[a].max[k] <= around[b].min[k] || around[b].max[k] <= around[a].min[k];
            if (apart) continue;
            auto room = [](const Solid& s) { return static_cast<double>(s.cubes.size()) * s.cell * s.cell * s.cell; };
            const bool first = room(*solids[a]) <= room(*solids[b]);
            const std::size_t small = first ? a : b, big = first ? b : a;
            const auto to = places[big].inverse() * places[small];
            std::size_t hits = 0, inside = 0;
            for (auto& c : solids[small]->cubes) {
                const int at = solids[big]->at(to.apply(c));
                hits += at > 0, inside += at > 1;
            }
            const double share = static_cast<double>(hits) / static_cast<double>(solids[small]->cubes.size());
            const double deep = static_cast<double>(inside) / static_cast<double>(solids[small]->cubes.size());
            if (hits && (share >= least || deep >= least * kDeep)) out.push_back({a, b, share * room(*solids[small]), share, deep});
        }
    return out;
}

WareBook::WareBook(const pugi::xml_node& wares) {
    for (auto w : wares.children("ware")) {
        by_id_.emplace_back(w.attribute("id").value(), w);
        for (auto c : w.children("component"))
            if (const auto ref = lower(c.attribute("ref").value()); !ref.empty()) by_macro_.emplace_back(ref, w);
    }
    auto first = [](auto& a, auto& b) { return a.first < b.first; };
    std::stable_sort(by_id_.begin(), by_id_.end(), first), std::stable_sort(by_macro_.begin(), by_macro_.end(), first);
}

namespace {
pugi::xml_node lookup(const std::vector<std::pair<std::string, pugi::xml_node>>& in, std::string_view key) {
    auto at = std::lower_bound(in.begin(), in.end(), key, [](auto& a, std::string_view k) { return a.first < k; });
    return at != in.end() && at->first == key ? at->second : pugi::xml_node();
}
// the way a ware is made that a module asks for, else the usual one, else the first
pugi::xml_node way_of(const pugi::xml_node& ware, std::string_view method) {
    for (std::string_view m : {method, std::string_view("default")})
        for (auto p : ware.children("production"))
            if (!m.empty() && m == p.attribute("method").value()) return p;
    return ware.child("production");
}
std::vector<WareAmount> needs_of(const pugi::xml_node& way) {
    std::vector<WareAmount> out;
    for (auto w : way.child("primary").children("ware")) add(out, w.attribute("ware").value(), std::max(0.0, number(w.attribute("amount"), 1)));
    return out;
}
}  // namespace

pugi::xml_node WareBook::find(std::string_view id) const { return lookup(by_id_, id); }
double WareBook::price(std::string_view ware) const { return std::max(0.0, number(find(ware).child("price").attribute("average"))); }
std::vector<WareAmount> WareBook::cost(std::string_view macro) const { return needs_of(way_of(lookup(by_macro_, lower(macro)), "")); }

std::vector<WareAmount> WareBook::eaten(std::string_view race) const {
    const auto way = way_of(find("workunit_busy"), race);
    const double seconds = number(way.attribute("time")), workers = number(way.attribute("amount"));
    if (seconds <= 0 || workers <= 0) return {};
    auto out = needs_of(way);
    for (auto& w : out) w.amount *= 3600 / seconds / workers;
    return out;
}

ModuleFacts WareBook::module(const GameFs& fs, const AssetIndex& index, std::string_view macro) const {
    ModuleFacts f;
    const auto ware = lookup(by_macro_, lower(macro));
    f.ware = ware.attribute("id").value();
    const auto built = way_of(ware, "");
    f.cost = needs_of(built);
    f.build_seconds = std::max(0.0, number(built.attribute("time")));
    const auto m = find_macro(fs, index, macro);
    if (!m) return f;
    const auto doc = read_index_file(fs, m->match.path);
    pugi::xml_node node;
    for (auto n : doc->document_element().children("macro"))
        if (lower(n.attribute("name").value()) == lower(macro)) node = n;
    f.cls = node.attribute("class").value();
    const auto p = node.child("properties");
    f.workers = std::max(0.0, number(p.child("workforce").attribute("max")));
    f.housing = std::max(0.0, number(p.child("workforce").attribute("capacity")));
    f.race = p.child("workforce").attribute("race").value();
    f.cargo = std::max(0.0, number(p.child("cargo").attribute("max")));
    f.cargo_kinds = words(p.child("cargo").attribute("tags").value());
    // one ware, or several in turn (the recyclers)
    const auto queue = p.child("production").child("queue");
    std::vector<std::pair<pugi::xml_node, pugi::xml_node>> turns;  // ware, way
    auto take = [&](const pugi::xml_node& n) {
        if (const auto w = find(n.attribute("ware").value())) turns.emplace_back(w, way_of(w, n.attribute("method").value()));
    };
    take(queue);
    for (auto i : queue.children("item")) take(i);
    double round = 0;
    for (auto& [w, way] : turns) round += std::max(0.0, number(way.attribute("time")));
    if (round <= 0) return f;
    for (auto& [w, way] : turns) {
        ModuleProduct made;
        made.ware = w.attribute("id").value();
        made.per_hour = std::max(0.0, number(way.attribute("amount"), 1)) * 3600 / round;
        for (auto e : way.child("effects").children("effect")) {
            const std::string_view type = e.attribute("type").value();
            if (type == "work") made.workers = number(e.attribute("product"));
            if (type == "sunlight") made.sunlight = true;
        }
        made.needs = needs_of(way);
        for (auto& n : made.needs) n.amount *= 3600 / round;
        f.products.push_back(std::move(made));
    }
    return f;
}

StationSums station_sums(const WareBook& book, std::span<const ModuleFacts* const> modules, std::span<const std::pair<std::string, double>> equipment) {
    StationSums s;
    std::map<std::string, StationSums::Flow> flows;
    std::map<std::string, double> homes, storage;
    for (auto* m : modules) {
        for (auto& w : m->cost) add(s.cost, w.ware, w.amount);
        s.build_seconds += m->build_seconds;
        s.workers += m->workers;
        s.housing += m->housing;
        if (m->housing > 0) homes[m->race] += m->housing;
        for (auto& k : m->cargo_kinds) storage[k] += m->cargo;
    }
    for (auto& [macro, count] : equipment)
        for (auto& w : book.cost(macro)) add(s.cost, w.ware, w.amount * count);
    for (auto& w : s.cost) s.cost_credits += w.amount * book.price(w.ware);
    // what workers add goes by the share of those needed that live here
    const double at_work = s.workers > 0 ? std::min(1.0, s.housing / s.workers) : 0;
    for (auto* m : modules)
        for (auto& p : m->products) {
            auto& f = flows[p.ware];
            f.made += p.per_hour * (1 + p.workers * at_work);
            f.sunlight |= p.sunlight;
            for (auto& n : p.needs) flows[n.ware].used += n.amount;
        }
    for (auto& [race, places] : homes)
        for (auto& w : book.eaten(race)) flows[w.ware].eaten += w.amount * places;
    for (auto& [ware, f] : flows) f.ware = ware, s.flows.push_back(f);
    std::sort(s.cost.begin(), s.cost.end(), [&](auto& a, auto& b) { return a.amount * book.price(a.ware) > b.amount * book.price(b.ware); });
    s.homes.assign(homes.begin(), homes.end());
    s.storage.assign(storage.begin(), storage.end());
    return s;
}

}  // namespace x4
