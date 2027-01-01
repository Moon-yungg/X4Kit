// x4kit-strangers: does X4Kit know a mod's things whatever they are called? Takes some of each kind from the installed game, gives them,
// their macros and their components names and folders that say nothing ("zq17", stuff/zq17m.xml), puts them into a mod in a scratch
// folder and asks for them again: a stranger must be listed where its original is, with the same values, and be offered in the same
// slots. What only a name tells in the game's own data (kByName) is said below, with the reason. The game is only read.
//
//   x4kit-strangers [--each 6] [--seed 1] [--kind weapon] [--game <folder>] [--keep]
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "x4/entity.h"
#include "x4/error.h"
#include "x4/gamefs.h"
#include "x4/index.h"
#include "x4/model.h"
#include "x4/text.h"

namespace fs = std::filesystem;
using x4::EntityKind, x4::EntityStore, x4::EntityValue;

namespace {

// nothing in the row says what it is: X4Kit has to go by the name, as a mod has to
const std::map<std::string, std::string> kByName = {
    {"module: in another group", "a trade station's ring is a connection by its class, only its id says more"},
    {"equipmentmod: no name", "the row is called by the ware it is: a row without a ware of its name has none"},
    {"paint: no name", "as above"},
    {"bridge: another name", "the game calls them all \"Bridge\" and only the id tells them apart; a mod's has the name its maker gave it"},
    {"factionbanner: no name", "a picture has only its name; the list shows the picture"},
    {"factionicon: no name", "as above"},
    {"raceicon: no name", "as above"},
    {"factioncolor: no name", "as above, a colour"},
    {"clothingmod: no name", "called by the ware of its name, as an equipmentmod"},
    {"effect: in another group", "the groups are the beginnings of the game's names, nothing in an effect says what it is for"},
    {"startgroup: another name", "a group is called after its number"},
};

std::string flat(const EntityValue& v) {
    std::string s = v.present ? v.text : "~";
    for (auto& row : v.rows) {
        s += "{";
        for (auto& [k, c] : row) s += k + "=" + flat(c) + ";";
        s += "}";
    }
    return s;
}
std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

struct View {
    std::shared_ptr<const x4::GameFs> game;
    std::shared_ptr<const x4::AssetIndex> index;
    std::unique_ptr<EntityStore> store;
    explicit View(const x4::GameFsOptions& o) {
        game = x4::GameFs::open(o);
        index = std::make_shared<x4::AssetIndex>(x4::AssetIndex::load(*game));
        store = std::make_unique<EntityStore>(game, game, index, "", [g = game, known = std::make_shared<std::map<int, std::shared_ptr<const x4::TextDb>>>()](int l) {
            auto& t = (*known)[l];
            if (!t) t = std::make_shared<x4::TextDb>(x4::TextDb::load(*g, l));
            return t;
        });
    }
};

struct Stranger {
    const EntityKind* kind;
    std::string from, id, macro_from, macro, component_from, component;
};

struct Disguise {
    const View& v;
    fs::path mod;
    int count = 0;
    std::map<std::string, std::unique_ptr<pugi::xml_document>> patches;
    std::map<std::string, std::unique_ptr<pugi::xml_document>> files;
    std::map<std::string, int> written;
    std::map<std::string, std::string> macros, components;  // lower-cased original -> the stranger's
    std::vector<Stranger> all;

    pugi::xml_node into(const std::string& file, const std::string& sel) {
        auto& doc = patches[file];
        if (!doc) doc = std::make_unique<pugi::xml_document>(), doc->append_child("diff");
        auto root = doc->document_element();
        for (auto a : root.children("add"))
            if (sel == a.attribute("sel").value()) return a;
        auto a = root.append_child("add");
        a.append_attribute("sel") = sel.c_str();
        return a;
    }
    void write(const std::string& name, const char* root, const pugi::xml_node& node, const char* table) {
        // (three to a file: a mod need not give each its own)
        const std::string file = std::string(root) + std::to_string(written[root]++ / 3);
        auto& d = files[file];
        if (!d) d = std::make_unique<pugi::xml_document>(), d->append_child(root);
        d->document_element().append_copy(node);
        auto e = into(std::string("index/") + table + ".xml", "/index").append_child("entry");
        e.append_attribute("name") = name.c_str(), e.append_attribute("value") = ("extensions\\x4strangers\\stuff\\" + file).c_str();
    }
    pugi::xml_node named(const std::string& path, const char* element, const std::string& name) {
        for (auto n : v.store->document(path)->document_element().children(element))
            if (lower(n.attribute("name").value()) == lower(name)) return n;
        return {};
    }
    std::string component(const std::string& from) {
        if (auto it = components.find(lower(from)); it != components.end()) return it->second;
        const auto at = v.index->components.resolve(from);
        const auto node = at && at->exists ? named(at->path, "component", from) : pugi::xml_node();
        if (!node) return from;
        pugi::xml_document d;
        auto copy = d.append_copy(node);
        const std::string name = "zq" + std::to_string(++count) + "c";
        copy.attribute("name") = name.c_str();
        write(name, "components", copy, "components");
        return components[lower(from)] = name;
    }
    std::string macro(const std::string& from) {
        if (auto it = macros.find(lower(from)); it != macros.end()) return it->second;
        const auto at = v.index->macros.resolve(from);
        const auto node = at && at->exists ? named(at->path, "macro", from) : pugi::xml_node();
        if (!node) return "";
        pugi::xml_document d;
        auto copy = d.append_copy(node);
        const std::string name = "zq" + std::to_string(++count) + "m";
        copy.attribute("name") = name.c_str();
        if (auto ref = copy.child("component").attribute("ref")) ref = component(ref.value()).c_str();
        write(name, "macros", copy, "macros");
        return macros[lower(from)] = name;
    }
    // another of what names the original, for the stranger: a faction with its symbol
    bool name_it(const EntityKind& k, const std::string& id, const std::string& stranger) {
        for (auto& [file, by, among] : k.named) {
            const auto doc = v.store->document(file);
            for (auto& a : doc->select_nodes(by.c_str())) {
                if (id != a.attribute().value()) continue;
                auto n = a.parent();
                auto below = n;
                while (n.parent().parent().type() == pugi::node_element) below = n, n = n.parent();
                // (one section of a file, as <engine> of equipmentmods.xml: the row in it, a section twice is nothing a mod writes)
                const auto root = n.parent();
                const auto named = root.children(n.name());
                const bool section = below != n && !n.attribute("id") && !n.attribute("name") && std::distance(named.begin(), named.end()) == 1;
                std::string where = "/" + std::string(root.name());
                if (section) where += "/" + std::string(n.name()), n = below;
                pugi::xml_document d;
                auto copy = d.append_copy(n);
                (copy.attribute("id") ? copy.attribute("id") : copy.append_attribute("id")) = ("by_" + stranger).c_str();
                const std::string attribute = by.substr(by.rfind('/'));  // ("/@ware")
                for (auto& b : d.select_nodes(("/" + attribute).c_str()))
                    if (id == b.attribute().value()) b.attribute() = stranger.c_str();
                into(file, where).append_copy(copy);
                return true;
            }
        }
        return false;
    }
    // false: this row is none that a mod adds this way
    bool take(const EntityKind& k, const std::string& id) {
        if (!v.game->find(k.file)) return false;  // (films: X4Kit makes that list itself)
        const auto doc = v.store->document(k.file);
        pugi::xml_node row;
        for (auto n : doc->select_nodes(k.rows.c_str()))
            if (n.node() && row_id(k, n.node()) == id && (!k.accept || k.accept(n.node()))) row = n.node();
        if (!row || !row.parent() || row.parent().type() != pugi::node_element) return false;
        Stranger s{&k, id, "zq" + std::to_string(++count), "", "", "", ""};
        if (k.file == "index/macros.xml") {
            s.macro_from = id;
            const auto at = v.index->macros.resolve(id);
            const std::string cls = at && at->exists ? named(at->path, "macro", id).attribute("class").value() : "";
            // (a few of the game's are called like the rest and are something else: the corners of a room, two wrecks)
            if (std::find(k.classes.begin(), k.classes.end(), cls) == k.classes.end()) return false;
            if (s.macro = macro(id), s.macro.empty()) return false;
            s.id = s.macro;
        } else {
            std::string sel;
            for (auto p = row.parent(); p.type() == pugi::node_element; p = p.parent()) {
                if (p.parent().type() == pugi::node_element) {  // (only where the way there is plain)
                    if (p.previous_sibling(p.name()) || p.next_sibling(p.name())) {
                        const auto a = p.attribute("id") ? p.attribute("id") : p.attribute("name");
                        if (!a) return false;
                        sel = "/" + std::string(p.name()) + "[@" + a.name() + "='" + a.value() + "']" + sel;
                        continue;
                    }
                }
                sel = "/" + std::string(p.name()) + sel;
            }
            pugi::xml_document d;
            auto copy = d.append_copy(row);
            copy.attribute(k.id_attribute.c_str()) = s.id.c_str();
            if (!k.macro_ref.empty())
                if (auto ref = copy.select_node(k.macro_ref.c_str()).attribute()) {
                    s.macro_from = ref.value();
                    if (s.macro = macro(s.macro_from), s.macro.empty()) return false;
                    ref = s.macro.c_str();
                }
            if (!k.named.empty() && !name_it(k, id, s.id)) return false;
            into(k.file, sel).append_copy(copy);
        }
        all.push_back(s);
        return true;
    }
    void save() {
        std::ofstream(mod / "content.xml", std::ios::binary) << "<content id=\"x4strangers\" version=\"100\" name=\"Strangers\" enabled=\"1\" save=\"0\"/>\n";
        fs::create_directories(mod / "stuff");
        for (auto& [name, doc] : files) doc->save_file((mod / "stuff" / (name + ".xml")).c_str());
        for (auto& [path, doc] : patches) fs::create_directories((mod / path).parent_path()), doc->save_file((mod / path).c_str());
    }
};

}  // namespace

int main(int argc, char** argv) try {
    x4::GameFsOptions options;
    options.select = x4::ExtensionSelect::Manifest;
    std::size_t each = 6;
    unsigned seed = 1;
    std::string only;
    bool keep = false;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto value = [&] {
            if (i + 1 >= argc) throw x4::Error(a + " needs a value");
            return std::string(argv[++i]);
        };
        if (a == "--each") each = std::stoul(value());
        else if (a == "--seed") seed = static_cast<unsigned>(std::stoul(value()));
        else if (a == "--kind") only = value();
        else if (a == "--game") options.game = value();
        else if (a == "--keep") keep = true;
        else throw x4::Error("unknown option " + a);
    }
    std::mt19937 random(seed);
    std::random_device entropy;
    const auto folder = fs::temp_directory_path() / ("x4kit-strangers-" + std::to_string(entropy()));
    if (!fs::create_directories(folder / "x4strangers")) throw x4::Error("the scratch folder is there already");

    const View before(options);
    Disguise d{before, folder / "x4strangers"};
    std::vector<std::string> left_out;
    std::map<std::string, std::map<std::string, x4::EntitySummary>> was;
    for (auto& k : x4::entity_kinds()) {
        if ((!only.empty() && k.id != only) || !k.only.empty() || k.no_copy || k.id_of) continue;
        auto list = before.store->list(k, x4::kEnglish);
        for (auto& s : list) was[k.id][s.id] = s;
        std::shuffle(list.begin(), list.end(), random);
        // of each group one first: they are told apart by different things
        std::map<std::string, int> seen;
        std::stable_sort(list.begin(), list.end(), [](auto&, auto&) { return false; });
        std::vector<std::pair<int, std::string>> order;
        for (auto& s : list) order.emplace_back(seen[s.group + "|" + s.id.substr(0, s.id.find('_'))]++, s.id);
        std::stable_sort(order.begin(), order.end(), [](auto& a, auto& b) { return a.first < b.first; });
        std::size_t taken = 0;
        for (auto& [n, id] : order) {
            if (taken >= each) break;
            taken += d.take(k, id);
        }
        if (!taken && !list.empty()) left_out.push_back(k.id);
    }
    d.save();
    options.extension_dirs = {folder};
    const View after(options);

    std::map<std::string, std::vector<std::string>> problems;
    std::map<std::string, std::map<std::string, x4::EntitySummary>> is;
    std::map<std::string, int> tried;
    for (auto& s : d.all) {
        ++tried[s.kind->id];
        auto& known = is[s.kind->id];
        if (known.empty())
            for (auto& x : after.store->list(*s.kind, x4::kEnglish)) known[x.id] = x;
        const std::string who = s.from + " as " + s.id;
        auto it = known.find(s.id);
        if (it == known.end())  // (names of macros may come in another case)
            it = std::find_if(known.begin(), known.end(), [&](auto& x) { return lower(x.first) == s.id; });
        if (it == known.end()) {
            problems[s.kind->id + ": not listed"].push_back(who);
            continue;
        }
        const auto& a = was[s.kind->id][s.from];
        const auto& b = it->second;
        if (a.group_name != b.group_name) problems[s.kind->id + ": in another group"].push_back(who + " (" + a.group_name + " -> " + b.group_name + ")");
        if (a.name != b.name && b.name != s.id && a.name != a.id) problems[s.kind->id + ": another name"].push_back(who + " (" + a.name + " -> " + b.name + ")");
        if (a.name != a.id && b.name == s.id) problems[s.kind->id + ": no name"].push_back(who + " (" + a.name + ")");
        if (a.icon.empty() != b.icon.empty()) problems[s.kind->id + ": picture"].push_back(who + " (" + a.icon + " -> " + b.icon + ")");
        if (s.kind->sections.empty()) continue;
        const auto x = before.store->read(*s.kind, s.from, x4::kEnglish), y = after.store->read(*s.kind, it->first, x4::kEnglish);
        if (!x || !y) {
            problems[s.kind->id + ": cannot be read"].push_back(who);
            continue;
        }
        if (y->summary.group != b.group) problems[s.kind->id + ": another group on its page than in the list"].push_back(who + " (" + b.group + " -> " + y->summary.group + ")");
        for (auto& [key, value] : x->values) {
            const auto now = y->values.find(key);
            std::string l = flat(value), r = now == y->values.end() ? "(no such field)" : flat(now->second);
            if (l != r && lower(l) != lower(s.from) && r.find(s.id) == r.npos && (s.macro.empty() || r.find(s.macro) == r.npos))
                problems[s.kind->id + "." + key + ": another value"].push_back(who + " (" + l.substr(0, 60) + " -> " + r.substr(0, 60) + ")");
        }
    }

    // what hangs at a ship: a stranger in every slot its original goes in, and a strange ship with the same slots and choices
    std::size_t ships = 0;
    for (auto& s : d.all) {
        if (s.kind->id != "ship" || s.macro.empty() || ships >= 12) continue;
        ++ships;
        const auto x = x4::equipment_slots(*before.game, *before.index, s.macro_from), y = x4::equipment_slots(*after.game, *after.index, s.macro);
        if (x.slots.size() != y.slots.size()) problems["ship: slots"].push_back(s.from + " (" + std::to_string(x.slots.size()) + " -> " + std::to_string(y.slots.size()) + ")");
    }
    std::map<std::string, x4::Equipment> items;
    for (auto& i : x4::load_equipment(*after.game, *after.index)) items[lower(i.macro)] = i;
    for (auto& s : d.all) {
        if (s.macro.empty()) continue;
        const auto from = items.find(lower(s.macro_from)), to = items.find(s.macro);
        if (from == items.end()) continue;
        if (to == items.end()) problems["equipment: not offered for a slot"].push_back(s.from + " as " + s.macro);
        else if (to->second.cls != from->second.cls || to->second.tags != from->second.tags || to->second.ware.empty() != from->second.ware.empty())
            problems["equipment: offered as something else"].push_back(s.from + " as " + s.macro);
    }

    std::set<std::string> thrusters;
    for (auto& t : x4::thrusters_fitting(*after.game, *after.index, "small medium large extralarge")) thrusters.insert(lower(t.name));
    for (auto& s : d.all)
        if (thrusters.contains(lower(s.macro_from)) && !thrusters.contains(s.macro)) problems["thrusters: not offered"].push_back(s.from + " as " + s.macro);
    // nothing got worse for the game's own
    for (auto& [kind, list] : was)
        for (auto& x : after.store->list(*x4::find_entity_kind(kind), x4::kEnglish))
            if (const auto it = list.find(x.id); it != list.end() && it->second.name != x.name) problems[kind + ": the game's own changed its name"].push_back(x.id);

    int bad = 0;
    for (auto& [what, who] : problems) {
        const auto reason = kByName.find(what);
        std::cout << (reason == kByName.end() ? "! " : "  ") << what << ", " << who.size() << " of " << tried[what.substr(0, what.find_first_of(":."))] << "\n";
        for (std::size_t i = 0; i < std::min<std::size_t>(3, who.size()); ++i) std::cout << "      " << who[i] << "\n";
        if (reason != kByName.end()) std::cout << "      " << reason->second << "\n";
        else ++bad;
    }
    std::cout << d.all.size() << " strangers of " << tried.size() << " kinds";
    if (!left_out.empty()) {
        std::cout << "; not tried:";
        for (auto& k : left_out) std::cout << " " << k;
    }
    std::cout << "\n";
    if (!keep) fs::remove_all(folder);
    else std::cout << folder.string() << "\n";
    std::cout << (bad ? std::to_string(bad) + " kinds of problems\n" : "all good\n");
    return bad ? 1 : 0;
} catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << "\n";
    return 2;
}
