// Language texts and the reference resolver; the rules and their evidence are in docs/formats/text.md
#include "x4/text.h"
#include "x4/xml_patch.h"
#include <set>

#include <charconv>
#include <format>

#include "x4/error.h"
#include "x4/gamefs.h"
#include "x4/xml.h"

namespace x4 {

namespace {

// a whole string of 1..10 digits that fits 32 bits; ids in the data are plain decimal
std::optional<std::uint32_t> parse_u32(std::string_view s) {
    if (s.empty() || s.size() > 10) return std::nullopt;
    for (char c : s)
        if (c < '0' || c > '9') return std::nullopt;
    std::uint64_t v = 0;
    std::from_chars(s.data(), s.data() + s.size(), v);
    if (v > 0xFFFFFFFFull) return std::nullopt;
    return static_cast<std::uint32_t>(v);
}

void append_utf8(std::string& out, std::uint32_t cp) {
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

// bytes of the UTF-8 sequence starting at s[i] that are present (1 for a stray continuation byte)
std::size_t utf8_len(std::string_view s, std::size_t i) {
    auto c = static_cast<unsigned char>(s[i]);
    std::size_t n = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
    std::size_t k = 1;
    while (k < n && i + k < s.size() && (static_cast<unsigned char>(s[i + k]) & 0xC0) == 0x80) ++k;
    return k;
}

// "{page,id}" / "{,id}" at s[i]: the key and the length of the reference; page 0 = "same page" (written empty)
struct RefAt {
    TextKey key;
    bool same_page = false;
    std::size_t len = 0;
};

std::optional<RefAt> ref_at(std::string_view s, std::size_t i) {
    // the longest reference is "{4294967295, 4294967295}" plus a few spaces; scan no further
    auto close = s.find('}', i);
    if (close == std::string_view::npos || close - i > 40) return std::nullopt;
    auto body = s.substr(i + 1, close - i - 1);
    auto comma = body.find(',');
    if (comma == std::string_view::npos) return std::nullopt;  // {1} {8}: format placeholders, not references
    auto trim = [](std::string_view v) {
        while (!v.empty() && v.front() == ' ') v.remove_prefix(1);
        while (!v.empty() && v.back() == ' ') v.remove_suffix(1);
        return v;
    };
    auto ps = trim(body.substr(0, comma)), is = trim(body.substr(comma + 1));
    auto id = parse_u32(is);
    if (!id) return std::nullopt;
    RefAt r;
    r.len = close - i + 1;
    r.key.id = *id;
    if (ps.empty()) {
        r.same_page = true;
        return r;
    }
    auto page = parse_u32(ps);
    if (!page) return std::nullopt;
    r.key.page = *page;
    return r;
}

// "[mp:he|fp:she]": the form for the player (p), speaker (s), recipient (r) or somebody spoken of (t), m or f; several
// conditions may stand together ("mp:fs:"). Gives the chosen text and the length of the whole.
struct GenderForms {
    std::string_view text;
    std::size_t len = 0;
};

std::optional<GenderForms> gender_forms_at(std::string_view s, std::size_t i, bool female) {
    std::size_t at = i + 1;
    std::optional<std::string_view> first, fitting;
    while (true) {
        bool fits = true;
        std::size_t conditions = 0;
        while (at + 2 < s.size() && (s[at] == 'm' || s[at] == 'f') && std::string_view("sprt").find(s[at + 1]) != std::string_view::npos && s[at + 2] == ':') {
            fits &= (s[at] == 'f') == female;
            at += 3;
            ++conditions;
        }
        if (!conditions) return std::nullopt;
        std::size_t end = at;
        while (end < s.size() && s[end] != '|' && s[end] != ']' && s[end] != '[') end += s[end] == '\\' ? 2 : 1;
        if (end >= s.size() || s[end] == '[') return std::nullopt;
        const auto text = s.substr(at, end - at);
        if (!first) first = text;
        if (fits && !fitting) fitting = text;
        at = end + 1;
        if (s[end] == ']') return GenderForms{fitting.value_or(*first), at - i};
    }
}

struct Resolver {
    const TextDb& db;
    const ResolveOptions& opt;
    std::string out;
    std::size_t expansions = 0;  // bounds the work of a wide reference tree whose leaves are empty
    static constexpr std::size_t kMaxExpansions = 100000;

    const std::string* lookup(TextKey k) const {
        if (auto t = db.raw(k)) return t;
        return opt.fallback ? opt.fallback->raw(k) : nullptr;
    }

    bool voiced(std::uint32_t page) const { return db.voiced(page) || (opt.fallback && opt.fallback->voiced(page)); }

    bool full() const { return out.size() >= opt.max_length; }

    void run(std::string_view s, std::uint32_t page, int depth) {
        for (std::size_t i = 0; i < s.size() && !full();) {
            char c = s[i];
            if (c == '\\' && i + 1 < s.size()) {
                if (!opt.decode_escapes) {
                    auto n = 1 + utf8_len(s, i + 1);
                    out.append(s.substr(i, n));
                    i += n;
                    continue;
                }
                char e = s[i + 1];
                if (e == 'n') {
                    out += '\n';
                    i += 2;
                } else if (e == '-') {
                    append_utf8(out, 0xAD);  // soft hyphen: a break point in long compounds (German)
                    i += 2;
                } else if (e == 't' || e == 'r' || e == 'b') {
                    out += e == 't' ? '\t' : e == 'r' ? '\r' : '\b';
                    i += 2;
                } else if (e >= '0' && e <= '7') {
                    // octal: \033 (ESC, the markup lead for icons/colours), \053 '+', \061 '1'; the game takes every
                    // octal digit that follows, not three, and keeps the low byte
                    std::uint32_t v = 0;
                    for (++i; i < s.size() && s[i] >= '0' && s[i] <= '7'; ++i) v = (v * 8 + static_cast<std::uint32_t>(s[i] - '0')) & 0xFF;
                    if (v) append_utf8(out, v);
                } else {
                    // \( \) \' \" and any other: the character itself
                    auto n = utf8_len(s, i + 1);
                    out.append(s.substr(i + 1, n));
                    i += 1 + n;
                }
                continue;
            }
            if (c == '(' && opt.strip_comments) {
                // a comment for translators runs to the matching unescaped ')'; nested pairs occur in the data
                int level = 0;
                std::size_t j = i;
                for (; j < s.size(); ++j) {
                    if (s[j] == '\\') {
                        ++j;
                        continue;
                    }
                    if (s[j] == '(') ++level;
                    else if (s[j] == ')' && --level == 0) break;
                }
                i = j < s.size() ? j + 1 : s.size();  // without its end the comment takes the rest, as in the game
                continue;
            }
            if (c == ')' && opt.strip_comments) {  // the game drops one that closes nothing
                ++i;
                continue;
            }
            if (c == '\n' && opt.decode_escapes) {  // a line break of the file is a space; one to see is written \n
                out += ' ';
                ++i;
                continue;
            }
            if (c == '{') {
                if (auto r = ref_at(s, i); r && !(r->same_page && !voiced(page))) {  // {,id}: only in spoken lines
                    TextKey k = r->key;
                    if (r->same_page) k.page = page;
                    if (depth >= opt.max_depth || expansions >= kMaxExpansions) {
                        out.append(s.substr(i, r->len));  // too deep: probably a cycle; left as written
                    } else if (auto t = lookup(k)) {
                        ++expansions;
                        run(*t, k.page, depth + 1);
                    } else {
                        out += missing_text(k);
                    }
                    i += r->len;
                    continue;
                }
            }
            if (c == '[' && opt.gender_forms)
                if (auto g = gender_forms_at(s, i, opt.female); g && depth < opt.max_depth) {
                    run(g->text, page, depth + 1);
                    i += g->len;
                    continue;
                }
            out += c;
            ++i;
        }
    }
};

}  // namespace

std::string TextDb::path_for(int lang) {
    if (lang < 0 || lang > 999) throw Error(std::format("language id {} out of range 0..999", lang));
    return std::format("t/0001-l{:03}.xml", lang);
}

std::vector<int> TextDb::languages(const GameFs& fs) {
    std::vector<int> out;
    const std::string prefix = "t/0001-l";
    auto& files = fs.files();
    for (auto it = files.lower_bound(prefix); it != files.end() && it->first.starts_with(prefix); ++it) {
        std::string_view rest = std::string_view(it->first).substr(prefix.size());
        if (rest.size() != 7 || !rest.ends_with(".xml")) continue;
        auto n = parse_u32(rest.substr(0, 3));
        if (n) out.push_back(static_cast<int>(*n));
    }
    return out;
}

TextDb TextDb::load(const GameFs& fs, int lang) {
    auto path = path_for(lang);
    if (!fs.find(path)) throw Error("no text file " + path + " for language " + std::to_string(lang));
    auto m = fs.merge_xml(path);
    TextDb db;
    db.add(*m.doc);
    db.merge_errors_ = m.errors();
    // An extension without a file for this language has its t/0001.xml read instead: the mods' default language
    // (fs_exp, the Star Wars mod ship English only so). Its texts fill what the language's files leave out.
    {
        // (the game has no t/0001.xml, so each extension's stands at extensions/<dir>/t/0001.xml in its own files)
        std::set<std::string> has;
        if (auto* own = fs.find(path)) {
            if (own->base) has.insert(own->base->owner);
            for (auto& p : own->patches) has.insert(p.owner);
        }
        for (auto& e : fs.load_order()) {
            if (has.contains(e.id)) continue;
            auto* neutral = fs.find("extensions/" + normalize_path(e.dir) + "/t/0001.xml");
            if (!neutral || !neutral->base) continue;
            try {
                auto bytes = fs.read(*neutral->base);
                auto doc = parse_xml(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()), "t/0001.xml");
                if (is_diff_document(*doc)) {
                    // a patch of the language file (the Star Wars mod's is <add sel="/language">): on top of it
                    auto lang_doc = clone(*m.doc);
                    apply_diff(*lang_doc, doc->document_element());
                    db.add(*lang_doc);
                    continue;
                }
                TextDb extra;
                extra.add(*doc);
                for (auto& [k, v] : extra.texts_) db.texts_.try_emplace(k, v);
                db.voiced_.insert(extra.voiced_.begin(), extra.voiced_.end());
            } catch (const Error&) {  // (an unreadable default file only leaves its texts out, as it would in the game)
            }
        }
    }
    if (!db.language_) db.language_ = lang;
    return db;
}

void TextDb::add(const pugi::xml_document& doc) {
    auto root = doc.document_element();
    if (std::string_view(root.name()) != "language")
        throw Error(std::string("a text file's root is <language>, not <") + root.name() + ">");
    if (auto lid = parse_u32(root.attribute("id").value()); lid && *lid <= 999) language_ = static_cast<int>(*lid);
    for (auto page : root.children("page")) {
        auto pid = parse_u32(page.attribute("id").value());
        if (pid && page.attribute("voice").as_bool()) voiced_.insert(*pid);
        for (auto t : page.children("t")) {
            auto tid = parse_u32(t.attribute("id").value());
            if (!pid || !tid) {
                ++skipped_;
                continue;
            }
            texts_.insert_or_assign(TextKey{*pid, *tid}, direct_text(t));
        }
    }
}

const std::string* TextDb::raw(TextKey k) const {
    auto it = texts_.find(k);
    return it == texts_.end() ? nullptr : &it->second;
}

bool has_gender_forms(std::string_view raw) {
    for (auto i = raw.find('['); i != std::string_view::npos; i = raw.find('[', i + 1))
        if (gender_forms_at(raw, i, false)) return true;
    return false;
}

std::string missing_text(TextKey k) { return std::format("=ReadText{}-{}=", k.page, k.id); }

std::optional<TextKey> parse_text_ref(std::string_view s) {
    if (s.empty() || s.front() != '{') return std::nullopt;
    auto r = ref_at(s, 0);
    if (!r || r->same_page || r->len != s.size()) return std::nullopt;
    return r->key;
}

std::string resolve_text(const TextDb& db, std::string_view raw, std::uint32_t context_page,
                         const ResolveOptions& opt) {
    Resolver r{db, opt, {}};
    r.run(raw, context_page, 0);
    if (r.out.size() >= opt.max_length) {  // stopped at the limit, maybe after half a code point
        r.out.resize(opt.max_length);
        // never end inside a UTF-8 sequence
        std::size_t lead = r.out.size();
        while (lead > 0 && (static_cast<unsigned char>(r.out[lead - 1]) & 0xC0) == 0x80) --lead;
        if (lead > 0) {
            --lead;
            auto c = static_cast<unsigned char>(r.out[lead]);
            std::size_t want = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
            if (lead + want > r.out.size()) r.out.resize(lead);
        }
    }
    return r.out;
}

std::string plain_text(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '\x1b') {
            out += s[i];
            continue;
        }
        const auto next = i + 1 < s.size() ? s[i + 1] : '\0';
        if (next == '#' || next == '[') {
            // a code that never closes is text: only its ESC goes
            const auto end = s.find(next == '#' ? '#' : ']', i + 2);
            const bool colour = end != std::string_view::npos && end - i - 2 >= 6 && end - i - 2 <= 8 &&
                                s.substr(i + 2, end - i - 2).find_first_not_of("0123456789abcdefABCDEF") == std::string_view::npos;
            if (next == '#' ? colour : end != std::string_view::npos) i = end;
        } else if ((next >= 'A' && next <= 'Z') || (next >= 'a' && next <= 'z')) {
            ++i;
        }
    }
    return out;
}

std::string text(const TextDb& db, TextKey k, const ResolveOptions& opt) {
    const std::string* t = db.raw(k);
    if (!t && opt.fallback) t = opt.fallback->raw(k);
    if (!t) return missing_text(k);
    return resolve_text(db, *t, k.page, opt);
}

std::string folded(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    auto put = [&](unsigned c) { out += static_cast<char>(0xC0 | c >> 6), out += static_cast<char>(0x80 | (c & 0x3F)); };
    for (std::size_t i = 0; i < s.size(); ++i) {
        const auto b = static_cast<unsigned char>(s[i]);
        if (b < 0x80) { out += b >= 'A' && b <= 'Z' ? static_cast<char>(b + 32) : s[i]; continue; }
        if (b == 0xC2 && i + 1 < s.size() && s[i + 1] == '\xAD') { ++i; continue; }
        // all these letters take two bytes; anything else, broken UTF-8 too, stays as it is
        if (b < 0xC3 || b > 0xD3 || i + 1 == s.size() || (static_cast<unsigned char>(s[i + 1]) & 0xC0) != 0x80) { out += s[i]; continue; }
        unsigned c = (b & 0x1Fu) << 6 | (static_cast<unsigned char>(s[++i]) & 0x3Fu);
        if (c == 0x130 || c == 0x131) { out += 'i'; continue; }                                    // dotted capital, dotless small
        if ((c >= 0xC0 && c <= 0xDE && c != 0xD7) || (c >= 0x410 && c <= 0x42F)) c += 32;
        else if (c >= 0x400 && c <= 0x40F) c += 80;
        else if (c == 0x178) c = 0xFF;
        else if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E)) c += c & 1;               // capitals are the odd ones
        else if ((c >= 0x100 && c <= 0x177) || (c >= 0x48A && c <= 0x4BF)) c |= 1;                   // ... the even ones
        put(c);
    }
    return out;
}

}  // namespace x4
