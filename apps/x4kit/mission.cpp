// x4kit-cli mission: Mission Director scripts as steps with values (docs/MISSIONS.md)
#include <algorithm>
#include <format>
#include <iostream>
#include <map>
#include <set>

#include "commands.h"
#include "x4/entity.h"
#include "x4/error.h"
#include "x4/extension.h"
#include "x4/index.h"
#include "x4/mission.h"
#include "x4/schema.h"
#include "x4/xml_diff.h"

namespace {

std::string printable_text(std::string_view s, bool newlines) {
    std::string out;
    for (char c : s) {
        auto u = static_cast<unsigned char>(c);
        if (c == '\n' && !newlines) out += "\\n";
        else if ((u < 0x20 && c != '\n') || u == 0x7F) out += std::format("\\{:03o}", u);
        else out += c;
    }
    return out;
}

std::string words(const std::vector<x4::MissionWord>& list) {
    std::string out;
    for (auto& w : list) out += (out.empty() || out.ends_with("(") || w.text == ")" ? "" : " ") + w.text;
    return out;
}

// attributes that differ between two documents of one structure; any other difference counts as a million
std::size_t changed_attributes(const pugi::xml_node& a, const pugi::xml_node& b) {
    std::size_t n = std::string_view(a.name()) != b.name() || std::string_view(a.value()) != b.value() ? 1000000 : 0;
    auto x = a.first_attribute(), y = b.first_attribute();
    for (; x && y; x = x.next_attribute(), y = y.next_attribute()) n += std::string_view(x.value()) != y.value();
    if (x || y) n += 1000000;
    auto c = a.first_child(), d = b.first_child();
    for (; c && d; c = c.next_sibling(), d = d.next_sibling()) n += changed_attributes(c, d);
    return c || d ? n + 1000000 : n;
}

// every value of every mission script through edit() and make_diff (which applies its own patch as a check)
int check_missions(const std::shared_ptr<const x4::GameFs>& fs) {
    std::map<int, std::shared_ptr<const x4::TextDb>> texts;
    x4::MissionStore store(fs, fs, "x4kit_check", [&](int l) {
        auto& t = texts[l];
        if (!t) t = std::make_shared<x4::TextDb>(x4::TextDb::load(*fs, l));
        return t;
    });
    std::size_t scripts = 0, values = 0, computed = 0, single = 0, structural = 0, bad = 0;
    std::map<std::string, std::size_t> kinds;
    for (auto& s : store.list(x4::kEnglish)) {
        ++scripts;
        try {
            auto d = store.read(s.id, x4::kEnglish);
            std::map<std::string, const x4::MissionValue*> all;
            for (auto& v : d->variants)
                for (auto& t : v.values) all.emplace(t.key, &t);
            for (auto& c : d->cues)
                for (auto& st : c.steps) {
                    ++kinds[st.kind];
                    for (auto& v : st.values) all.emplace(v.key, &v);
                }
            for (auto& c : d->cues)
                for (auto& k : c.conditions) {
                    ++kinds["when " + k.kind];
                    for (auto& v : k.values) all.emplace(v.key, &v);
                }
            std::vector<x4::MissionChange> same, other;
            std::set<std::string> attributes;
            for (auto& [key, v] : all) {
                same.push_back({key, v->text, v->text});
                std::string next = v->text;
                switch (v->type) {
                    case x4::MissionValueType::Expression: ++computed; continue;
                    case x4::MissionValueType::Integer: next = std::to_string(std::stoll(v->text) + (v->unit == "%" && v->text == "100" ? -1 : 1)); break;
                    case x4::MissionValueType::Number: next = "77.5"; break;
                    case x4::MissionValueType::Bool: next = v->text == "true" ? "false" : "true"; break;
                    case x4::MissionValueType::Ref:
                        next = v->ref == "faction" ? (v->text == "argon" ? "teladi" : "argon") : v->ref == "sector" ? "Cluster_01_Sector001_macro"
                             : v->key.find("macro") != std::string::npos ? "" : v->text == "ice" ? "ore" : "ice";
                        if (next.empty() || next == v->text) continue;
                        try {  // (an item the script names by its macro takes only one that has one)
                            store.edit(s.id, {{key, next, {}}}, x4::kEnglish);
                        } catch (const x4::Error&) {
                            continue;
                        }
                        break;
                    case x4::MissionValueType::Choice: next = v->text == "level.easy" ? "level.hard" : "level.easy"; break;
                    default: next = "It's (a) \\ check " + std::to_string(values); break;
                }
                ++values;
                other.push_back({key, next, v->text});
                if (v->type != x4::MissionValueType::GameText) attributes.insert(key.substr(0, key.find_first_of("#~")));
            }
            for (auto& [path, doc] : store.edit(s.id, same, x4::kEnglish))
                if (x4::make_diff(*store.document(path), *doc).ops) throw x4::Error("saving it unchanged gives a patch");
            for (auto& [path, doc] : store.edit(s.id, other, x4::kEnglish)) {
                x4::make_diff(*store.document(path), *doc, x4::project_diff_options(path));
                if (path != s.id) continue;
                auto n = changed_attributes(store.document(path)->document_element(), doc->document_element());
                if (n != attributes.size()) throw x4::Error(std::to_string(attributes.size()) + " edited attributes, " + std::to_string(n) + " changed");
            }
            // alone, a few per script: a diff of a big story takes tens of milliseconds
            for (std::size_t i = 0; i < other.size(); i += std::max<std::size_t>(1, other.size() / 6)) {
                auto files = store.edit(s.id, {other[i]}, x4::kEnglish);
                auto it = files.find(s.id);
                if (it == files.end()) continue;  // a text on the game's own page
                ++single;
                if (auto n = x4::make_diff(*store.document(s.id), *it->second, x4::project_diff_options(s.id)).ops; n != 1)
                    throw x4::Error(other[i].key + " alone gives " + std::to_string(n) + " ops");
            }
            // the steps: a block at the end of a cue and behind a step, and what each kind of step says may be done with it
            auto operate = [&](x4::MissionOp op) {
                ++structural;
                auto files = store.edit(s.id, std::vector<x4::MissionOp>{op}, x4::kEnglish);
                if (!x4::make_diff(*store.document(s.id), *files.at(s.id), x4::project_diff_options(s.id)).ops) throw x4::Error(op.kind + " " + op.at + " changes nothing");
            };
            std::set<std::string> tried;
            for (auto& c : d->cues) {
                if (std::find(c.can.begin(), c.can.end(), "insert") != c.can.end() && !c.steps.empty() && tried.insert("insert").second) {
                    operate({"insert", {}, c.name + ":", "notify", {{"text", "X"}}});
                    operate({"insert", {}, c.name + ":", "ships", {{"ship", "ship_arg_s_fighter_01_a"}, {"amount", "2"}, {"faction", "xenon"}, {"sector", "Cluster_01_Sector001_macro"}}});
                }
                for (auto& st : c.steps)
                    for (auto& w : st.can) {
                        if (!tried.insert(st.kind + w).second) continue;
                        x4::MissionOp op{w == "up" || w == "down" ? "move" : w == "after" ? "insert" : w, {}, st.place, "money", {}, w == "up" ? -1 : 1};
                        if (w == "after") op.values = {{"money", "5"}};
                        operate(op);
                    }
            }
        } catch (const std::exception& e) {
            ++bad;
            std::cout << s.id << ": " << e.what() << "\n";
        }
    }
    // a mission of one's own from every building block, against the game's schema
    try {
        const std::map<std::string, std::string> things{{"ship", "ship_arg_m_trans_container_01_a"}, {"ware", "energycells"}, {"faction", "argon"}, {"enemy", "xenon"},
                                                        {"sector", "Cluster_01_Sector001_macro"}, {"target", "Cluster_01_Sector001_macro"}, {"difficulty", "level.easy"},
                                                        {"relation", "noenemy"}};
        auto filled = [&](const std::vector<x4::Field>& fields) {
            std::map<std::string, std::string> out;
            for (auto& f : fields) {
                auto t = things.find(f.key);
                out[f.key] = t != things.end() ? t->second : f.type == x4::FieldType::Name ? "Text" : "1";
            }
            return out;
        };
        x4::MissionStore::NewMission m{"x4kit_check", filled(x4::new_mission_fields()), {}};
        for (auto& b : x4::mission_blocks())
            if (b.where == "step") m.steps.push_back({b.id, filled(b.fields)});
        store.create(m, x4::kEnglish);
        std::cout << "a new mission of " << m.steps.size() << " steps: fine\n";
    } catch (const std::exception& e) {
        ++bad;
        std::cout << "a new mission: " << e.what() << "\n";
    }
    std::cout << scripts << " scripts, " << values << " editable values, " << computed << " computed, " << single << " changed alone with one op each, " << structural << " changes of steps, " << bad << " problems\n";
    for (auto& [k, n] : kinds) std::cout << "  " << k << "\t" << n << "\n";
    return bad ? 1 : 0;
}

}  // namespace

int cmd_mission(const CommandLine& a, const x4::GameFsOptions& options) {
    const bool changes = a.has("changes"), revert = a.has("revert"), save = a.pos.size() > 2;
    const auto projects = options.extension_folders;
    if (a.has("blocks")) {
        auto fields = [](const std::vector<x4::Field>& list) {
            for (auto& f : list) {
                std::cout << "    " << f.key << "\t" << f.label << (f.unit.empty() ? "" : " [" + f.unit + "]") << (f.ref.empty() ? "" : " (id of a " + f.ref + ")")
                          << (f.optional ? " (may be left out)" : "");
                for (auto& c : f.choices) std::cout << " " << c.value;
                std::cout << "\n";
            }
        };
        for (auto& b : x4::mission_blocks()) {
            std::cout << b.where << " " << b.id << "\t" << b.label << (b.help ? std::string(": ") + b.help : "") << "\n    after " << b.example << "\n";
            fields(b.fields);
        }
        std::cout << "new mission\n";
        fields(x4::new_mission_fields());
        return 0;
    }
    if ((changes || save || revert) && projects.size() != 1) throw x4::Error("this needs exactly one --project <dir>");
    const int lang = std::stoi(a.get("lang", std::to_string(x4::kEnglish)));
    std::shared_ptr<const x4::GameFs> with = x4::GameFs::open(options), without = with;
    std::string project;
    if (projects.size() == 1) {
        project = x4::parse_extension(projects[0]).id;
        auto o = options;
        o.extension_folders.clear();
        o.exclude_ids.push_back(project);
        without = x4::GameFs::open(o);
    }
    if (a.has("check")) return check_missions(without);
    if (a.has("schema")) {  // the game's own scripts against its own schema: what the check calls a problem there is no news
        auto schema = x4::Schema::load(*with, "libraries/md.xsd");
        std::map<std::string, std::size_t> messages;
        std::size_t scripts = 0, clean = 0;
        for (auto& [path, vf] : with->files()) {
            if (!vf.base || !path.ends_with(".xml") || !(path.starts_with("md/") || path.contains("/md/"))) continue;
            if (!a.get("schema").empty() && !path.contains(a.get("schema"))) continue;
            auto m = with->merge_xml(path);
            if (std::string_view(m.doc->document_element().name()) != "mdscript") continue;
            ++scripts;
            auto problems = schema->validate(m.doc->document_element());
            clean += problems.empty();
            for (auto& p : problems) {
                ++messages[p.message];
                if (a.has("all")) std::cout << path << "\t" << p.path << "\t" << p.message << "\n";
            }
        }
        std::cout << scripts << " scripts, " << clean << " without a problem\n";
        std::vector<std::pair<std::size_t, std::string>> sorted;
        for (auto& [text, n] : messages) sorted.emplace_back(n, text);
        std::sort(sorted.rbegin(), sorted.rend());
        for (auto& [n, text] : sorted) std::cout << "  " << n << "\t" << text << "\n";
        return 0;
    }
    std::map<int, std::shared_ptr<const x4::TextDb>> texts;
    x4::MissionStore store(with, without, project, [&](int l) {
        auto& t = texts[l];
        if (!t) t = std::make_shared<x4::TextDb>(x4::TextDb::load(*with, l));
        return t;
    });
    auto write = [&](const x4::EditedFiles& files) {
        // texts of the project that nothing names any more go with the change (asked before the files change)
        x4::EntityStore entities(with, without, std::make_shared<x4::AssetIndex>(x4::AssetIndex::load(*with)), project,
                                 [&](int l) { return std::make_shared<x4::TextDb>(x4::TextDb::load(*with, l)); });
        const auto left_over = entities.unused_texts(files);
        for (auto* set : {&files, &left_over})
            for (auto& w : x4::write_project_files(*without, projects[0], *set)) std::cout << w.path << "\t" << w.ops << " ops\n";
        return 0;
    };
    auto pairs = [&](std::size_t from, std::size_t to) {
        std::map<std::string, std::string> out;
        for (std::size_t i = from; i < to; ++i) {
            auto eq = a.pos[i].find('=');
            if (eq == std::string::npos) throw x4::Error("expected <field>=<value>, got " + a.pos[i]);
            out[a.pos[i].substr(0, eq)] = a.pos[i].substr(eq + 1);
        }
        return out;
    };
    // mission new <file> <field>=<value> ... step:<block> <field>=<value> ... step:<block> ...
    if (a.pos.size() > 2 && a.pos[1] == "new") {
        x4::MissionStore::NewMission m;
        m.file = a.pos[2];
        std::vector<std::size_t> starts;
        for (std::size_t i = 3; i < a.pos.size(); ++i)
            if (a.pos[i].starts_with("step:")) starts.push_back(i);
        m.values = pairs(3, starts.empty() ? a.pos.size() : starts[0]);
        for (std::size_t k = 0; k < starts.size(); ++k)
            m.steps.emplace_back(a.pos[starts[k]].substr(5), pairs(starts[k] + 1, k + 1 < starts.size() ? starts[k + 1] : a.pos.size()));
        return write(store.create(m, lang));
    }
    if (changes) {
        for (auto& c : store.project_changes(lang)) {
            std::cout << c.id << " (" << c.name << ")";
            if (!c.key.empty()) std::cout << "\t" << c.where << "\t" << c.label << ": " << printable_text(c.before, true) << " -> " << printable_text(c.after, true);
            std::cout << "\n";
        }
        return 0;
    }
    auto lower = [](std::string s) {
        for (auto& ch : s) if (ch >= 'A' && ch <= 'Z') ch += 32;
        return s;
    };
    if (a.pos.size() < 2) {
        auto want = lower(a.get("find"));
        std::size_t n = 0;
        for (auto& s : store.list(lang)) {
            std::string all;
            for (auto& m : s.missions) all += (all.empty() ? "" : " | ") + m;
            if (!want.empty() && !lower(s.id + " " + s.name + " " + all).contains(want)) continue;
            std::cout << (s.own ? "+" : s.modified ? "*" : " ") << s.id << "\t" << s.name << "\t" << s.group << "\t" << printable_text(all, true) << "\n";
            ++n;
        }
        std::cerr << n << " scripts\n";
        return 0;
    }
    std::string id = a.pos[1];
    if (id.find('/') == std::string::npos)  // a file name alone
        for (auto& [path, vf] : with->files())
            if (vf.base && path.ends_with("/" + lower(id) + (lower(id).ends_with(".xml") ? "" : ".xml")) && store.is_mission(path)) id = path;
    if (save && !revert)
        if (const auto& what = a.pos[2]; what == "insert" || what == "remove" || what == "duplicate" || what == "up" || what == "down" || what == "delete") {
            if (what == "delete") return write(store.remove(id));
            if (a.pos.size() < 4) throw x4::Error("mission <script> " + what + " <place> ...");
            x4::MissionOp op;
            op.kind = what == "up" || what == "down" ? "move" : what;
            op.by = what == "up" ? -1 : 1;
            op.at = a.pos[3];
            if (what == "insert") {
                if (a.pos.size() < 5) throw x4::Error("mission <script> insert <place> <block> <field>=<value> ...");
                op.block = a.pos[4];
                op.values = pairs(5, a.pos.size());
            }
            return write(store.edit(id, std::vector<x4::MissionOp>{op}, lang));
        }
    if (id == "rewards") {  // what missions pay: numbers by key, "share:<script>" in percent
        if (save || revert) {
            std::vector<x4::MissionChange> edits;
            for (auto& [k, v] : pairs(2, a.pos.size())) edits.push_back({k, v, {}});
            return write(revert ? store.revert_rewards(lang) : store.edit_rewards(edits, lang));
        }
        auto r = store.rewards(lang);
        for (auto& v : r.values)
            std::cout << v.group << (v.level.empty() ? "" : " " + v.level) << "\t" << v.value.label << ": " << v.value.text
                      << (v.value.has_game && v.value.text != v.value.game_text ? "   (in the game: " + v.value.game_text + ")" : "") << "\n    " << v.value.key << "\n";
        for (auto& v : r.shares)
            std::cout << v.mission.name << "\t" << v.value.text << " %" << (v.costs_refunded ? " plus costs" : "")
                      << (v.value.has_game && v.value.text != v.value.game_text ? "   (in the game: " + v.value.game_text + " %)" : "") << "\n    " << v.value.key << "\n";
        return 0;
    }
    if (save || revert) {
        std::vector<x4::MissionChange> edits;
        for (std::size_t i = 2; i < a.pos.size(); ++i) {
            // (the key ends at the first '=' after its '@': cue names hold none)
            auto eq = a.pos[i].find('=');
            if (eq == std::string::npos) throw x4::Error("expected <key>=<value>, got " + a.pos[i]);
            edits.push_back({a.pos[i].substr(0, eq), a.pos[i].substr(eq + 1), {}});
        }
        return write(revert ? store.revert(id, lang) : store.edit(id, edits, lang));
    }
    auto d = store.read(id, lang);
    if (!d) throw x4::Error("no mission script " + a.pos[1]);
    const bool all = a.has("all");
    std::cout << d->summary.name << "\n" << d->summary.id << "\n";
    auto print = [&](const x4::MissionValue& v, const std::string& indent) {
        std::cout << indent << v.label << (v.type == x4::MissionValueType::Expression ? " (computed)" : "") << ": "
                  << printable_text(v.display.empty() ? v.text : v.display, true) << (v.unit.empty() ? "" : " " + v.unit) << "\n"
                  << indent << "  " << v.key << (v.via.empty() ? "" : "  (set in " + v.via + ")") << "\n";
        if (v.has_game && v.game_text != v.text)
            std::cout << indent << "  in the game: " << printable_text(v.game_display.empty() ? v.game_text : v.game_display, true) << "\n";
    };
    for (auto& v : d->variants) {
        std::cout << "\nVariant " << (v.name.empty() ? "(texts of all)" : v.name) << "\n";
        for (auto& t : v.values) print(t, "  ");
    }
    for (auto& c : d->cues) {
        if (c.technical && !all) continue;
        const bool any = std::any_of(c.steps.begin(), c.steps.end(), [&](auto& s) { return all || !s.technical; });
        if (!any) continue;
        const std::string indent(static_cast<std::size_t>(c.depth) * 2, ' ');
        std::cout << "\n" << indent << (c.library ? "[library] " : "") << c.name << (c.calls.empty() ? "" : " = " + c.calls);
        if (c.conditions.empty())
            for (auto& t : c.triggers) std::cout << "\n" << indent << "  when " << t.label;
        std::cout << "\n";
        for (auto& k : c.conditions) {
            const std::string in = indent + std::string(static_cast<std::size_t>(k.depth) * 2, ' ');
            std::cout << in << "  when " << words(k.words) << "\n";
            for (auto& v : k.values) print(v, in + "      ");
        }
        for (auto& s : c.steps) {
            if (s.technical && !all) continue;
            std::cout << indent << "  - " << s.label << (s.caption.empty() ? "" : ": " + printable_text(s.caption, true))
                      << (s.kind == "if" ? " " + words(s.words) : s.words.empty() ? s.condition.empty() ? "" : "   [otherwise]" : "   [if " + words(s.words) + "]") << "\n";
            if (all && !s.can.empty()) {
                std::cout << indent << "      " << s.place << " :";
                for (auto& w : s.can) std::cout << " " << w;
                std::cout << "\n";
            }
            for (auto& v : s.values) print(v, indent + "      ");
        }
    }
    return 0;
}
