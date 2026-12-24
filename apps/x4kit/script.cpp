// x4kit-cli script: every Mission Director and AI script as cues or sections, triggers and actions, and what names what (docs/SCRIPTS.md)
#include <algorithm>
#include <atomic>
#include <chrono>
#include <format>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <mutex>
#include <thread>

#include "commands.h"
#include "x4/entity.h"
#include "x4/error.h"
#include "x4/extension.h"
#include "x4/index.h"
#include "x4/script.h"

namespace {

std::string printable(std::string_view s) {
    std::string out;
    for (char c : s) {
        const auto u = static_cast<unsigned char>(c);
        if (u < 0x20 || u == 0x7F) out += c == '\n' ? "\\n" : std::format("\\{:03o}", u);
        else out += c;
    }
    return out;
}

std::string message_of(const x4::ScriptProblem& p) {
    std::string out = p.element.empty() ? "" : p.element + ": ";
    for (std::size_t i = 0; i < p.message.size(); ++i) {
        const auto k = i + 1 < p.message.size() ? static_cast<std::size_t>(p.message[i + 1] - '1') : 9;
        if (p.message[i] == '%' && k < p.args.size()) out += p.args[k], ++i;
        else out += p.message[i];
    }
    return printable(out);
}

std::string lower(std::string s) {
    for (auto& c : s)
        if (c >= 'A' && c <= 'Z') c += 32;
    return s;
}

double since(std::chrono::steady_clock::time_point t) { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count(); }

// Every MD and AI script of the game: its text can be read, everything found in it lies where it says, setting a value to what it
// is changes nothing, and copying and renaming a step passes the check
int check_scripts(const x4::ScriptStore& store) {
    std::atomic<std::size_t> next = 0, scripts = 0, elements = 0, marks = 0, problems = 0, bad = 0, copies = 0;
    std::mutex out;  // guards what follows, and the output
    double slowest = 0;
    std::string slowest_id;
    auto check = [&](const x4::ScriptSummary& s) {
        ++scripts;
        auto fail = [&](const std::string& why) {
            ++bad;
            std::lock_guard lock(out);
            std::cout << s.id << "\t" << printable(why) << "\n";
        };
        try {
            const auto source = store.source(s.id);
            const auto began = std::chrono::steady_clock::now();
            const auto a = store.analyze(s.id, source.text, x4::kEnglish);
            const auto nodes = store.outline(source.text, x4::kEnglish);
            if (std::lock_guard lock(out); since(began) > slowest) slowest = since(began), slowest_id = s.id;
            if (!a.readable) fail("is not readable: " + message_of(a.problems.at(0)));
            for (auto& p : a.problems) {
                ++problems;
                if (!p.known) fail("line " + std::to_string(p.at.line) + ": a problem of its own: " + message_of(p));
            }
            marks += a.marks.size();
            for (auto& m : a.marks)
                if (!a.things.contains(m.key)) fail("a mark without a thing: " + m.key);
            elements += nodes.size();
            const x4::ScriptNode* cue = nullptr;
            for (auto& n : nodes)
                if (n.name == (s.ai ? "handler" : "cue") && !cue) cue = &n;
            for (auto& n : nodes) {
                if (n.attributes.empty() || n.name == "cue" || n.name == "library") continue;
                x4::ScriptOp same{.kind = "set", .at = n.at, .into = {}, .index = -1, .name = {}, .values = {{n.attributes[0].name, n.attributes[0].value}}, .by = 0};
                if (auto r = store.apply(source.text, same); r.text != source.text || r.refused || r.at != n.at) fail("setting a value to itself changes the script");
                break;
            }
            if (cue) {
                auto r = store.apply(source.text, {.kind = "duplicate", .at = cue->at, .into = {}, .index = -1, .name = {}, .values = {}, .by = 0});
                if (r.refused) fail("copying a step: " + message_of(*r.refused));
                auto back = store.apply(r.text, {.kind = "remove", .at = r.at, .into = {}, .index = -1, .name = {}, .values = {}, .by = 0});
                if (back.text != source.text) fail("copying a step and removing the copy leaves a change");
                ++copies;
                if (s.ai) return;  // (a reaction has no name others count on)
                auto named = store.apply(source.text, {.kind = "rename", .at = cue->at, .into = {}, .index = -1, .name = "X4K_Other", .values = {}, .by = 0});
                if (named.refused) fail("renaming a step: " + message_of(*named.refused));
            }
        } catch (const std::exception& e) {
            fail(e.what());
        }
    };
    const auto all = store.list(x4::kEnglish);
    {
        std::vector<std::jthread> workers;
        for (unsigned n = std::clamp(std::thread::hardware_concurrency(), 1u, 8u); n; --n)
            workers.emplace_back([&] {
                for (std::size_t i; (i = next++) < all.size();) check(all[i]);
            });
    }
    std::cout << scripts << " scripts, " << elements << " elements, " << marks << " names, " << problems << " problems the game's own scripts have, " << copies
              << " copied and renamed; slowest to show: " << std::format("{:.2f} s", slowest) << " " << slowest_id << "\n"
              << (bad ? std::to_string(bad) + " BAD" : "all good") << "\n";
    return bad ? 1 : 0;
}

void print_uses(const char* title, const std::vector<x4::ScriptUse>& list) {
    std::cout << title << "\n";
    for (auto& u : list) {
        std::cout << (u.script.own ? "+" : u.script.modified ? "*" : " ") << u.script.id << "\t" << u.count << "x\t";
        for (std::size_t i = 0; i < u.cues.size() && i < 6; ++i)
            std::cout << (i ? ", " : "") << (u.cues[i].first.empty() ? "-" : u.cues[i].first) << (u.cues[i].second > 1 ? " (" + std::to_string(u.cues[i].second) + ")" : "");
        if (u.cues.size() > 6) std::cout << ", " << u.cues.size() - 6 << " more";
        std::cout << "\n";
    }
}

}  // namespace

int cmd_script(const CommandLine& a, const x4::GameFsOptions& options) {
    const auto projects = options.extension_folders;
    if (projects.size() > 1) throw x4::Error("this takes one --project <dir>");
    const int lang = static_cast<int>(number_of(a.get("lang", std::to_string(x4::kEnglish)), "--lang", 0, 999));
    const auto [with, without, project] = x4::open_views(options);
    std::map<int, std::shared_ptr<const x4::TextDb>> texts;
    auto text_of = [&](int l) {
        auto& t = texts[l];
        if (!t) t = std::make_shared<x4::TextDb>(x4::TextDb::load(*with, l));
        return t;
    };
    std::shared_ptr<const x4::AssetIndex> assets;
    auto index = [&] {
        if (!assets) assets = std::make_shared<x4::AssetIndex>(x4::AssetIndex::load(*with));
        return assets;
    };
    auto missions = std::make_shared<const x4::MissionStore>(with, without, project, text_of);
    const x4::ScriptStore store(missions, with, without, project, text_of, [&](const std::string& macro) {
        auto m = x4::find_macro(*with, *index(), macro);
        return m ? m->info.cls : std::string();
    });
    auto write = [&](const x4::EditedFiles& files) {
        if (projects.empty()) throw x4::Error("this needs one --project <dir>");
        for (auto& w : x4::write_project_files(*without, projects[0], files)) std::cout << w.path << "\t" << w.ops << " ops\n";
        return 0;
    };
    auto pairs = [&](std::size_t from) {
        std::map<std::string, std::string> out;
        for (std::size_t i = from; i < a.pos.size(); ++i) {
            const auto eq = a.pos[i].find('=');
            if (eq == std::string::npos) throw x4::Error("expected <name>=<value>, got " + a.pos[i]);
            out[a.pos[i].substr(0, eq)] = a.pos[i].substr(eq + 1);
        }
        return out;
    };
    auto print = [&](const x4::ScriptAnalysis& r) {
        for (auto& p : r.problems) std::cout << p.at.line << ":" << p.at.column << "\t" << (p.warning ? "saved games" : p.known ? "as before" : "new") << "\t" << message_of(p) << "\n";
    };

    if (a.has("references")) {
        const auto what = a.get("references");
        const auto colon = what.find(':');
        if (colon == std::string::npos) throw x4::Error("script --references <kind>:<id>, e.g. faction:argon");
        const auto uses = store.uses(what.substr(0, colon), what.substr(colon + 1), lang);
        print_uses(("named in " + std::to_string(uses->scripts.size()) + " scripts").c_str(), uses->scripts);
        if (!uses->class_key.empty()) print_uses(("its class " + uses->class_key + " in " + std::to_string(uses->by_class.size())).c_str(), uses->by_class);
        std::cerr << std::format("index of all scripts: {:.2f} s\n", uses->seconds);
        return 0;
    }
    if (a.has("describe")) {
        std::vector<std::string> path;
        std::string part;
        for (char c : a.get("describe") + "/")
            if (c == '/') path.push_back(std::exchange(part, {}));
            else part += c;
        const auto e = store.describe(path, path[0] == "aiscript");
        if (!e) throw x4::Error("the schema has no such element there");
        std::cout << e->name << "\t" << e->help << "\n";
        for (auto& x : e->attributes) {
            std::cout << "  " << x.name << (x.required ? " (required)" : "") << (x.several ? " (any number of)" : "") << "\t" << x.type << "\t" << x.help << "\n";
            for (auto& c : x.choices) std::cout << "      " << c.value << "\t" << c.help << "\n";
        }
        for (auto& c : e->children) std::cout << "  <" << c.name << ">\t" << c.help << "\n";
        return 0;
    }
    if (a.has("texts")) {
        for (auto& t : store.texts())
            for (auto& [l, words] : t.wording) std::cout << "{" << t.key.page << "," << t.key.id << "}\t" << t.used << "x\t" << l << "\t" << printable(words) << "\n";
        return 0;
    }
    if (a.pos.size() > 2 && a.pos[1] == "text") {
        const auto [key, files] = store.add_text(a.pos[2], lang);
        write(files);
        std::cout << "{" << key.page << "," << key.id << "}\n";
        return 0;
    }
    if (a.pos.size() > 3 && a.pos[1] == "new") {
        x4::NewScript s{a.pos[2], a.pos[3], {}, {}, a.get("title")};
        std::size_t from = 4;
        if (s.start.starts_with("event_")) s.event = std::exchange(s.start, "event");
        s.values = pairs(from);
        const auto made = store.create(s, lang);
        write(made.files);
        std::cout << made.id << "\n";
        return 0;
    }
    if (a.pos.size() < 2) {
        if (a.has("check")) return check_scripts(store);
        const auto want = lower(a.get("find"));
        std::size_t n = 0;
        for (auto& s : store.list(lang)) {
            std::string all;
            for (auto& m : s.missions) all += " " + m;
            if (!want.empty() && !lower(s.id + " " + s.name + all).contains(want)) continue;
            if (a.has("mine") && !s.own && !s.modified) continue;
            std::cout << (s.own ? "+" : s.modified ? "*" : " ") << s.id << "\t" << s.name << "\t" << s.group << "\n";
            ++n;
        }
        std::cerr << n << " scripts\n";
        return 0;
    }
    std::string id = a.pos[1];
    if (id.find('/') == std::string::npos)  // a file name alone
        for (auto& [path, vf] : with->files())
            if (path.ends_with("/" + lower(id) + (lower(id).ends_with(".xml") ? "" : ".xml")) && store.is_script(path)) id = path;
    if (a.has("revert")) return write(store.revert(id));
    const auto source = store.source(id);
    std::string text = source.text;
    if (a.has("from")) {
        std::ifstream in(std::filesystem::path(a.get("from")), std::ios::binary);
        if (!in) throw x4::Error("cannot read " + a.get("from"));
        text.assign(std::istreambuf_iterator<char>(in), {});
    }
    if (a.has("check")) {
        const auto r = store.analyze(id, text, lang);
        print(r);
        const auto fresh = std::count_if(r.problems.begin(), r.problems.end(), [](auto& p) { return !p.known && !p.warning; });
        std::cout << fresh << " new problems, " << r.marks.size() << " names\n";
        return fresh ? 1 : 0;
    }
    if (a.pos.size() > 2) {
        const auto& what = a.pos[2];
        if (what == "delete") return write(store.remove(id));
        if (a.pos.size() < 4) throw x4::Error("script <script> " + what + " <place> ...");
        x4::ScriptOp op;
        op.kind = what == "up" || what == "down" ? "move" : what;
        op.by = what == "up" ? -1 : 1;
        op.at = a.pos[3] == "." ? "" : a.pos[3];
        std::size_t from = 4;
        if (what == "insert" || what == "rename") {
            if (a.pos.size() < 5) throw x4::Error("script <script> " + what + " <place> <name> ...");
            op.name = a.pos[from++];
            // "actions/debug_text": into a part of the step, which is made when it is missing
            if (auto slash = op.name.find('/'); slash != std::string::npos) {
                op.into = op.name.substr(0, slash);
                op.name.erase(0, slash + 1);
            }
        }
        for (auto& [k, v] : pairs(from)) op.values[k] = v.empty() ? std::nullopt : std::optional(v);
        const auto r = store.apply(text, op, id);
        if (r.refused) throw x4::Error("line " + std::to_string(r.refused->at.line) + ": " + message_of(*r.refused));
        return write(store.edit(id, r.text, source.version, false));
    }
    if (a.has("from")) return write(store.edit(id, text, source.version, a.has("force")));
    if (a.has("source")) {
        std::cout << text;
        return 0;
    }
    for (auto& n : store.outline(text, lang)) {
        const std::string indent(static_cast<std::size_t>(n.depth) * 2, ' ');
        if (n.name.empty()) {
            std::cout << indent << "# " << printable(n.comment) << "\n";
            continue;
        }
        std::cout << indent << (n.label.empty() ? n.name : n.label + " (" + n.name + ")") << "  [" << (n.at.empty() ? "." : n.at) << "]";
        for (auto& x : n.attributes) {
            std::cout << "  " << x.name << "=";
            if (x.pieces.empty()) std::cout << printable(x.value);
            for (auto& p : x.pieces) std::cout << (p.kind.empty() ? "" : "<") << printable(p.text) << (p.kind.empty() ? "" : ">");
        }
        std::cout << "\n";
    }
    return 0;
}
