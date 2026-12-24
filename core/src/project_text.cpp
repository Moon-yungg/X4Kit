#include "project_text.h"

#include <algorithm>
#include <cstdint>
#include <set>
#include <vector>

#include "x4/error.h"
#include "x4/text.h"

namespace x4 {

std::shared_ptr<const pugi::xml_document> document_or_empty(const DocumentSource& document, const std::string& path, bool with_project) {
    try {
        if (auto doc = document(path, with_project)) return doc;
    } catch (const Error&) {
    }
    return std::make_shared<const pugi::xml_document>();
}

pugi::xml_document& editable_document(EditedFiles& files, const DocumentSource& document, const std::string& path) {
    auto& doc = files[path];
    if (!doc) {
        doc = std::make_unique<pugi::xml_document>();
        doc->reset(*document(path, true));
    }
    return *doc;
}

std::string escape_text(std::string_view text) {
    auto digit = [&](std::size_t i) { return i < text.size() && text[i] >= '0' && text[i] <= '9'; };
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        const auto u = static_cast<unsigned char>(c);
        if (c == '\r') continue;
        if (c == '\n') out += "\\n";
        else if (u < 32) {
            out += {'\\', char('0' + u / 64), char('0' + u / 8 % 8), char('0' + u % 8)};  // octal
            // the game reads every octal digit that follows: an empty note, which it drops, ends the number
            if (i + 1 < text.size() && text[i + 1] >= '0' && text[i + 1] <= '7') out += "()";
        }
        else if (text.substr(i, 2) == "\xc2\xad") out += "\\-", ++i;  // a soft hyphen: where a long word may break
        else if (c == '\\' && digit(i + 1) && digit(i + 2) && digit(i + 3)) out += c;  // a control code written out
        else if (c == '(' || c == ')' || c == '\\') (out += '\\') += c;
        else out += c;
    }
    return out;
}

std::string write_project_text(EditedFiles& files, const DocumentSource& document, const std::string& project,
                               const std::string& current, const std::string& raw, int lang) {
    // the project's own page: the one its earlier names are on, else a new number derived from its id (stable, so two
    // mods of different ids do not meet)
    if (project.empty()) throw Error("no project is open");
    auto own_pages = [&](int l) {
        std::set<std::uint32_t> game, base;
        auto collect = [](const pugi::xml_document& d, std::set<std::uint32_t>& out) {
            for (auto p : d.document_element().children("page")) out.insert(p.attribute("id").as_uint());
        };
        collect(*document(TextDb::path_for(l), true), game);
        collect(*document(TextDb::path_for(l), false), base);
        for (auto b : base) game.erase(b);
        return game;
    };
    std::set<std::uint32_t> own = own_pages(kEnglish);
    std::uint32_t page = 0;
    if (!own.empty()) page = *own.begin();
    else {
        std::uint32_t h = 2166136261u;  // FNV-1a
        for (unsigned char c : project) h = (h ^ c) * 16777619u;
        page = 900000 + h % 90000;
        auto taken = [&](std::uint32_t p) {
            auto doc = document(TextDb::path_for(kEnglish), true);
            return static_cast<bool>(doc->document_element().find_child_by_attribute("page", "id", std::to_string(p).c_str()));
        };
        while (taken(page)) ++page;
    }
    auto key = parse_text_ref(current);
    std::uint32_t id = 0;
    if (key && key->page == page) id = key->id;  // this name is the project's already: change its text
    std::vector<int> langs{lang};
    if (lang != kEnglish) langs.push_back(kEnglish);
    if (!id) {
        // free in every language written here: a text first written in English has no entry in the others yet
        id = 1;
        for (int l : langs)
            for (auto t : editable_document(files, document, TextDb::path_for(l)).document_element()
                              .find_child_by_attribute("page", "id", std::to_string(page).c_str()).children("t"))
                id = std::max(id, t.attribute("id").as_uint() + 1);
    }
    for (int l : langs) {
        auto& doc = editable_document(files, document, TextDb::path_for(l));
        auto root = doc.document_element();
        auto p = root.find_child_by_attribute("page", "id", std::to_string(page).c_str());
        if (!p) {
            p = root.append_child("page");
            p.append_attribute("id").set_value(page);
            p.append_attribute("title").set_value(project.c_str());
        }
        auto t = p.find_child_by_attribute("t", "id", std::to_string(id).c_str());
        // English keeps its own wording once it has one; the language the user works in gets the new text
        if (t && l != lang) continue;
        if (!t) {
            t = p.append_child("t");
            t.append_attribute("id").set_value(id);
        }
        t.text().set(raw.c_str());
    }
    return "{" + std::to_string(page) + "," + std::to_string(id) + "}";
}

}  // namespace x4
