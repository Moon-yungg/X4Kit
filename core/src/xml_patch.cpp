#include "x4/xml_patch.h"

#include "x4/xml.h"

#include <algorithm>
#include <memory>
#include <regex>
#include <string_view>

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
    for (auto a : op.attributes())
        if (same(a.name(), name)) return a;
    return {};
}

bool truthy(const pugi::xml_attribute& a) {
    return same(a.value(), "true") || same(a.value(), "1") || same(a.value(), "yes");
}

// comments and CDATA of a patch never reach the target
bool is_payload(const pugi::xml_node& n) { return n.type() == pugi::node_element || n.type() == pugi::node_pcdata; }

void refuse(OpResult& r, std::string why) {
    r.status = OpStatus::Invalid;
    r.message = std::move(why);
}

void apply_add(OpResult& r, const pugi::xml_node& op, const pugi::xpath_node& hit) {
    auto target = hit.node();
    const std::string_view pos = attr(op, "pos").value();  // empty: at the end; "append" itself is no word the game knows
    // before/after may anchor on any node (the DLCs anchor on comment "patchmarkers"); at the end or start needs an element
    const bool before = same(pos, "before"), prepend = same(pos, "prepend"), sibling = before || same(pos, "after");
    if (hit.attribute() || !target || (target.type() != pugi::node_element && !(sibling && target.parent()))) {
        r.status = OpStatus::Invalid;
        r.message = "add needs an element as sel";
        return;
    }
    if (auto type = attr(op, "type")) {
        if (target.type() != pugi::node_element) {
            r.status = OpStatus::Invalid;
            r.message = "add type=@... needs an element as sel";
            return;
        }
        std::string_view t = type.value();
        if (t.size() < 2 || t[0] != '@') {
            r.status = OpStatus::Invalid;
            r.message = "unsupported add type '" + std::string(t) + "'";
            return;
        }
        std::string name(t.substr(1));
        for (auto c : op.children())
            if (c.type() == pugi::node_element) return refuse(r, "add type=@... takes text, not an element");
        if (!*op.child_value()) return refuse(r, "the game ignores an empty value for an attribute");
        auto a = target.attribute(name.c_str());  // one that is there is overwritten
        (a ? a : target.append_attribute(name.c_str())).set_value(op.child_value());
        r.status = OpStatus::Applied;
        return;
    }
    if (sibling && target.type() == pugi::node_element && target.parent().type() == pugi::node_document) {
        r.status = OpStatus::Invalid;
        r.message = "cannot add a sibling of the root element";
        return;
    }
    // operation on operation could nest past what parse_xml lets in, and pugixml frees a tree by recursion
    std::size_t depth = 0;
    for (auto n = target; n; n = n.parent()) ++depth;
    if (depth > kMaxXmlDepth) {
        r.status = OpStatus::Invalid;
        r.message = "nested deeper than " + std::to_string(kMaxXmlDepth) + " elements";
        return;
    }
    if (!pos.empty() && !sibling && !prepend)
        return refuse(r, "unknown pos '" + std::string(pos) + "' (the end is where it goes without pos)");
    pugi::xml_node anchor;  // the last inserted node, so several payload nodes keep their order
    for (auto c : op.children()) {
        if (!is_payload(c)) continue;
        if (anchor) anchor = anchor.parent().insert_copy_after(c, anchor);
        else if (pos.empty()) anchor = target.append_copy(c);
        else if (prepend) anchor = target.prepend_copy(c);
        else if (before) anchor = target.parent().insert_copy_before(c, target);
        else anchor = target.parent().insert_copy_after(c, target);
    }
    r.status = OpStatus::Applied;
}

void apply_replace(OpResult& r, const pugi::xml_node& op, const pugi::xpath_node& hit) {
    if (auto a = hit.attribute()) {
        if (!*op.child_value()) return refuse(r, "the game ignores an empty value for an attribute");
        a.set_value(op.child_value());
        r.status = OpStatus::Applied;
        return;
    }
    auto target = hit.node();
    int elements = 0;
    for (auto c : op.children()) elements += c.type() == pugi::node_element;
    const bool text_target = target.type() == pugi::node_pcdata || target.type() == pugi::node_cdata;
    if (text_target && elements == 0) {
        // the game sets the content of the element around it, whatever else is in there
        auto around = target.parent();
        around.remove_children();
        around.append_child(pugi::node_pcdata).set_value(op.child_value());
        r.status = OpStatus::Applied;
        return;
    }
    if (target.type() != pugi::node_element && target.type() != pugi::node_comment && !text_target) {
        r.status = OpStatus::Invalid;
        r.message = "replace cannot target this node type";
        return;
    }
    // X4 goes beyond RFC 5261 here: one node may be replaced by several (the DLCs do it for elements and comments)
    if (elements == 0) {
        r.status = OpStatus::Invalid;
        r.message = "replace of an element needs an element";
        return;
    }
    if (elements > 1 && target.parent().type() == pugi::node_document) {
        r.status = OpStatus::Invalid;
        r.message = "the root element can only be replaced by one element";
        return;
    }
    auto parent = target.parent();
    pugi::xml_node anchor = target;
    for (auto c : op.children())
        if (is_payload(c)) anchor = parent.insert_copy_after(c, anchor);
    parent.remove_child(target);
    r.status = OpStatus::Applied;
}

void apply_remove(OpResult& r, const pugi::xpath_node& hit) {
    if (auto a = hit.attribute()) {
        hit.parent().remove_attribute(a);
        r.status = OpStatus::Applied;
        return;
    }
    auto target = hit.node();
    if (target.parent().type() == pugi::node_document && target.type() == pugi::node_element) {
        r.status = OpStatus::Invalid;
        r.message = "cannot remove the root element";
        return;
    }
    if (target.type() == pugi::node_comment) return refuse(r, "the game does not remove comments");
    if (target.type() == pugi::node_pcdata || target.type() == pugi::node_cdata) target.parent().remove_children();  // all of it
    else target.parent().remove_child(target);
    r.status = OpStatus::Applied;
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

// Compiles an XPath. The game's parser is more lenient than XPath 1.0: an Egosoft DLC writes `or.='x'` (no space
// between the operator and the context node), which a strict parser reads as a name `or.`. On a parse error we retry
// once with a space after such operators and say so in `note`.
std::unique_ptr<pugi::xpath_query> compile(const std::string& expr, std::string& note) {
    try {
        return std::make_unique<pugi::xpath_query>(expr.c_str());
    } catch (const pugi::xpath_exception&) {
        static const std::regex lenient(R"(([\s\]\)'"])(or|and)\.)");
        std::string fixed = std::regex_replace(expr, lenient, "$1$2 .");
        if (fixed == expr) throw;
        auto q = std::make_unique<pugi::xpath_query>(fixed.c_str());  // throws the second error if still bad
        note = "lenient XPath: read as \"" + fixed + "\"";
        return q;
    }
}

}  // namespace

bool is_diff_document(const pugi::xml_document& doc) { return same(doc.document_element().name(), "diff"); }

bool append_whole(pugi::xml_document& target, const pugi::xml_document& whole) {
    auto root = target.document_element(), from = whole.document_element();
    if (!same(root.name(), from.name())) return false;
    for (auto a : from.attributes())
        if (!root.attribute(a.name())) root.append_attribute(a.name()).set_value(a.value());
    for (auto c : from.children())
        if (c.type() != pugi::node_comment) root.append_copy(c);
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
                    holds = compile(cond.value(), r.message)->evaluate_boolean(target);
                } catch (const pugi::xpath_exception& e) {
                    r.message = std::string("if cannot be read, the game takes it as true: ") + e.what();
                }
                if (!holds) {
                    r.status = OpStatus::SkippedByIf;
                    rep.ops.push_back(std::move(r));
                    continue;
                }
            }
            auto q = compile(r.sel, r.message);
            if (q->return_type() != pugi::xpath_type_node_set) {
                r.message = "sel is not a node-set expression";
                rep.ops.push_back(std::move(r));
                continue;
            }
            auto hits = q->evaluate_node_set(target);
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
        } catch (const pugi::xpath_exception& e) {
            r.status = OpStatus::Invalid;
            r.message = std::string("XPath: ") + e.what();
        }
        rep.ops.push_back(std::move(r));
    }
    return rep;
}

}  // namespace x4
