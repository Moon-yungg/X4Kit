// x4kit-soak: plays random sequences of what a modder does with entities (change, copy, save again, take back, remove, put back) against
// the installed game, in a scratch project, and checks after each step what single tests miss: the features' interplay.
//   - a change arrives, and changes nobody else (but who shares the model or projectile with an original of the game)
//   - a copy is like what it was made from, and is left alone by whatever becomes of that one
//   - saving what is there already changes no byte
//   - what is taken back or removed leaves nothing: at the end of a round only content.xml is there
// Deterministic: --seed N reproduces a run. The game is only read.
//
//   x4kit-soak [--seconds 60] [--seed 1] [--kind ship] [--game <folder>] [--with <folder>] [--keep] [--verbose]
// --with: a folder with mods, whose things it plays with instead of the game's: what `x4kit-strangers --keep`
// leaves behind, or real mods
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <random>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "x4/entity.h"
#include "x4/error.h"
#include "x4/gamefs.h"
#include "x4/index.h"
#include "x4/text.h"

namespace fs = std::filesystem;
using x4::EntityData, x4::EntityKind, x4::EntityStore, x4::EntityValue, x4::Field, x4::FieldType;

namespace {

constexpr int kLang = x4::kEnglish;

std::string flat(const EntityValue& v) {
    std::string s = v.present ? v.text : "~";
    for (auto& row : v.rows) {
        s += "{";
        for (auto& [k, c] : row) s += k + "=" + flat(c) + ";";
        s += "}";
    }
    return s;
}

struct Soak {
    fs::path project;
    x4::GameFsOptions options;
    std::shared_ptr<const x4::GameFs> with, without;
    std::unique_ptr<EntityStore> store;
    std::mt19937 random;
    bool verbose = false;
    std::vector<std::string> log;  // the steps of this round
    std::map<std::string, std::string> found;  // problem, without names -> the first case
    std::map<std::string, std::size_t> times, refused;
    std::size_t steps = 0;
    std::unique_ptr<EntityStore> bare;  // --with: the game without these mods
    std::set<std::string> asked;        // the kinds in `ids`
    std::map<std::string, std::vector<std::string>> ids;  // of each kind, of the game

    std::size_t pick(std::size_t n) { return n ? random() % n : 0; }

    void open() {
        if (!without) {
            auto views = x4::open_views(options);
            with = views.with, without = views.without;
        } else with = x4::GameFs::open(options, without.get());
        auto texts = [known = std::make_shared<std::map<int, std::shared_ptr<const x4::TextDb>>>(), game = with](int l) {
            auto& t = (*known)[l];
            if (!t) t = std::make_shared<x4::TextDb>(x4::TextDb::load(*game, l));
            return t;
        };
        auto next = std::make_unique<EntityStore>(with, without, std::make_shared<x4::AssetIndex>(x4::AssetIndex::load(*with)), "x4soak", texts);
        if (store) next->take_over(*store);
        store = std::move(next);
    }
    void write(const x4::EditedFiles& files) {
        auto all = store->unused_texts(files);  // (in one go, as the editor writes them)
        for (auto& [path, doc] : files) {
            if (all.contains(path)) continue;
            auto& copy = all[path];
            if (doc) copy = std::make_unique<pugi::xml_document>(), copy->reset(*doc);
        }
        x4::write_project_files(*without, project, all);
        open();
    }
    std::map<std::string, std::string> on_disk() const {
        std::map<std::string, std::string> out;
        for (auto& e : fs::recursive_directory_iterator(project))
            if (e.is_regular_file() && e.path().filename() != "content.xml") {
                std::ifstream in(e.path(), std::ios::binary);
                out[e.path().lexically_relative(project).generic_string()] = std::string(std::istreambuf_iterator<char>(in), {});
            }
        return out;
    }
    void problem(const std::string& what, const std::string& detail) {
        if (times[what]++) return;
        std::string all = detail + "\n";
        for (auto& l : log) all += "      " + l + "\n";
        found[what] = all;
        std::cout << "! " << what << "\n    " << all << std::flush;
    }
    std::string of_game(const EntityKind& kind) {
        auto& known = ids[kind.id];
        if (!asked.insert(kind.id).second) return known.empty() ? "" : known[pick(known.size())];
        std::set<std::string> plain;  // (what is there without the mods)
        if (!options.extension_dirs.empty()) {
            if (!bare) {
                x4::GameFsOptions o;
                o.game = options.game;
                std::shared_ptr<const x4::GameFs> game = x4::GameFs::open(o);
                bare = std::make_unique<EntityStore>(game, game, std::make_shared<x4::AssetIndex>(x4::AssetIndex::load(*game)), "",
                                                     [t = std::make_shared<x4::TextDb>(x4::TextDb::load(*game, kLang))](int) { return t; });
            }
            for (auto& s : bare->list(kind, kLang)) plain.insert(s.id);
        }
        for (auto& s : store->list(kind, kLang))
            if (!s.added && !plain.contains(s.id)) known.push_back(s.id);
        return known.empty() ? "" : known[pick(known.size())];
    }

    // another value for a field: one an entity of the kind really has, or a number beside the one there is
    std::optional<EntityValue> another(const EntityKind& kind, const Field& f, const EntityData& d) {
        const auto it = d.values.find(f.key);
        if (it == d.values.end()) return {};
        const auto& now = it->second;
        if (f.type == FieldType::Rows) return other_rows(f, now);
        EntityValue v;
        v.present = true;
        if (f.type == FieldType::Name || (f.type == FieldType::Text && f.path.find("name") != f.path.npos)) return v.text = "Soak \xC3\xA4 & <" + std::to_string(random() % 1000) + ">", v;
        if (f.type == FieldType::Number || f.type == FieldType::Integer) return number(f, now);
        if (f.type == FieldType::Bool) return v.text = now.text == "1" || now.text == "true" ? "0" : "1", v;
        if (f.type == FieldType::Choice && !f.choices.empty()) return v.text = f.choices[pick(f.choices.size())].value, v.present = !v.text.empty(), v;
        for (int i = 0; i < 8; ++i) {
            const auto other = store->read(kind, of_game(kind), kLang);
            if (!other) continue;
            const auto at = other->values.find(f.key);
            if (at != other->values.end() && at->second.present && at->second.text != now.text) return v.text = at->second.text, v;
        }
        return {};
    }
    std::optional<EntityValue> number(const Field& f, const EntityValue& now) {
        double n = 0;
        try { n = now.text.empty() ? 1 : std::stod(now.text); } catch (...) { return {}; }
        n = f.type == FieldType::Integer ? std::floor(n) + 1 + static_cast<double>(pick(20)) : std::round((n * 1.25 + 0.125) * 1000) / 1000;
        if (n > f.max) n = std::isfinite(f.min) ? f.min : f.max;
        if (n < f.min) n = f.min;
        std::ostringstream s;
        s.precision(12);
        s << n;
        EntityValue v;
        v.present = true, v.text = s.str();
        return v;
    }
    std::optional<EntityValue> other_rows(const Field& f, EntityValue v) {
        v.present = true;
        const auto own = [&](const std::map<std::string, EntityValue>& r) { return !f.own_rows.empty() && r.at(f.columns[0].key).text.starts_with(f.own_rows); };
        const auto text = [](std::string s) { EntityValue c; return c.present = true, c.text = std::move(s), c; };
        if (!f.own_rows.empty() && pick(2)) {  // a place of its own: one more, or one less
            for (std::size_t i = 0; i < v.rows.size(); ++i)
                if (own(v.rows[i]) && pick(2)) return v.rows.erase(v.rows.begin() + static_cast<std::ptrdiff_t>(i)), v;
            std::map<std::string, EntityValue> row{{"name", text(f.own_rows + "soak_" + std::to_string(random() % 100000))}, {"x", text("1.5")}, {"y", text("2")}, {"z", text("-3")}, {"turn", text("90 0 0")}};
            if (f.key == "mounts") row["tags"] = text(pick(2) ? "turret medium combat" : "weapon small combat"), row["group"] = text("");
            else row["macro"] = text(pick(2) ? "dockarea_arg_s_ship_01_macro" : "dockarea_arg_m_ship_01_macro"), row["line"] = text(pick(2) ? "0 50 0" : ""), row["leave"] = text(""), row["path"] = text(""), row["whole"] = text(pick(2) ? "1" : "0");
            v.rows.push_back(row);
            return v;
        }
        if (v.rows.empty()) return {};
        const auto at = pick(v.rows.size());
        if ((!f.fixed_rows || f.can_go) && pick(3) == 0) return v.rows.erase(v.rows.begin() + static_cast<std::ptrdiff_t>(at)), v;
        for (std::size_t i = 0, n = pick(f.columns.size()); i < f.columns.size(); ++i) {
            const auto& c = f.columns[(i + n) % f.columns.size()];
            if (c.readonly || (c.type != FieldType::Number && c.type != FieldType::Integer)) continue;
            auto cell = v.rows[at].find(c.key);
            if (cell == v.rows[at].end() || (f.fixed_rows && !cell->second.present)) continue;
            if (auto w = number(c, cell->second)) return cell->second = *w, v;
        }
        return {};
    }

    static std::string without_numbers(std::string s) {
        std::string out;
        for (char c : s) if (!isdigit(static_cast<unsigned char>(c))) out += c;
        return out;
    }
    template <class F> bool attempt(const std::string& what, F&& f) {
        ++steps;
        log.push_back(what);
        if (verbose) std::cout << "  " << what << std::endl;
        try {
            return f(), true;
        } catch (const x4::Error& e) {  // refused with a reason: the project must be as it was
            log.back() += "   -> refused: " + std::string(e.what());
            ++refused[what.substr(0, what.find(' ')) + ": " + without_numbers(e.what())];
        } catch (const std::exception& e) {
            problem("a foreign exception: " + std::string(e.what()), what);
        }
        return false;
    }

    using Values = std::map<std::string, std::string>;
    struct Known {
        std::string id, from;  // from: the copy's original
        Values values;
        std::string component, shot;
        bool added = false, there = true;
    };
    Values values_of(const EntityData& d) {
        Values v;
        for (auto& [k, x] : d.values) v[k] = flat(x);
        return v;
    }
    void look(const EntityKind& kind, Known& k) {
        const auto d = store->read(kind, k.id, kLang);
        k.there = static_cast<bool>(d);
        if (!d) return;
        k.values = values_of(*d), k.component = d->component_path, k.shot = d->shot_path, k.added = d->summary.added;
    }
    // what stands otherwise than before, apart from `changed`
    void others(const EntityKind& kind, std::vector<Known>& all, const Known* changed, const std::string& step) {
        for (auto& k : all) {
            if (&k == changed) continue;
            Known now = k;
            look(kind, now);
            if (now.there != k.there) problem(kind.id + ": " + step + " of one entity makes another " + (now.there ? "appear" : "go"), k.id);
            else if (now.there)
                for (auto& [key, was] : k.values) {
                    const auto f = x4::find_field(kind, key);
                    if (now.values[key] == was) continue;
                    if (key == "pads") {  // (points given to a pad for all ships show with every ship that has it)
                        static const std::regex pad_only("(line|leave|path|whole)=[^;}]*;");
                        if (std::regex_replace(now.values[key], pad_only, "") == std::regex_replace(was, pad_only, "")) continue;
                    }
                    if (key == "motions") continue;  // (they go with the meshes, which a copy shares; its page says so)
                    // the model of an original belongs to all that show it
                    const bool one_shot = changed && !k.shot.empty() && k.shot == changed->shot;
                    // (a copied launcher keeps its missile, a ware of its own: docs/ENTITIES.md)
                    const bool missile = f && f->part == 3 && one_shot && k.shot.find("/missile_") != std::string::npos;
                    const bool shared = missile || (f && f->part >= 2 && changed && !changed->added && (k.component == changed->component || one_shot));
                    if (!shared) problem(kind.id + "." + key + ": " + step + " of one entity changes another (" + (k.added ? "a copy" : "of the game") + ")", k.id + ": " + was.substr(0, 300) + "\n    now " + now.values[key].substr(0, 300));
                }
            k = now;
        }
    }
    void sound(const EntityKind& kind) {  // what the project names must be there
        for (auto* index : {&store->index().macros, &store->index().components})
            for (auto& [path, text] : on_disk())
                if (path == (index == &store->index().macros ? "index/macros.xml" : "index/components.xml"))
                    for (std::size_t at = 0; (at = text.find("<entry name=\"", at)) != text.npos;) {
                        at += 13;
                        const auto name = text.substr(at, text.find('"', at) - at);
                        const auto e = index->resolve(name);
                        if (!e || !e->exists) problem(kind.id + ": the index names a file that is not there", name);
                    }
        for (auto& [path, text] : on_disk()) {
            const auto& components = store->index().components;
            for (std::size_t at = 0; path.ends_with("_macro.xml") && (at = text.find("<component ref=\"", at)) != text.npos;) {
                at += 16;
                const auto name = text.substr(at, text.find('"', at) - at);
                if (const auto e = components.resolve(name); !e || !e->exists) problem(kind.id + ": a macro names a component that is not there", path + " " + name);
            }
        }
    }

    void change(const EntityKind& kind, std::vector<Known>& all, Known& k) {
        const auto d = store->read(kind, k.id, kLang);
        if (!d) return;
        std::vector<const Field*> fields;
        for (auto& s : kind.sections)
            for (auto& f : s.fields)
                if (!f.readonly && d->values.contains(f.key)) fields.push_back(&f);
        if (fields.empty()) return;
        std::vector<x4::EntityChange> changes;
        std::string what = "change " + kind.id + " " + k.id;
        for (std::size_t i = 0, n = 1 + pick(3); i < n; ++i) {
            const Field* f = fields[pick(fields.size())];
            if (!pick(3))  // (the lists and models are where files are shared)
                for (int t = 0; t < 20 && f->part < 2 && f->type != FieldType::Rows; ++t) f = fields[pick(fields.size())];
            if (std::any_of(changes.begin(), changes.end(), [&](auto& c) { return c.key == f->key; })) continue;
            if (auto v = another(kind, *f, *d)) {
                changes.push_back({f->key, *v, f->can_go ? std::optional(d->values.at(f->key)) : std::nullopt});
                what += " " + f->key + "=" + flat(*v).substr(0, 60);
            }
        }
        if (changes.empty()) return;
        const auto before = on_disk();
        if (!attempt(what, [&] { write(store->edit(kind, k.id, changes, kLang)); })) {
            if (on_disk() != before) problem(kind.id + ": a refused change leaves the project changed", what);
            return;
        }
        const auto was = k.values;
        look(kind, k);
        if (!k.there) return problem(kind.id + ": a change makes the entity go", what);
        for (auto& c : changes) {
            const auto f = x4::find_field(kind, c.key);
            if (f->can_go && store->read(kind, k.id, kLang)->values.at(c.key).rows.size() != c.value.rows.size()) problem(kind.id + "." + c.key + ": a place does not come or go", what);
            if (f->type == FieldType::Rows || f->type == FieldType::Name) continue;
            const auto now = store->read(kind, k.id, kLang)->values.at(c.key);
            if (now.text != c.value.text) problem(kind.id + "." + c.key + ": the change does not arrive", what + "\n    reads " + now.text);
        }
        for (auto& [key, now] : k.values) {
            const auto f = x4::find_field(kind, key);
            const bool meant = std::any_of(changes.begin(), changes.end(), [&](auto& c) { return c.key == key || (f && f->goes_with == c.key); });
            if (key == "bullet") continue;  // (a copy's projectile becomes its own with its first change)
            if ((key == "yaw_min" || key == "tilt_min" || key == "yaw_max" || key == "tilt_max") && was.at(key) == "~") continue;  // (a turret's limit needs its other end: settle_limits)
            if (!meant && was.contains(key) && was.at(key) != now) problem(kind.id + "." + key + ": changes along with " + changes[0].key, was.at(key).substr(0, 300) + "\n    now " + now.substr(0, 300));
        }
        others(kind, all, &k, "a change");
    }
    void again(const EntityKind& kind, std::vector<Known>& all, Known& k) {
        const auto d = store->read(kind, k.id, kLang);
        if (!d) return;
        std::vector<x4::EntityChange> same;
        for (auto& [key, v] : d->values)
            if (const auto f = x4::find_field(kind, key); f && !f->readonly && f->type != FieldType::Name && (v.present || f->type == FieldType::Rows)) same.push_back({key, v});
        const auto before = on_disk();
        if (!attempt("save again " + kind.id + " " + k.id, [&] { write(store->edit(kind, k.id, same, kLang)); })) return;
        const auto after = on_disk();
        for (auto& [path, text] : after)
            if (!before.contains(path) || before.at(path) != text) problem(kind.id + ": saving what is there changes a file (" + without_numbers(fs::path(path).extension().string()) + ")", path + "\n" + text.substr(0, 1200));
        others(kind, all, nullptr, "saving again");
    }
    bool revert(const EntityKind& kind, std::vector<Known>& all, Known& k) {
        const auto d = store->read(kind, k.id, kLang);
        if (d && d->summary.added) return remove(kind, all, k);
        // as the editor's "Reset to game" (host/entities.cpp, entity.revert)
        const bool ok = attempt("reset " + kind.id + " " + k.id, [&] {
            if (!d) write(store->put_back(kind, k.id));  // (with what was changed on its model before: that goes next)
            const auto there = store->read(kind, k.id, kLang);
            if (!there) return;
            std::vector<x4::EntityChange> changes;
            for (auto& [key, v] : there->game_values)
                if (const auto f = x4::find_field(kind, key); f && !f->readonly && !(there->values.at(key) == v)) changes.push_back({key, v});
            if (!changes.empty()) write(store->edit(kind, k.id, changes, kLang));
        });
        if (!ok) return problem(kind.id + ": a reset is refused", log.back()), false;
        if (const auto now = store->read(kind, k.id, kLang)) {
            for (auto& [key, v] : now->game_values)
                if (const auto f = x4::find_field(kind, key); f && !f->readonly && !(now->values.at(key) == v)) problem(kind.id + "." + key + ": is not the game's after a reset", k.id + ": " + flat(now->values.at(key)).substr(0, 300) + "\n    game " + flat(v).substr(0, 300));
        } else problem(kind.id + ": is not there after a reset", k.id);
        look(kind, k);
        others(kind, all, &k, "a reset");
        return true;
    }
    bool remove(const EntityKind& kind, std::vector<Known>& all, Known& k) {
        const bool copy = k.added;
        if (!attempt("remove " + kind.id + " " + k.id, [&] { write(store->remove(kind, k.id)); })) return false;
        look(kind, k);
        if (k.there) problem(kind.id + ": is still there after it was removed", k.id);
        if (copy)
            for (auto& [path, text] : on_disk())
                // (a copy's hangar keeps the name its place had on the model it was copied from: only the copy's two files say it)
                if (const auto at = std::regex_replace(path + "\n" + text, std::regex("con_x4kithangar_\\w+"), "").find(k.id); at != std::string::npos) problem(kind.id + ": a removed copy is still named in " + without_numbers(path.substr(0, path.find('/'))), path + "\n" + (path + "\n" + text).substr(at < 400 ? 0 : at - 400, 600));
        others(kind, all, &k, "removing");
        return true;
    }
    void copy(const EntityKind& kind, std::vector<Known>& all, const std::string& from) {
        const auto source = store->read(kind, from, kLang);
        if (!source) return;
        Known k;
        k.id = "soak" + std::to_string(steps) + "x", k.from = from;
        if (!attempt("copy " + kind.id + " " + from + " -> " + k.id, [&] { write(store->duplicate(kind, from, k.id, "Soak copy", kLang)); })) return;
        look(kind, k);
        if (!k.there) return problem(kind.id + ": a copy is not there", k.id);
        for (auto& [key, was] : values_of(*source))
            // (a changed projectile becomes the copy's own; a copied job must find places the mod does not bring)
            if (const auto f = x4::find_field(kind, key); f && f->type != FieldType::Name && key != "bullet" && key != "match_extension" && f->path != kind.name && k.values[key] != was) problem(kind.id + "." + key + ": a copy has another value", from + ": " + was.substr(0, 300) + "\n    copy " + k.values[key].substr(0, 300));
        others(kind, all, nullptr, "copying");
        all.push_back(k);
    }

    void round(const EntityKind& kind) {
        log.clear();
        std::vector<Known> all;
        all.reserve(32);
        const auto first = of_game(kind);
        if (first.empty()) return;
        // one, its neighbour in the file (often a variant with the same model), and any other
        auto& known = ids[kind.id];
        const auto at = static_cast<std::size_t>(std::find(known.begin(), known.end(), first) - known.begin());
        const std::vector<std::string> three{first, known[(at + 1) % known.size()], of_game(kind)};
        for (auto& id : three) {
            if (std::any_of(all.begin(), all.end(), [&](auto& k) { return k.id == id; })) continue;
            Known k;
            k.id = id;
            all.push_back(k);
            look(kind, all.back());
            if (!all.back().there) all.pop_back();
        }
        for (std::size_t i = 0, n = 6 + pick(8); i < n && !all.empty(); ++i) {
            auto& k = all[pick(all.size())];
            switch (pick(10)) {
                case 0: case 1: case 2: case 3: if (k.there) change(kind, all, k); break;
                case 4: case 5: if (k.there && !kind.no_copy && all.size() < 10) copy(kind, all, std::string(k.id)); break;
                case 6: if (k.there) again(kind, all, k); break;
                case 7: case 8: if (k.there || !k.from.size()) revert(kind, all, k); break;
                case 9: if (k.there && !kind.no_remove) remove(kind, all, k); break;
            }
        }
        sound(kind);
        std::shuffle(all.begin(), all.end(), random);
        for (auto& k : all)
            if (k.there || k.from.empty()) revert(kind, all, k);
        // points given to a pad for all ships are the pad's own change: no ship takes them back
        if (kind.id == "ship")
            for (const char* pad : {"dockarea_arg_s_ship_01_macro", "dockarea_arg_m_ship_01_macro"}) attempt(std::string("reset pad ") + pad, [&] { write(store->edit_pad(pad, {})); });
        const auto left = on_disk();
        for (auto& [path, text] : left) problem(kind.id + ": left over at the end: " + without_numbers(path.substr(0, path.find('/'))), path + "\n" + text.substr(0, 1200));
        if (!left.empty()) {  // a clean start for the next round
            for (auto& e : fs::directory_iterator(project))
                if (e.path().filename() != "content.xml") fs::remove_all(e.path());
            open();
        }
    }
};

}  // namespace

int main(int argc, char** argv) try {
    double seconds = 60;
    unsigned seed = 1;
    std::string only;
    bool keep = false;
    Soak s;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto value = [&] {
            if (i + 1 >= argc) throw x4::Error(a + " needs a value");
            return std::string(argv[++i]);
        };
        if (a == "--seconds") seconds = std::stod(value());
        else if (a == "--seed") seed = static_cast<unsigned>(std::stoul(value()));
        else if (a == "--kind") only = value();
        else if (a == "--game") s.options.game = value();
        else if (a == "--with") s.options.extension_dirs = {value()};
        else if (a == "--keep") keep = true;
        else if (a == "--verbose") s.verbose = true;
        else throw x4::Error("unknown option " + a);
    }
    s.random.seed(seed);
    // a new folder of its own: nothing that is there is ever touched
    std::random_device entropy;
    s.project = fs::temp_directory_path() / ("x4kit-soak-" + std::to_string(entropy()) + "-" + std::to_string(seed));
    if (!fs::create_directory(s.project)) throw x4::Error("the scratch folder is there already");
    std::ofstream(s.project / "content.xml", std::ios::binary) << "<content id=\"x4soak\" version=\"100\" name=\"Soak\" enabled=\"1\" save=\"0\"/>\n";
    s.options.extension_folders = {s.project};
    s.open();
    std::vector<const EntityKind*> kinds;
    for (auto& k : x4::entity_kinds())
        if (!k.sections.empty() && (only.empty() || k.id == only)) kinds.push_back(&k);
    if (kinds.empty()) throw x4::Error("no such kind");
    const auto until = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
    std::map<std::string, int> rounds;
    std::vector<const EntityKind*> turn;
    while (std::chrono::steady_clock::now() < until) {
        if (turn.empty()) turn = kinds, std::shuffle(turn.begin(), turn.end(), s.random);
        const auto* k = turn.back();
        turn.pop_back();
        s.round(*k);
        ++rounds[k->id];
    }
    std::cout << "\nrefused, with a reason:\n";
    for (auto& [what, n] : s.refused) std::cout << "  " << n << "x " << what << "\n";
    std::cout << s.steps << " steps, " << rounds.size() << " kinds, seed " << seed << "\n";
    if (!keep) fs::remove_all(s.project);
    else std::cout << s.project.string() << "\n";
    std::cout << (s.found.empty() ? "all good\n" : std::to_string(s.found.size()) + " kinds of problems\n");
    return s.found.empty() ? 0 : 1;
} catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << "\n";
    return 2;
}
