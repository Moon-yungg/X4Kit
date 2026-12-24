#include "x4/xml.h"

#include <algorithm>
#include <fstream>
#include <map>
#include <regex>
#include <sstream>

#include "x4/error.h"
#include "x4/files.h"
#include "xml_read.h"
#include "xml_steps.h"

namespace x4 {

namespace {
bool is_text(const pugi::xml_node& n) {
    return n.type() == pugi::node_pcdata || n.type() == pugi::node_cdata;
}

std::string path_of(const pugi::xml_node& n) {
    std::string p;
    for (auto c = n; c && c.type() == pugi::node_element; c = c.parent()) p = "/" + std::string(c.name()) + p;
    return p.empty() ? "/" : p;
}
}  // namespace

const std::vector<std::string>& default_key_attributes() {
    static const std::vector<std::string> keys = {"id",      "name",       "macro",     "ware",   "ref",     "method",
                                                  "race",    "faction",    "class",     "group",  "language", "tag",
                                                  "connection", "component", "sector", "cluster", "zone"};
    return keys;
}

std::string xpath_quote(std::string_view v) {
    if (v.find('\'') == std::string_view::npos) return "'" + std::string(v) + "'";
    if (v.find('"') == std::string_view::npos) return "\"" + std::string(v) + "\"";
    return {};
}

std::size_t SiblingCounts::Named::with(const std::string& attribute, const std::string& value) const {
    auto a = values.find(attribute);
    if (a == values.end()) return 0;
    auto v = a->second.find(value);
    return v == a->second.end() ? 0 : v->second;
}

const SiblingCounts::Named* SiblingCounts::of(const pugi::xml_node& parent, const std::string& name) {
    auto it = parents_.find(parent.internal_object());
    if (it == parents_.end()) {
        std::size_t n = 0;
        for (auto c = parent.first_child(); c && n < 64; c = c.next_sibling()) ++n;
        if (n < 64) return nullptr;
        it = parents_.try_emplace(parent.internal_object()).first;
        for (auto c : parent.children())
            if (c.type() == pugi::node_element) change(c, 1);
    }
    return &it->second[name];
}

void SiblingCounts::change(const pugi::xml_node& n, int by) {
    auto it = parents_.find(n.parent().internal_object());
    if (it == parents_.end()) return;
    it->second[n.name()].count += static_cast<std::size_t>(by);
    for (auto a : n.attributes())
        if (n.attribute(a.name()) == a) change(n, a.name(), by);
}

void SiblingCounts::change(const pugi::xml_node& n, const char* attribute, int by) {
    auto it = parents_.find(n.parent().internal_object());
    if (it == parents_.end()) return;
    if (auto a = n.attribute(attribute)) it->second[n.name()].values[attribute][a.value()] += static_cast<std::size_t>(by);
}

void SiblingCounts::out(const pugi::xml_node& n) {
    change(n, -1);
    if (!parents_.empty()) forget(n);
}

void SiblingCounts::forget(const pugi::xml_node& n) {
    parents_.erase(n.internal_object());
    for (auto c : n.children()) forget(c);
}

namespace {
// the name in a step. A prefix is bound to nothing in a selector (xml_patch.cpp), but the whole name can be compared
std::string name_test(std::string_view name) {
    return name.find(':') == name.npos ? std::string(name) : "*[name()='" + std::string(name) + "']";
}

std::string path_step(const pugi::xml_node& n, const std::vector<std::string>& keys, SiblingCounts* counts) {
    const std::string name = n.name(), test = name_test(name);
    auto parent = n.parent();
    const auto* known = counts ? counts->of(parent, name) : nullptr;
    for (auto& attr : keys) {
        auto a = n.attribute(attr.c_str());
        if (!a) continue;
        auto q = xpath_quote(a.value());
        if (q.empty()) continue;
        if (known) {
            if (known->with(attr, a.value()) == 1) return test + "[@" + attr + "=" + q + "]";
            continue;
        }
        int same = 0;
        for (auto s : parent.children(name.c_str())) {
            auto sa = s.attribute(attr.c_str());
            same += sa && std::string_view(sa.value()) == a.value();
        }
        if (same == 1) return test + "[@" + attr + "=" + q + "]";
    }
    if (known) {
        if (known->count == 1) return test;
        std::size_t index = 1;
        for (auto s = n.previous_sibling(name.c_str()); s; s = s.previous_sibling(name.c_str())) ++index;
        return test + "[" + std::to_string(index) + "]";
    }
    int count = 0, index = 0;
    for (auto s : parent.children(name.c_str())) {
        ++count;
        if (s == n) index = count;
    }
    return count == 1 ? test : test + "[" + std::to_string(index) + "]";
}
}  // namespace

std::string path_step(const pugi::xml_node& n, const std::vector<std::string>& keys) { return path_step(n, keys, nullptr); }

namespace {
bool positional(const std::string& step) {  // name[3]
    const auto digit = step.empty() || step.back() != ']' ? std::string::npos : step.find_last_not_of("0123456789", step.size() - 2);
    return digit != std::string::npos && step[digit] == '[' && digit + 2 < step.size();
}

std::string attribute_step(const pugi::xml_node& n, const std::vector<std::string>& keys, SiblingCounts* counts) {
    std::string step = path_step(n, keys, counts);
    if (!positional(step)) return step;  // keyed or single
    const std::string name = n.name();
    auto parent = n.parent();
    struct Cand { std::string name; std::string_view value; std::string pred; };
    std::vector<Cand> cands;
    for (auto a : n.attributes()) {
        // a prefixed name (xsi:...) needs a namespace binding the patch engine's XPath does not have
        if (std::string_view(a.name()).find(':') != std::string_view::npos) continue;
        std::string_view v = a.value();
        if (v.size() > 100 || v.find_first_of("\t\r\n") != std::string_view::npos) continue;
        auto q = xpath_quote(v);
        if (q.empty()) continue;
        cands.push_back({std::string(a.name()), v, "[@" + std::string(a.name()) + "=" + q + "]"});
    }
    // siblings that match every chosen attribute; 1 means only n itself
    auto matches = [&](std::initializer_list<const Cand*> cs) {
        int count = 0;
        for (auto s : parent.children(name.c_str())) {
            bool all = true;
            for (auto c : cs) {
                auto sa = s.attribute(c->name.c_str());
                if (!sa || c->value != sa.value()) { all = false; break; }
            }
            if (all && ++count > 1) return count;
        }
        return count;
    };
    const auto* known = counts ? counts->of(parent, name) : nullptr;
    for (auto& c : cands)
        if (known ? known->with(c.name, std::string(c.value)) == 1 : matches({&c}) == 1) return name_test(name) + c.pred;
    for (std::size_t i = 0; i < cands.size(); ++i)
        for (std::size_t j = i + 1; j < cands.size(); ++j)
            if (matches({&cands[i], &cands[j]}) == 1) return name_test(name) + cands[i].pred + cands[j].pred;
    return step;
}

pugi::xml_node element_sibling(pugi::xml_node n, bool next) {
    for (n = next ? n.next_sibling() : n.previous_sibling(); n; n = next ? n.next_sibling() : n.previous_sibling())
        if (n.type() == pugi::node_element) return n;
    return {};
}

std::string anchor_step(const pugi::xml_node& n, const std::vector<std::string>& keys, SiblingCounts* counts) {
    std::string step = attribute_step(n, keys, counts);
    if (!positional(step)) return step;
    // nothing on n itself tells it apart: name it from its direct neighbour, which another mod's insertion elsewhere
    // in the list does not shift (`find_sector[@macro='x']/following-sibling::do_if[1]`)
    for (bool from_prev : {true, false}) {
        auto nb = element_sibling(n, !from_prev);
        if (!nb) continue;
        std::string ns = attribute_step(nb, keys, counts);
        if (positional(ns)) continue;
        return ns + (from_prev ? "/following-sibling::" : "/preceding-sibling::") + name_test(n.name()) + "[1]";
    }
    return step;
}

}  // namespace

std::string anchor_step(const pugi::xml_node& n, const std::vector<std::string>& keys) { return anchor_step(n, keys, nullptr); }
std::string anchor_step(const pugi::xml_node& n, const std::vector<std::string>& keys, SiblingCounts& counts) { return anchor_step(n, keys, &counts); }

std::string node_path(const pugi::xml_node& n, const std::vector<std::string>& keys) {
    std::string path;
    for (auto c = n; c && c.type() == pugi::node_element; c = c.parent()) {
        if (c.parent().type() == pugi::node_document) return "/" + name_test(c.name()) + path;
        path = "/" + path_step(c, keys) + path;
    }
    return path;
}

std::pair<std::size_t, std::size_t> line_col(std::string_view text, std::ptrdiff_t offset) {
    std::size_t line = 1, col = 1;
    for (std::ptrdiff_t i = 0; i < offset && i < static_cast<std::ptrdiff_t>(text.size()); ++i) {
        if (text[i] == '\n') { ++line; col = 1; } else ++col;
    }
    return {line, col};
}

namespace {
// the next node of the whole document in reading order, without recursion; `depth` follows it
pugi::xml_node step_through(pugi::xml_node n, std::size_t& depth) {
    if (auto c = n.first_child()) return ++depth, c;
    while (!n.next_sibling()) {
        if (!depth) return {};
        n = n.parent(), --depth;
    }
    return n.next_sibling();
}

// the <add>, <replace> or <remove> of a patch: what it holds is a value, line breaks included
bool is_op(const pugi::xml_node& n) {
    const std::string_view root = n.parent().name();
    return n.parent().parent().type() == pugi::node_document && root.size() == 4 && (root[0] | 32) == 'd' && (root[1] | 32) == 'i' && (root[2] | 32) == 'f' && (root[3] | 32) == 'f';
}

// text that is dropped when it is read again
bool only_layout(const pugi::xml_node& n) {
    const std::string_view v = n.value();
    if (n.type() != pugi::node_pcdata || v.empty() || v.find_first_not_of(" \t\r\n") != v.npos) return false;
    if (!n.next_sibling() && !n.previous_sibling()) return !is_op(n.parent()) && v.find_first_of("\r\n") != v.npos;
    for (auto c : n.parent().children())
        if (c.type() == pugi::node_element) return false;  // (beside elements it says nothing)
    return true;
}
}  // namespace

void drop_layout(pugi::xml_document& doc) {
    std::size_t depth = 0;
    std::vector<pugi::xml_node> drop;
    for (auto n = doc.first_child(); n; n = step_through(n, depth))
        // (what walks elements knows no processing instructions: only those beside the root, a style sheet, are kept)
        if (only_layout(n) || (depth && n.type() == pugi::node_pi)) drop.push_back(n);
    for (auto n : drop) n.parent().remove_child(n);
}

XmlDoc parse_xml(std::string_view text, std::string_view name) {
    auto doc = std::make_unique<pugi::xml_document>();
    auto r = doc->load_buffer(text.data(), text.size(), kXmlFlags, pugi::encoding_auto);
    if (!r) {
        auto [l, c] = line_col(text, r.offset);
        throw Error(std::string(name) + ":" + std::to_string(l) + ":" + std::to_string(c) + ": " + r.description());
    }
    std::size_t depth = 0;
    for (auto n = doc->first_child(); n; n = step_through(n, depth))
        if (depth > kMaxXmlDepth)
            throw Error(std::string(name) + ":" + std::to_string(line_col(text, n.offset_debug()).first) + ": elements are nested more than " +
                        std::to_string(kMaxXmlDepth) + " deep");
    drop_layout(*doc);
    return doc;
}

XmlDoc parse_xml(std::span<const std::uint8_t> bytes, std::string_view name) {
    return parse_xml(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()), name);
}

XmlDoc load_xml_file(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw Error("cannot open " + path.string());
    std::string text((std::istreambuf_iterator<char>(f)), {});
    return parse_xml(std::string_view(text), path.string());
}

XmlDoc clone(const pugi::xml_document& doc) {
    auto out = std::make_unique<pugi::xml_document>();
    out->reset(doc);
    return out;
}

namespace {
// The checks of libxml2's parser that pugixml does not make, in one pass over the text. Tags need not be matched here
// again: this is asked about files that parse_xml has read.
class Faults {
public:
    explicit Faults(std::string_view t) : t_(t) {}

    std::string find() {
        if (t_.starts_with("\xef\xbb\xbf")) i_ = 3;
        if (t_.substr(i_).starts_with("<?xml") && blank(i_ + 5)) {
            const auto end = t_.find("?>", i_);
            if (end == t_.npos) return at(i_, "the XML declaration does not end");
            static const std::regex declaration(R"~(<\?xml\s+version\s*=\s*(["'])[0-9]\.[0-9]+\1(\s+encoding\s*=\s*(["'])[A-Za-z][A-Za-z0-9._-]*\3)?(\s+standalone\s*=\s*(["'])(yes|no)\5)?\s*)~");
            if (end - i_ > 200 || !std::regex_match(t_.begin() + static_cast<std::ptrdiff_t>(i_), t_.begin() + static_cast<std::ptrdiff_t>(end), declaration))
                return at(i_, "a malformed XML declaration (version, then encoding)");
            i_ = end + 2;
        }
        for (; i_ < t_.size() && why_.empty();) {
            if (t_[i_] != '<') text();
            else if (t_.substr(i_).starts_with("<!--")) comment();
            else if (t_.substr(i_).starts_with("<![CDATA[")) cdata();
            else if (t_.substr(i_).starts_with("<!")) doctype();
            else if (t_.substr(i_).starts_with("<?")) instruction();
            else tag();
        }
        if (why_.empty() && !roots_) fail(t_.size(), "there is no element");
        return why_;
    }

private:
    std::string at(std::size_t i, std::string_view why) const {
        auto [l, c] = line_col(t_, static_cast<std::ptrdiff_t>(i));
        return std::to_string(l) + ":" + std::to_string(c) + ": " + std::string(why);
    }
    void fail(std::size_t i, std::string_view why) {
        if (why_.empty()) why_ = at(i, why);
        i_ = t_.size();
    }
    bool blank(std::size_t i) const { return i < t_.size() && (t_[i] == ' ' || t_[i] == '\t' || t_[i] == '\r' || t_[i] == '\n'); }

    // one character that XML allows, by its bytes; 0 at anything else
    static std::size_t character(std::string_view s) {
        const auto b = [&](std::size_t k) { return k < s.size() ? static_cast<unsigned char>(s[k]) : 0u; };
        const unsigned c = b(0);
        if (c < 0x80) return c >= 0x20 || c == '\t' || c == '\n' || c == '\r';
        const std::size_t n = c >= 0xc2 && c < 0xe0 ? 2 : c >= 0xe0 && c < 0xf0 ? 3 : c >= 0xf0 && c < 0xf5 ? 4 : 0;
        for (std::size_t k = 1; k < n; ++k)
            if ((b(k) & 0xc0) != 0x80) return 0;
        if (n == 3 && ((c == 0xe0 && b(1) < 0xa0) || (c == 0xed && b(1) >= 0xa0) || (c == 0xef && b(1) == 0xbf && b(2) >= 0xbe))) return 0;
        if (n == 4 && ((c == 0xf0 && b(1) < 0x90) || (c == 0xf4 && b(1) >= 0x90))) return 0;
        return n;
    }
    bool characters(std::size_t from, std::size_t to) {
        for (std::size_t i = from; i < to;) {
            const auto n = character(t_.substr(i, to - i));
            if (!n) return fail(i, "a character that XML does not allow (is the file UTF-8?)"), false;
            i += n;
        }
        return true;
    }
    bool references(std::size_t from, std::size_t to) {
        const auto part = t_.substr(0, to);  // (looking further would make a file without any "&" quadratic)
        for (auto i = part.find('&', from); i != part.npos; i = part.find('&', i + 1)) {
            const auto end = part.find(';', i);
            auto name = end != part.npos ? t_.substr(i + 1, end - i - 1) : std::string_view();
            bool good = false;
            if (name.starts_with('#')) {
                const bool hex = name.starts_with("#x");
                name.remove_prefix(hex ? 2 : 1);
                unsigned long code = 0;
                good = !name.empty();
                for (char c : name) {
                    const int d = c >= '0' && c <= '9' ? c - '0' : hex && c >= 'a' && c <= 'f' ? c - 'a' + 10 : hex && c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
                    good = good && d >= 0;
                    code = std::min(code * (hex ? 16ul : 10ul) + static_cast<unsigned long>(std::max(d, 0)), 0x110000ul);
                }
                good = good && (code >= 0x20 || code == 9 || code == 10 || code == 13) && code < 0x110000 && !(code >= 0xd800 && code < 0xe000) && code != 0xfffe && code != 0xffff;
            } else {
                good = name == "amp" || name == "lt" || name == "gt" || name == "quot" || name == "apos" || (dtd_ && !name.empty() && this->name(i + 1) == end);
            }
            if (!good) return fail(i, "a \"&\" that begins no reference (it is written &amp;)"), false;
        }
        return true;
    }
    // the end of the name that begins at i; i when none does
    std::size_t name(std::size_t i) const {
        const auto from = i;
        for (; i < t_.size(); ++i) {
            const char c = t_[i];
            const bool start = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == ':' || static_cast<unsigned char>(c) >= 0x80;
            if (!start && (i == from || !((c >= '0' && c <= '9') || c == '-' || c == '.'))) break;
        }
        return i;
    }

    void text() {
        const auto from = i_, to = std::min(t_.find('<', i_), t_.size());
        if (depth_ == 0) {
            for (auto i = from; i < to; ++i)
                if (!blank(i)) return fail(i, "text outside the root element");
        } else {
            if (const auto e = t_.substr(from, to - from).find("]]>"); e != std::string_view::npos) return fail(from + e, "\"]]>\" in a text");
            if (!characters(from, to) || !references(from, to)) return;
        }
        i_ = to;
    }
    void comment() {
        const auto end = t_.find("--", i_ + 4);
        if (end == t_.npos) return fail(i_, "a comment does not end");
        if (!t_.substr(end).starts_with("-->")) return fail(end, "\"--\" within a comment");
        if (characters(i_ + 4, end)) i_ = end + 3;
    }
    void cdata() {
        const auto end = t_.find("]]>", i_);
        if (depth_ == 0 || end == t_.npos) return fail(i_, "CDATA outside the root element, or without an end");
        if (characters(i_, end)) i_ = end + 3;
    }
    void instruction() {
        const auto end = t_.find("?>", i_), n = name(i_ + 2);
        if (end == t_.npos || n == i_ + 2 || n > end || (n < end && !blank(n))) return fail(i_, "a malformed processing instruction");
        if (t_.substr(i_ + 2, n - i_ - 2) == "xml") return fail(i_, "<?xml is allowed only at the very start of the file");
        if (characters(i_, end)) i_ = end + 2;
    }
    void doctype() {
        if (depth_ || roots_ || dtd_ || !t_.substr(i_).starts_with("<!DOCTYPE")) return fail(i_, "\"<!\" where the game knows nothing by it");
        dtd_ = true;
        int inner = 0;
        for (char quote = 0; i_ < t_.size(); ++i_) {
            const char c = t_[i_];
            if (quote) quote = c == quote ? 0 : quote;
            else if (c == '"' || c == '\'') quote = c;
            else if (c == '[') ++inner;
            else if (c == ']') --inner;
            else if (c == '>' && inner <= 0) { ++i_; return; }
        }
        fail(t_.size(), "the DOCTYPE does not end");
    }
    void tag() {
        const auto from = i_;
        const bool end = t_.substr(i_).starts_with("</");
        i_ += end ? 2 : 1;
        const auto after = name(i_);
        if (after == i_) return fail(from, "\"<\" that begins no tag (it is written &lt;)");
        if (!characters(i_, after)) return;
        if (!end && depth_ == 0 && roots_++) return fail(from, "a second root element");
        i_ = after;
        std::vector<std::string_view> seen;
        while (true) {
            const bool gap = blank(i_);
            while (blank(i_)) ++i_;
            if (i_ >= t_.size()) return fail(from, "a tag does not end");
            if (t_[i_] == '>') { depth_ += end ? -1 : 1; ++i_; return; }
            if (!end && t_.substr(i_).starts_with("/>")) { i_ += 2; return; }
            const auto n = name(i_);
            if (end || n == i_ || !gap) return fail(i_, "something in a tag that is no attribute, or no space before one");
            const auto attribute = t_.substr(i_, n - i_);
            if (std::find(seen.begin(), seen.end(), attribute) != seen.end()) return fail(i_, "the attribute " + std::string(attribute) + " stands there twice");
            seen.push_back(attribute);
            if (!characters(i_, n)) return;
            i_ = n;
            while (blank(i_)) ++i_;
            if (i_ >= t_.size() || t_[i_] != '=') return fail(i_, "an attribute without a value");
            ++i_;
            while (blank(i_)) ++i_;
            if (i_ >= t_.size() || (t_[i_] != '"' && t_[i_] != '\'')) return fail(i_, "a value without quotes");
            const auto close = t_.find(t_[i_], i_ + 1);
            if (close == t_.npos) return fail(i_, "a value does not end");
            if (auto lt = t_.substr(i_, close - i_).find('<'); lt != std::string_view::npos) return fail(i_ + lt, "\"<\" in a value (it is written &lt;)");
            if (!characters(i_ + 1, close) || !references(i_ + 1, close)) return;
            i_ = close + 1;
        }
    }

    std::string_view t_;
    std::size_t i_ = 0;
    std::string why_;
    int depth_ = 0, roots_ = 0;
    bool dtd_ = false;
};
}  // namespace

std::string xml_fault(std::string_view text) {
    // (UTF-16: both parsers convert it first; Latin-1 is read as it says of itself, every byte is a character)
    if (text.starts_with("\xff\xfe") || text.starts_with("\xfe\xff")) return {};
    const auto head = text.substr(0, std::min(text.find("?>"), std::size_t(200)));
    if (head.starts_with("<?xml") && (head.find("8859-1") != head.npos || head.find("atin1") != head.npos)) {
        std::string utf8;
        for (unsigned char c : text) {
            if (c < 0x80) utf8 += static_cast<char>(c);
            else (utf8 += static_cast<char>(0xc0 | c >> 6)) += static_cast<char>(0x80 | (c & 0x3f));
        }
        return Faults(utf8).find();
    }
    return Faults(text).find();
}

void keep_spaces(pugi::xml_node root) {
    std::vector<pugi::xml_node> found;
    std::size_t depth = 0;
    for (auto n = root.first_child(); n; n = step_through(n, depth))
        if (only_layout(n)) found.push_back(n);
    for (auto n : found) {
        auto parent = n.parent();
        const std::string value = n.value();
        parent.insert_child_before(pugi::node_cdata, n).set_value(value.c_str());
        parent.remove_child(n);
    }
}

std::string to_string(const pugi::xml_document& doc) {
    std::size_t depth = 0;
    for (auto n = doc.first_child(); n; n = step_through(n, depth))
        if (only_layout(n)) {
            auto kept = clone(doc);
            keep_spaces(*kept);
            return to_string(*kept);
        }
    std::ostringstream os;
    unsigned flags = pugi::format_indent;
    // write our own declaration so the output is stable whatever the input had
    os << "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n";
    for (auto c : doc.children()) {
        if (c.type() == pugi::node_declaration) continue;
        c.print(os, "  ", flags, pugi::encoding_utf8);
    }
    return os.str();
}

std::string to_string(const pugi::xml_node& node) {
    std::ostringstream os;
    node.print(os, "  ", pugi::format_indent, pugi::encoding_utf8);
    return os.str();
}

void save_xml(const pugi::xml_document& doc, const std::filesystem::path& path) {
    write_file(path, to_string(doc));
}

std::string direct_text(const pugi::xml_node& n, int* text_nodes) {
    std::string t;
    int count = 0;
    bool elements = false;
    for (auto c : n.children()) {
        if (is_text(c)) { t += c.value(); ++count; }
        elements = elements || c.type() == pugi::node_element;
    }
    if (text_nodes) *text_nodes = count;
    // text beside child elements carries no data in X4 (a DLC file has a broken comment leaving " -->" in a
    // container); it is not significant, so neither compared nor patched
    return elements ? std::string() : t;
}

bool xml_equal(const pugi::xml_node& a, const pugi::xml_node& b, std::string* where) {
    auto fail = [&](const pugi::xml_node& at, const std::string& what) {
        if (where) *where = path_of(at) + ": " + what;
        return false;
    };
    if (a.type() == pugi::node_document || b.type() == pugi::node_document) {
        auto root = [](const pugi::xml_node& n) {
            if (n.type() != pugi::node_document) return n;
            for (auto c : n.children())
                if (c.type() == pugi::node_element) return c;
            return pugi::xml_node();
        };
        return xml_equal(root(a), root(b), where);
    }
    if (std::string_view(a.name()) != b.name()) return fail(a, std::string("element ") + a.name() + " vs " + b.name());
    std::map<std::string_view, std::string_view> aa, ba;
    for (auto at : a.attributes()) if (!is_namespace_decl(at)) aa[at.name()] = at.value();
    for (auto at : b.attributes()) if (!is_namespace_decl(at)) ba[at.name()] = at.value();
    if (aa != ba) {
        for (auto& [k, v] : aa) {
            auto it = ba.find(k);
            if (it == ba.end()) return fail(a, "attribute " + std::string(k) + " removed");
            if (it->second != v) return fail(a, "attribute " + std::string(k) + " changed");
        }
        for (auto& [k, v] : ba)
            if (!aa.contains(k)) return fail(a, "attribute " + std::string(k) + " added");
    }
    if (direct_text(a) != direct_text(b)) return fail(a, "text differs");
    auto ca = a.first_child(), cb = b.first_child();
    auto next_el = [](pugi::xml_node n) {
        while (n && n.type() != pugi::node_element) n = n.next_sibling();
        return n;
    };
    ca = next_el(ca);
    cb = next_el(cb);
    while (ca && cb) {
        if (!xml_equal(ca, cb, where)) return false;
        ca = next_el(ca.next_sibling());
        cb = next_el(cb.next_sibling());
    }
    if (ca) return fail(ca, "element removed");
    if (cb) return fail(a, std::string("element ") + cb.name() + " added");
    return true;
}

}  // namespace x4
