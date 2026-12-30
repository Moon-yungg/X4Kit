#include "ui_files.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <fstream>

#include "x4/catalog.h"
#include "x4/entity.h"
#include "x4/error.h"
#include "x4/md5.h"
#include "x4/message.h"
#include "x4/text.h"

namespace x4 {

bool word(std::string_view s, bool upper) {
    return !s.empty() && s.size() <= 100 && std::all_of(s.begin(), s.end(), [&](char c) {
        return (c >= 'a' && c <= 'z') || (upper && c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
    });
}
bool simple_id(std::string_view s) { return word(s, false) && s.size() <= 40 && s[0] >= 'a' && s[0] <= 'z'; }

// a mod's id as part of a Lua or script name: published ids hold spaces and more
std::string name_part(std::string_view s) {
    std::string out;
    for (char c : s) out += (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ? c : '_';
    return out;
}

std::string number(double v) {
    if (v == std::floor(v) && std::abs(v) < 1e15) return std::to_string(static_cast<long long>(v));
    // six digits that count, two behind the point at least, never an exponent: "1.2e+06Cr" is no number to a script
    if (!std::isfinite(v) || v == 0) return "0";
    char out[400];
    const int digits = std::clamp(6 - (static_cast<int>(std::floor(std::log10(std::abs(v)))) + 1), 2, 20);
    std::string s(out, std::to_chars(out, out + sizeof out, v, std::chars_format::fixed, digits).ptr);
    if (s.find('.') != s.npos) {
        while (s.back() == '0') s.pop_back();
        if (s.back() == '.') s.pop_back();
    }
    return s == "-0" ? "0" : s;
}

std::string read_file(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

std::string md5_of(std::string_view s) { return md5_hex({reinterpret_cast<const std::uint8_t*>(s.data()), s.size()}); }

// The first line says who made the file and what is in it, so that a hand's change is never overwritten
constexpr std::string_view kMark = "Made by X4Kit for this mod; a change here is refused at the next save. md5 ";
constexpr std::string_view kOldMark = "Made by X4Kit from the menus of this mod; a change here is refused at the next save. md5 ";  // up to 0.9.1
std::string marked(const std::string& body, std::string_view open, std::string_view close) {
    return std::string(open) + std::string(kMark) + md5_of(body) + std::string(close) + "\n" + body;
}
bool untouched(const std::string& file) {
    const auto end = file.find('\n');
    if (end == file.npos) return false;
    for (auto mark : {kMark, kOldMark})
        if (const auto at = file.find(mark); at < end) return file.substr(at + mark.size(), 32) == md5_of(std::string_view(file).substr(end + 1));
    return false;
}

std::string lua_quoted(std::string_view s) {
    std::string out = "\"";
    for (unsigned char c : s) {
        if (c < 32 || c == '"' || c == '\\' || c == 127) {
            char esc[8];
            std::snprintf(esc, sizeof esc, "\\%03d", c);
            out += esc;
        } else out += static_cast<char>(c);
    }
    return out + "\"";
}
std::string lua_text(const std::string& raw) {
    const auto key = parse_text_ref(raw);
    return key ? "{ " + std::to_string(key->page) + ", " + std::to_string(key->id) + " }" : lua_quoted(raw);
}
// ui.xml with our file in it, or without; empty: nothing is left, the file goes
std::string addon_file(const std::filesystem::path& project, std::string_view mod, std::string_view file, bool with) {
    const auto disk = project / "ui.xml";
    pugi::xml_document doc;
    if (std::filesystem::exists(disk)) {
        doc.reset(*load_xml_file(disk));
        if (std::string_view(doc.document_element().name()) != "addon")
            throw MessageError({L("The mod's %1 is not what the game expects there: put it right first."), {"ui.xml"}});
    } else if (with) {
        auto addon = doc.append_child("addon");
        std::string name = name_part(mod);
        if (name.starts_with("ego_")) name = "x4kit_" + name;  // (that beginning is Egosoft's, the loader refuses it)
        addon.append_attribute("name") = name.c_str();
        addon.append_attribute("xmlns:xsi") = "http://www.w3.org/2001/XMLSchema-instance";
        addon.append_attribute("xsi:noNamespaceSchemaLocation") = "../../ui/core/addon.xsd";
    } else return {};
    auto addon = doc.document_element();
    auto env = addon.find_child_by_attribute("environment", "type", "menus");
    const auto ours = [&](const pugi::xml_node& n) {
        return std::string_view(n.name()) == "file" && normalize_path(n.attribute("name").value()) == file;
    };
    const char* helper = "ego_detailmonitorhelper";  // `Helper` and the widgets come from there: loaded before us
    if (!with) {
        while (auto n = env.find_child(ours)) env.remove_child(n);
        if (!env.child("file")) addon.remove_child(env);
        return addon.child("environment") ? to_string(doc) : std::string();
    }
    if (!env) {
        env = addon.append_child("environment");
        env.append_attribute("type") = "menus";
    }
    if (!env.find_child(ours)) env.append_child("file").append_attribute("name") = std::string(file).c_str();
    bool needs = true;
    for (auto d : env.children("dependency")) needs &= normalize_path(d.attribute("name").value()) != helper;
    if (needs) env.append_child("dependency").append_attribute("name") = "ego_detailmonitorHelper";
    return to_string(doc);
}

// texts no menu names any more leave the mod's page, in every language
void drop_texts(EditedFiles& files, const EntityStore& store, const std::filesystem::path& project, const std::set<std::string>& gone, const std::string& kind) {
    std::error_code ec;
    if (gone.empty()) return;
    const DocumentSource documents = [&](const std::string& path, bool with) { return store.document(path, with); };
    const auto ours = project_text_page(documents, store.project());
    const auto uses = project_text_uses(store.game(), store.project(), {kind});
    for (auto& e : std::filesystem::directory_iterator(project / "t", ec)) {
        if (e.path().extension() != ".xml") continue;
        const std::string path = "t/" + normalize_path(e.path().filename().string());
        const auto now = document_or_empty(documents, path, true), game = document_or_empty(documents, path, false);
        for (auto& ref : gone) {
            const auto key = parse_text_ref(ref);
            if (!key || key->page != ours || uses.contains(*key)) continue;
            const auto page = std::to_string(key->page), id = std::to_string(key->id);
            auto text_in = [&](const pugi::xml_document& d) {
                return d.document_element().find_child_by_attribute("page", "id", page.c_str()).find_child_by_attribute("t", "id", id.c_str());
            };
            if (!text_in(*now) || text_in(*game)) continue;
            auto t = text_in(editable_document(files, documents, path));
            auto p = t.parent();
            p.remove_child(t);
            if (!p.first_child()) p.parent().remove_child(p);
        }
    }
}

void refuse_unread_notes(const std::filesystem::path& project, const std::string& kind, const std::set<std::string>& read) {
    std::error_code ec;
    for (auto& e : std::filesystem::directory_iterator(project / ".x4kit" / kind, ec)) {
        if (e.path().extension() != ".json") continue;
        if (std::none_of(read.begin(), read.end(), [&](auto& id) { return e.path().stem() == utf8_path(id); })) {
            const auto name = e.path().filename().u8string();
            throw MessageError({L("The file %1 cannot be read."), {".x4kit/" + kind + "/" + std::string(name.begin(), name.end())}});
        }
    }
}

}  // namespace x4
