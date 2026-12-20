// x4kit-cli: every core feature is reachable here before the editor gets it (docs/CLI.md)
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <vector>

#include "x4/error.h"
#include "x4/gamefs.h"
#include "x4/xml_diff.h"
#include "x4/xml_patch.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace {

constexpr const char* kUsage = R"(x4kit-cli - X4: Foundations modkit

usage: x4kit-cli [global options] <command> [arguments]

game files
  info                               game folder, version, catalogs, extensions
  ext                                extensions found and the load order of the active ones
  ls [text] [-l] [--patched]         virtual files whose path contains text (-l: size, source, patches)
  extract <text> <out> [--merged]    write matching files to <out> (--merged: XML with all patches applied)
  cat <path> [--raw] [--steps] [-o file]
                                     the merged XML the game sees at <path> (--raw: the base file only)
  verify [--roundtrip]               apply every active extension's patches to the game; --roundtrip also
                                     regenerates each merged file's patch and checks it reproduces the result

XML patches
  patch <base> <diff> [-o file]      apply a <diff> patch
  diff <original> <modified> [-o file] [--short] [--replace-threshold N]
                                     write the <diff> patch that turns original into modified
  (<base>/<original> may be game:<path>: the merged game file)

global options
  --game <folder>                    X4 folder (else X4KIT_GAME, else Steam)
  --ext-dir <folder>                 another folder holding extensions (repeatable)
  --all-extensions | --no-extensions | --ext id,id   which extensions are active (default: content.xml enabled)
  --nondiff append|ignore            an extension's whole XML file at a base path: append its root's
                                     children (default; research) or leave it out
)";

struct Args {
    std::vector<std::string> pos;
    std::map<std::string, std::string> opt;  // --name value / --flag ""
    bool has(const std::string& k) const { return opt.contains(k); }
    std::string get(const std::string& k, std::string def = {}) const {
        auto it = opt.find(k);
        return it == opt.end() ? def : it->second;
    }
};

x4::GameFsOptions g_fs_options;
std::unique_ptr<x4::GameFs> g_fs;
x4::NonDiffMode g_nondiff = x4::NonDiffMode::Append;

x4::GameFs& game() {
    if (!g_fs) g_fs = x4::GameFs::open(g_fs_options);
    return *g_fs;
}

void print_warnings() {
    if (!g_fs) return;
    for (auto& w : g_fs->warnings()) std::cerr << "warning: " << w << "\n";
}

std::string read_file(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) throw x4::Error("cannot open " + p.string());
    return std::string(std::istreambuf_iterator<char>(f), {});
}

void write_out(const std::string& text, const std::string& out) {
    if (out.empty()) {
        std::cout << text;
        return;
    }
    std::filesystem::path p = x4::utf8_path(out);
    if (p.has_parent_path()) std::filesystem::create_directories(p.parent_path());
    std::ofstream f(p, std::ios::binary);
    if (!f) throw x4::Error("cannot write " + out);
    f << text;
}

// a file on disk, or game:<path> for the merged game file
x4::XmlDoc load_doc(const std::string& spec) {
    if (spec.starts_with("game:")) {
        auto m = game().merge_xml(spec.substr(5), g_nondiff);
        return std::move(m.doc);
    }
    return x4::load_xml_file(x4::utf8_path(spec));
}

void print_report(const x4::PatchReport& rep, const std::string& label, std::string_view source_text = {}) {
    for (auto& o : rep.ops) {
        if (o.status == x4::OpStatus::Applied || o.status == x4::OpStatus::SkippedByIf) continue;
        if (o.status == x4::OpStatus::NotFound && o.silent) continue;
        std::cerr << label;
        if (!source_text.empty() && o.offset >= 0) std::cerr << ":" << x4::line_col(source_text, o.offset).first;
        std::cerr << ": " << x4::to_string(o.kind) << " sel=\"" << o.sel << "\": " << x4::to_string(o.status);
        if (!o.message.empty()) std::cerr << " (" << o.message << ")";
        std::cerr << "\n";
    }
}

int cmd_info(const Args&) {
    auto& fs = game();
    std::size_t entries = 0;
    for (auto& [k, v] : fs.files()) entries += v.base.has_value();
    std::cout << "game      " << fs.game_folder().string() << "\n"
              << "version   " << fs.game_version() << "\n"
              << "catalogs  " << fs.catalog_count() << "\n"
              << "files     " << entries << " (" << fs.tombstones() << " deleted by 0-byte entries)\n"
              << "extensions " << fs.extensions().size() << " found, " << fs.load_order().size() << " active\n";
    for (auto& e : fs.load_order()) std::cout << "  " << e.id << " (" << e.name << ")\n";
    print_warnings();
    return 0;
}

int cmd_ext(const Args&) {
    auto& fs = game();
    std::cout << "load order:\n";
    int i = 0;
    for (auto& e : fs.load_order()) {
        std::cout << "  " << ++i << ". " << e.id << "  v" << e.version << "  \"" << e.name << "\"";
        if (e.save) std::cout << "  [save]";
        std::cout << "\n";
        for (auto& d : e.dependencies)
            if (!d.id.empty()) std::cout << "       needs " << d.id << (d.optional ? " (optional)" : "") << "\n";
    }
    std::cout << "inactive:\n";
    for (auto& e : fs.extensions()) {
        bool active = std::any_of(fs.load_order().begin(), fs.load_order().end(), [&](auto& a) { return a.id == e.id; });
        if (!active) std::cout << "  " << e.id << "  \"" << e.name << "\"" << (e.enabled ? "" : "  (disabled in content.xml)") << "\n";
    }
    print_warnings();
    return 0;
}

int cmd_ls(const Args& a) {
    auto& fs = game();
    std::string text = a.pos.size() > 1 ? x4::normalize_path(a.pos[1]) : "";
    bool longf = a.has("l"), patched = a.has("patched");
    std::size_t n = 0;
    for (auto& [path, vf] : fs.files()) {
        if (!text.empty() && path.find(text) == std::string::npos) continue;
        if (patched && vf.patches.empty()) continue;
        ++n;
        if (!longf) {
            std::cout << path << "\n";
            continue;
        }
        char size[32] = "-";
        if (vf.base) std::snprintf(size, sizeof size, "%llu", static_cast<unsigned long long>(vf.base->size));
        std::cout << size << "\t" << (vf.base ? vf.base->origin() : "(no base)") << "\t" << path;
        for (auto& p : vf.patches) std::cout << "\t+" << p.owner;
        std::cout << "\n";
    }
    std::cerr << n << " files\n";
    print_warnings();
    return 0;
}

int cmd_extract(const Args& a) {
    if (a.pos.size() < 3) throw x4::Error("usage: extract <text> <out> [--merged]");
    auto& fs = game();
    std::string text = x4::normalize_path(a.pos[1]);
    std::filesystem::path out = x4::utf8_path(a.pos[2]);
    bool merged = a.has("merged");
    std::size_t n = 0, errors = 0;
    for (auto& [path, vf] : fs.files()) {
        if (!vf.base || path.find(text) == std::string::npos) continue;
        auto dest = out / x4::utf8_path(path);
        std::filesystem::create_directories(dest.parent_path());
        try {
            if (merged && path.ends_with(".xml") && !vf.patches.empty()) {
                auto m = fs.merge_xml(path, g_nondiff);
                errors += m.errors();
                x4::save_xml(*m.doc, dest);
            } else {
                auto bytes = fs.read(*vf.base);
                std::ofstream f(dest, std::ios::binary);
                f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            }
            ++n;
        } catch (const x4::Error& e) {
            std::cerr << path << ": " << e.what() << "\n";
            ++errors;
        }
    }
    std::cerr << n << " files written" << (errors ? ", " + std::to_string(errors) + " errors" : "") << "\n";
    print_warnings();
    return errors ? 1 : 0;
}

int cmd_cat(const Args& a) {
    if (a.pos.size() < 2) throw x4::Error("usage: cat <path> [--raw] [--steps] [-o file]");
    auto& fs = game();
    if (a.has("raw")) {
        auto vf = fs.find(a.pos[1]);
        if (!vf || !vf->base) throw x4::Error(a.pos[1] + ": no such file");
        auto bytes = fs.read(*vf->base);
        write_out(std::string(bytes.begin(), bytes.end()), a.get("o"));
        return 0;
    }
    auto m = fs.merge_xml(a.pos[1], g_nondiff);
    if (a.has("steps") || m.errors()) {
        for (auto& s : m.steps) {
            std::cerr << s.file.origin() << ": ";
            if (s.replaced) std::cerr << "replaces the file\n";
            else if (s.appended) std::cerr << "not a <diff>: root children appended (--nondiff)\n";
            else if (s.ignored) std::cerr << "not a <diff>: left out (--nondiff)\n";
            else
                std::cerr << s.report.count(x4::OpStatus::Applied) << " applied, "
                          << s.report.count(x4::OpStatus::SkippedByIf) << " skipped by if, " << s.report.errors()
                          << " errors\n";
            if (s.report.errors()) {
                auto text = fs.read(s.file);
                print_report(s.report, "  " + s.file.origin(), std::string_view(reinterpret_cast<const char*>(text.data()), text.size()));
            }
        }
    }
    write_out(x4::to_string(*m.doc), a.get("o"));
    print_warnings();
    return m.errors() ? 1 : 0;
}

int cmd_patch(const Args& a) {
    if (a.pos.size() < 3) throw x4::Error("usage: patch <base> <diff> [-o file]");
    auto doc = load_doc(a.pos[1]);
    auto text = read_file(x4::utf8_path(a.pos[2]));
    auto diff = x4::parse_xml(std::string_view(text), a.pos[2]);
    if (!x4::is_diff_document(*diff)) throw x4::Error(a.pos[2] + " is not a <diff> document");
    auto rep = x4::apply_diff(*doc, diff->document_element());
    print_report(rep, a.pos[2], text);
    std::cerr << rep.count(x4::OpStatus::Applied) << " applied, " << rep.count(x4::OpStatus::SkippedByIf)
              << " skipped by if, " << rep.errors() << " errors\n";
    write_out(x4::to_string(*doc), a.get("o"));
    return rep.errors() ? 1 : 0;
}

int cmd_diff(const Args& a) {
    if (a.pos.size() < 3) throw x4::Error("usage: diff <original> <modified> [-o file] [--short] [--replace-threshold N]");
    auto orig = load_doc(a.pos[1]);
    auto mod = load_doc(a.pos[2]);
    x4::DiffOptions o;
    o.short_selectors = a.has("short");
    if (a.has("replace-threshold")) o.replace_threshold = std::stoul(a.get("replace-threshold"));
    auto r = x4::make_diff(*orig, *mod, o);
    std::cerr << r.ops << " ops\n";
    write_out(x4::to_string(*r.diff), a.get("o"));
    return 0;
}

int cmd_verify(const Args& a) {
    auto& fs = game();
    bool roundtrip = a.has("roundtrip");
    auto t0 = std::chrono::steady_clock::now();
    struct Stat { std::size_t files = 0, applied = 0, skipped = 0, silent = 0, errors = 0, ignored = 0, appended = 0; };
    std::map<std::string, Stat> per_ext;
    std::size_t merged = 0, failures = 0, rt_ok = 0, rt_fail = 0, rt_ops = 0;
    for (auto& [path, vf] : fs.files()) {
        if (vf.patches.empty() || !path.ends_with(".xml")) continue;
        if (!vf.base) {
            std::cerr << path << ": patches without a base file (";
            for (auto& p : vf.patches) std::cerr << p.owner << " ";
            std::cerr << ")\n";
            continue;
        }
        try {
            auto m = fs.merge_xml(path, g_nondiff);
            ++merged;
            for (auto& s : m.steps) {
                auto& st = per_ext[s.file.owner];
                ++st.files;
                st.ignored += s.ignored;
                st.appended += s.appended;
                st.applied += s.report.count(x4::OpStatus::Applied);
                st.skipped += s.report.count(x4::OpStatus::SkippedByIf);
                for (auto& o : s.report.ops) st.silent += o.status == x4::OpStatus::NotFound && o.silent;
                st.errors += s.report.errors();
                if (s.report.errors()) {
                    auto text = fs.read(s.file);
                    print_report(s.report, s.file.origin() + ":" + path,
                                 std::string_view(reinterpret_cast<const char*>(text.data()), text.size()));
                }
                if (s.ignored) std::cerr << s.file.origin() << ":" << path << ": not a <diff>, left out\n";
            }
            if (roundtrip) {
                auto base = x4::parse_xml(fs.read(*vf.base), path);
                try {
                    auto d = x4::make_diff(*base, *m.doc);
                    rt_ops += d.ops;
                    ++rt_ok;
                } catch (const x4::Error& e) {
                    ++rt_fail;
                    std::cerr << path << ": roundtrip: " << e.what() << "\n";
                }
            }
        } catch (const x4::Error& e) {
            ++failures;
            std::cerr << path << ": " << e.what() << "\n";
        }
    }
    std::size_t errors = failures;
    std::cout << merged << " patched XML files merged\n";
    for (auto& [ext, st] : per_ext) {
        std::cout << "  " << (ext.empty() ? "(base)" : ext) << ": " << st.files << " files, " << st.applied << " applied, "
                  << st.skipped << " skipped by if, " << st.silent << " silent misses, " << st.errors << " errors";
        if (st.appended) std::cout << ", " << st.appended << " non-diff files appended";
        if (st.ignored) std::cout << ", " << st.ignored << " non-diff files left out";
        std::cout << "\n";
        errors += st.errors;
    }
    if (roundtrip) std::cout << "roundtrip: " << rt_ok << " ok (" << rt_ops << " ops), " << rt_fail << " failed\n";
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    std::cout << (errors + rt_fail ? "PROBLEMS" : "all good") << " (" << ms << " ms)\n";
    print_warnings();
    return errors + rt_fail ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    Args a;
    for (int i = 1; i < argc; ++i) {
        std::string s = argv[i];
        auto value = [&]() -> std::string {
            if (i + 1 >= argc) throw x4::Error(s + " needs a value");
            return argv[++i];
        };
        try {
            if (s == "--game") g_fs_options.game = x4::utf8_path(value());
            else if (s == "--ext-dir") g_fs_options.extension_dirs.push_back(x4::utf8_path(value()));
            else if (s == "--nondiff") {
                std::string m = value();
                if (m != "append" && m != "ignore") throw x4::Error("--nondiff takes append or ignore");
                g_nondiff = m == "append" ? x4::NonDiffMode::Append : x4::NonDiffMode::Ignore;
            } else if (s == "--all-extensions") g_fs_options.select = x4::ExtensionSelect::All;
            else if (s == "--no-extensions") g_fs_options.select = x4::ExtensionSelect::None;
            else if (s == "--ext") {
                g_fs_options.select = x4::ExtensionSelect::List;
                std::string list = value();
                for (std::size_t p = 0; p <= list.size();) {
                    auto c = list.find(',', p);
                    if (c == std::string::npos) c = list.size();
                    if (c > p) g_fs_options.extension_ids.push_back(list.substr(p, c - p));
                    p = c + 1;
                }
            } else if (s == "-o" || s == "--replace-threshold") a.opt[s == "-o" ? "o" : s.substr(2)] = value();
            else if (s == "-h" || s == "--help") { std::cout << kUsage; return 0; }
            else if (s.starts_with("--")) a.opt[s.substr(2)] = "";
            else if (s.starts_with("-") && s.size() > 1) a.opt[s.substr(1)] = "";
            else a.pos.push_back(s);
        } catch (const x4::Error& e) {
            std::cerr << "error: " << e.what() << "\n";
            return 2;
        }
    }
    if (a.pos.empty()) {
        std::cout << kUsage;
        return 0;
    }
    try {
        const std::string& c = a.pos[0];
        if (c == "info") return cmd_info(a);
        if (c == "ext") return cmd_ext(a);
        if (c == "ls") return cmd_ls(a);
        if (c == "extract") return cmd_extract(a);
        if (c == "cat") return cmd_cat(a);
        if (c == "verify") return cmd_verify(a);
        if (c == "patch") return cmd_patch(a);
        if (c == "diff") return cmd_diff(a);
        std::cerr << "unknown command " << c << "\n" << kUsage;
        return 2;
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << "\n";
        return 1;
    }
}
