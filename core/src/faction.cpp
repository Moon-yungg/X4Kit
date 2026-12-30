#include "x4/faction.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>

#include "project_text.h"
#include "x4/entity.h"
#include "x4/error.h"
#include "x4/index.h"
#include "x4/map_edit.h"
#include "x4/message.h"

namespace x4 {

namespace {

constexpr const char *kFactions = "libraries/factions.xml", *kGod = "libraries/god.xml", *kJobs = "libraries/jobs.xml", *kWares = "libraries/wares.xml",
                     *kShips = "libraries/ships.xml", *kStations = "libraries/stations.xml", *kPeople = "libraries/characters.xml", *kModules = "libraries/modules.xml",
                     *kThemes = "libraries/themes.xml", *kLoadouts = "libraries/loadoutrules.xml", *kDiplomacy = "libraries/diplomacy.xml", *kColours = "libraries/colors.xml",
                     *kLogic = "md/factionlogic.xml";
// god.xml's kinds a faction starts with, in the order its sectors get them; a defence goes into each sector
constexpr const char* kStarts[] = {"shipyard", "wharf", "equipmentdock", "tradestation", "piratebase"};
constexpr double kApart = 20'000;  // metres between a new station and anything else: the largest of the game's are about 10 km wide

std::string lower(std::string_view s) {
    std::string out(s);
    for (auto& c : out)
        if (c >= 'A' && c <= 'Z') c += 32;
    return out;
}

// "[argon, antigone]", "argon antigone", "antigone": all three stand in the libraries
std::vector<std::string> words(std::string_view list) {
    std::vector<std::string> out(1);
    for (char c : list) {
        if (c == '[' || c == ']' || c == ',' || c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            if (!out.back().empty()) out.emplace_back();
        } else out.back() += c;
    }
    if (out.back().empty()) out.pop_back();
    return out;
}
bool names(const pugi::xml_attribute& a, std::string_view word) {
    const std::string_view all = a.value();
    if (all.find(word) == all.npos) return false;
    const auto list = words(all);
    return std::find(list.begin(), list.end(), word) != list.end();
}

pugi::xml_attribute put(pugi::xml_node n, const char* key, const std::string& value) {
    auto a = n.attribute(key) ? n.attribute(key) : n.append_attribute(key);
    a.set_value(value.c_str());
    return a;
}

std::string id_of(const pugi::xml_node& n) { return n.attribute("id").value(); }

// the new one's id for something of the template's: "antigone_miner_l" -> "guild_miner_l", "ant_silk" -> "guild_ant_silk"
std::string renamed(const std::string& id, const std::string& from, const std::string& to) {
    const auto at = id.find(from);
    return at == id.npos ? to + "_" + id : id.substr(0, at) + to + id.substr(at + from.size());
}

struct Documents {
    const EntityStore& store;
    EditedFiles& files;
    bool has(const char* path) const { return files.contains(path) || store.exists(path); }
    pugi::xml_node root(const char* path) {
        return editable_document(files, [this](const std::string& p, bool with) { return store.document(p, with); }, path).document_element();
    }
};

std::string tag_of(const pugi::xml_node& station) {
    const auto tags = words(station.child("station").child("select").attribute("tags").value());
    return tags.empty() ? std::string() : tags.front();
}
bool picks_own(const pugi::xml_node& station, const std::string& faction) { return names(station.child("station").child("select").attribute("faction"), faction); }

bool in_galaxy(const pugi::xml_node& location) { return std::string_view(location.attribute("class").value()) == "galaxy"; }

// The logic the game gives a faction: "<cue ref='Manager'><param name='Faction' value='faction.argon'/>..."
pugi::xml_node manager_of(const pugi::xml_node& script, const std::string& faction) {
    return script.find_node([&](const pugi::xml_node& n) {
        if (std::string_view(n.name()) != "cue" || std::string_view(n.attribute("ref").value()) != "Manager") return false;
        const auto of = n.find_child_by_attribute("param", "name", "Faction");
        return std::string_view(of.attribute("value").value()) == "faction." + faction;
    });
}

// Jobs a new faction gets: those that work anywhere in the galaxy from the start, and their escorts. A job for one sector of the template's, one
// a story wakes up by its name or one that is off would never be of use to another
std::set<std::string> jobs_to_take(const pugi::xml_node& jobs, const std::string& from) {
    std::map<std::string, pugi::xml_node> all;
    for (auto j : jobs.children("job"))
        if (names(j.child("category").attribute("faction"), from) && !j.attribute("disabled").as_bool()) all.emplace(id_of(j), j);
    std::vector<std::string> next;
    for (auto& [id, j] : all) {
        const bool police = names(j.child("category").attribute("tags"), "police");  // (woken up by md/faction_relations.xml for one faction)
        if (!j.attribute("startactive").as_bool(true) && !police) continue;
        if (auto at = j.child("location"); at && !in_galaxy(at)) continue;
        next.push_back(id);
    }
    std::set<std::string> out;
    while (!next.empty()) {
        const auto id = next.back();
        next.pop_back();
        const auto it = all.find(id);
        if (it == all.end() || !out.insert(id).second) continue;
        for (auto s : it->second.child("subordinates").children("subordinate")) next.push_back(s.attribute("job").value());
    }
    return out;
}

void scale(pugi::xml_node quota, double by) {
    for (auto key : {"galaxy", "maxgalaxy"})
        if (auto a = quota.attribute(key); a && a.as_int() > 0) a.set_value(static_cast<int>(std::ceil(a.as_int() * by - 1e-9)));
}

// Places for stations in a sector: from the middle outwards, clear of what stands there
class Places {
public:
    Places(const EntityStore& store, const std::string& sector) {
        const auto plan = sector_plan(store, sector, kEnglish);
        for (auto& s : plan.spots) {
            taken_.emplace_back(s.x, s.z);
            if (s.kind == "gate") gates_.emplace_back(s.x, s.z);
        }
        reach_ = plan.reach > 0 ? plan.reach : 250'000;
        // the ring of a local highway is no thing with one place: the game knows where a station fits beside it
        if (const auto file = store.index().macros.resolve(sector); file && file->exists)
            if (const auto doc = store.document(file->path))
                for (auto m : doc->document_element().children("macro"))
                    if (lower(m.attribute("name").value()) == lower(sector))
                        for (auto c : m.child("connections").children("connection")) ring_ |= std::string_view(c.attribute("ref").value()) == "zonehighways";
    }
    // nothing: the game finds one itself
    std::optional<std::pair<double, double>> next(bool at_gate) {
        if (ring_) return std::nullopt;
        if (at_gate && !gates_.empty()) {  // in front of the gate, towards the middle
            const auto [x, z] = gates_.front();
            if (const double far = std::hypot(x, z); far > 3 * kApart)
                if (const double k = 1 - 1.05 * kApart / far; free(x * k, z * k)) return take(x * k, z * k);
        }
        for (double r = kApart; r < reach_ * 0.8; r += kApart / 2)
            for (int i = 0; i < 12; ++i) {
                const double turn = (i * 150 % 360) * 3.14159265358979 / 180;  // (not side by side)
                const double x = r * std::sin(turn), z = r * std::cos(turn);
                if (free(x, z)) return take(x, z);
            }
        return std::nullopt;
    }

private:
    bool free(double x, double z) const {
        return std::none_of(taken_.begin(), taken_.end(), [&](auto& t) { return std::hypot(t.first - x, t.second - z) < kApart; });
    }
    std::pair<double, double> take(double x, double z) {
        taken_.emplace_back(std::round(x / 100) * 100, std::round(z / 100) * 100);
        return taken_.back();
    }
    std::vector<std::pair<double, double>> taken_, gates_;
    double reach_ = 0;
    bool ring_ = false;
};

}  // namespace

std::vector<FactionTemplate> faction_templates(const EntityStore& store, int lang) {
    std::vector<FactionTemplate> out;
    for (auto path : {kFactions, kGod, kJobs, kLogic})
        if (!store.exists(path)) return out;
    const auto god = store.document(kGod), jobs = store.document(kJobs), logic = store.document(kLogic), factions = store.document(kFactions);
    for (auto& f : store.list(*find_entity_kind("faction"), lang)) {
        // (Xenon and their like: nobody could deal with another of them)
        if (!manager_of(*logic, f.id) || names(factions->document_element().find_child_by_attribute("faction", "id", f.id.c_str()).attribute("tags"), "notradeoffer")) continue;
        FactionTemplate t{f.id, f.name};
        bool defends = false;
        for (auto s : god->document_element().child("stations").children("station")) {
            if (f.id != s.attribute("owner").value()) continue;
            if (in_galaxy(s.child("location"))) ++t.factories;
            else if (picks_own(s, f.id)) {
                const auto tag = tag_of(s);
                defends |= tag == "defence";
                if (std::find(std::begin(kStarts), std::end(kStarts), tag) != std::end(kStarts) && std::find(t.stations.begin(), t.stations.end(), tag) == t.stations.end()) t.stations.push_back(tag);
            }
        }
        for (auto p : god->document_element().child("products").children("product")) t.factories += f.id == p.attribute("owner").value();
        std::ranges::sort(t.stations, {}, [](auto& s) { return std::find(std::begin(kStarts), std::end(kStarts), s); });
        t.jobs = static_cast<int>(jobs_to_take(jobs->document_element(), f.id).size());
        // (who defends nothing owns no sector)
        if (defends && !t.stations.empty() && t.jobs) out.push_back(std::move(t));
    }
    return out;
}

std::vector<StartStation> suggested_stations(const FactionTemplate& like, const std::vector<std::string>& sectors) {
    std::vector<StartStation> out;
    for (auto& s : sectors) out.push_back({"defence", s});
    if (!sectors.empty())
        for (std::size_t i = 0; i < like.stations.size(); ++i) out.push_back({like.stations[i], sectors[i % sectors.size()]});
    return out;
}

FactionEdit add_faction(const EntityStore& store, const NewFaction& what, int lang) {
    // (scripts write it as faction.<id>)
    if (what.id.empty() || what.id.front() < 'a' || what.id.front() > 'z' || what.id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") != what.id.npos)
        throw MessageError({L("A faction's id begins with a letter and has only small letters, digits and _: %1"), {what.id}});
    if (what.name.empty()) throw Error("a new faction needs a name");
    if (what.prefix.empty()) throw Error("a new faction needs the prefix of its ships");
    if (what.sectors.empty()) throw Error("a new faction needs a sector");
    if (!(what.strength > 0 && what.strength <= 1)) throw Error("its strength lies above 0 and up to 1");
    for (int c : {what.r, what.g, what.b})
        if (c > 255 || (c < 0) != (what.r < 0)) throw Error("a colour is three numbers from 0 to 255");
    const auto templates = faction_templates(store, lang);
    const auto like = std::ranges::find(templates, what.like, &FactionTemplate::id);
    if (like == templates.end()) throw Error("a new faction cannot be made after " + what.like);
    std::set<std::string> known;
    for (auto& s : what.sectors) {
        if (!known.insert(lower(s)).second) throw Error("the sector " + s + " twice");
        if (!store.read(*find_entity_kind("sector"), s, lang)) throw Error("no sector " + s);
    }
    auto wanted = what.stations ? *what.stations : suggested_stations(*like, what.sectors);
    if (wanted.size() > 200) throw Error("a new faction begins with 200 stations at most");
    for (auto& s : wanted) {
        if (!known.contains(lower(s.sector))) throw Error("the station " + s.kind + " stands in " + s.sector + ", which is none of the faction's sectors");
        if (s.kind != "defence" && std::ranges::find(like->stations, s.kind) == like->stations.end()) throw Error(what.like + " has no station of the kind " + s.kind);
    }

    const std::string &from = what.like, &to = what.id;
    FactionEdit out;
    out.files = store.duplicate(*find_entity_kind("faction"), from, to, what.name, lang);
    Documents d{store, out.files};
    const DocumentSource source = [&](const std::string& p, bool with) { return store.document(p, with); };
    auto text = [&](const std::string& s) { return write_project_text(out.files, source, store.project(), "", escape_text(s), lang, &store.game()); };

    auto factions = d.root(kFactions);
    auto own = factions.find_child_by_attribute("faction", "id", to.c_str());
    const std::string name = own.attribute("name").value();
    put(own, "shortname", text(what.prefix));
    for (auto key : {"prefixname", "spacename", "homespacename"}) put(own, key, name);
    put(own, "description", what.description.empty() ? name : text(what.description));
    if (own.attribute("policefaction")) put(own, "policefaction", to);
    if (what.r >= 0 && d.has(kColours)) {  // as each of the game's: a colour, and "faction_<id>" that stands for it
        auto colours = d.root(kColours);
        const std::string mapped = "faction_" + to, colour = to + "_colour";
        auto c = colours.child("colors").append_child("color");
        put(c, "id", colour);
        put(c, "r", std::to_string(what.r)), put(c, "g", std::to_string(what.g)), put(c, "b", std::to_string(what.b)), put(c, "a", "255");
        auto m = colours.child("mappings").append_child("mapping");
        put(m, "id", mapped), put(m, "ref", colour);
        own.remove_child("color");
        put(own.prepend_child("color"), "ref", mapped);
    }
    // the game's relations stand on both sides, always with the same number
    std::map<std::string, std::string> towards;
    for (auto r : own.child("relations").children("relation")) towards.emplace(r.attribute("faction").value(), r.attribute("relation").value());
    if (!towards.contains(from)) {
        auto r = (own.child("relations") ? own.child("relations") : own.append_child("relations")).append_child("relation");
        put(r, "faction", from), put(r, "relation", "0.1");
        towards.emplace(from, "0.1");
    }
    for (auto f : factions.children("faction")) {
        if (f == own) continue;
        if (const auto r = towards.find(id_of(f)); r != towards.end()) {
            auto list = f.child("relations");
            if (!list) list = f.child("licences") ? f.insert_child_after("relations", f.child("licences")) : f.append_child("relations");
            auto n = list.append_child("relation");
            put(n, "faction", to), put(n, "relation", r->second);
        }
        // what the template lets others do from the start
        std::vector<pugi::xml_node> granted;
        for (auto l : f.child("licences").children("licence"))
            if (names(l.attribute("factions"), from)) granted.push_back(l);
        for (auto l : granted) {
            auto n = f.child("licences").append_child("licence");
            put(n, "type", l.attribute("type").value()), put(n, "factions", to);
        }
    }

    // a copy of a row for the new one alone
    auto take_row = [&](pugi::xml_node row) {
        auto copy = row.parent().append_copy(row);
        put(copy, "id", renamed(id_of(row), from, to));
        put(copy.child("category"), "faction", to);
        return copy;
    };
    auto rows_of = [&](pugi::xml_node root, const char* element) {
        std::vector<pugi::xml_node> rows;
        for (auto n : root.children(element))
            if (names(n.child("category").attribute("faction"), from)) rows.push_back(n);
        return rows;
    };
    std::set<std::string> crew;  // factions whose people the template's ships take, and that are among the new one's own now
    for (auto n : d.has(kPeople) ? rows_of(d.root(kPeople), "character") : std::vector<pugi::xml_node>()) {
        for (auto& f : words(n.child("category").attribute("faction").value())) crew.insert(f);
        auto owner = take_row(n).child("owner");
        if (owner.attribute("list")) owner.remove_attribute("list");
        if (owner) put(owner, "exact", to);
    }
    if (d.has(kShips))
        for (auto n : rows_of(d.root(kShips), "ship")) {
            auto copy = take_row(n);
            ++out.ships;
            if (auto pilot = copy.child("pilot").child("select").attribute("faction"); pilot && crew.contains(pilot.value())) pilot.set_value(to.c_str());
            if (auto owner = copy.child("owner"); names(owner.attribute("exact"), from)) put(owner, "exact", to);
        }
    if (d.has(kStations))
        for (auto n : rows_of(d.root(kStations), "station")) take_row(n);
    if (d.has(kModules))
        for (auto m : d.root(kModules).children("module")) {
            auto c = m.child("category");
            bool builds = names(c.attribute("faction"), from);
            for (auto e : c.children("extension")) builds |= names(e.attribute("faction"), from);
            if (builds) put(c.append_child("extension"), "faction", to);
        }
    for (auto w : d.root(kWares).children("ware")) {
        for (auto o : w.children("owner"))
            if (from == o.attribute("faction").value()) {
                put(w.insert_copy_after(o, o), "faction", to);
                break;
            }
        if (auto a = w.attribute("illegal"); names(a, from)) a.set_value((std::string(a.value()) + " " + to).c_str());
    }
    if (d.has(kThemes))
        for (auto t : d.root(kThemes).children("theme")) {
            if (t.find_child_by_attribute("group", "faction", "player") && names(t.attribute("tags"), "permit")) continue;  // (paint the player gets from the template)
            if (auto g = t.find_child_by_attribute("group", "faction", from.c_str())) put(t.insert_copy_after(g, g), "faction", to);
        }
    if (d.has(kLoadouts)) {
        std::vector<pugi::xml_node> found;
        d.root(kLoadouts).find_node([&](const pugi::xml_node& n) {
            if (names(n.attribute("factions"), from)) found.push_back(n);
            return false;
        });
        for (auto n : found) put(n.parent().insert_copy_after(n, n), "factions", to);
    }
    if (d.has(kDiplomacy)) {
        std::vector<pugi::xml_node> gifts;
        d.root(kDiplomacy).find_node([&](const pugi::xml_node& n) {
            if (std::string_view(n.name()) != "gift") return false;
            bool likes = names(n.attribute("faction"), from);
            for (auto f : n.children("faction")) likes |= names(f.attribute("faction"), from);
            if (likes) gifts.push_back(n);
            return false;
        });
        for (auto n : gifts) put(n.append_child("faction"), "faction", to);
    }

    // The mod's own jobs and stations look for their place in the mod's own sectors only, unless this is off (jobs.xsd, god.xsd)
    auto anywhere = [&](pugi::xml_node location) {
        if (location) put(location, "matchextension", "false");
    };
    auto jobs = d.root(kJobs);
    const auto taken = jobs_to_take(jobs, from);
    std::vector<pugi::xml_node> rows;
    for (auto j : jobs.children("job"))
        if (taken.contains(id_of(j)) && names(j.child("category").attribute("faction"), from)) rows.push_back(j);
    for (auto n : rows) {
        auto j = take_row(n);
        ++out.jobs;
        j.remove_attribute("comment");
        j.remove_attribute("friendgroup");  // (groups the template's scripts steer)
        if (names(j.child("category").attribute("tags"), "police")) j.remove_attribute("startactive");
        scale(j.child("quota"), what.strength);
        auto at = j.child("location");
        anywhere(at);
        for (auto key : {"faction", "policefaction", "stationfaction"})
            if (names(at.attribute(key), from)) put(at, key, to);
        for (auto s : j.child("subordinates").children("subordinate"))
            if (taken.contains(s.attribute("job").value())) put(s, "job", renamed(s.attribute("job").value(), from, to));
        for (auto s : j.child("ship").children("select"))
            if (names(s.attribute("faction"), from)) put(s, "faction", to);
        if (auto owner = j.child("ship").child("owner"); names(owner.attribute("exact"), from)) put(owner, "exact", to);
    }

    auto stations = d.root(kGod).child("stations"), products = d.root(kGod).child("products");
    auto factory = [&](pugi::xml_node n) {
        auto copy = n.parent().append_copy(n);
        put(copy, "id", renamed(id_of(n), from, to)), put(copy, "owner", to);
        for (auto q : copy.child("quotas").children("quota")) scale(q, what.strength);
        auto at = copy.child("location");
        anywhere(at);
        if (names(at.attribute("faction"), from)) put(at, "faction", to);
        for (auto s : copy.child("station").children("select"))
            if (names(s.attribute("faction"), from)) put(s, "faction", to);
        ++out.factories;
    };
    std::vector<pugi::xml_node> factories;
    std::map<std::string, pugi::xml_node> patterns;
    for (auto s : stations.children("station")) {
        if (from != s.attribute("owner").value()) continue;
        if (in_galaxy(s.child("location"))) factories.push_back(s);
        else if (picks_own(s, from)) patterns.emplace(tag_of(s), s);
    }
    for (auto p : products.children("product"))
        if (from == p.attribute("owner").value() && in_galaxy(p.child("location"))) factories.push_back(p);
    for (auto n : factories) factory(n);
    std::vector<Places> places;
    for (auto& s : what.sectors) places.emplace_back(store, s);
    std::map<std::string, int> same;
    auto place = [&](const StartStation& one) {
        const auto& tag = one.kind;
        const auto it = patterns.find(tag);
        if (it == patterns.end()) return;
        const auto sector = static_cast<std::size_t>(std::ranges::find(what.sectors, lower(one.sector), lower) - what.sectors.begin());
        const auto name = to + "_" + tag + "_" + std::to_string(sector + 1);
        const int nth = ++same[name];
        auto s = stations.append_copy(it->second);
        put(s, "id", nth > 1 ? name + "_" + std::to_string(nth) : name), put(s, "owner", to);
        for (auto q : s.child("quotas").children("quota")) {
            while (q.first_attribute()) q.remove_attribute(q.first_attribute());
            put(q, "galaxy", "1"), put(q, "sector", "1");
        }
        s.remove_child("position");
        auto at = s.child("location");
        while (at.first_attribute()) at.remove_attribute(at.first_attribute());
        while (at.first_child()) at.remove_child(at.first_child());
        put(at, "class", "sector"), put(at, "macro", what.sectors[sector]);
        anywhere(at);
        if (const auto p = places[sector].next(tag == "defence")) {
            auto n = s.insert_child_after("position", at);
            put(n, "x", std::to_string(std::lround(p->first))), put(n, "y", "0"), put(n, "z", std::to_string(std::lround(p->second)));
        }
        put(s.child("station").child("select"), "faction", to);
        ++out.stations;
    };
    // (the defences first: they get the places at the gates)
    std::ranges::stable_partition(wanted, [](auto& s) { return s.kind == "defence"; });
    for (auto& s : wanted) place(s);

    // Its own logic beside the others': goals, new stations, wars. The tables are those md/setup.xml makes for the game's factions
    auto script = d.root(kLogic);
    auto manager = manager_of(script, from);
    auto cues = manager.parent().parent().parent();  // <cues><cue name="ArgonFactionLogic"><cues><cue ref="Manager">
    if (std::string_view(cues.name()) != "cues") throw Error("md/factionlogic.xml is built differently: no place for another faction");
    auto cue = cues.append_child("cue");
    put(cue, "name", to + "_FactionLogic");
    auto actions = cue.append_child("actions");
    for (const std::string table : {"md.$FactionData.{faction." + to + "}", std::string("md.$EquipmentTable")}) {
        auto check = actions.append_child("do_if");
        put(check, "value", "not " + table + "?");
        auto set = check.append_child("set_value");
        put(set, "name", table), put(set, "exact", "table[]");
    }
    auto gear = actions.append_child("get_ware_definition");
    put(gear, "result", "md.$EquipmentTable.{faction." + to + "}"), put(gear, "faction", "faction." + to), put(gear, "flags", "equipment");
    auto run = cue.append_child("cues").append_child("cue");
    put(run, "name", to + "_FactionLogic_Manager"), put(run, "ref", "Manager");
    for (auto p : manager.children("param")) {
        const std::string_view key = p.attribute("name").value();
        // (sectors and factions of the template's own story)
        if (key == "ConsumedFactions" || key == "ExcludedSectorMacros" || key == "EconomicallyExcludedSectorMacros" || key == "PeriodicCallback" || key == "ExpeditionEnemies") continue;
        auto copy = run.append_copy(p);
        copy.remove_attribute("comment");
        if (key == "Faction") put(copy, "value", "faction." + to);
        if (key == "PreferredHQSpaceMacro") put(copy, "value", "macro." + lower(what.sectors.front()));
    }
    return out;
}

const std::vector<std::string> kJobTasks{"Patrol", "TradeRoutine", "MiningRoutine", "Recon", "Plunder"};

namespace {
constexpr const char* kGroups = "libraries/shipgroups.xml";
std::string entry_of_job(std::string_view job) { return "x4kit_" + std::string(job); }
std::string order_of(const pugi::xml_node& job) { return (job.child("orders") ? job.child("orders") : job).child("order").attribute("order").value(); }
}  // namespace

EditedFiles add_job(const EntityStore& store, const NewJob& what, int lang) {
    static constexpr std::string_view sizes[] = {"ship_s", "ship_m", "ship_l", "ship_xl"};
    if (what.id.empty() || what.id.size() > 100 || !std::ranges::all_of(what.id, [](unsigned char c) { return c < 128 && (std::isalnum(c) || c == '_'); })) throw Error("bad id of a job: " + what.id.substr(0, 100));
    if (what.name.empty()) throw Error("a job needs a name");
    if (std::ranges::find(kJobTasks, what.task) == kJobTasks.end()) throw Error("no such task: " + what.task);
    if (what.count < 1 || what.count > 1000) throw Error("a job has 1 to 1000 ships");
    if (!store.document(kFactions)->document_element().find_child_by_attribute("faction", "id", what.faction.c_str())) throw Error("no such faction: " + what.faction);
    if (!what.sector.empty()) {
        const auto all = store.list(*find_entity_kind("sector"), lang);
        if (std::ranges::none_of(all, [&](auto& s) { return lower(s.id) == lower(what.sector); })) throw Error("no such sector: " + what.sector);
    }
    std::string size = what.size, macro;
    bool liquid = false;
    if (!what.ship.empty()) {
        const auto ship = store.read(*find_entity_kind("ship"), what.ship, lang);
        if (!ship || ship->macro.empty()) throw Error("no such ship: " + what.ship);
        macro = ship->macro;
        const auto file = store.document(ship->macro_path);
        const auto element = file->select_node(("//macro[@name='" + macro + "']").c_str()).node();
        size = element.attribute("class").value();
        if (auto c = ship->values.find("cargo_tags"); c != ship->values.end()) {
            const auto stores = words(c->second.text);
            liquid = std::ranges::find(stores, "liquid") != stores.end() && std::ranges::find(stores, "solid") == stores.end();
        }
    }
    if (std::ranges::find(sizes, size) == std::end(sizes)) throw Error("a job's ship is of size S, M, L or XL");

    EditedFiles files;
    Documents d{store, files};
    auto jobs = d.root(kJobs);
    if (jobs.find_child_by_attribute("job", "id", what.id.c_str())) throw Error(what.id + " is there already");
    // The game's own job that comes nearest: the same task, then the faction, the size. Its settings, wares and kind of ship are taken over
    const auto ships = store.document(kShips), groups = store.document(kGroups);
    pugi::xml_node like;
    int best = -1;
    for (auto j : jobs.children("job")) {
        const auto select = j.child("ship").child("select");
        if (order_of(j) != what.task || !select || j.child("modifiers").attribute("subordinate").as_bool() || j.attribute("disabled").as_bool()) continue;
        const bool same_size = size == select.attribute("size").value();
        if (macro.empty() && (!same_size || job_ships(*ships, *groups, what.faction, select.attribute("tags").value(), size).empty())) continue;
        const bool gases = std::string_view(j.child("basket").attribute("basket").value()) == "gases";
        const int near_by = (what.task == "MiningRoutine" && !macro.empty() && gases == liquid ? 8 : 0) + (same_size ? 4 : 0) + (names(j.child("category").attribute("faction"), what.faction) ? 2 : 0) +
                            (j.attribute("startactive").as_bool(true) ? 1 : 0);
        if (near_by > best) best = near_by, like = j;
    }
    if (!like) throw MessageError({L("This faction has no ship of this size for the task. Choose another size or a certain ship."), {}});

    auto job = jobs.append_child("job");
    put(job, "id", what.id);
    const DocumentSource source = [&](const std::string& p, bool with) { return store.document(p, with); };
    put(job, "name", write_project_text(files, source, store.project(), "", escape_text(what.name), lang, &store.game()));
    put(job.append_child("modifiers"), "commandeerable", "true");
    if (auto o = like.child("orders")) job.append_copy(o);
    else job.append_child("orders").append_copy(like.child("order"));
    if (what.task == "Patrol")  // (the game's differ: one zone, one sector ...)
        if (auto range = job.child("orders").child("order").find_child_by_attribute("param", "name", "range")) put(range, "value", "class.sector");
    if (auto basket = like.child("basket")) job.append_copy(basket);
    auto category = job.append_child("category");
    put(category, "faction", what.faction);
    // (not "factionlogic" and its phases: the faction's logic would count these ships as its own and switch them)
    std::string tags;
    for (auto& w : words(like.child("category").attribute("tags").value()))
        if (w != "factionlogic" && !w.starts_with("fleetphase")) tags += (tags.empty() ? "" : ", ") + w;
    if (!tags.empty()) put(category, "tags", "[" + tags + "]");
    put(category, "size", size);
    auto quota = job.append_child("quota");
    put(quota, "galaxy", std::to_string(what.count));
    auto at = job.append_child("location");
    if (what.sector.empty()) {
        const auto galaxy = like.child("location");
        put(at, "class", "galaxy");
        put(at, "macro", in_galaxy(galaxy) && galaxy.attribute("macro") ? galaxy.attribute("macro").value() : "xu_ep2_universe_macro");
        put(at, "faction", what.faction), put(at, "relation", "self"), put(at, "comparison", "exact");
    } else {
        put(at, "class", "sector"), put(at, "macro", what.sector);
        put(quota, "sector", std::to_string(what.count));
    }
    put(at, "matchextension", "false");  // (else a mod's job looks for its place in the mod's own sectors only)

    bool built = true;  // by the faction's shipyards: only what it has the plans of
    auto ship = job.append_child("ship");
    if (macro.empty()) {
        auto select = ship.append_copy(like.child("ship").child("select"));
        put(select, "faction", what.faction), put(select, "size", size);
    } else {
        // An entry of its own in ships.xml under a tag nobody else asks for: the job picks it the way all the game's jobs pick theirs. Crew and loot are those of the nearest there is
        const auto ware = store.document(kWares)->document_element().find_child_by_attribute("ware", "id", what.ship.c_str());
        built = static_cast<bool>(ware.find_child_by_attribute("owner", "faction", what.faction.c_str()));
        const auto wanted = words(like.child("ship").child("select").attribute("tags").value());
        auto list = d.root(kShips);
        pugi::xml_node pattern;
        int most = -1;
        for (auto s : list.children("ship")) {
            const auto c = s.child("category");
            if (!c || !s.child("pilot")) continue;
            const auto have = words(c.attribute("tags").value());
            const bool fits = std::ranges::all_of(wanted, [&](auto& w) { return std::ranges::find(have, w) != have.end(); });
            const int near_by = (size == c.attribute("size").value() ? 4 : 0) + (names(c.attribute("faction"), what.faction) ? 2 : 0) + (fits ? 1 : 0);
            if (near_by > most) most = near_by, pattern = s;
        }
        if (!pattern) throw Error("libraries/ships.xml has no ship with a pilot");
        const auto entry = entry_of_job(what.id);
        auto own = list.append_copy(pattern);
        put(own, "id", entry), put(own, "group", entry);
        own.remove_attribute("comment");
        own.remove_child("owner");
        auto sort = own.child("category");
        while (sort.first_attribute()) sort.remove_attribute(sort.first_attribute());
        put(sort, "tags", "[" + entry + "]"), put(sort, "faction", what.faction), put(sort, "size", size);
        auto group = d.root(kGroups).append_child("group");
        put(group, "name", entry);
        put(group.append_child("select"), "macro", macro);
        auto select = ship.append_child("select");
        put(select, "faction", what.faction), put(select, "tags", "[" + entry + "]"), put(select, "size", size);
    }
    if (auto loadout = like.child("ship").child("loadout")) ship.append_copy(loadout);
    auto owner = ship.append_child("owner");
    put(owner, "exact", what.faction), put(owner, "overridenpc", "true");
    put(job.insert_child_before("environment", ship), "buildatshipyard", built ? "true" : "false");
    return files;
}

void drop_job_ship(const EntityStore& store, std::string_view job, EditedFiles& files) {
    const auto entry = entry_of_job(job);
    if (!store.exists(kShips) || !store.exists(kGroups) || !store.document(kShips)->document_element().find_child_by_attribute("ship", "id", entry.c_str())) return;
    Documents d{store, files};
    for (auto j : d.root(kJobs).children("job"))
        if (id_of(j) != job && names(j.child("ship").child("select").attribute("tags"), entry)) return;
    if (auto s = d.root(kShips).find_child_by_attribute("ship", "id", entry.c_str())) s.parent().remove_child(s);
    if (auto g = d.root(kGroups).find_child_by_attribute("group", "name", entry.c_str())) g.parent().remove_child(g);
}

void drop_faction(const EntityStore& store, std::string_view id, EditedFiles& files) {
    const std::string gone(id);
    std::vector<std::string> jobs_gone;
    // (a file that does not name it is not written)
    auto each = [&](const char* path, const std::function<void(pugi::xml_node, std::vector<pugi::xml_node>&)>& find) {
        if (!store.exists(path)) return;
        std::vector<pugi::xml_node> out;
        const auto now = files.contains(path) ? nullptr : store.document(path);
        if (now) {
            bool any = false;
            now->find_node([&](const pugi::xml_node& n) {
                for (auto a : n.attributes()) any |= std::string_view(a.value()).find(gone) != std::string_view::npos;
                return any;
            });
            if (!any) return;
        }
        Documents d{store, files};
        find(d.root(path), out);
        for (auto n : out) n.parent().remove_child(n);
    };
    // the name out of a list; true: nobody else was in it
    auto alone = [&](pugi::xml_attribute a) {
        if (!names(a, gone)) return false;
        auto list = words(a.value());
        if (list.size() == 1) return true;
        std::erase(list, gone);
        const bool bracket = a.value()[0] == '[';
        std::string left;
        for (auto& w : list) left += (left.empty() ? "" : bracket ? ", " : " ") + w;
        a.set_value((bracket ? "[" + left + "]" : left).c_str());
        return false;
    };
    auto by_category = [&](const char* element) {
        return [&alone, element](pugi::xml_node root, std::vector<pugi::xml_node>& out) {
            for (auto n : root.children(element))
                if (alone(n.child("category").attribute("faction"))) out.push_back(n);
        };
    };
    each(kFactions, [&](pugi::xml_node root, auto& out) {
        for (auto f : root.children("faction")) {
            for (auto r : f.child("relations").children("relation"))
                if (gone == r.attribute("faction").value()) out.push_back(r);
            for (auto l : f.child("licences").children("licence"))
                if (alone(l.attribute("factions"))) out.push_back(l);
        }
    });
    each(kPeople, by_category("character"));
    each(kShips, by_category("ship"));
    each(kStations, by_category("station"));
    // where others' jobs and stations stand by its space: it is no place any more
    auto forget_space = [&](pugi::xml_node n) {
        for (auto key : {"faction", "policefaction", "stationfaction"})
            if (auto at = n.child("location"); alone(at.attribute(key))) at.remove_attribute(key);
    };
    each(kJobs, [&](pugi::xml_node root, auto& out) {
        by_category("job")(root, out);
        for (auto j : out) jobs_gone.push_back(id_of(j));
        for (auto j : root.children("job")) forget_space(j);
    });
    for (auto& j : jobs_gone) drop_job_ship(store, j, files);
    each(kGod, [&](pugi::xml_node root, auto& out) {
        for (auto list : {root.child("stations"), root.child("products"), root.child("objects")})
            for (auto n : list.children())
                if (gone == n.attribute("owner").value()) out.push_back(n);
                else forget_space(n);
    });
    each(kWares, [&](pugi::xml_node root, auto& out) {
        for (auto w : root.children("ware")) {
            for (auto o : w.children("owner"))
                if (gone == o.attribute("faction").value()) out.push_back(o);
            if (alone(w.attribute("illegal"))) w.remove_attribute("illegal");
        }
    });
    each(kModules, [&](pugi::xml_node root, auto& out) {
        for (auto m : root.children("module"))
            for (auto e : m.child("category").children("extension"))
                if (alone(e.attribute("faction"))) out.push_back(e);
    });
    each(kThemes, [&](pugi::xml_node root, auto& out) {
        for (auto t : root.children("theme"))
            for (auto g : t.children("group"))
                if (gone == g.attribute("faction").value()) out.push_back(g);
    });
    each(kLoadouts, [&](pugi::xml_node root, auto& out) {
        root.find_node([&](const pugi::xml_node& n) {
            if (alone(n.attribute("factions"))) out.push_back(n);
            return false;
        });
    });
    each(kDiplomacy, [&](pugi::xml_node root, auto& out) {
        root.find_node([&](const pugi::xml_node& n) {
            if (std::string_view(n.name()) == "faction" && std::string_view(n.parent().name()) == "gift" && alone(n.attribute("faction"))) out.push_back(n);
            return false;
        });
    });
    each(kColours, [&](pugi::xml_node root, auto& out) {
        for (auto [list, element, key] : {std::tuple{"colors", "color", gone + "_colour"}, {"mappings", "mapping", "faction_" + gone}})
            if (auto n = root.child(list).find_child_by_attribute(element, "id", key.c_str())) out.push_back(n);
    });
    each(kLogic, [&](pugi::xml_node root, auto& out) {
        if (auto n = root.find_node([&](const pugi::xml_node& c) { return gone + "_FactionLogic" == c.attribute("name").value(); })) out.push_back(n);
    });
}

}  // namespace x4
