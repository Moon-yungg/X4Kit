#include "x4/xml_diff.h"

#include <algorithm>
#include <functional>
#include <map>
#include <unordered_map>
#include <unordered_set>

#include "x4/error.h"
#include "x4/xml_patch.h"

namespace x4 {

namespace {

std::vector<pugi::xml_node> element_children(const pugi::xml_node& n) {
    std::vector<pugi::xml_node> v;
    for (auto c : n.children())
        if (c.type() == pugi::node_element) v.push_back(c);
    return v;
}

bool has_element_child(const pugi::xml_node& n) {
    for (auto c : n.children())
        if (c.type() == pugi::node_element) return true;
    return false;
}

pugi::xml_node next_element(pugi::xml_node n) {
    for (n = n.next_sibling(); n; n = n.next_sibling())
        if (n.type() == pugi::node_element) return n;
    return {};
}

// order-independent serialization for the content hash of elements no attribute identifies
void canon(const pugi::xml_node& n, std::string& out) {
    out += '<';
    out += n.name();
    std::map<std::string_view, std::string_view> attrs;
    for (auto a : n.attributes()) if (!is_namespace_decl(a)) attrs[a.name()] = a.value();
    for (auto& [k, v] : attrs) {
        out += ' ';
        out += k;
        out += "=\"";
        out += v;
        out += '"';
    }
    out += '>';
    out += direct_text(n);
    for (auto c : n.children())
        if (c.type() == pugi::node_element) canon(c, out);
    out += "</>";
}

std::string quote(std::string_view v) {
    if (v.find('\'') == std::string_view::npos) return "'" + std::string(v) + "'";
    if (v.find('"') == std::string_view::npos) return "\"" + std::string(v) + "\"";
    return {};
}

// longest common subsequence of two key sequences as matched index pairs, increasing in both
std::vector<std::pair<std::size_t, std::size_t>> match_sequences(const std::vector<std::string>& a,
                                                                 const std::vector<std::string>& b) {
    std::vector<std::pair<std::size_t, std::size_t>> out;
    std::size_t pre = 0;
    while (pre < a.size() && pre < b.size() && a[pre] == b[pre]) {
        out.emplace_back(pre, pre);
        ++pre;
    }
    std::size_t suf = 0;
    while (suf < a.size() - pre && suf < b.size() - pre && a[a.size() - 1 - suf] == b[b.size() - 1 - suf]) ++suf;
    const std::size_t n = a.size() - pre - suf, m = b.size() - pre - suf;
    std::vector<std::pair<std::size_t, std::size_t>> mid;
    if (n && m) {
        if (n * m <= 4'000'000) {
            // exact LCS by dynamic programming
            std::vector<std::uint32_t> dp((n + 1) * (m + 1), 0);
            auto at = [&](std::size_t i, std::size_t j) -> std::uint32_t& { return dp[i * (m + 1) + j]; };
            for (std::size_t i = n; i-- > 0;)
                for (std::size_t j = m; j-- > 0;)
                    at(i, j) = a[pre + i] == b[pre + j] ? at(i + 1, j + 1) + 1 : std::max(at(i + 1, j), at(i, j + 1));
            for (std::size_t i = 0, j = 0; i < n && j < m;) {
                if (a[pre + i] == b[pre + j]) { mid.emplace_back(pre + i, pre + j); ++i; ++j; }
                else if (at(i + 1, j) >= at(i, j + 1)) ++i;
                else ++j;
            }
        } else {
            // large lists (text pages, big libraries): pair each a with the next unused equal b, then keep the
            // longest increasing run of b positions (exact when keys are unique, which keyed lists are)
            std::unordered_map<std::string_view, std::vector<std::size_t>> where;
            for (std::size_t j = m; j-- > 0;) where[b[pre + j]].push_back(pre + j);
            std::vector<std::pair<std::size_t, std::size_t>> seq;
            for (std::size_t i = 0; i < n; ++i) {
                auto it = where.find(a[pre + i]);
                if (it == where.end() || it->second.empty()) continue;
                seq.emplace_back(pre + i, it->second.back());
                it->second.pop_back();
            }
            std::vector<std::size_t> tails, prev(seq.size(), SIZE_MAX), tail_idx;
            for (std::size_t k = 0; k < seq.size(); ++k) {
                auto pos = std::lower_bound(tails.begin(), tails.end(), seq[k].second) - tails.begin();
                if (pos == static_cast<std::ptrdiff_t>(tails.size())) { tails.push_back(seq[k].second); tail_idx.push_back(k); }
                else { tails[pos] = seq[k].second; tail_idx[pos] = k; }
                prev[k] = pos ? tail_idx[pos - 1] : SIZE_MAX;
            }
            if (!tail_idx.empty())
                for (std::size_t k = tail_idx.back(); k != SIZE_MAX; k = prev[k]) mid.push_back(seq[k]);
            std::reverse(mid.begin(), mid.end());
        }
    }
    out.insert(out.end(), mid.begin(), mid.end());
    for (std::size_t s = suf; s-- > 0;) out.emplace_back(a.size() - 1 - s, b.size() - 1 - s);
    return out;
}

class Differ {
public:
    Differ(const DiffOptions& o, pugi::xml_document& work, pugi::xml_node out) : opt_(o), work_(work), out_(out) {}

    std::size_t ops() const { return ops_; }

    pugi::xml_node diff_element(pugi::xml_node w, const pugi::xml_node& b) {
        const bool is_root = w.parent().type() == pugi::node_document;
        if (opt_.replace_threshold && !is_root && estimate(w, b, opt_.replace_threshold) > opt_.replace_threshold)
            return replace_whole(w, b);

        int wt = 0, bt = 0;
        const std::string tw = direct_text(w, &wt), tb = direct_text(b, &bt);
        // significant text changes and several text nodes (split by comments): one text() selector cannot say which
        if (tw != tb && wt > 1) {
            if (is_root) throw Error("the root element's text is split by comments and changes: cannot be patched");
            return replace_whole(w, b);
        }

        diff_attributes(w, b);

        if (tw != tb) {
            if (wt == 0) {
                emit("add", sel(w)).append_child(pugi::node_pcdata).set_value(tb.c_str());
                w.append_child(pugi::node_pcdata).set_value(tb.c_str());
            } else {
                pugi::xml_node text;
                for (auto c : w.children())
                    if (c.type() == pugi::node_pcdata || c.type() == pugi::node_cdata) text = c;
                if (tb.empty()) {
                    emit("remove", sel(w) + "/text()");
                    w.remove_child(text);
                } else {
                    emit("replace", sel(w) + "/text()").append_child(pugi::node_pcdata).set_value(tb.c_str());
                    text.set_value(tb.c_str());
                }
            }
        }

        diff_children(w, b);
        return w;
    }

private:
    struct KeyRule {
        enum Kind { Attr, Unique, Hash } kind = Hash;
        std::string attr;
    };
    using Plan = std::unordered_map<std::string, KeyRule>;

    Plan make_plan(const std::vector<pugi::xml_node>& wl, const std::vector<pugi::xml_node>& bl) const {
        std::unordered_map<std::string, std::pair<std::vector<pugi::xml_node>, std::vector<pugi::xml_node>>> groups;
        for (auto& n : wl) groups[n.name()].first.push_back(n);
        for (auto& n : bl) groups[n.name()].second.push_back(n);
        Plan plan;
        for (auto& [name, g] : groups) {
            KeyRule rule;
            for (auto& attr : opt_.key_attributes) {
                auto unique_on = [&](const std::vector<pugi::xml_node>& v) {
                    std::unordered_set<std::string_view> seen;
                    for (auto& n : v) {
                        auto a = n.attribute(attr.c_str());
                        if (!a || !seen.insert(a.value()).second) return false;
                    }
                    return true;
                };
                if (unique_on(g.first) && unique_on(g.second)) {
                    rule.kind = KeyRule::Attr;
                    rule.attr = attr;
                    break;
                }
            }
            if (rule.kind == KeyRule::Hash && g.first.size() <= 1 && g.second.size() <= 1) rule.kind = KeyRule::Unique;
            plan[name] = rule;
        }
        return plan;
    }

    static std::vector<std::string> keys(const std::vector<pugi::xml_node>& list, const Plan& plan) {
        std::vector<std::string> out;
        out.reserve(list.size());
        for (auto& n : list) {
            const auto& rule = plan.at(n.name());
            std::string k = n.name();
            if (rule.kind == KeyRule::Attr) {
                k += '\x01';
                k += n.attribute(rule.attr.c_str()).value();
            } else if (rule.kind == KeyRule::Hash) {
                std::string c;
                canon(n, c);
                k += '\x02';
                k += std::to_string(std::hash<std::string>{}(c));
            }
            out.push_back(std::move(k));
        }
        return out;
    }

    void diff_attributes(pugi::xml_node w, const pugi::xml_node& b) {
        std::vector<std::string> names;
        for (auto a : w.attributes()) if (!is_namespace_decl(a)) names.emplace_back(a.name());
        for (auto& name : names) {
            auto wa = w.attribute(name.c_str());
            auto ba = b.attribute(name.c_str());
            if (!ba) {
                emit("remove", sel(w) + "/@" + name);
                w.remove_attribute(wa);
            } else if (std::string_view(wa.value()) != ba.value()) {
                // the selector is taken before the change: a key attribute changing must still find its element
                emit("replace", sel(w) + "/@" + name).append_child(pugi::node_pcdata).set_value(ba.value());
                wa.set_value(ba.value());
            }
        }
        for (auto ba : b.attributes()) {
            if (is_namespace_decl(ba)) continue;
            if (w.attribute(ba.name())) continue;
            auto op = emit("add", sel(w));
            op.append_attribute("type").set_value((std::string("@") + ba.name()).c_str());
            op.append_child(pugi::node_pcdata).set_value(ba.value());
            w.append_attribute(ba.name()).set_value(ba.value());
        }
    }

    void diff_children(pugi::xml_node w, const pugi::xml_node& b) {
        auto wl = element_children(w);
        auto bl = element_children(b);
        if (wl.empty() && bl.empty()) return;
        auto plan = make_plan(wl, bl);
        auto pairs = match_sequences(keys(wl, plan), keys(bl, plan));

        std::vector<char> w_matched(wl.size(), 0);
        for (auto& [i, j] : pairs) w_matched[i] = 1;
        for (std::size_t i = 0; i < wl.size(); ++i) {
            if (w_matched[i]) continue;
            emit("remove", sel(wl[i]));
            w.remove_child(wl[i]);
        }

        std::vector<pugi::xml_node> b_to_w(bl.size());
        for (auto& [i, j] : pairs) b_to_w[j] = diff_element(wl[i], bl[j]);

        pugi::xml_node anchor;
        for (std::size_t j = 0; j < bl.size();) {
            if (b_to_w[j]) {
                anchor = b_to_w[j++];
                continue;
            }
            std::size_t end = j;
            while (end < bl.size() && !b_to_w[end]) ++end;
            // append to the parent when the run ends the list: robust against reordering by other mods
            std::string pos;
            pugi::xml_node target = w;
            if (!anchor) pos = has_element_child(w) ? "prepend" : "";
            else if (next_element(anchor)) { pos = "after"; target = anchor; }
            auto op = emit("add", sel(target));
            if (!pos.empty()) op.append_attribute("pos").set_value(pos.c_str());
            for (std::size_t k = j; k < end; ++k) {
                op.append_copy(bl[k]);
                pugi::xml_node ins;
                if (anchor) ins = w.insert_copy_after(bl[k], anchor);
                else if (pos == "prepend") ins = w.prepend_copy(bl[k]);
                else ins = w.append_copy(bl[k]);
                b_to_w[k] = anchor = ins;
            }
            j = end;
        }
    }

    pugi::xml_node replace_whole(pugi::xml_node w, const pugi::xml_node& b) {
        emit("replace", sel(w)).append_copy(b);
        auto parent = w.parent();
        auto n = parent.insert_copy_after(b, w);
        parent.remove_child(w);
        return n;
    }

    // ops needed to patch w into b, stopping early once past `limit`
    std::size_t estimate(const pugi::xml_node& w, const pugi::xml_node& b, std::size_t limit) const {
        std::size_t e = 0;
        for (auto a : w.attributes()) {
            if (is_namespace_decl(a)) continue;
            auto ba = b.attribute(a.name());
            e += !ba || std::string_view(ba.value()) != a.value();
        }
        for (auto a : b.attributes()) e += !is_namespace_decl(a) && !w.attribute(a.name());
        e += direct_text(w) != direct_text(b);
        if (e > limit) return e;
        auto wl = element_children(w);
        auto bl = element_children(b);
        auto plan = make_plan(wl, bl);
        auto pairs = match_sequences(keys(wl, plan), keys(bl, plan));
        e += wl.size() - pairs.size();
        std::vector<char> bm(bl.size(), 0);
        for (auto& [i, j] : pairs) bm[j] = 1;
        for (std::size_t j = 0; j < bl.size(); ++j) e += !bm[j] && (j == 0 || bm[j - 1]);
        for (auto& [i, j] : pairs) {
            if (e > limit) return e;
            e += estimate(wl[i], bl[j], limit - e);
        }
        return e;
    }

    pugi::xml_node emit(const char* kind, const std::string& selector) {
        ++ops_;
        auto op = out_.append_child(kind);
        op.append_attribute("sel").set_value(selector.c_str());
        return op;
    }

    // one location step that identifies n among its siblings: key attribute, else the name alone, else position
    std::string step(const pugi::xml_node& n) const {
        const std::string name = n.name();
        auto parent = n.parent();
        for (auto& attr : opt_.key_attributes) {
            auto a = n.attribute(attr.c_str());
            if (!a) continue;
            auto q = quote(a.value());
            if (q.empty()) continue;
            int same = 0;
            for (auto s : parent.children(name.c_str())) same += std::string_view(s.attribute(attr.c_str()).value()) == a.value() && s.attribute(attr.c_str());
            if (same == 1) return name + "[@" + attr + "=" + q + "]";
        }
        int count = 0, index = 0;
        for (auto s : parent.children(name.c_str())) {
            ++count;
            if (s == n) index = count;
        }
        return count == 1 ? name : name + "[" + std::to_string(index) + "]";
    }

    std::string sel(const pugi::xml_node& n) const {
        std::string path;
        for (auto c = n; c && c.type() == pugi::node_element; c = c.parent()) {
            if (c.parent().type() == pugi::node_document) return "/" + std::string(c.name()) + path;
            std::string s = step(c);
            if (opt_.short_selectors && s.find("[@") != std::string::npos) {
                try {
                    if (work_.select_nodes(("//" + s).c_str()).size() == 1) return "//" + s + path;
                } catch (const pugi::xpath_exception&) {
                }
            }
            path = "/" + s + path;
        }
        return path;
    }

    const DiffOptions& opt_;
    pugi::xml_document& work_;
    pugi::xml_node out_;
    std::size_t ops_ = 0;
};

}  // namespace

DiffResult make_diff(const pugi::xml_document& original, const pugi::xml_document& modified,
                     const DiffOptions& options) {
    auto a = original.document_element();
    auto b = modified.document_element();
    if (!a || !b) throw Error("both documents need a root element");
    if (std::string_view(a.name()) != b.name())
        throw Error(std::string("root elements differ (") + a.name() + " vs " + b.name() + "): ship the whole file");

    DiffResult res;
    res.diff = std::make_unique<pugi::xml_document>();
    auto root = res.diff->append_child("diff");
    auto work = clone(original);
    Differ d(options, *work, root);
    d.diff_element(work->document_element(), b);
    res.ops = d.ops();

    // self-check with the real patch engine on a fresh copy: a wrong selector or op order shows here, not in the game
    auto check = clone(original);
    auto rep = apply_diff(*check, root);
    std::string where;
    if (rep.errors() != 0) {
        for (auto& o : rep.ops)
            if (o.status != OpStatus::Applied)
                throw Error("internal: generated op " + std::to_string(o.index) + " (" + to_string(o.kind) + " " + o.sel +
                            ") " + to_string(o.status) + " " + o.message);
    }
    if (!xml_equal(*check, modified, &where)) throw Error("internal: generated patch does not reproduce the target: " + where);
    return res;
}

}  // namespace x4
