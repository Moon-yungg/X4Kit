#include "project_text.h"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <optional>
#include <vector>

#include "x4/catalog.h"
#include "x4/error.h"
#include "x4/gamefs.h"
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

namespace {

// every reference in a text: "{page,id}", "{page, id}", readtext.{page}.{id}, in Lua also { page, id } and ReadText(page, id);
// "{,id}" where the page is known
template <class F>
void each_reference(std::string_view s, std::uint32_t page, F&& found) {
    std::string_view rest;
    auto skip = [&](char c) {
        while (!rest.empty() && (rest[0] == ' ' || rest[0] == '\t' || rest[0] == '\r' || rest[0] == '\n')) rest.remove_prefix(1);
        return !rest.empty() && rest[0] == c ? (rest.remove_prefix(1), true) : false;
    };
    auto number = [&]() -> std::optional<std::uint32_t> {
        skip('\0');
        std::uint64_t v = 0;
        std::size_t n = 0;
        for (; n < rest.size() && rest[n] >= '0' && rest[n] <= '9'; ++n)
            if ((v = v * 10 + static_cast<std::uint64_t>(rest[n] - '0')) > 0xffffffffu) return std::nullopt;
        rest.remove_prefix(n);
        return n ? std::optional(static_cast<std::uint32_t>(v)) : std::nullopt;
    };
    for (std::size_t i = s.find('{'); i != s.npos; i = s.find('{', i + 1)) {
        rest = s.substr(i + 1);
        const auto p = number();
        const bool same = skip(',');
        if (!same && !(p && skip('}') && skip('.') && skip('{'))) continue;
        const auto id = number();
        if (id && (p || page) && (!same || skip('}'))) found(TextKey{p.value_or(page), *id});
    }
    constexpr std::string_view kRead = "ReadText(";
    for (std::size_t i = s.find(kRead); i != s.npos; i = s.find(kRead, i + 1)) {
        rest = s.substr(i + kRead.size());
        const auto p = number();
        if (!p || !skip(',')) continue;
        if (const auto id = number()) found(TextKey{*p, *id});
    }
}

// calls f for every element of a document, however deep it goes
template <class F>
void each_node(const pugi::xml_node& root, F&& f) {
    for (pugi::xml_node n = root; n;) {
        f(n);
        if (auto c = n.first_child()) {
            n = c;
            continue;
        }
        while (n && n != root && !n.next_sibling()) n = n.parent();
        if (!n || n == root) return;
        n = n.next_sibling();
    }
}

// the page something in a text file stands on: of the <page> around it, or of the place a patch puts it
std::uint32_t page_of(pugi::xml_node n) {
    for (; n; n = n.parent()) {
        if (std::string_view(n.name()) == "page") return n.attribute("id").as_uint();
        const std::string_view sel = n.attribute("sel").value();
        if (const auto at = sel.find("page[@id="); at != sel.npos && at + 10 < sel.size())
            return static_cast<std::uint32_t>(std::strtoul(std::string(sel.substr(at + 10)).c_str(), nullptr, 10));
    }
    return 0;
}

// the project's own files at a path: its whole file, its patches
template <class F>
void each_own(const VirtualFile& vf, const std::string& project, F&& f) {
    if (vf.base && vf.base->owner == project) f(*vf.base);
    for (auto& p : vf.patches)
        if (p.owner == project) f(p);
}

bool is_text_file(std::string_view path) {
    const auto folder = path.rfind("t/0001");
    return path.ends_with(".xml") && folder != path.npos && (folder == 0 || path[folder - 1] == '/');
}

std::string text_of(const GameFs& game, const FileRef& f) {
    const auto bytes = game.read(f);
    return {bytes.begin(), bytes.end()};
}

// the first number on `page` above all the project uses there, in whatever language
std::uint32_t free_id(const GameFs& game, const std::string& project, std::uint32_t page) {
    std::uint32_t id = 1;
    for (auto& [path, vf] : game.files()) {
        if (!is_text_file(path)) continue;
        each_own(vf, project, [&](const FileRef& f) {
            try {
                const auto doc = parse_xml(game.read(f), f.origin());
                each_node(doc->document_element(), [&](const pugi::xml_node& n) {
                    if (std::string_view(n.name()) == "t" && page_of(n) == page) id = std::max(id, n.attribute("id").as_uint() + 1);
                });
            } catch (const Error&) {  // (the game skips such a file)
            }
        });
    }
    return id;
}

std::string voice_title(const std::string& project) { return project + " (spoken)"; }

// a number derived from the project's id: stable, so that two mods of different ids do not meet
std::uint32_t new_page(const DocumentSource& document, const std::string& project, std::uint32_t first, std::uint32_t count) {
    std::uint32_t h = 2166136261u;  // FNV-1a
    for (unsigned char c : project) h = (h ^ c) * 16777619u;
    std::uint32_t page = first + h % count;
    const auto english = document(TextDb::path_for(kEnglish), true);
    while (english->document_element().find_child_by_attribute("page", "id", std::to_string(page).c_str())) ++page;
    return page;
}

}  // namespace

std::uint32_t project_voice_page(const DocumentSource& document, const std::string& project) {
    const auto title = voice_title(project);
    for (auto p : document(TextDb::path_for(kEnglish), true)->document_element().children("page"))
        if (const auto id = p.attribute("id").as_uint(); id >= 990000 && title == p.attribute("title").value()) return id;
    return new_page(document, project, 990000, 9000);
}

std::uint32_t project_text_page(const DocumentSource& document, const std::string& project) {
    const auto now = document(TextDb::path_for(kEnglish), true), before = document(TextDb::path_for(kEnglish), false);
    std::set<std::uint32_t> game;
    for (auto p : before->document_element().children("page")) game.insert(p.attribute("id").as_uint());
    std::uint32_t first = 0, ours = 0;
    for (auto p : now->document_element().children("page")) {
        const auto id = p.attribute("id").as_uint();
        if (!id || game.contains(id) || voice_title(project) == p.attribute("title").value()) continue;
        if (!first || id < first) first = id;
        if (id >= 900000 && project == p.attribute("title").value() && (!ours || id < ours)) ours = id;
    }
    return ours ? ours : first;
}

void count_text_uses(const pugi::xml_node& root, TextUses& uses) {
    auto add = [&](const TextKey& k) { ++uses[k]; };
    each_node(root, [&](const pugi::xml_node& n) {
        if (n.type() == pugi::node_comment) return;
        // (where a patch does something is no use of what it finds there)
        const bool op = std::string_view(n.parent().name()) == "diff";
        for (auto a : n.attributes()) {
            const std::string_view name = a.name(), value = a.value();
            if (value.find('{') != value.npos && name != "comment" && !(op && (name == "sel" || name == "if"))) each_reference(value, 0, add);
        }
        if (const std::string_view value = n.value(); value.find('{') != value.npos)
            each_reference(value, std::string_view(n.parent().name()) == "t" || op ? page_of(n) : 0, add);
    });
}

TextUses project_text_uses(const GameFs& game, const std::string& project, const std::set<std::string>& without) {
    TextUses uses;
    if (project.empty()) return uses;
    auto add = [&](const TextKey& k) { ++uses[k]; };
    std::string own;
    std::filesystem::path folder;
    for (auto& e : game.extensions())
        if (e.id == project) own = "extensions/" + normalize_path(e.dir) + "/", folder = e.folder;
    // Menus and panels: their notes, also one that does not read as a menu; the files made of them where the notes are missing
    std::set<std::string> made;
    for (const std::string kind : {"menus", "panels"}) {
        bool notes = false;
        std::error_code ec;
        if (!folder.empty())
            for (auto& e : std::filesystem::directory_iterator(folder / ".x4kit" / kind, ec)) {
                if (e.path().extension() != ".json") continue;
                notes = true;
                if (without.contains(kind)) continue;
                std::ifstream in(e.path(), std::ios::binary);
                each_reference(std::string(std::istreambuf_iterator<char>(in), {}), 0, add);
            }
        if (notes || without.contains(kind))
            for (auto file : {"ui/x4kit_", "md/x4kit_"}) made.insert(own + file + kind + (file[0] == 'u' ? ".lua" : ".xml"));
    }
    std::set<TextKey> by_texts;  // (sixteen languages say the same: once)
    for (auto& [path, vf] : game.files()) {
        const bool lua = path.ends_with(".lua"), texts = is_text_file(path);
        if (!(lua || path.ends_with(".xml")) || without.contains(path) || made.contains(path) || (texts && without.contains("t"))) continue;
        each_own(vf, project, [&](const FileRef& f) {
            if (lua) return each_reference(text_of(game, f), 0, add);
            TextUses here;
            try {
                count_text_uses(*parse_xml(game.read(f), f.origin()), here);
            } catch (const Error&) {  // broken for now: what it names is still wanted
                each_reference(text_of(game, f), 0, [&](const TextKey& k) { ++here[k]; });
            }
            for (auto& [k, n] : here)
                if (!texts) uses[k] += n;
                else if (by_texts.insert(k).second) ++uses[k];
        });
    }
    return uses;
}

std::string change_project_text(EditedFiles& files, const DocumentSource& document, const GameFs& game, const std::string& project,
                                const std::string& current, const std::string& raw, int lang, bool shared) {
    const auto ref = write_project_text(files, document, project, shared ? std::string() : current, raw, lang, &game);
    const auto key = parse_text_ref(current);
    if (!shared || !key) return ref;
    auto said = [&](const std::string& path, bool with_project) {
        const auto doc = document_or_empty(document, path, with_project);
        return std::string(doc->document_element().find_child_by_attribute("page", "id", std::to_string(key->page).c_str())
                               .find_child_by_attribute("t", "id", std::to_string(key->id).c_str()).text().get());
    };
    for (int other : TextDb::languages(game)) {
        const auto path = TextDb::path_for(other);
        const auto* vf = other == lang ? nullptr : game.find(path);
        bool mine = false;
        if (vf) each_own(*vf, project, [&](const FileRef& f) { mine |= !GameFs::any_language(f); });
        if (!mine || !said(path, false).empty()) continue;  // (a text of the game: as before)
        if (const auto words = said(path, true); !words.empty()) write_project_text(files, document, project, ref, words, other, &game);
    }
    return ref;
}

std::string write_project_text(EditedFiles& files, const DocumentSource& document, const std::string& project,
                               const std::string& current, const std::string& raw, int lang, const GameFs* game, bool spoken) {
    // the project's own page: the one its earlier names are on, else a new number
    if (project.empty()) throw Error("no project is open");
    const auto key = parse_text_ref(current);
    const std::uint32_t voice = project_voice_page(document, project);
    spoken |= key && key->page == voice;
    std::uint32_t page = spoken ? voice : project_text_page(document, project);
    const bool made = !page;
    if (made) page = new_page(document, project, 900000, 90000);
    std::uint32_t id = 0;
    if (key && key->page == page) id = key->id;  // this name is the project's already: change its text
    std::vector<int> langs{lang};
    if (lang != kEnglish) langs.push_back(kEnglish);
    if (!id) {
        // free in every language written here: a text first written in English has no entry in the others yet
        id = game && !made ? free_id(*game, project, page) : 1;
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
            p.append_attribute("title").set_value(spoken ? voice_title(project).c_str() : project.c_str());
            if (spoken) p.append_attribute("voice").set_value("yes");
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
