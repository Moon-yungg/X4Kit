#include "x4/report.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <optional>
#include <queue>
#include <set>
#include <utility>

#include "x4/entity.h"
#include "x4/error.h"
#include "x4/icons.h"
#include "x4/map.h"
#include "x4/map_edit.h"
#include "x4/model.h"

namespace x4 {

namespace {

using Type = ReportColumn::Type;

std::string lower(std::string_view s) {
    std::string out(s);
    for (auto& c : out)
        if (c >= 'A' && c <= 'Z') c += 32;
    return out;
}
std::optional<double> number(const std::string& s) {
    if (s.empty()) return {};
    char* end = nullptr;
    const double v = std::strtod(s.c_str(), &end);
    return end == s.c_str() || !std::isfinite(v) ? std::nullopt : std::optional(v);
}
const EntityKind& kind_of(const char* id) {
    auto k = find_entity_kind(id);
    if (!k) throw Error(std::string("no kind ") + id);
    return *k;
}
bool has_file(const EntityStore& store, const EntityKind& k) { return store.exists(k.file); }

ReportCell words(std::string s) { return {.text = std::move(s)}; }
ReportCell figure(std::optional<double> v) { return {.number = v}; }
ReportCell link(std::string kind, std::string id, std::string name) {
    if (name.empty()) name = id;
    return {.text = std::move(name), .kind = std::move(kind), .id = std::move(id)};
}
bool mine(const EntitySummary& s) { return s.modified || s.added; }

// what is usual in each group: the median of what the mod does not touch. A mod that makes a game of its own leaves only
// remains of the game's: where it brings most of a group, all of the group count
void set_usual(Report& r) {
    std::map<std::vector<std::string>, int> total, theirs;
    for (auto& row : r.rows) ++total[row.group], theirs[row.group] += !row.mine;
    std::map<std::pair<std::vector<std::string>, std::size_t>, std::vector<double>> seen;
    for (auto& row : r.rows)
        for (std::size_t i = 0; i < r.columns.size(); ++i)
            if (r.columns[i].compared && (!row.mine || theirs[row.group] * 2 < total[row.group]) && row.cells[i].number) seen[{row.group, i}].push_back(*row.cells[i].number);
    std::map<std::pair<std::vector<std::string>, std::size_t>, double> middle;
    for (auto& [key, v] : seen) {
        if (v.size() < 3) continue;  // (one or two of a kind say nothing about what is usual)
        std::sort(v.begin(), v.end());
        const auto n = v.size();
        middle[key] = n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2;
    }
    for (auto& row : r.rows)
        for (std::size_t i = 0; i < r.columns.size(); ++i)
            if (auto it = middle.find({row.group, i}); it != middle.end()) row.cells[i].usual = it->second;
}

// a table of some fields of a kind, cells by key
class Fields {
public:
    Fields(const EntityStore& store, const char* kind, std::vector<std::string> keys, int lang) : keys_(std::move(keys)), table_(store.table(kind_of(kind), keys_, lang)) {}
    const std::vector<EntityTable::Row>& rows() const { return table_.rows; }
    const EntityValue& at(const EntityTable::Row& r, std::string_view key) const {
        return r.values[static_cast<std::size_t>(std::find(keys_.begin(), keys_.end(), key) - keys_.begin())];
    }
    std::optional<double> num(const EntityTable::Row& r, std::string_view key) const { return number(at(r, key).text); }
    double or_zero(const EntityTable::Row& r, std::string_view key) const { return num(r, key).value_or(0); }

private:
    std::vector<std::string> keys_;
    EntityTable table_;
};

const char* choice_label(const EntityKind& k, const char* field, const std::string& value) {
    if (auto f = find_field(k, field))
        for (auto& c : f->choices)
            if (c.value == value) return find_field(k, field)->choices[static_cast<std::size_t>(&c - f->choices.data())].label.c_str();
    return "";
}

// --- balance

Report balance_ships(const EntityStore& store, int lang) {
    Report r{.id = "balance:ship"};
    r.columns = {{"name", L("Ship"), "", Type::Link},
                 {"price", L("Average price"), L("Cr"), Type::Number, true, L("The reference price of the economy.")},
                 {"hull", L("Hull"), L("MJ"), Type::Number, true, L("Damage the ship takes before it is destroyed.")},
                 {"speed", L("Top speed"), L("m/s"), Type::Number, true, L("With the usual engine of its size: the median thrust of all engines on sale.")},
                 {"turrets", L("Turrets"), "", Type::Number, true, L("How many places for turrets the hull has.")},
                 {"weapons", L("Weapons"), "", Type::Number, true, L("How many places for weapons of the pilot the hull has.")},
                 {"shields", L("Shield generators"), "", Type::Number, true, L("How many places for shield generators the hull has, those of turret groups included.")},
                 {"hull_price", L("Hull for 1,000 Cr"), L("MJ"), Type::Number, true, L("How much hull the buyer gets for the money: higher is better value.")}};
    r.notes = {L("Usual is the median of the game's ships of the same size and role. A percentage says how far a ship is from it."), L("Where your mod brings most of a class, its own count for the median, too.")};
    // the usual thrust by size
    std::map<std::string, std::vector<double>> thrusts;
    Fields engines(store, "engine", {"thrust_forward"}, lang);
    for (auto& e : engines.rows())
        if (auto t = engines.num(e, "thrust_forward"); t && *t > 0) thrusts[e.summary.group_name].push_back(*t);
    std::map<std::string, double> thrust;
    for (auto& [size, v] : thrusts) {
        std::sort(v.begin(), v.end());
        thrust[size] = v[v.size() / 2];
    }
    const auto& kind = kind_of("ship");
    Fields ships(store, "ship", {"purpose", "price_average", "hull", "drag_forward"}, lang);
    for (auto& s : ships.rows()) {
        std::map<std::string, int> places;
        try {
            if (auto d = store.read(kind, s.summary.id, lang))
            {
                const auto mounts = d->values.find("mounts");
                // (an imported ship has no such list on its page)
                if (mounts == d->values.end())
                    for (auto& s : equipment_slots(store.game(), store.index(), d->macro).slots) ++places[s.kind];
                else for (auto& m : mounts->second.rows)
                    for (auto w : {"engine", "turret", "weapon", "shield"})
                        if ((" " + (m.contains("tags") ? m.at("tags").text : std::string()) + " ").find(std::string(" ") + w + " ") != std::string::npos) {
                            ++places[w];
                            break;
                        }
            }
        } catch (const Error&) {  // a ship whose files cannot be read has its price at least
        }
        const auto price = ships.num(s, "price_average"), hull = ships.num(s, "hull"), drag = ships.num(s, "drag_forward");
        std::optional<double> speed;
        if (auto t = thrust.find(s.summary.group_name); t != thrust.end() && drag && *drag > 0 && places["engine"]) speed = t->second * places["engine"] / *drag;
        ReportRow row{.id = s.summary.id, .group = {s.summary.group_name, choice_label(kind, "purpose", ships.at(s, "purpose").text)}, .mine = mine(s.summary)};
        row.cells = {link("ship", s.summary.id, s.summary.name), figure(price), figure(hull), figure(speed), figure(places["turret"]), figure(places["weapon"]), figure(places["shield"]),
                     figure(price && *price > 0 && hull ? std::optional(*hull / *price * 1000) : std::nullopt)};
        r.rows.push_back(std::move(row));
    }
    set_usual(r);
    return r;
}

bool is_turret(const EntityStore& store, const EntitySummary& gun) {
    if ((gun.id + " " + gun.macro).find("turret_") != std::string::npos) return true;
    const auto m = find_macro(store.game(), store.index(), gun.macro);
    return m && m->info.cls.ends_with("turret");
}

Report balance_weapons(const EntityStore& store, int lang) {
    Report r{.id = "balance:weapon"};
    r.columns = {{"name", L("Weapon"), "", Type::Link},
                 {"price", L("Average price"), L("Cr"), Type::Number, true, L("The reference price of the economy.")},
                 {"dps", L("Damage per second"), L("MJ/s"), Type::Number, true, L("Against shields and hull together, without pauses for cooling.")},
                 {"damage", L("Damage of a shot"), L("MJ"), Type::Number, true, L("All projectiles of one shot together, against shields and hull.")},
                 {"range", L("Range"), L("m"), Type::Number, true, L("How far a shot reaches.")},
                 {"rotation", L("Turn rate"), L("°/s"), Type::Number, true, L("How fast the weapon turns to its target. Higher helps against small, agile ships.")},
                 {"hull", L("Hull"), L("MJ"), Type::Number, true, L("Damage the weapon takes before it is destroyed.")}};
    r.notes = {L("Usual is the median of the game's weapons of the same size and kind. A percentage says how far a weapon is from it."), L("Where your mod brings most of a class, its own count for the median, too.")};
    Fields w(store, "weapon", {"price_average", "rotation", "hull", "shot_damage", "shot_shield", "shot_hull", "area_damage", "area_shield", "area_hull", "missile_damage",
                               "missile_shield", "missile_hull", "shot_rate", "shot_time", "shot_clip", "shot_clip_reload", "shot_charge", "shot_range", "shot_speed", "shot_lifetime", "missile_range",
                               "shot_amount", "shot_barrels", "missile_amount", "missile_barrels", "shot_noshield", "shot_beam"}, lang);
    for (auto& s : w.rows()) {
        auto v = [&](const char* key) { return w.or_zero(s, key); };
        const bool missile = w.num(s, "missile_damage").has_value();
        // as the page counts it (frontend/src/play.ts fireOf, docs/formats/flight.md)
        const auto& attached = w.at(s, "shot_beam").text;
        const bool beam = attached == "1" || attached == "true";
        const double life = w.num(s, "shot_lifetime").value_or(1);
        const double shield = v("area_shield") + v(missile ? "missile_shield" : "shot_shield"), bare = missile ? 0 : v("shot_noshield");
        double damage = v("area_damage") + v("area_hull") + v(missile ? "missile_damage" : "shot_damage") + v(missile ? "missile_hull" : "shot_hull") + std::max(shield, bare);
        if (beam) damage *= life;
        double barrels = v(missile ? "missile_barrels" : "shot_barrels");
        if (barrels > 1)  // (no more of them fire than it has muzzles, X4.exe 9.00 `81f910`)
            if (auto d = store.read(kind_of("weapon"), s.summary.id, lang))
                if (auto n = count_muzzles(store.game(), store.index(), d->macro)) barrels = std::min<double>(barrels, *n);
        damage *= std::max(1.0, v(missile ? "missile_amount" : "shot_amount")) * std::max(1.0, barrels);
        auto per = [](double x) { return x > 0 ? 1 / x : 0; };
        double pause = v("shot_time");
        if (pause <= 0) pause = per(w.num(s, "shot_rate").value_or(1));  // (a weapon's own reload time counts for nothing, X4.exe 9.00)
        if (beam) pause = std::max(pause, life);
        const double charge = std::max(0.0, v("shot_charge")), between = pause;
        pause += charge;
        double shots = per(pause);
        if (const double clip = v("shot_clip"), reload = v("shot_clip_reload"); clip > 0 && reload > 0) shots = clip / ((clip - 1) * pause + std::max(between, reload) + charge);
        const double range = missile ? v("missile_range") : v("shot_range") > 0 && (beam || v("shot_speed") <= 0) ? v("shot_range") : v("shot_speed") * life;
        auto some = [](double x) { return x > 0 ? std::optional(x) : std::nullopt; };
        ReportRow row{.id = s.summary.id, .group = {s.summary.group_name, is_turret(store, s.summary) ? L("Turrets") : L("Weapons")}, .mine = mine(s.summary)};
        row.cells = {link("weapon", s.summary.id, s.summary.name), figure(w.num(s, "price_average")), figure(some(damage * shots)), figure(some(damage)), figure(some(range)),
                     figure(w.num(s, "rotation")), figure(w.num(s, "hull"))};
        r.rows.push_back(std::move(row));
    }
    set_usual(r);
    return r;
}

// shields and engines: their own values as they are
Report balance_plain(const EntityStore& store, const char* kind, std::vector<ReportColumn> columns, int lang) {
    Report r{.id = std::string("balance:") + kind, .columns = std::move(columns)};
    r.notes = {L("Usual is the median of the game's equipment of the same size. A percentage says how far a part is from it."), L("Where your mod brings most of a class, its own count for the median, too.")};
    std::vector<std::string> keys;
    for (std::size_t i = 1; i < r.columns.size(); ++i) keys.push_back(r.columns[i].key);
    Fields f(store, kind, keys, lang);
    for (auto& s : f.rows()) {
        ReportRow row{.id = s.summary.id, .group = {s.summary.group_name}, .mine = mine(s.summary)};
        // (thrusters steer and push nothing forward)
        if (std::string_view(kind) == "engine") row.group.push_back(f.num(s, "thrust_forward") ? L("Engines") : L("Thrusters"));
        row.cells.push_back(link(kind, s.summary.id, s.summary.name));
        for (auto& k : keys) row.cells.push_back(figure(f.num(s, k)));
        r.rows.push_back(std::move(row));
    }
    set_usual(r);
    return r;
}

// --- economy

Report economy(const EntityStore& store, int lang) {
    Report r{.id = "economy"};
    r.columns = {{"name", L("Ware"), "", Type::Link},
                 {"price", L("Average price"), L("Cr"), Type::Number, false, L("The reference price of the economy.")},
                 {"inputs", L("Ingredients, bought"), L("Cr"), Type::Number, false, L("What the ingredients of one unit cost at their average prices.")},
                 {"profit", L("Profit"), "", Type::Percent, false, L("What is left of the price once the ingredients are paid.")},
                 {"chain", L("Cost of the whole chain"), L("Cr"), Type::Number, false, L("Everything made by oneself, down to what is mined: only the raw materials are paid.")},
                 {"hourly", L("Profit per hour"), L("Cr"), Type::Number, false, L("Of one production line, without a workforce, all ingredients bought.")},
                 {"made", L("Modules that make it"), "", Type::Number, false, L("How many production modules of the game and the mods can make it. 0: no station can.")},
                 {"used", L("Recipes that need it"), "", Type::Number, false, L("How many wares, ships and other goods have it among their ingredients.")},
                 {"hint", L("Worth a look"), "", Type::Text, false, L("What may be wrong with this ware, e.g. that no module makes it.")}};
    r.notes = {L("At average prices and by the usual recipe; a workforce and sunlight are not counted.")};
    struct Recipe {
        double amount = 0, time = 0;
        std::vector<std::pair<std::string, double>> needs;
    };
    struct Ware {
        double price = 0;
        bool mined = false, known = false;
        std::optional<Recipe> recipe;
        int used = 0;
    };
    std::map<std::string, Ware> wares;
    const auto doc = store.document("libraries/wares.xml");
    for (auto n : doc->document_element().children("ware")) {
        auto& w = wares[n.attribute("id").value()];
        w.known = true;
        w.price = n.child("price").attribute("average").as_double();
        w.mined = (" " + std::string(n.attribute("tags").value()) + " ").find(" minable ") != std::string::npos;
        std::set<std::string> needs;
        for (auto p : n.children("production")) {
            Recipe made{p.attribute("amount").as_double(1), p.attribute("time").as_double(), {}};
            for (auto i : p.child("primary").children("ware")) {
                made.needs.emplace_back(i.attribute("ware").value(), i.attribute("amount").as_double());
                needs.insert(i.attribute("ware").value());
            }
            const std::string_view method = p.attribute("method").value();
            if (made.amount > 0 && (!w.recipe || method == "default")) w.recipe = std::move(made);
        }
        for (auto& i : needs) ++wares[i].used;
    }
    std::map<std::string, int> modules;
    {
        Fields m(store, "module", {"produces"}, lang);
        for (auto& row : m.rows())
            if (auto& id = m.at(row, "produces").text; !id.empty()) ++modules[id];
    }
    std::map<std::string, std::optional<double>> chains;
    std::set<std::string> open;
    std::function<std::optional<double>(const std::string&)> chain = [&](const std::string& id) -> std::optional<double> {
        if (auto it = chains.find(id); it != chains.end()) return it->second;
        const auto& w = wares[id];
        if (!w.known) return {};
        if (w.mined || !w.recipe) return w.price > 0 ? std::optional(w.price) : std::nullopt;
        if (open.size() > 64 || !open.insert(id).second) return {};  // (a ware that needs itself, over whatever detour)
        std::optional<double> sum = 0;
        for (auto& [i, n] : w.recipe->needs) {
            auto c = chain(i);
            sum = c && sum ? std::optional(*sum + *c * n) : std::nullopt;
        }
        open.erase(id);
        return chains[id] = sum ? std::optional(*sum / w.recipe->amount) : std::nullopt;
    };
    const auto& kind = kind_of("ware");
    for (auto& s : store.list(kind, lang)) {
        const auto& w = wares[s.id];
        ReportRow row{.id = s.id, .group = {s.group_name}, .mine = mine(s)};
        std::optional<double> inputs, profit, hourly;
        if (w.recipe && !w.mined) {
            double sum = 0;
            bool all = true;  // (an ingredient without a price makes no cheap ware, but one that cannot be told)
            for (auto& [i, n] : w.recipe->needs) sum += wares[i].price * n, all &= wares[i].price > 0;
            if (all) inputs = sum / w.recipe->amount;
            if (inputs && w.price > 0) profit = (w.price - *inputs) / w.price * 100;
            if (inputs && w.price > 0 && w.recipe->time > 0) hourly = (w.price - *inputs) * w.recipe->amount / w.recipe->time * 3600;
        }
        const int made = modules.contains(s.id) ? modules[s.id] : 0;
        ReportCell hint;
        if (!w.mined && w.used && !made) hint.labels.push_back(w.recipe ? L("Needed, but no module makes it") : L("Needed, but there is no recipe"));
        if (profit && *profit < 0) hint.labels.push_back(L("Costs more than it brings"));
        if (!w.used && made) hint.labels.push_back(L("Made, but no recipe needs it"));
        for (auto& [i, n] : w.recipe ? w.recipe->needs : std::vector<std::pair<std::string, double>>())
            if (!wares[i].known) {
                hint.labels.push_back(L("An ingredient does not exist"));
                break;
            }
        row.cells = {link("ware", s.id, s.name), figure(w.price > 0 ? std::optional(w.price) : std::nullopt), figure(inputs), figure(profit),
                     figure(w.recipe && !w.mined ? chain(s.id) : std::nullopt), figure(hourly), figure(made), figure(w.used), std::move(hint)};
        r.rows.push_back(std::move(row));
    }
    return r;
}

// --- factions and sectors

GalaxyMap galaxy_of(const EntityStore& store, int lang, std::string_view wanted, Report& r) {
    auto open = [&](const std::string& p) { return store.document(p); };
    r.galaxies = galaxies_of(store.index(), open);
    r.galaxy = chosen_galaxy(r.galaxies, wanted);
    return load_map(store.index(), open, [&](std::string_view s) { return store.readable(s, lang); }, r.galaxy);
}
std::string joined(const std::vector<std::string>& v) {
    std::string out;
    for (auto& s : v) out += (out.empty() ? "" : ", ") + s;
    return out;
}

Report factions(const EntityStore& store, int lang, std::string_view galaxy) {
    Report r{.id = "factions"};
    r.columns = {{"name", L("Faction"), "", Type::Link},
                 {"sectors", L("Sectors"), "", Type::Number, false, L("Where most of the stations placed at the start are theirs. A defence station counts ten times.")},
                 {"stations", L("Stations at the start"), "", Type::Number, false, L("How many stations the faction owns when a new game begins.")},
                 {"yards", L("Shipyards and wharfs"), "", Type::Number, false, L("How many of these stations build ships. Without one, a faction cannot replace what it loses by itself.")},
                 {"ships", L("Ships by jobs"), "", Type::Number, false, L("The most its jobs keep flying in the whole galaxy, without escorts.")},
                 {"war", L("Warships among them"), "", Type::Number, false, L("How many of these ships are military ones.")},
                 {"enemies", L("Enemies"), "", Type::Text, false, L("Who begins as an enemy of the faction: they attack each other.")},
                 {"friends", L("Friends"), "", Type::Text, false, L("Who begins on good terms with the faction.")}};
    r.notes = {L("As a game starts: what factions build and conquer later is not in the game's files."),
               L("Enemies stand at -10 or lower with the faction, friends at 10 or higher.")};
    struct Sum {
        int sectors = 0, stations = 0, yards = 0;
        double ships = 0, war = 0;
    };
    std::map<std::string, Sum> sums;
    for (auto& c : galaxy_of(store, lang, galaxy, r).clusters)
        for (auto& s : c.sectors) {
            if (!s.owner.empty()) ++sums[s.owner].sectors;
            for (auto& st : s.stations) {
                ++sums[st.owner].stations;
                sums[st.owner].yards += st.type == "shipyard" || st.type == "wharf";
            }
        }
    Fields jobs(store, "job", {"faction", "ship_faction", "disabled", "quota_galaxy", "ship_tags", "subordinate"}, lang);
    for (auto& j : jobs.rows()) {
        auto on = [&](const char* key) { return jobs.at(j, key).text == "1" || jobs.at(j, key).text == "true"; };
        if (on("disabled") || on("subordinate")) continue;
        const double n = jobs.or_zero(j, "quota_galaxy");
        auto& sum = sums[jobs.at(j, "faction").text];
        sum.ships += n;
        const auto& tags = jobs.at(j, "ship_tags").text;
        if (tags.find("military") != std::string::npos) sum.war += n;
    }
    const auto& kind = kind_of("faction");
    for (auto& s : store.list(kind, lang)) {
        const auto d = store.read(kind, s.id, lang);
        std::vector<std::string> enemies, friends;
        if (d)
            for (auto& rel : d->values.at("relations").rows) {
                const auto v = number(rel.at("relation").text);
                const auto& f = rel.at("faction");
                if (!v || f.text == s.id) continue;
                if (std::abs(*v) < 0.01) continue;
                auto& side = *v < 0 ? enemies : friends;
                // (three factions are called "Criminal")
                if (const auto& name = f.display.empty() ? f.text : f.display; std::find(side.begin(), side.end(), name) == side.end()) side.push_back(name);
            }
        const auto& sum = sums[s.id];
        ReportRow row{.id = s.id, .mine = mine(s)};
        row.cells = {link("faction", s.id, s.name), figure(sum.sectors), figure(sum.stations), figure(sum.yards), figure(sum.ships), figure(sum.war), words(joined(enemies)), words(joined(friends))};
        r.rows.push_back(std::move(row));
    }
    return r;
}

Report universe(const EntityStore& store, int lang, std::string_view galaxy) {
    Report r{.id = "universe"};
    r.columns = {{"name", L("Sector"), "", Type::Link},
                 {"owner", L("Owner"), "", Type::Link, false, L("Whose sector it is at the start, judged by the stations there; a defence station counts for ten.")},
                 {"sunlight", L("Sunlight"), "", Type::Percent, false, L("How much energy solar power plants make here; 100 % is normal.")},
                 {"security", L("Security"), "", Type::Percent, false, L("How safe the sector is, from 0 to 100 %. Higher means fewer random attacks on the player.")},
                 {"stations", L("Stations at the start"), "", Type::Number, false, L("How many stations stand here when a new game begins.")},
                 {"kinds", L("Resources"), "", Type::Number, false, L("How many different wares can be mined here.")},
                 {"resources", L("What can be mined"), "", Type::Text, false, L("The wares miners find here.")},
                 {"shipyard", L("Jumps to a shipyard"), "", Type::Number, false, L("Gates and superhighways on the way to the nearest shipyard, which builds large ships. 0: there is one in the sector.")},
                 {"wharf", L("Jumps to a wharf"), "", Type::Number, false, L("Gates and superhighways on the way to the nearest wharf, which builds small and medium ships. 0: there is one in the sector.")},
                 {"trade", L("Jumps to a trading station"), "", Type::Number, false, L("Gates and superhighways on the way to the nearest trading station. 0: there is one in the sector.")}};
    r.notes = {L("Jumps count gates and superhighways to the nearest one placed at the start, whoever owns it. Empty: none can be reached."),
               L("As a game starts: what factions build and conquer later is not in the game's files.")};
    const auto map = galaxy_of(store, lang, galaxy, r);
    std::map<std::string, std::vector<std::string>> next;
    for (auto& l : map.links) next[lower(l.from)].push_back(lower(l.to)), next[lower(l.to)].push_back(lower(l.from));
    auto distances = [&](const char* type) {
        std::map<std::string, int> far;
        std::queue<std::string> q;
        for (auto& c : map.clusters)
            for (auto& s : c.sectors)
                if (std::any_of(s.stations.begin(), s.stations.end(), [&](auto& st) { return st.type == type; }) && far.emplace(lower(s.macro), 0).second) q.push(lower(s.macro));
        while (!q.empty()) {
            const auto at = q.front();
            q.pop();
            for (auto& n : next[at])
                if (far.emplace(n, far[at] + 1).second) q.push(n);
        }
        return far;
    };
    const auto yard = distances("shipyard"), wharf = distances("wharf"), trade = distances("tradingstation");
    std::map<std::string, std::string> wares, owners;
    for (auto& w : store.list(kind_of("ware"), lang)) wares[w.id] = w.name;
    for (auto& f : map.factions) owners[f.id] = f.name;
    std::set<std::string> touched;
    for (auto& s : store.list(kind_of("sector"), lang))
        if (mine(s)) touched.insert(lower(s.id));
    for (auto& c : map.clusters)
        for (auto& s : c.sectors) {
            std::set<std::string> found;
            for (auto& m : s.resources) found.insert(wares.contains(m.ware) ? wares[m.ware] : m.ware);
            auto far = [&](const std::map<std::string, int>& of) {
                auto it = of.find(lower(s.macro));
                return figure(it == of.end() ? std::nullopt : std::optional<double>(it->second));
            };
            ReportRow row{.id = s.macro, .mine = touched.contains(lower(s.macro))};
            row.cells = {link("sector", s.macro, s.name), s.owner.empty() ? ReportCell{} : link("faction", s.owner, owners[s.owner]), figure(s.sunlight * 100), figure(s.security * 100),
                         figure(static_cast<double>(s.stations.size())), figure(static_cast<double>(found.size())), words(joined({found.begin(), found.end()})), far(yard), far(wharf), far(trade)};
            r.rows.push_back(std::move(row));
        }
    return r;
}

}  // namespace

const std::vector<std::string>& report_ids() {
    static const std::vector<std::string> ids = {"balance:ship", "balance:weapon", "balance:shield", "balance:engine", "economy", "factions", "universe"};
    return ids;
}

Report make_report(const EntityStore& store, std::string_view id, int lang, std::string_view galaxy) {
    if (id == "balance:ship") return balance_ships(store, lang);
    if (id == "balance:weapon") return balance_weapons(store, lang);
    if (id == "balance:shield")
        return balance_plain(store, "shield", {{"name", L("Shield generator"), "", Type::Link}, {"price_average", L("Average price"), L("Cr"), Type::Number, true, L("The reference price of the economy.")}, {"capacity", L("Capacity"), L("MJ"), Type::Number, true, L("Damage the full shield absorbs before the hull is hit.")},
                                               {"rate", L("Recharge rate"), L("MW"), Type::Number, true, L("How fast the shield fills up once it recharges.")}, {"delay", L("Recharge delay"), L("s"), Type::Number, true, L("The time without damage before the shield recharges.")}}, lang);
    if (id == "balance:engine")
        return balance_plain(store, "engine", {{"name", L("Engine"), "", Type::Link}, {"price_average", L("Average price"), L("Cr"), Type::Number, true, L("The reference price of the economy.")}, {"thrust_forward", L("Forward thrust"), L("kN"), Type::Number, true, L("More thrust makes the ship faster and lets it speed up sooner.")},
                                               {"boost_thrust", L("Boost thrust factor"), "", Type::Number, true, L("How many times its usual top speed a ship reaches while boosting.")}, {"travel_thrust", L("Travel thrust factor"), "", Type::Number, true, L("How many times its usual top speed a ship reaches with the travel drive.")},
                                               {"travel_charge", L("Travel drive charge time"), L("s"), Type::Number, true, L("How long the travel drive charges before the ship speeds up. Shorter is better.")}}, lang);
    if (id == "economy") return economy(store, lang);
    if (id == "factions") return factions(store, lang, galaxy);
    if (id == "universe") return universe(store, lang, galaxy);
    throw Error("no report " + std::string(id));
}

// --- gaps -----------------------------------------------------------------------------------------------------------------

namespace {

// the text ids of the mod's own text files, by language; 0 is the file for every language (t/0001.xml)
std::map<int, std::set<TextKey>> own_texts(const EntityStore& store) {
    std::map<int, std::set<TextKey>> out;
    // a file for every language stands among the mod's own files: the game has none (TextDb::load)
    const auto neutral = "extensions/" + normalize_path(store.project_dir()) + "/t/0001.xml";
    for (auto& [path, vf] : store.game().files()) {
        if (path != neutral && !(path.starts_with("t/0001-l") && path.ends_with(".xml"))) continue;
        const int lang = path == neutral ? 0 : std::atoi(path.c_str() + 8);
        std::vector<FileRef> files = vf.patches;
        if (vf.base) files.push_back(*vf.base);
        for (auto& f : files) {
            if (f.owner != store.project()) continue;
            const auto bytes = store.game().read(f);
            pugi::xml_document doc;
            if (!doc.load_buffer(bytes.data(), bytes.size())) continue;  // (a file that is no XML is told by the check of the patches)
            for (auto n : doc.select_nodes("//page"))
                for (auto t : n.node().children("t")) out[lang].insert({n.node().attribute("id").as_uint(), t.attribute("id").as_uint()});
            // <add sel="/language/page[@id='20101']"><t id=…: single texts into a page of the game
            for (auto n : doc.select_nodes("//add[t]")) {
                const std::string sel = n.node().attribute("sel").value();
                const auto at = sel.find("@id");
                const auto digit = at == sel.npos ? sel.npos : sel.find_first_of("0123456789", at);
                if (digit == sel.npos) continue;
                for (auto t : n.node().children("t")) out[lang].insert({static_cast<std::uint32_t>(std::strtoul(sel.c_str() + digit, nullptr, 10)), t.attribute("id").as_uint()});
            }
        }
    }
    return out;
}

const std::set<std::string_view> kSold = {"ship", "weapon", "shield", "engine", "module"};

}  // namespace

// what the project took out while others still name it
static void find_left_behind(const EntityStore& store, int lang, const ScriptsNaming& scripts, const std::vector<ProjectChange>& changes, std::vector<Finding>& out) {
    std::set<std::pair<std::string, std::string>> seen;
    for (auto& c : changes) {
        if (c.action != "removed" || !seen.emplace(c.kind, c.id).second) continue;
        std::string kind = c.kind, id = c.id;
        if (kind == "clusterposition") {  // the cluster at that place
            const auto galaxy = store.document("maps/xu_ep2_universe/galaxy.xml", false);
            kind = "cluster";
            id.clear();  // (compared, not put into an XPath: a name may hold a quote)
            for (auto n : galaxy->select_nodes("//connection"))
                if (c.id == n.node().attribute("name").value()) id = n.node().child("macro").attribute("ref").value();
            if (id.empty()) continue;
        }
        if (!find_entity_kind(kind)) continue;
        const auto all = store.uses(kind, id, lang);
        std::size_t n = 0;
        for (auto& u : all.uses) n += !u.minor && !(u.by_macro && all.macro_stays);
        if (scripts) n += scripts(kind, id);
        if (n) out.push_back({true, kind, id, c.name, {L("Your mod removes it, but other things still name it."), {}}, {}, n});
    }
}

namespace {

// Entries the project adds beside a neighbour (`pos="after"`) that only a DLC or another mod brings, which it does not require:
// the game leaves them out for a player without that one. By file: the attributes' values of such an entry -> whose neighbour
class HungEntries {
public:
    explicit HungEntries(const EntityStore& store) : store_(store) {
        for (auto& e : store.game().load_order())
            if (e.id == store.project())
                for (auto& d : e.dependencies)
                    if (!d.optional && !d.id.empty()) sure_.insert(d.id);
        sure_.insert(store.project());
        // (a DLC a required mod requires itself)
        for (bool more = true; more;) {
            more = false;
            for (auto& e : store.game().load_order())
                if (e.id != store.project() && sure_.contains(e.id))
                    for (auto& d : e.dependencies)
                        if (!d.optional && !d.id.empty()) more = sure_.insert(d.id).second || more;
        }
    }
    // the extension's id, empty when the entry is there for everybody
    std::string on(const std::string& path, const std::string& attribute, const std::string& value) {
        auto [it, fresh] = files_.try_emplace(path);
        if (fresh) read(path, it->second);
        auto found = it->second.find({attribute, value});
        return found == it->second.end() ? std::string() : found->second;
    }

private:
    using Hung = std::map<std::pair<std::string, std::string>, std::string>;
    void read(const std::string& path, Hung& out) {
        const auto* file = store_.game().find(path);
        if (!file || !file->base) return;
        try {
            const FileRef* mine = nullptr;
            for (auto& p : file->patches)
                if (p.owner == store_.project()) mine = &p;
            if (!mine) return;
            const auto patch = parse_xml(store_.game().read(*mine), mine->origin());
            const auto beside = [](pugi::xml_node op) {
                const std::string_view pos = op.attribute("pos").value();
                return std::string_view(op.name()) == "add" && (pos == "after" || pos == "before");
            };
            if (!is_diff_document(*patch) || std::none_of(patch->document_element().begin(), patch->document_element().end(), beside)) return;
            // the file for a player who has only what the project requires, then with one more at a time
            const auto with = [&](std::size_t foreign) {
                auto doc = parse_xml(store_.game().read(*file->base), path);
                std::size_t n = 0;
                for (auto& p : file->patches) {
                    if (&p == mine) break;
                    if (!sure_.contains(p.owner) && n++ >= foreign) continue;
                    if (auto d = parse_xml(store_.game().read(p), p.origin()); is_diff_document(*d)) apply_diff(*doc, d->document_element());
                }
                return apply_diff(*doc, patch->document_element());
            };
            std::vector<std::string> owners;
            for (auto& p : file->patches) {
                if (&p == mine) break;
                if (!sure_.contains(p.owner)) owners.push_back(p.owner);
            }
            const auto alone = with(0), all = with(owners.size());
            for (std::size_t n = 0; n < owners.size(); ++n) {
                std::optional<PatchReport> now;
                std::size_t i = 0;
                for (auto op : patch->document_element().children()) {
                    if (op.type() != pugi::node_element) continue;
                    const auto at = i++;
                    if (!beside(op) || at >= alone.ops.size() || alone.ops[at].status != OpStatus::NotFound || all.ops[at].status != OpStatus::Applied) continue;
                    if (!now) now = with(n + 1);
                    if (now->ops[at].status != OpStatus::Applied) continue;
                    for (auto c : op.children())
                        for (auto a : c.attributes()) out.try_emplace({a.name(), a.value()}, owners[n]);
                }
            }
        } catch (const Error&) {  // (a file that cannot be read is told by the check of the patches)
        }
    }
    const EntityStore& store_;
    std::set<std::string> sure_;
    std::map<std::string, Hung> files_;
};

}  // namespace

std::vector<Finding> find_gaps(const EntityStore& store, int lang, const ScriptsNaming& scripts) {
    std::vector<Finding> out;
    if (store.project().empty()) return out;
    const auto texts = own_texts(store);
    const auto languages = TextDb::languages(store.game());
    const auto icons = store.exists("libraries/icons.xml") ? std::optional(IconIndex::load(store.game())) : std::nullopt;
    // a value that leads nowhere in the game itself, too, is the game's affair
    auto games_own = [&](const EntityKind& kind, const std::string& value) {
        if (!store.base().find(kind.file) || value.find('\'') != value.npos) return false;
        return static_cast<bool>(store.document(kind.file, false)->select_node(("//@*[.='" + value + "']").c_str()));
    };
    std::map<std::string, std::set<std::string>> ids;
    auto ids_of = [&](const EntityKind& of) -> const std::set<std::string>& {
        auto [it, fresh] = ids.try_emplace(of.id);
        if (fresh)
            for (auto& e : store.list(of, kEnglish)) it->second.insert(e.id);
        return it->second;
    };
    // the names in "[argon, teladi]" that lead nowhere; a place may be a zone or a galaxy, which are no entities
    auto lost_names = [&](const EntityKind& to, const std::string& value) {
        std::vector<std::string> lost;
        if (!value.starts_with('[')) lost.push_back(value);
        else
            for (std::size_t p = 1; p < value.size();) {
                const auto end = value.find_first_of(", ]", p);
                if (end != p) {
                    const auto name = value.substr(p, end - p);
                    if (!ids_of(to).contains(name)) lost.push_back(name);
                }
                p = end == value.npos ? value.size() : end + 1;
            }
        std::erase_if(lost, [&](auto& name) {
            const auto m = store.index().macros.resolve(name);
            return m && m->exists;
        });
        return lost;
    };
    std::set<std::pair<std::string, std::string>> seen;
    const auto changes = store.project_changes(lang);
    find_left_behind(store, lang, scripts, changes, out);
    HungEntries hung(store);
    const auto parent = store.project_folder().parent_path().filename().u8string();  // (string() throws for names outside the code page)
    const bool in_game = lower({reinterpret_cast<const char*>(parent.data()), parent.size()}) == "extensions";
    bool told_unpacked = false;
    const auto bare = resources_without_field(store);
    for (auto& change : changes) {
        auto kind = find_entity_kind(change.kind);
        if (!kind || kind->lookup || change.action == "removed" || !seen.emplace(change.kind, change.id).second) continue;
        std::optional<EntityData> d;
        try {
            d = store.read(*kind, change.id, lang);
        } catch (const Error&) {
        }
        if (!d) continue;
        const bool added = d->summary.added;
        auto tell = [&](bool serious, Message m, std::string label = {}) { out.push_back({serious, kind->id, change.id, d->summary.name, std::move(m), std::move(label)}); };
        if (added) {
            auto on = hung.on(kind->file, kind->id_attribute, change.id);
            if (on.empty() && !d->macro.empty()) on = hung.on("index/macros.xml", "name", d->macro);
            for (auto& e : store.game().extensions())
                if (!on.empty() && e.id == on && !e.name.empty()) { on = e.name; break; }
            if (!on.empty()) tell(true, {L("It is written beside an entry of %1, which your mod does not require: players without that one do not get it."), {on}});
        }

        std::function<void(const std::vector<Field>&, const std::map<std::string, EntityValue>&, const std::map<std::string, EntityValue>*, const std::string&)> walk =
            [&](const std::vector<Field>& fields, const std::map<std::string, EntityValue>& now, const std::map<std::string, EntityValue>* game, const std::string& list) {
                for (auto& f : fields) {
                    auto it = now.find(f.key);
                    if (it == now.end()) continue;
                    const auto& v = it->second;
                    const EntityValue* was = nullptr;
                    if (game)
                        if (auto g = game->find(f.key); g != game->end()) was = &g->second;
                    if (was && *was == v) continue;
                    const std::string label = list.empty() ? f.label : list;
                    if (f.type == FieldType::Rows) {
                        for (auto& row : v.rows) {
                            if (was && std::find(was->rows.begin(), was->rows.end(), row) != was->rows.end()) continue;
                            walk(f.columns, row, nullptr, f.label);
                        }
                    } else if (f.type == FieldType::Ref && !v.text.empty() && v.display.empty()) {
                        auto to = find_entity_kind(f.ref);
                        if (to && has_file(store, *to) && !games_own(*kind, v.text))
                            for (auto& name : lost_names(*to, v.text)) tell(true, {L("%1 does not exist."), {name}}, label);
                    } else if (f.type == FieldType::Name && !v.text.empty()) {
                        const auto key = parse_text_ref(v.text);
                        if (!key) continue;
                        if (v.display == missing_text(*key)) {
                            tell(true, {L("The text %1 does not exist."), {v.text}}, label);
                            continue;
                        }
                        // only texts the mod brings itself; one without a language is for all of them
                        std::vector<int> have;
                        for (auto& [l, keys] : texts)
                            if (keys.contains(*key)) have.push_back(l);
                        if (have.empty() || have.front() == 0) continue;
                        if (!std::count(have.begin(), have.end(), kEnglish)) tell(true, {L("The text is missing in English."), {}}, label);
                        // (packing adds the file for every language; the game reads this folder as it is)
                        if (in_game && have.size() < languages.size() && !std::exchange(told_unpacked, true))
                            tell(true, {L("The game reads this folder as it is, and your mod's texts are not there in every language: who plays in another one sees =ReadText...= instead. Pack the mod and use the packed one."), {}}, label);
                        else if (have.size() < languages.size()) tell(false, {L("Translated into %1 of the %2 languages of your game."), {std::to_string(have.size()), std::to_string(languages.size())}}, label);
                    }
                }
            };
        for (auto& s : kind->sections) walk(s.fields, d->values, d->game_values.empty() ? nullptr : &d->game_values, "");

        auto rows = [&](const std::map<std::string, EntityValue>& v, const char* key) {
            auto it = v.find(key);
            return it == v.end() ? std::size_t(0) : it->second.rows.size();
        };
        // gone or never there: what the game itself leaves empty is meant so
        auto lost = [&](const char* key) { return find_field(*kind, key) && !rows(d->values, key) && (added || rows(d->game_values, key)); };
        if (kSold.contains(kind->id)) {
            if (lost("owners")) tell(true, {L("No faction offers it: nobody can buy or order it."), {}}, L("Sold by"));
            if (lost("production")) tell(true, {L("It has no recipe: no shipyard or station can build it."), {}}, L("Production"));
            if (auto tags = d->values.find("tags"); tags != d->values.end() && added && (" " + tags->second.text + " ").find(" noplayerblueprint ") != std::string::npos)
                tell(false, {L("Players cannot get a blueprint of it."), {}}, L("Tags"));
        }
        if (kind->id == "sector")
            if (auto it = bare.find(normalize_path(change.id)); it != bare.end())
                tell(true, std::none_of(it->second.begin(), it->second.end(), [](auto& w) { return has_ready_field(w); }) ? Message{L("Ships find nothing to mine here: the resources have no asteroid or gas field."), {}} :
                           Message{L("Ships find nothing to mine here: the sector has no asteroid or gas field for its resources. \u201cAdd the missing fields\u201d on the map puts that right."), {}}, L("Resources"));
        if (kind->id == "ship") try {
            if (store.turrets_without_officer(*kind, change.id))
                tell(true, {L("Its turrets never fire: ships of this size have no defence officer to give them targets. Move one of its turrets a little and save: X4Kit then adds the officer."), {}}, L("Places for equipment"));
        } catch (const Error&) {  // (a file that cannot be read is told elsewhere)
        }
        if (auto price = d->values.find("price_average"); price != d->values.end() && added && kind->id != "research" && number(price->second.text).value_or(0) <= 0)
            tell(false, {L("It has no price."), {}}, L("Price"));
        auto unset = [&](const char* key) {
            const auto it = d->values.find(key);
            return it == d->values.end() || it->second.text.empty();
        };
        if (added && find_field(*kind, "match_extension") && (unset("match_extension") || d->values.at("match_extension").text == "true" || d->values.at("match_extension").text == "1"))
            tell(false, {L("The game uses only sectors of your own mod for it. Switch this off to reach the sectors of the game."), {}}, L("Only where its own mod or DLC is"));
        if (added && find_field(*kind, "use_factions") && unset("threshold") && unset("use_factions") && unset("use_purposes"))
            tell(false, {L("Ships and stations the game equips itself never get it: no use threshold is set."), {}}, L("Use threshold"));
        if (icons && added && (kSold.contains(kind->id) || kind->id == "ware")) {
            const auto& icon = d->summary.icon;
            const auto hit = icon.empty() ? IconMatch{} : icons->find(icon);
            if (hit.file.empty()) tell(false, {L("It has no picture: the game shows a placeholder."), {}});
        }
    }
    std::stable_sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.serious > b.serious; });
    return out;
}

std::vector<ClusterClash> cluster_clashes(const EntityStore& store, int lang) {
    constexpr const char* kFile = "maps/xu_ep2_universe/galaxy.xml";
    std::vector<ClusterClash> out;
    if (!store.exists(kFile)) return out;
    // who brings which connection: the extensions' own files say it
    std::map<std::string, std::vector<std::string>> owners;
    if (auto vf = store.game().find(kFile))
        for (auto& p : vf->patches) {
            const auto bytes = store.game().read(p);
            pugi::xml_document doc;
            if (!doc.load_buffer(bytes.data(), bytes.size())) continue;
            for (auto n : doc.select_nodes("//connection[@ref='clusters']")) owners[lower(n.node().attribute("name").value())].push_back(p.owner);
        }
    std::map<std::string, int> total, met;
    const auto doc = store.document(kFile);
    const auto list = doc->select_nodes("//connection[@ref='clusters']");
    for (auto n : list) ++total[lower(n.node().attribute("name").value())];
    struct Placed {
        ClusterClash::Side side;
        double x, z;
    };
    std::vector<Placed> all;
    std::map<std::string, std::string> names;
    for (auto& c : store.list(kind_of("cluster"), lang)) names[lower(c.id)] = c.name;
    for (auto found : list) {
        const auto n = found.node();
        const auto key = lower(n.attribute("name").value());
        Placed p{{n.attribute("name").value(), n.child("macro").attribute("ref").value(), "", "", met[key]++, false},
                 n.child("offset").child("position").attribute("x").as_double(), n.child("offset").child("position").attribute("z").as_double()};
        p.side.name = names.contains(lower(p.side.macro)) ? names[lower(p.side.macro)] : p.side.macro;
        // of several with one name the game's comes first, then the extensions' as they load
        const auto& who = owners[key];
        const int own = p.side.nth - (total[key] - static_cast<int>(who.size()));
        if (own >= 0 && own < static_cast<int>(who.size())) p.side.owner = who[static_cast<std::size_t>(own)];
        p.side.removable = !p.side.owner.empty() && !p.side.owner.starts_with("ego_dlc_");
        all.push_back(std::move(p));
    }
    for (std::size_t i = 0; i < all.size(); ++i)
        for (std::size_t j = i + 1; j < all.size(); ++j) {
            const auto &a = all[i], &b = all[j];
            const bool same = lower(a.side.macro) == lower(b.side.macro);
            // neighbours are a whole step apart in one direction or the other
            const bool place = std::abs(a.x - b.x) < kClusterWidth / 2 && std::abs(a.z - b.z) < kClusterHeight / 2;
            if ((same || place) && (a.side.removable || b.side.removable)) out.push_back({a.side, b.side, same});
        }
    return out;
}

// --- versions -------------------------------------------------------------------------------------------------------------

namespace {

std::string flat(const std::vector<std::map<std::string, EntityValue>>& rows, const std::vector<Field>& columns, char between) {
    std::string out;
    for (auto& row : rows) {
        std::string line;
        for (auto& c : columns) {
            auto it = row.find(c.key);
            if (it == row.end()) continue;
            const auto text = c.type == FieldType::Rows ? "(" + flat(it->second.rows, c.columns, ',') + ")" : c.type == FieldType::Name && !it->second.display.empty() ? it->second.display : it->second.text;
            if (!text.empty() && text != "()") line += (line.empty() ? "" : " ") + text;
        }
        for (auto& ch : line)
            if (ch == '\n') ch = ' ';
        out += (out.empty() ? "" : std::string(1, between)) + line;
    }
    return out;
}
std::string escaped(std::string_view s) {
    std::string out;
    for (char c : s) {
        if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\t') out += "\\t";
        else if (c != '\r') out += c;
    }
    return out;
}
std::string plain(std::string_view s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\r') continue;  // as escaped() leaves it out: names that differ by it alone are one
        if (s[i] != '\\' || i + 1 == s.size()) out += s[i];
        else ++i, out += s[i] == 'n' ? '\n' : s[i] == 't' ? '\t' : s[i];
    }
    return out;
}
constexpr std::string_view kSnapshot = "x4kit snapshot 1\t";

}  // namespace

Snapshot take_snapshot(const EntityStore& store) {
    Snapshot s{.version = store.game().game_version()};
    for (auto& kind : entity_kinds()) {
        if (kind.lookup || kind.sections.empty() || !has_file(store, kind)) continue;
        auto& of = s.kinds[kind.id];
        for (auto& e : store.list(kind, kEnglish)) {
            Snapshot::Entity one{.name = e.name};
            try {
                if (auto d = store.read(kind, e.id, kEnglish))
                    for (auto& section : kind.sections)
                        for (auto& f : section.fields) {
                            const auto& v = d->values.at(f.key);
                            // (names by what is read: a text may change under its number)
                            auto text = f.type == FieldType::Rows ? flat(v.rows, f.columns, '\n') : f.type == FieldType::Name ? v.display : v.text;
                            if (!text.empty()) one.values.emplace(f.key, std::move(text));
                        }
            } catch (const Error&) {  // one whose files cannot be read is there at least
            }
            of.emplace(e.id, std::move(one));
        }
    }
    return s;
}

Snapshot snapshot_of_game(GameFsOptions options) {
    options.extension_folders.clear();
    options.overrides.clear();
    options.workshop = false;
    options.extension_dirs.clear();
    for (auto& e : GameFs::open(options)->extensions())
        if (!e.id.starts_with("ego_dlc_")) options.exclude_ids.push_back(e.id);
    const std::shared_ptr<const GameFs> fs = GameFs::open(options);
    const auto texts = std::make_shared<const TextDb>(TextDb::load(*fs, kEnglish));
    return take_snapshot(EntityStore(fs, fs, std::make_shared<AssetIndex>(AssetIndex::load(*fs)), "", [texts](int) { return texts; }));
}

std::string write_snapshot(const Snapshot& s) {
    std::string out = std::string(kSnapshot) + escaped(s.version) + "\n";
    for (auto& [kind, all] : s.kinds) {
        out += "k\t" + escaped(kind) + "\n";
        for (auto& [id, e] : all) {
            out += "e\t" + escaped(id) + "\t" + escaped(e.name) + "\n";
            for (auto& [key, text] : e.values) out += "v\t" + escaped(key) + "\t" + escaped(text) + "\n";
        }
    }
    return out;
}

Snapshot read_snapshot(std::string_view text) {
    if (!text.starts_with(kSnapshot)) throw Error("not a snapshot of X4Kit");
    Snapshot s;
    std::map<std::string, Snapshot::Entity>* kind = nullptr;
    Snapshot::Entity* entity = nullptr;
    bool first = true;
    while (!text.empty()) {
        const auto end = std::min(text.find('\n'), text.size());
        auto line = text.substr(0, end);
        text.remove_prefix(std::min(end + 1, text.size()));
        if (first) {
            s.version = plain(line.substr(kSnapshot.size()));
            first = false;
            continue;
        }
        if (line.size() < 2 || line[1] != '\t') throw Error("a damaged snapshot");
        const char what = line[0];
        line.remove_prefix(2);
        const auto tab = line.find('\t');
        const auto a = plain(line.substr(0, tab)), b = tab == line.npos ? std::string() : plain(line.substr(tab + 1));
        if (what == 'k') kind = &s.kinds[a], entity = nullptr;
        else if (what == 'e' && kind) entity = &(*kind)[a], entity->name = b;
        else if (what == 'v' && entity) entity->values[a] = b;
        else throw Error("a damaged snapshot");
    }
    return s;
}

std::vector<VersionChange> compare_versions(const Snapshot& before, const Snapshot& after, const std::vector<ProjectChange>& mod) {
    std::set<std::pair<std::string, std::string>> mine;
    std::set<std::tuple<std::string, std::string, std::string>> fields;
    for (auto& c : mod)
        if (!c.kind.empty()) mine.emplace(c.kind, c.id), fields.emplace(c.kind, c.id, c.field);
    std::vector<VersionChange> out;
    for (auto& kind : entity_kinds()) {
        const auto was = before.kinds.find(kind.id), now = after.kinds.find(kind.id);
        // (a kind only one of them knows is no change of hundreds of things)
        if (was == before.kinds.end() || now == after.kinds.end()) continue;
        auto change = [&](const std::string& id, const std::string& name, const char* action) {
            return VersionChange{.kind = kind.id, .id = id, .name = name, .action = action, .mine = mine.contains({kind.id, id})};
        };
        for (auto& [id, e] : was->second)
            if (!now->second.contains(id)) out.push_back(change(id, e.name, "removed"));
        for (auto& [id, e] : now->second) {
            const auto old = was->second.find(id);
            if (old == was->second.end()) {
                out.push_back(change(id, e.name, "added"));
                continue;
            }
            for (auto& s : kind.sections)
                for (auto& f : s.fields) {
                    auto text = [&](const Snapshot::Entity& of) {
                        auto it = of.values.find(f.key);
                        return it == of.values.end() ? std::string() : it->second;
                    };
                    auto a = text(old->second), b = text(e);
                    if (a == b) continue;
                    if (auto x = number(a), y = number(b); f.type != FieldType::Rows && (f.type == FieldType::Number || f.type == FieldType::Integer) && x && y && *x == *y) continue;  // "1.0" is "1"
                    if (f.type == FieldType::Rows) {  // only the rows that differ
                        auto lines = [](std::string_view s) {
                            std::multiset<std::string> l;
                            while (!s.empty()) {
                                const auto end = std::min(s.find('\n'), s.size());
                                l.emplace(s.substr(0, end));
                                s.remove_prefix(std::min(end + 1, s.size()));
                            }
                            return l;
                        };
                        const auto la = lines(a), lb = lines(b);
                        auto only = [](const std::multiset<std::string>& x, const std::multiset<std::string>& y) {
                            std::vector<std::string> v;
                            std::set_difference(x.begin(), x.end(), y.begin(), y.end(), std::back_inserter(v));
                            std::string s;
                            for (auto& l : v) s += (s.empty() ? "" : "; ") + l;
                            return s;
                        };
                        a = only(la, lb), b = only(lb, la);
                        if (a.empty() && b.empty()) continue;  // (another order alone)
                    }
                    auto c = change(id, e.name, "changed");
                    c.field = f.key, c.label = f.label, c.before = std::move(a), c.after = std::move(b);
                    c.same_field = fields.contains({kind.id, id, f.key});
                    out.push_back(std::move(c));
                }
        }
    }
    std::stable_sort(out.begin(), out.end(), [](auto& a, auto& b) { return std::pair(a.same_field, a.mine) > std::pair(b.same_field, b.mine); });
    return out;
}

std::vector<BuildCheck> ship_buildable(const EntityStore& store, std::string_view ship, int lang) {
    const auto d = store.read(kind_of("ship"), ship, lang);
    if (!d) throw Error("no such ship: " + std::string(ship));
    const auto wares = store.document("libraries/wares.xml"), factions = store.document("libraries/factions.xml");
    const auto row = wares->document_element().find_child_by_attribute("ware", "id", std::string(ship).c_str());
    auto text = [&](const char* key) {
        const auto it = d->values.find(key);
        return it == d->values.end() ? std::string() : it->second.text;
    };
    std::vector<BuildCheck> out;
    auto tell = [&](BuildCheck::State state, const char* id, Message m) { out.push_back({state, id, std::move(m)}); };
    std::map<std::string, std::string> names;
    for (auto& f : store.list(kind_of("faction"), lang)) names[f.id] = f.name;
    auto listed = [&](const std::vector<std::string>& ids) {
        std::string all;
        for (std::size_t i = 0; i < ids.size() && i < 6; ++i) all += (i ? ", " : "") + (names.contains(ids[i]) ? names[ids[i]] : ids[i]);
        return ids.size() > 6 ? all + " (+" + std::to_string(ids.size() - 6) + ")" : all;
    };

    std::size_t parts = 0;
    std::string gone;
    for (auto p : row.children("production"))
        for (auto w : p.child("primary").children("ware")) {
            ++parts;
            if (!wares->document_element().find_child_by_attribute("ware", "id", w.attribute("ware").value())) gone = w.attribute("ware").value();
        }
    if (!gone.empty()) tell(BuildCheck::No, "recipe", {L("Its recipe needs %1, which does not exist."), {gone}});
    else if (!parts) tell(BuildCheck::No, "recipe", {L("It has no recipe: no shipyard or station can build it."), {}});
    else tell(BuildCheck::Yes, "recipe", {L("It has a recipe."), {}});

    std::vector<std::string> sellers, yards, licensed;
    for (auto o : row.children("owner")) sellers.push_back(o.attribute("faction").value());
    if (sellers.empty()) tell(BuildCheck::No, "sellers", {L("No faction offers it: nobody can buy or order it."), {}});
    else tell(BuildCheck::Yes, "sellers", {L("Offered by: %1"), {listed(sellers)}});

    // S and M come from a wharf, L and XL from a shipyard
    std::string size;
    if (!d->macro_path.empty()) size = store.document(d->macro_path)->select_node(("//macro[@name='" + d->macro + "']").c_str()).node().attribute("class").value();
    const bool large = size == "ship_l" || size == "ship_xl";
    if (!sellers.empty() && store.exists("libraries/god.xml")) {
        std::set<std::string> have;
        const auto god = store.document("libraries/god.xml");
        for (auto s : god->document_element().child("stations").children("station"))
            if (std::string_view(s.child("station").child("select").attribute("tags").value()).find(large ? "shipyard" : "wharf") != std::string_view::npos) have.insert(s.attribute("owner").value());
        for (auto& f : sellers)
            if (have.contains(f)) yards.push_back(f);
        if (yards.empty()) tell(BuildCheck::Look, "yard", {large ? L("None of them has a shipyard when a game starts.") : L("None of them has a wharf when a game starts."), {}});
        else tell(BuildCheck::Yes, "yard", {large ? L("Shipyards of: %1") : L("Wharfs of: %1"), {listed(yards)}});
    }

    if (number(text("price_average")).value_or(0) > 0) tell(BuildCheck::Yes, "price", {L("It has a price."), {}});
    else tell(BuildCheck::Look, "price", {L("It has no price."), {}});

    if (const std::string licence = text("licence"); !licence.empty() && !sellers.empty()) {
        for (auto& f : sellers) {
            const auto all = factions->document_element().find_child_by_attribute("faction", "id", f.c_str()).child("licences");
            if (all.find_child_by_attribute("licence", "type", licence.c_str())) licensed.push_back(f);
        }
        if (licensed.empty()) tell(BuildCheck::Look, "licence", {L("The player needs a licence that none of them gives."), {}});
        else tell(BuildCheck::Yes, "licence", {L("The licence comes from: %1"), {listed(licensed)}});
    }

    const std::string tags = " " + text("tags") + " ";
    auto tagged = [&](const char* t) { return tags.find(" " + std::string(t) + " ") != tags.npos; };
    if (tagged("noplayerbuild")) tell(BuildCheck::Look, "blueprint", {L("The player cannot have it built."), {}});
    else if (tagged("noblueprint") || tagged("noplayerblueprint")) tell(BuildCheck::Look, "blueprint", {L("Players cannot get a blueprint of it."), {}});
    else tell(BuildCheck::Yes, "blueprint", {L("Players can get its blueprint."), {}});

    if (const auto mounts = d->values.find("mounts"); mounts != d->values.end()) {
        const bool engine = std::ranges::any_of(mounts->second.rows, [](auto& r) { const auto t = r.find("tags"); return t != r.end() && t->second.text.find("engine") != std::string::npos; });
        if (!engine) tell(BuildCheck::Look, "engine", {L("It has no place for an engine."), {}});
    }
    return out;
}

}  // namespace x4
