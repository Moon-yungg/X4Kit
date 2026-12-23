#include "x4/xml_patch.h"

#include "x4/xml.h"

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

bool is_diff_document(const pugi::xml_document& doc) {
    return std::string_view(doc.document_element().name()) == "diff";
}

namespace {

bool truthy(const pugi::xml_attribute& a) {
    std::string_view v = a.value();
    return v == "true" || v == "1";
}

bool is_payload(const pugi::xml_node& n) {
    auto t = n.type();
    return t == pugi::node_element || t == pugi::node_pcdata || t == pugi::node_cdata || t == pugi::node_comment;
}

void apply_add(OpResult& r, const pugi::xml_node& op, const pugi::xpath_node& hit) {
    auto target = hit.node();
    std::string_view pos = op.attribute("pos") ? op.attribute("pos").value() : "append";
    // before/after may anchor on any node (the DLCs anchor on comment "patchmarkers"); append/prepend need an element
    const bool sibling = pos == "before" || pos == "after";
    if (hit.attribute() || !target || (target.type() != pugi::node_element && !(sibling && target.parent()))) {
        r.status = OpStatus::Invalid;
        r.message = "add needs an element as sel";
        return;
    }
    if (auto type = op.attribute("type")) {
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
        if (target.attribute(name.c_str())) {
            r.status = OpStatus::Invalid;
            r.message = "attribute " + name + " exists already";
            return;
        }
        target.append_attribute(name.c_str()).set_value(op.child_value());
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
    pugi::xml_node anchor;  // the last inserted node, so several payload nodes keep their order
    for (auto c : op.children()) {
        if (!is_payload(c)) continue;
        if (anchor) anchor = anchor.parent().insert_copy_after(c, anchor);
        else if (pos == "append") anchor = target.append_copy(c);
        else if (pos == "prepend") anchor = target.prepend_copy(c);
        else if (pos == "before") anchor = target.parent().insert_copy_before(c, target);
        else if (pos == "after") anchor = target.parent().insert_copy_after(c, target);
        else {
            r.status = OpStatus::Invalid;
            r.message = "unknown pos '" + std::string(pos) + "'";
            return;
        }
    }
    r.status = OpStatus::Applied;
}

void apply_replace(OpResult& r, const pugi::xml_node& op, const pugi::xpath_node& hit) {
    if (auto a = hit.attribute()) {
        a.set_value(op.child_value());
        r.status = OpStatus::Applied;
        return;
    }
    auto target = hit.node();
    int elements = 0;
    for (auto c : op.children()) elements += c.type() == pugi::node_element;
    const bool text_target = target.type() == pugi::node_pcdata || target.type() == pugi::node_cdata;
    if (text_target && elements == 0) {
        target.set_value(op.child_value());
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
    target.parent().remove_child(target);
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
        std::string_view pos = op.attribute("pos").value();
        if (r.kind == OpKind::Add && op.attribute("type")) {
            element = hit.node();
            r.touch = Touch::Attribute;
            // (an empty or bare type="" is refused below; the trace must not throw on it first)
            std::string_view type = op.attribute("type").value();
            r.target = node_path(element) + "/@" + std::string(type.substr(std::min<std::size_t>(1, type.size())));
        } else if (r.kind == OpKind::Add) {
            element = pos == "before" || pos == "after" ? hit.node().parent() : hit.node();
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

PatchReport apply_diff(pugi::xml_document& target, const pugi::xml_node& diff_root, bool trace) {
    PatchReport rep;
    std::size_t index = 0;
    for (auto op : diff_root.children()) {
        if (op.type() != pugi::node_element) continue;
        OpResult r;
        r.index = index++;
        r.offset = op.offset_debug();
        std::string_view name = op.name();
        r.kind = name == "add" ? OpKind::Add : name == "replace" ? OpKind::Replace : name == "remove" ? OpKind::Remove
                                                                                                     : OpKind::Unknown;
        r.sel = op.attribute("sel").value();
        r.silent = truthy(op.attribute("silent"));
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
            if (auto cond = op.attribute("if")) {
                auto q = compile(cond.value(), r.message);
                if (!q->evaluate_boolean(target)) {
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
