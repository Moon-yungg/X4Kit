#include "x4/xml.h"

#include <fstream>
#include <map>
#include <sstream>

#include "x4/error.h"

namespace x4 {

namespace {
constexpr unsigned kParseFlags = pugi::parse_default | pugi::parse_declaration | pugi::parse_comments;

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

std::string path_step(const pugi::xml_node& n, const std::vector<std::string>& keys) {
    const std::string name = n.name();
    auto parent = n.parent();
    for (auto& attr : keys) {
        auto a = n.attribute(attr.c_str());
        if (!a) continue;
        auto q = xpath_quote(a.value());
        if (q.empty()) continue;
        int same = 0;
        for (auto s : parent.children(name.c_str())) {
            auto sa = s.attribute(attr.c_str());
            same += sa && std::string_view(sa.value()) == a.value();
        }
        if (same == 1) return name + "[@" + attr + "=" + q + "]";
    }
    int count = 0, index = 0;
    for (auto s : parent.children(name.c_str())) {
        ++count;
        if (s == n) index = count;
    }
    return count == 1 ? name : name + "[" + std::to_string(index) + "]";
}

namespace {
std::string attribute_step(const pugi::xml_node& n, const std::vector<std::string>& keys) {
    std::string step = path_step(n, keys);
    if (step.empty() || step.back() != ']' || step.find("[@") != std::string::npos) return step;  // keyed or single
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
    for (auto& c : cands)
        if (matches({&c}) == 1) return name + c.pred;
    for (std::size_t i = 0; i < cands.size(); ++i)
        for (std::size_t j = i + 1; j < cands.size(); ++j)
            if (matches({&cands[i], &cands[j]}) == 1) return name + cands[i].pred + cands[j].pred;
    return step;
}

bool positional(const std::string& step) { return step.back() == ']' && step.find("[@") == std::string::npos; }

pugi::xml_node element_sibling(pugi::xml_node n, bool next) {
    for (n = next ? n.next_sibling() : n.previous_sibling(); n; n = next ? n.next_sibling() : n.previous_sibling())
        if (n.type() == pugi::node_element) return n;
    return {};
}
}  // namespace

std::string anchor_step(const pugi::xml_node& n, const std::vector<std::string>& keys) {
    std::string step = attribute_step(n, keys);
    if (!positional(step)) return step;
    // nothing on n itself tells it apart: name it from its direct neighbour, which another mod's insertion elsewhere
    // in the list does not shift (`find_sector[@macro='x']/following-sibling::do_if[1]`)
    for (bool from_prev : {true, false}) {
        auto nb = element_sibling(n, !from_prev);
        if (!nb) continue;
        std::string ns = attribute_step(nb, keys);
        if (positional(ns)) continue;
        return ns + (from_prev ? "/following-sibling::" : "/preceding-sibling::") + n.name() + "[1]";
    }
    return step;
}

std::string node_path(const pugi::xml_node& n, const std::vector<std::string>& keys) {
    std::string path;
    for (auto c = n; c && c.type() == pugi::node_element; c = c.parent()) {
        if (c.parent().type() == pugi::node_document) return "/" + std::string(c.name()) + path;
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

XmlDoc parse_xml(std::string_view text, std::string_view name) {
    auto doc = std::make_unique<pugi::xml_document>();
    auto r = doc->load_buffer(text.data(), text.size(), kParseFlags, pugi::encoding_auto);
    if (!r) {
        auto [l, c] = line_col(text, r.offset);
        throw Error(std::string(name) + ":" + std::to_string(l) + ":" + std::to_string(c) + ": " + r.description());
    }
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

std::string to_string(const pugi::xml_document& doc) {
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
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path());
    std::ofstream f(path, std::ios::binary);
    if (!f) throw Error("cannot write " + path.string());
    f << to_string(doc);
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
