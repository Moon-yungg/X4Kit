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
