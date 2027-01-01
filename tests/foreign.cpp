// x4kit-foreign: does X4Kit know what a real mod brings? Reads a mod as the game would, without X4Kit's own idea of what is what, and
// compares: every ware and macro the mod adds has to be in the lists where the game's own of its class are; every row it adds or changes
// has to open, name only things the pickers offer, and hold values the forms allow; every slot of its ships has to have something to put in.
// Said is what X4Kit misses ("!") and, apart from it, what the mod itself names and nobody has. Nothing is written.
//
//   x4kit-foreign <mod folder> [<more it needs>...] [--each 60] [--seed 1] [--kind ship] [--show 4] [--game <folder>]
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "x4/entity.h"
#include "x4/error.h"
#include "x4/gamefs.h"
#include "x4/index.h"
#include "x4/model.h"
#include "x4/text.h"

namespace fs = std::filesystem;
using x4::EntityKind, x4::EntityStore, x4::EntityValue, x4::Field, x4::FieldType;

namespace {

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

struct Clock {
    std::chrono::steady_clock::time_point from = std::chrono::steady_clock::now();
    double ms() const { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count(); }
};

struct View {
    std::shared_ptr<const x4::GameFs> game;
    std::shared_ptr<const x4::AssetIndex> index;
    std::unique_ptr<EntityStore> store;
    std::map<std::string, std::vector<x4::EntitySummary>> lists;          // by kind
    std::map<std::string, std::set<std::string>> ids, macros;             // lower case, of the lists
    explicit View(const x4::GameFsOptions& o) {
        game = x4::GameFs::open(o);
        index = std::make_shared<x4::AssetIndex>(x4::AssetIndex::load(*game));
        store = std::make_unique<EntityStore>(game, game, index, "", [g = game, known = std::make_shared<std::map<int, std::shared_ptr<const x4::TextDb>>>()](int l) {
            auto& t = (*known)[l];
            if (!t) t = std::make_shared<x4::TextDb>(x4::TextDb::load(*g, l));
            return t;
        });
    }
    std::string class_of(const std::string& macro) const {
        const auto at = index->macros.resolve(macro);
        if (!at || !at->exists) return {};
        try {
            for (auto m : store->document(at->path)->document_element().children("macro"))
                if (lower(m.attribute("name").value()) == lower(macro)) return m.attribute("class").value();
        } catch (const x4::Error&) {}
        return {};
    }
};

struct Findings {
    std::map<std::string, std::vector<std::string>> ours, theirs;
    std::map<std::string, std::size_t> tried;
};

// every single value of an entity, those in rows too, with the field that describes it
template <typename F>
void each_value(const std::vector<Field>& fields, const std::map<std::string, EntityValue>& values, const std::string& before, const F& f) {
    for (auto& field : fields) {
        const auto it = values.find(field.key);
        if (it == values.end()) continue;
        if (field.type == FieldType::Rows)
            for (auto& row : it->second.rows) each_value(field.columns, row, before + field.key + ".", f);
        else if (it->second.present && !it->second.text.empty()) f(field, before + field.key, it->second);
    }
}

}  // namespace

int main(int argc, char** argv) try {
    x4::GameFsOptions options;
    options.select = x4::ExtensionSelect::List;
    std::size_t each = 60, show = 4;
    unsigned seed = 1;
    std::string only;
    std::vector<fs::path> mods;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto value = [&] {
            if (i + 1 >= argc) throw x4::Error(a + " needs a value");
            return std::string(argv[++i]);
        };
        if (a == "--each") each = std::stoul(value());
        else if (a == "--seed") seed = static_cast<unsigned>(std::stoul(value()));
        else if (a == "--show") show = std::stoul(value());
        else if (a == "--kind") only = value();
        else if (a == "--game") options.game = value();
        else if (a.starts_with("--")) throw x4::Error("unknown option " + a);
        else mods.push_back(x4::utf8_path(a));
    }
    if (mods.empty()) throw x4::Error("which mod?");
    // (the installed mods stay out: they would be found, too)
    {
        const auto all = x4::GameFs::open(options);
        for (auto& e : all->extensions())
            if (e.id.starts_with("ego_dlc_")) options.extension_ids.push_back(e.id);
    }
    std::mt19937 random(seed);
    Clock whole;
    // (what the mod needs is there before it)
    options.extension_folders = {mods.begin() + 1, mods.end()};
    View before(options);
    options.extension_folders = {mods.begin(), mods.end()};
    Clock opening;
    View after(options);
    std::cout << "opened in " << static_cast<int>(opening.ms()) << " ms\n";

    Findings found;
    auto ours = [&](const std::string& what, const std::string& who) { found.ours[what].push_back(who); };

    // the lists, and how long each takes
    for (auto* v : {&before, &after})
        for (auto& k : x4::entity_kinds()) {
            Clock c;
            try {
                v->lists[k.id] = v->store->list(k, x4::kEnglish);
            } catch (const std::exception& e) {
                if (v == &after) ours(k.id + ": the list fails", e.what());
            }
            if (v == &after && c.ms() > 4000) ours(k.id + ": the list is slow", std::to_string(static_cast<int>(c.ms())) + " ms, " + std::to_string(v->lists[k.id].size()) + " rows");
            for (auto& s : v->lists[k.id]) {
                v->ids[k.id].insert(lower(s.id));
                if (!s.macro.empty()) v->macros[k.id].insert(lower(s.macro));
            }
        }

    // rows of each file, whatever kind they are: what stands there and no list has
    std::map<std::string, std::set<std::string>> standing;  // by the kind a field refers to
    for (auto& k : x4::entity_kinds()) {
        if (!k.only.empty() || !after.game->find(k.file)) continue;
        try {
            for (auto n : after.store->document(k.file)->select_nodes(k.rows.c_str()))
                if (n.node()) standing[k.id].insert(lower(x4::row_id(k, n.node())));
        } catch (const std::exception& e) {
            ours(k.id + ": its file fails", e.what());
        }
    }

    // wares and macros of a class: in the lists where most of the game's of that class are
    struct Thing {
        std::string id, cls;
        bool not_for_players = false;  // (its author says so: no blueprint of it)
    };
    auto wares = [&](const View& v, const View* without) {
        std::vector<Thing> out;
        std::set<std::string> old;
        if (without)
            for (auto w : without->store->document("libraries/wares.xml")->document_element().children("ware")) old.insert(w.attribute("id").value());
        for (auto w : v.store->document("libraries/wares.xml")->document_element().children("ware")) {
            const std::string macro = w.child("component").attribute("ref").value();
            if (macro.empty() || old.contains(w.attribute("id").value()) || std::string_view(w.attribute("tags").value()).find("noblueprint") != std::string_view::npos) continue;
            if (const auto c = v.class_of(macro); !c.empty()) out.push_back({w.attribute("id").value(), c, std::string_view(w.attribute("tags").value()).find("noplayerblueprint") != std::string_view::npos});
        }
        return out;
    };
    auto macros = [&](const View& v, const std::set<std::string>* old, std::size_t most) {
        std::vector<Thing> out;
        std::vector<std::string> names;
        for (auto& e : v.index->macros.entries())
            if (!e.wildcard && e.exists && !(old && old->contains(lower(e.name)))) names.push_back(e.name);
        std::shuffle(names.begin(), names.end(), random);
        if (names.size() > most) names.resize(most);
        for (auto& n : names)
            if (const auto c = v.class_of(n); !c.empty()) out.push_back({n, c});
        return out;
    };
    auto missing = [&](const std::string& sort, const std::vector<Thing>& own, const std::vector<Thing>& brought) {
        std::map<std::string, std::size_t> of_class;
        std::map<std::pair<std::string, std::string>, std::size_t> listed;
        for (auto& t : own) {
            ++of_class[t.cls];
            for (auto& [kind, ids] : before.ids) listed[{t.cls, kind}] += ids.contains(lower(t.id));
        }
        for (auto& t : brought) {
            if (of_class[t.cls] < 3) continue;
            for (auto& [kind, ids] : before.ids)
                if (!(t.not_for_players && kind == "blueprint") && listed[{t.cls, kind}] * 10 >= of_class[t.cls] * 9) {
                    ++found.tried[kind + ": " + sort + " not listed"];
                    if (!after.ids[kind].contains(lower(t.id))) ours(kind + ": " + sort + " not listed", t.id + " (" + t.cls + ")");
                }
        }
    };
    missing("ware", wares(before, nullptr), wares(after, &before));
    std::set<std::string> old_macros;
    for (auto& e : before.index->macros.entries()) old_macros.insert(lower(e.name));
    missing("macro", macros(before, nullptr, 2500), macros(after, &old_macros, 2500));

    // what is listed: its name, its group, its page
    std::map<std::string, std::size_t> opened;
    double longest = 0;
    std::string longest_of;
    for (auto& k : x4::entity_kinds()) {
        if (!only.empty() && k.id != only) continue;
        std::size_t named = 0, grouped = 0, all = 0;
        for (auto& s : before.lists[k.id]) ++all, named += s.name != s.id, grouped += !s.group.empty();
        std::vector<const x4::EntitySummary*> brought;
        std::map<std::string, const x4::EntitySummary*> was;
        for (auto& s : before.lists[k.id]) was[s.id] = &s;
        for (auto& s : after.lists[k.id]) {
            const auto it = was.find(s.id);
            if (it == was.end()) {
                brought.push_back(&s);
                ++found.tried[k.id + ": no name"], ++found.tried[k.id + ": no group"];
                if (named * 20 >= all * 19 && all && s.name == s.id) ours(k.id + ": no name", s.id);
                if (grouped * 20 >= all * 19 && all && s.group.empty()) ours(k.id + ": no group", s.id);
            } else if (it->second->group != s.group) ours(k.id + ": the game's own moved to another group", s.id + " (" + it->second->group_name + " -> " + s.group_name + ")");
        }
        if (k.sections.empty()) continue;
        std::shuffle(brought.begin(), brought.end(), random);
        if (brought.size() > each) brought.resize(each);
        std::vector<const x4::EntitySummary*> known;
        for (auto& s : after.lists[k.id])
            if (was.contains(s.id)) known.push_back(&s);
        std::shuffle(known.begin(), known.end(), random);
        if (known.size() > each) known.resize(each);
        brought.insert(brought.end(), known.begin(), known.end());
        std::map<std::string, std::set<std::string>> choices;
        for (auto* s : brought) {
            const bool new_one = !was.contains(s->id);
            const std::string who = s->id + (new_one ? "" : " (the game's)");
            Clock c;
            std::optional<x4::EntityData> data, own;
            try {
                data = after.store->read(k, s->id, x4::kEnglish);
                if (!new_one) own = before.store->read(k, s->id, x4::kEnglish);
            } catch (const std::exception& e) {
                ours(k.id + ": the page fails", who + ": " + e.what());
                continue;
            }
            const double took = c.ms();
            if (took > longest) longest = took, longest_of = k.id + " " + s->id;
            ++opened[k.id], ++found.tried[k.id + ": the page is slow"], ++found.tried[k.id + ": the page fails"];
            if (took > 1500) ours(k.id + ": the page is slow", who + " " + std::to_string(static_cast<int>(took)) + " ms");
            if (!data) {
                ours(k.id + ": the page fails", who + ": not found");
                continue;
            }
            if (data->summary.group != s->group) ours(k.id + ": another group on its page than in the list", who + " (" + s->group + " -> " + data->summary.group + ")");
            std::set<std::pair<std::string, std::string>> had;  // (what the game's own had before is not the mod's)
            if (own)
                for (auto& section : k.sections) each_value(section.fields, own->values, "", [&](const Field&, const std::string& key, const EntityValue& v) { had.emplace(key, v.text); });
            for (auto& section : k.sections)
                each_value(section.fields, data->values, "", [&](const Field& f, const std::string& key, const EntityValue& v) {
                    if (had.contains({key, v.text})) return;
                    const std::string at = k.id + "." + key;
                    ++found.tried[at];
                    if (f.type == FieldType::Ref && !f.ref.empty()) {
                        std::string want = lower(v.text);
                        if (f.quoted) std::erase(want, '\'');
                        const auto* to = x4::find_entity_kind(f.ref);
                        if (!to || want.empty() || want[0] == '$' || want.find_first_of(" (,[") != want.npos) return;
                        if (after.ids[f.ref].contains(want) || (!f.ref_by.empty() && after.macros[f.ref].contains(want)) || (to->alias && after.store->read(*to, want, x4::kEnglish))) return;
                        if (key.ends_with("location_macro") && after.class_of(want) == "galaxy") return;  // (the page says "Whole galaxy")
                        // the game's own names it as well: nothing the mod has to do with
                        if (before.ids[f.ref].empty()) return;
                        const bool there = standing[f.ref].contains(want) || (!f.ref_by.empty() && after.index->macros.resolve(want));
                        (there ? found.ours : found.theirs)[at + (there ? ": is there, but not in the list of " + f.ref : ": names a " + f.ref + " that is not there")].push_back(who + ": " + v.text);
                    } else if (f.type == FieldType::Number || f.type == FieldType::Integer) {
                        char* end = nullptr;
                        const double n = std::strtod(v.text.c_str(), &end);
                        if (end == v.text.c_str() || *end) found.theirs[at + ": not a number"].push_back(who + ": " + v.text);
                        else if (n < f.min - 1e-6 || n > f.max + 1e-6) ours(at + ": outside what the form allows", who + ": " + v.text);
                    } else if (f.type == FieldType::Choice) {
                        auto& there = choices[at];
                        if (there.empty())
                            {
                            for (auto& choice : after.store->choices(f, x4::kEnglish)) there.insert(lower(choice.value));
                            if (f.key == "order")
                                for (auto& o : *after.store->orders()) there.insert(lower(o.id));  // (the page has those of the loaded scripts, too)
                        }
                        if (!there.contains(lower(v.text))) ours(at + ": no such choice", who + ": " + v.text);
                    }
                });
        }
    }

    // each slot of its ships has something to put in, and its own equipment has a slot
    std::vector<x4::Equipment> items;
    try {
        Clock c;
        items = x4::load_equipment(*after.game, *after.index);
        if (c.ms() > 4000) ours("equipment: reading it is slow", std::to_string(static_cast<int>(c.ms())) + " ms, " + std::to_string(items.size()));
    } catch (const std::exception& e) {
        ours("equipment: reading it fails", e.what());
    }
    const std::map<std::string, std::vector<std::string>> goes_in = {{"engine", {"engine"}}, {"weapon", {"weapon", "missilelauncher", "bomblauncher"}}, {"turret", {"turret", "missileturret"}}, {"shield", {"shieldgenerator"}}};
    std::vector<std::string> ships;
    for (auto& s : after.lists["ship"])
        if (!s.macro.empty() && !before.ids["ship"].contains(lower(s.id))) ships.push_back(s.macro);
    std::shuffle(ships.begin(), ships.end(), random);
    if (ships.size() > each) ships.resize(each);
    for (auto& ship : ships) {
        try {
            for (auto& slot : x4::equipment_slots(*after.game, *after.index, ship).slots) {
                ++found.tried["ship: nothing fits a slot"];
                const auto to = goes_in.find(slot.kind);
                if (to == goes_in.end()) continue;
                const bool fits = std::any_of(items.begin(), items.end(), [&](auto& i) {
                    return std::find(to->second.begin(), to->second.end(), i.cls) != to->second.end() && x4::equipment_fits(slot.tags, i.tags);
                });
                if (!fits) found.theirs["ship: nothing fits a slot"].push_back(ship + " " + slot.name + " [" + slot.tags + "]");
            }
        } catch (const std::exception& e) {
            ours("ship: its slots fail", ship + ": " + e.what());
        }
    }

    auto tell = [&](const std::map<std::string, std::vector<std::string>>& all, const char* mark) {
        for (auto& [what, who] : all) {
            std::cout << mark << what << ": " << who.size();
            const auto of = found.tried.find(what), field = found.tried.find(what.substr(0, what.find(": ")));
            if (of != found.tried.end()) std::cout << " of " << of->second;
            else if (field != found.tried.end()) std::cout << " of " << field->second;
            std::cout << "\n";
            for (std::size_t i = 0; i < std::min(show, who.size()); ++i) std::cout << "      " << who[i].substr(0, 200) << "\n";
        }
    };
    tell(found.ours, "! ");
    if (!found.theirs.empty()) std::cout << "\nthe mod's own (or the game's):\n";
    tell(found.theirs, "  ");
    std::size_t pages = 0;
    for (auto& [kind, n] : opened) pages += n;
    std::cout << "\nadded:";
    for (auto& k : x4::entity_kinds()) {
        std::size_t n = 0;
        for (auto& id : after.ids[k.id]) n += !before.ids[k.id].contains(id);
        if (n) std::cout << " " << k.id << " " << n;
    }
    std::cout << "\n" << pages << " pages, the longest " << static_cast<int>(longest) << " ms (" << longest_of << "); " << static_cast<int>(whole.ms() / 1000) << " s\n";
    std::cout << (found.ours.empty() ? "all good\n" : std::to_string(found.ours.size()) + " kinds of problems\n");
    return found.ours.empty() ? 0 : 1;
} catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << "\n";
    return 2;
}
