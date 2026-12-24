#include "x4/xml_patch.h"

#include "x4/error.h"
#include "x4/xml.h"

#include <algorithm>
#include <memory>
#include <string_view>
#include <vector>

namespace x4 {

std::size_t PatchReport::count(OpStatus s) const {
    std::size_t n = 0;
    for (auto& o : ops) n += o.status == s;
    return n;
}

std::size_t PatchReport::errors() const {
    std::size_t n = 0;
    for (auto& o : ops) {
        if (o.status == OpStatus::Applied || o.status == OpStatus::SkippedByIf) continue;
        if (o.status == OpStatus::NotFound && o.silent) continue;
        ++n;
    }
    return n;
}

const char* to_string(OpKind k) {
    switch (k) {
        case OpKind::Add: return "add";
        case OpKind::Replace: return "replace";
        case OpKind::Remove: return "remove";
        default: return "?";
    }
}

const char* to_string(OpStatus s) {
    switch (s) {
        case OpStatus::Applied: return "applied";
        case OpStatus::SkippedByIf: return "skipped (if)";
        case OpStatus::NotFound: return "not found";
        case OpStatus::Ambiguous: return "ambiguous";
        default: return "invalid";
    }
}

namespace {

// The game compares the names of a patch (diff, add, sel, pos, @type ...) and its keywords without their case
bool same(std::string_view a, std::string_view b) {
    auto low = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [&](char x, char y) { return low(x) == low(y); });
}

pugi::xml_attribute attr(const pugi::xml_node& op, std::string_view name) {
    pugi::xml_attribute found;  // (sel and Sel on one op: the game keeps the last it reads)
    for (auto a : op.attributes())
        if (same(a.name(), name)) found = a;
    return found;
}

bool truthy(const pugi::xml_attribute& a) {
    return same(a.value(), "true") || same(a.value(), "1") || same(a.value(), "yes");
}

bool is_text(const pugi::xml_node& n) { return n.type() == pugi::node_pcdata || n.type() == pugi::node_cdata; }

void refuse(OpResult& r, std::string why) {
    r.status = OpStatus::Invalid;
    r.message = std::move(why);
}

// Adds text to the end of what a node holds; text that stands there already goes on, it does not become a second node
void append_text(pugi::xml_node to, const char* text) {
    auto last = to.last_child();
    const std::string_view t = text;
    if (last.type() == pugi::node_pcdata) last.set_value((std::string(last.value()) + text).c_str());
    // (line breaks alone are layout within an element, as parse_xml has it)
    else if (t.find_first_not_of(" \t\r\n") != t.npos || t.find_first_of("\r\n") == t.npos) to.append_child(pugi::node_pcdata).set_value(text);
}

// The new text of an element: the game reads the value of the op once more as if it were written in a file (libxml2's
// xmlNodeSetContent), so that an "&" in it opens a reference: "A & B" loses its "&", "&lt;" becomes "<"
std::string read_again(std::string_view s) {
    std::string out;
    while (!s.empty()) {
        const auto amp = s.find('&');
        out += s.substr(0, amp);
        if (amp == s.npos) break;
        s.remove_prefix(amp + 1);
        if (s.starts_with('#')) {
            const bool hex = s.starts_with("#x");
            s.remove_prefix(hex ? 2 : 1);
            unsigned code = 0;
            for (; !s.empty() && s[0] != ';'; s.remove_prefix(1)) {
                const char c = s[0];
                const int digit = c >= '0' && c <= '9' ? c - '0' : hex && c >= 'a' && c <= 'f' ? c - 'a' + 10 : hex && c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
                if (digit < 0) { code = 0; break; }
                code = std::min(code * (hex ? 16u : 10u) + static_cast<unsigned>(digit), 0x110000u);
            }
            if (s.starts_with(';')) s.remove_prefix(1);
            if (code >= 0x110000u) code = 0xfffd;
            if (!code) continue;
            if (code < 0x80) out += static_cast<char>(code);
            else {
                const int more = code < 0x800 ? 1 : code < 0x10000 ? 2 : 3;
                out += static_cast<char>((more == 1 ? 0xc0u : more == 2 ? 0xe0u : 0xf0u) | code >> 6 * more);
                for (int i = more; i-- > 0;) out += static_cast<char>(0x80 | (code >> 6 * i & 0x3f));
            }
            continue;
        }
        const auto end = s.find(';');
        if (end == s.npos) continue;  // no reference after all: only the "&" is gone
        const auto name = s.substr(0, end);
        if (name == "amp") out += '&';
        else if (name == "lt") out += '<';
        else if (name == "gt") out += '>';
        else if (name == "quot") out += '"';
        else if (name == "apos") out += '\'';
        // (any other becomes a reference to nothing, which reads as no text)
        s.remove_prefix(end + 1);
    }
    return out;
}

// Each child of an op is applied by itself, as in the game: one that does not fit is skipped, the others count
struct Tally {
    bool done = false;
    std::string why;  // the first refusal
    void refuse(std::string w) { if (why.empty()) why = std::move(w); }
    void into(OpResult& r, const char* nothing) {
        r.status = done ? OpStatus::Applied : OpStatus::Invalid;
        if (why.empty() && !done) why = nothing;
        if (!why.empty()) r.message = done ? "only a part applies: " + why : why;
    }
};

void apply_add(OpResult& r, const pugi::xml_node& op, const pugi::xpath_node& hit) {
    auto target = hit.node();
    const std::string_view pos = attr(op, "pos").value();  // empty: at the end; "append" itself is no word the game knows
    // before/after may anchor on any node (the DLCs anchor on comment "patchmarkers"); at the end or start needs an element
    const bool before = same(pos, "before"), prepend = same(pos, "prepend"), sibling = before || same(pos, "after");
    const bool element = target.type() == pugi::node_element;
    const std::string_view type = attr(op, "type").value();
    Tally t;

    if (type.starts_with('@')) {
        const std::string name(type.substr(1));
        if (!element) return refuse(r, "add type=@... needs an element as sel");
        if (name.empty()) return refuse(r, "add type=\"@\" names no attribute");
        for (auto c : op.children()) {
            if (c.type() == pugi::node_element) t.refuse("add type=@... takes text, not an element");
            else if (c.type() == pugi::node_cdata) t.refuse("the game does not read CDATA in an op");
            if (c.type() != pugi::node_pcdata || !*c.value()) continue;
            auto a = target.attribute(name.c_str());  // one that is there is overwritten
            (a ? a : target.append_attribute(name.c_str())).set_value(c.value());
            t.done = true;
        }
        return t.into(r, "the game ignores an empty value for an attribute");
    }

    // operation on operation could nest past what parse_xml lets in, and pugixml frees a tree by recursion
    std::size_t depth = 0;
    for (auto n = target; n; n = n.parent()) ++depth;
    if (depth > kMaxXmlDepth) return refuse(r, "nested deeper than " + std::to_string(kMaxXmlDepth) + " elements");

    std::string misfit;  // why no element can go there
    if (!pos.empty() && !sibling && !prepend) misfit = "unknown pos '" + std::string(pos) + "' (the end is where it goes without pos)";
    else if (hit.attribute() || !target || (!element && !(sibling && target.parent()))) misfit = "add needs an element as sel";
    else if (sibling && target.parent().type() == pugi::node_document) misfit = "cannot add a sibling of the root element";
    pugi::xml_node anchor;  // the last inserted element, so several keep their order
    bool any = false;
    for (auto c : op.children()) {
        if (c.type() == pugi::node_cdata) t.refuse("the game does not read CDATA in an op");
        if (c.type() == pugi::node_pcdata) {  // text goes to the end of what is selected, whatever pos says
            any = true;
            if (auto a = hit.attribute()) a.set_value((std::string(a.value()) + c.value()).c_str());
            else if (element) append_text(target, c.value());
            else if (is_text(target) || target.type() == pugi::node_comment) target.set_value((std::string(target.value()) + c.value()).c_str());
            else { t.refuse("add needs an element as sel"); continue; }
            t.done = true;
        }
        if (c.type() != pugi::node_element) continue;
        any = true;
        if (!misfit.empty()) { t.refuse(misfit); continue; }
        if (anchor) anchor = anchor.parent().insert_copy_after(c, anchor);
        else if (pos.empty()) anchor = target.append_copy(c);
        else if (prepend) anchor = target.prepend_copy(c);
        else if (before) anchor = target.parent().insert_copy_before(c, target);
        else anchor = target.parent().insert_copy_after(c, target);
        t.done = true;
    }
    if (!any && t.why.empty()) misfit.empty() ? void(t.done = true) : t.refuse(misfit);  // nothing to add is no mistake
    t.into(r, "");
}

void apply_replace(OpResult& r, const pugi::xml_node& op, const pugi::xpath_node& hit) {
    auto target = hit.node();
    auto a = hit.attribute();
    Tally t;
    if (a || target.type() == pugi::node_pcdata) {
        for (auto c : op.children()) {
            if (c.type() == pugi::node_element) t.refuse("an attribute or text is replaced by text, not by an element");
            else if (c.type() == pugi::node_cdata) t.refuse("the game does not read CDATA in an op");
            if (c.type() != pugi::node_pcdata) continue;
            if (a) a.set_value(c.value());
            else {
                // the game sets the content of the element around it, whatever else is in there
                auto around = target.parent();
                around.remove_children();
                if (const auto text = read_again(c.value()); !text.empty()) append_text(around, text.c_str());
            }
            t.done = true;
            if (!a) break;  // the text that was selected is gone
        }
        return t.into(r, a ? "the game ignores an empty value for an attribute" : "the game ignores an empty text (remove it instead)");
    }
    if (target.type() == pugi::node_cdata) return refuse(r, "the game does not replace CDATA");
    if (target.type() != pugi::node_element && target.type() != pugi::node_comment) return refuse(r, "replace cannot target this node type");
    // X4 goes beyond RFC 5261 here: one node may be replaced by several (the DLCs do it for elements and comments)
    std::size_t elements = 0;
    for (auto c : op.children()) {
        elements += c.type() == pugi::node_element;
        if (is_text(c)) t.refuse("an element is replaced by elements, text is left out");
    }
    if (elements == 0) return refuse(r, "replace of an element needs an element");
    auto parent = target.parent();
    if (parent.type() == pugi::node_document && (elements > 1 || target.type() != pugi::node_element))
        return refuse(r, "the root element can only be replaced by one element");
    pugi::xml_node anchor = target;
    for (auto c : op.children())
        if (c.type() == pugi::node_element) anchor = parent.insert_copy_after(c, anchor);
    parent.remove_child(target);
    t.done = true;
    t.into(r, "");
}

void apply_remove(OpResult& r, const pugi::xpath_node& hit) {
    r.status = OpStatus::Applied;
    if (auto a = hit.attribute()) {
        hit.parent().remove_attribute(a);
        return;
    }
    auto target = hit.node();
    if (target.type() == pugi::node_element) {
        if (target.parent().type() == pugi::node_document) return refuse(r, "cannot remove the root element");
        target.parent().remove_child(target);
    } else if (target.type() == pugi::node_pcdata) {
        target.parent().remove_children();  // all of it
    } else {
        refuse(r, target.type() == pugi::node_comment ? "the game does not remove comments"
                  : target.type() == pugi::node_cdata ? "the game does not remove CDATA" : "remove cannot target this node type");
    }
}

// records what the op is about to change (before the change, while the paths still name the old nodes)
void describe_touch(OpResult& r, const pugi::xml_node& op, const pugi::xpath_node& hit) {
    pugi::xml_node element;
    if (auto a = hit.attribute()) {
        element = hit.parent();
        r.touch = Touch::Attribute;
        r.target = node_path(element) + "/@" + a.name();
    } else if (hit.node().type() == pugi::node_element) {
        std::string_view pos = attr(op, "pos").value();
        if (r.kind == OpKind::Add && attr(op, "type")) {
            element = hit.node();
            r.touch = Touch::Attribute;
            // (an empty or bare type="" is refused below; the trace must not throw on it first)
            std::string_view type = attr(op, "type").value();
            r.target = node_path(element) + "/@" + std::string(type.substr(std::min<std::size_t>(1, type.size())));
        } else if (r.kind == OpKind::Add) {
            element = same(pos, "before") || same(pos, "after") ? hit.node().parent() : hit.node();
            r.touch = Touch::Children;
            r.target = node_path(element);
            element = element.parent();
        } else {
            element = hit.node().parent();
            r.touch = Touch::Node;
            r.target = node_path(hit.node());
        }
    } else {
        // text or comment: named by its element; an add before/after a comment inserts into that element
        element = hit.node().parent();
        r.touch = r.kind == OpKind::Add ? Touch::Children : Touch::Node;
        r.target = node_path(element) + (r.kind == OpKind::Add ? "" : hit.node().type() == pugi::node_comment ? "/comment()" : "/text()");
        if (r.kind == OpKind::Add) element = element.parent();
    }
    if (r.touch == Touch::Attribute || (r.touch == Touch::Node && hit.node().type() != pugi::node_element)) {
        r.ancestors.push_back(node_path(element));
        element = element.parent();
    }
    for (; element && element.type() == pugi::node_element; element = element.parent())
        r.ancestors.push_back(node_path(element));
}

// The selector as pugixml has to read it to find what the game finds (libxml2's XPath without a context node and without
// namespaces). Three differences:
// - `or`, `and`, `div` and `mod` end by themselves: an Egosoft DLC writes `or.='x'`, which pugixml reads as a name `or.`
// - a path that does not begin with "/" begins nowhere and finds nothing: `wares/ware` becomes `/../wares/ware`
// - a prefix (`@xsi:type`) is bound to nothing: the whole expression fails
std::string as_the_game_reads(std::string_view x, std::string& note) {
    auto letter = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || static_cast<unsigned char>(c) >= 0x80; };
    auto digit = [](char c) { return c >= '0' && c <= '9'; };
    auto space = [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; };
    std::string out;
    bool operand = false;  // the last token ends a value: a name now is an operator
    bool path = false;     // ... or is within a path: what follows goes on from there
    int predicates = 0;    // in [...] a path begins at the element
    auto begins = [&] {
        if (!path && predicates == 0) out += "/../";
    };
    for (std::size_t i = 0; i < x.size();) {
        const char c = x[i];
        std::size_t n = 1;
        if (space(c)) { out += c; ++i; continue; }
        if (c == '\'' || c == '"') {
            const auto end = x.find(c, i + 1);
            n = end == x.npos ? x.size() - i : end + 1 - i;
            operand = true, path = false;
        } else if (digit(c) || (c == '.' && i + 1 < x.size() && digit(x[i + 1]))) {
            while (i + n < x.size() && (digit(x[i + n]) || x[i + n] == '.')) ++n;
            operand = true, path = false;
        } else if (letter(c)) {
            while (i + n < x.size() && (letter(x[i + n]) || digit(x[i + n]) || x[i + n] == '.' || x[i + n] == '-')) ++n;
            const auto name = x.substr(i, n);
            if (operand) {
                std::string_view op;
                for (std::string_view o : {"or", "and", "div", "mod"})
                    if (name.starts_with(o)) op = o;
                if (!op.empty()) n = op.size();
                const bool tight = !op.empty() && (n < name.size() || (i && !space(x[i - 1])));
                if (tight) out += ' ';
                out += x.substr(i, n);
                if (tight) out += ' ';
                if (n < name.size() && !op.empty()) note = "lenient XPath";
                operand = path = false;
                i += n;
                continue;
            }
            auto next = i + n;
            while (next < x.size() && space(x[next])) ++next;
            const bool axis = x.substr(next).starts_with("::");
            if (!axis && next < x.size() && x[next] == ':' && name != "xml")
                throw Error("the prefix " + std::string(name) + ": is not known in a selector; the game cannot read it");
            const bool call = next < x.size() && x[next] == '(' && name != "node" && name != "text" && name != "comment" && name != "processing-instruction";
            if (!call) begins();
            operand = !axis && !call, path = true;
            if (call) path = false;
        } else if (c == '.' || c == '@' || (c == '*' && !operand)) {
            begins();
            if (x.substr(i).starts_with("..")) n = 2;
            operand = c != '@', path = true;
        } else if (c == '/' || c == ':') {
            operand = false, path = true;
        } else if (c == '$') {  // no variable is known: pugixml says so
            while (i + n < x.size() && (letter(x[i + n]) || digit(x[i + n]))) ++n;
            operand = true, path = false;
        } else if (c == '[') {
            ++predicates, operand = path = false;
        } else if (c == ']') {
            --predicates, operand = true, path = false;
        } else if (c == ')') {
            operand = true, path = false;
        } else {  // ( , | + - = ! < > and the * of a product
            operand = path = false;
        }
        out += x.substr(i, n);
        i += n;
    }
    if (!note.empty()) note += ": read as \"" + out + "\"";
    return out;
}

struct Unreadable {
    std::string why;
};

pugi::xpath_query compile(const char* expr, std::string& note) {
    try {
        return pugi::xpath_query(as_the_game_reads(expr, note).c_str());
    } catch (const pugi::xpath_exception& e) {
        throw Unreadable{e.what()};
    } catch (const Error& e) {
        throw Unreadable{e.what()};
    }
}

}  // namespace

bool is_diff_document(const pugi::xml_document& doc) { return same(doc.document_element().name(), "diff"); }

bool append_whole(pugi::xml_document& target, const pugi::xml_document& whole) {
    auto root = target.document_element(), from = whole.document_element();
    if (!same(root.name(), from.name())) return false;
    for (auto a : from.attributes())  // (xsi:... stays behind: the game takes only those without a namespace)
        if (!root.attribute(a.name()) && std::string_view(a.name()).find(':') == std::string_view::npos && !is_namespace_decl(a))
            root.append_attribute(a.name()).set_value(a.value());
    for (auto c : from.children()) {
        if (c.type() == pugi::node_element) root.append_copy(c);
        else if (c.type() == pugi::node_pcdata) append_text(root, c.value());
    }
    return true;
}

PatchReport apply_diff(pugi::xml_document& target, const pugi::xml_node& diff_root, bool trace) {
    PatchReport rep;
    std::size_t index = 0;
    for (auto op : diff_root.children()) {
        if (op.type() != pugi::node_element) continue;
        OpResult r;
        r.index = index++;
        r.offset = op.offset_debug();
        std::string_view name = op.name();
        r.kind = same(name, "add")       ? OpKind::Add
                 : same(name, "replace") ? OpKind::Replace
                 : same(name, "remove")  ? OpKind::Remove
                                         : OpKind::Unknown;
        r.sel = attr(op, "sel").value();
        r.silent = truthy(attr(op, "silent"));
        if (r.kind == OpKind::Unknown) {
            r.message = "unknown op <" + std::string(name) + ">";
            rep.ops.push_back(std::move(r));
            continue;
        }
        if (r.sel.empty()) {
            r.message = "missing sel";
            rep.ops.push_back(std::move(r));
            continue;
        }
        try {
            if (auto cond = attr(op, "if")) {
                bool holds = true;  // "Assuming condition true" when it cannot be read
                try {
                    holds = compile(cond.value(), r.message).evaluate_boolean(target);
                } catch (const Unreadable& e) {
                    r.message = "if cannot be read, the game takes it as true: " + e.why;
                }
                if (!holds) {
                    r.status = OpStatus::SkippedByIf;
                    rep.ops.push_back(std::move(r));
                    continue;
                }
            }
            auto q = compile(r.sel.c_str(), r.message);
            if (q.return_type() != pugi::xpath_type_node_set) {
                r.message = "sel is not a node-set expression";
                rep.ops.push_back(std::move(r));
                continue;
            }
            auto hits = q.evaluate_node_set(target);
            if (hits.empty()) {
                r.status = OpStatus::NotFound;
            } else if (hits.size() > 1) {
                r.status = OpStatus::Ambiguous;
                r.message = std::to_string(hits.size()) + " matches";
            } else {
                if (trace) describe_touch(r, op, hits[0]);
                if (r.kind == OpKind::Add) apply_add(r, op, hits[0]);
                else if (r.kind == OpKind::Replace) apply_replace(r, op, hits[0]);
                else apply_remove(r, hits[0]);
                if (r.status != OpStatus::Applied) {
                    r.touch = Touch::None;
                    r.target.clear();
                    r.ancestors.clear();
                }
            }
        } catch (const Unreadable& e) {
            r.status = OpStatus::Invalid;
            r.message = "XPath: " + e.why;
        }
        rep.ops.push_back(std::move(r));
    }
    return rep;
}

}  // namespace x4
