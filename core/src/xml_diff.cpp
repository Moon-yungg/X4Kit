#include "x4/xml_diff.h"

#include <algorithm>
#include <functional>
#include <map>
#include <unordered_map>
#include <unordered_set>

#include "x4/error.h"
#include "x4/xml_patch.h"
#include "xml_steps.h"

namespace x4 {

const std::vector<std::string>& default_unordered_lists() {
    static const std::vector<std::string> lists = {"/wares/ware", "/jobs/job", "/factions/faction"};
    return lists;
}

namespace {

// element names from the root: `/wares/ware`
std::string name_path(pugi::xml_node n) {
    std::string p;
    for (; n && n.type() == pugi::node_element; n = n.parent()) p = "/" + std::string(n.name()) + p;
    return p;
}

// parent name path -> child name, from DiffOptions::unordered_lists
std::unordered_map<std::string, std::string> unordered_map_of(const std::vector<std::string>& lists) {
    std::unordered_map<std::string, std::string> m;
    for (auto& l : lists) {
        auto slash = l.rfind('/');
        if (slash == std::string::npos || slash == 0 || slash + 1 == l.size()) continue;
        m[l.substr(0, slash)] = l.substr(slash + 1);
    }
    return m;
}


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


// a value that reaches the game from an op as it is: not empty, no line breaks only (parse_xml drops them), and none of
// the characters that a text cannot hold
bool fits_an_op(std::string_view v) {
    return v.find_first_not_of(" \t\n") != v.npos ? v.find('\r') == v.npos : !v.empty() && v.find('\n') == v.npos && v.find('\r') == v.npos;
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
    Differ(const DiffOptions& o, pugi::xml_document& work, pugi::xml_node out) : opt_(o), work_(work), out_(out) {
        if (o.append_new) unordered_ = unordered_map_of(o.unordered_lists);
    }

    std::size_t ops() const { return ops_; }

    pugi::xml_node diff_element(pugi::xml_node w, const pugi::xml_node& b) {
        const bool is_root = w.parent().type() == pugi::node_document;
        std::size_t most = opt_.replace_threshold;
        for (auto& [path, ops] : opt_.replace_over)
            if (path.ends_with(w.name())) {
                std::string at;
                for (auto e = w; e.type() == pugi::node_element; e = e.parent()) at = "/" + std::string(e.name()) + at;
                if (at == path) most = ops;
            }
        if (most && !is_root && estimate(w, b, most) > most) return replace_whole(w, b);

        int wt = 0, bt = 0;
        const std::string tw = direct_text(w, &wt), tb = direct_text(b, &bt);
        // significant text changes and several text nodes (split by comments): one text() selector cannot say which
        if (tw != tb && wt > 1) {
            if (is_root) throw Error("the root element's text is split by comments and changes: cannot be patched");
            return replace_whole(w, b);
        }

        // what the game would not do: set an attribute to nothing or to layout, set one with a prefix, change CDATA, or
        // change a text beside elements (it clears them all)
        bool attribute = false;
        for (auto a : b.attributes())
            if (!is_namespace_decl(a) && (!w.attribute(a.name()) || std::string_view(w.attribute(a.name()).value()) != a.value()))
                attribute = attribute || !fits_an_op(a.value()) || std::string_view(a.name()).find(':') != std::string_view::npos;
        pugi::xml_node text;  // the only one, see above
        for (auto c : w.children())
            if (c.type() == pugi::node_pcdata || c.type() == pugi::node_cdata) text = c;
        // (text beside elements says nothing, until the last of them goes)
        const bool beside = wt > 0 && has_element_child(w) && (tw != tb || !has_element_child(b));
        const bool unfit = tw != tb && (text.type() == pugi::node_cdata || (!tb.empty() && !fits_an_op(tb)) ||
                                         (!is_root && wt > 0 && tb.find('&') != tb.npos) ||  // (see below)
                                         // a comment beside the text: the game keeps the line break after it as a second text()
                                         (!is_root && (text.next_sibling() || text.previous_sibling())));
        if (attribute || beside || unfit) {
            if (is_root)
                throw Error(attribute ? "an attribute of the root element is set to nothing, or has a prefix (xsi:...) and changes: the game does neither in a patch"
                            : beside  ? "the root element's text changes beside its elements: cannot be patched"
                                      : "the root element's text cannot be patched");
            return replace_whole(w, b);
        }

        diff_attributes(w, b);

        if (tw != tb) {
            if (wt == 0) {
                emit("add", sel(w)).append_child(pugi::node_pcdata).set_value(tb.c_str());
                w.append_child(pugi::node_pcdata).set_value(tb.c_str());
            } else {
                if (tb.empty()) {
                    emit("remove", sel(w) + "/text()");
                    w.remove_child(text);
                } else if (tb.find('&') != tb.npos) {
                    // the game reads the text of a replace twice and loses the "&"; an added one it takes as it is
                    emit("remove", sel(w) + "/text()");
                    emit("add", sel(w)).append_child(pugi::node_pcdata).set_value(tb.c_str());
                    text.set_value(tb.c_str());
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
        std::unordered_set<std::string> doubled;  // Attr: values several elements share; those pair by content
    };
    using Plan = std::unordered_map<std::string, KeyRule>;

    Plan make_plan(const std::vector<pugi::xml_node>& wl, const std::vector<pugi::xml_node>& bl) const {
        std::unordered_map<std::string, std::pair<std::vector<pugi::xml_node>, std::vector<pugi::xml_node>>> groups;
        for (auto& n : wl) groups[n.name()].first.push_back(n);
        for (auto& n : bl) groups[n.name()].second.push_back(n);
        Plan plan;
        for (auto& [name, g] : groups) {
            KeyRule rule;
            // the only element of its name on both sides is the same element, even when its key changes: a renamed
            // <identification name=...> is an attribute replace, not a remove and an add
            if (g.first.size() == 1 && g.second.size() == 1) {
                rule.kind = KeyRule::Unique;
                plan[name] = rule;
                continue;
            }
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
            // a few doubled entries (mapdefaults.xml describes its demo clusters four times) must not cost the rest their
            // key: whoever has a value of its own keeps it, as long as that is most of the list
            for (auto& attr : opt_.key_attributes) {
                if (rule.kind != KeyRule::Hash || g.first.size() < 3 || g.second.size() < 3) break;
                std::unordered_set<std::string> doubled;
                auto collect = [&](const std::vector<pugi::xml_node>& v) {
                    std::unordered_set<std::string_view> seen;
                    for (auto& n : v)
                        if (auto a = n.attribute(attr.c_str()); a && !seen.insert(a.value()).second) doubled.insert(a.value());
                };
                collect(g.first), collect(g.second);
                auto mostly = [&](const std::vector<pugi::xml_node>& v) {
                    std::size_t own = 0;
                    for (auto& n : v) {
                        auto a = n.attribute(attr.c_str());
                        own += a && !doubled.contains(a.value());
                    }
                    return own * 2 > v.size();
                };
                if (!mostly(g.first) || !mostly(g.second)) continue;
                rule.kind = KeyRule::Attr;
                rule.attr = attr;
                rule.doubled = std::move(doubled);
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
            auto key = rule.kind == KeyRule::Attr ? n.attribute(rule.attr.c_str()) : pugi::xml_attribute();
            if (key && !rule.doubled.contains(key.value())) {
                k += '\x01';
                k += key.value();
            } else if (rule.kind != KeyRule::Unique) {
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
                emit("remove", sel(w) + (name.find(':') == name.npos ? "/@" + name : "/@*[name()='" + name + "']"));  // (no prefix is known to a selector)
                counts_.out(w, name.c_str());
                w.remove_attribute(wa);
                counts_.in(w, name.c_str());  // (one written twice: the second counts now)
            } else if (std::string_view(wa.value()) != ba.value()) {
                // the selector is taken before the change: a key attribute changing must still find its element
                emit("replace", sel(w) + "/@" + name).append_child(pugi::node_pcdata).set_value(ba.value());
                counts_.out(w, name.c_str());
                wa.set_value(ba.value());
                counts_.in(w, name.c_str());
            }
        }
        for (auto ba : b.attributes()) {
            if (is_namespace_decl(ba)) continue;
            if (w.attribute(ba.name())) continue;
            auto op = emit("add", sel(w));
            op.append_attribute("type").set_value((std::string("@") + ba.name()).c_str());
            op.append_child(pugi::node_pcdata).set_value(ba.value());
            w.append_attribute(ba.name()).set_value(ba.value());
            counts_.in(w, ba.name());
        }
    }

    // element names of the whole subtree: equal shapes differ in values only
    static bool same_shape(const pugi::xml_node& a, const pugi::xml_node& b) {
        if (std::string_view(a.name()) != b.name()) return false;
        auto x = next_element_from(a.first_child()), y = next_element_from(b.first_child());
        for (; x && y; x = next_element(x), y = next_element(y))
            if (!same_shape(x, y)) return false;
        return !x && !y;
    }
    static pugi::xml_node next_element_from(pugi::xml_node n) {
        while (n && n.type() != pugi::node_element) n = n.next_sibling();
        return n;
    }

    // still the same element: only values differ, or its attributes are the same and something went in or out of it
    // (an action added to the second of two <actions>)
    static bool alike(const pugi::xml_node& a, const pugi::xml_node& b) {
        if (std::string_view(a.name()) != b.name()) return false;
        if (same_shape(a, b)) return true;
        if (!has_element_child(a) || !has_element_child(b)) return false;
        std::size_t n = 0, m = 0;
        for (auto x : a.attributes()) {
            ++n;
            if (std::string_view(x.value()) != b.attribute(x.name()).value()) return false;
        }
        for ([[maybe_unused]] auto x : b.attributes()) ++m;
        return n == m;
    }

    // DiffOptions::pair_in_place: runs left over between the matched pairs, equally long on both sides
    static void pair_gaps(const std::vector<pugi::xml_node>& wl, const std::vector<pugi::xml_node>& bl, const std::vector<std::string>& wk,
                          const std::vector<std::string>& bk, std::vector<std::pair<std::size_t, std::size_t>>& pairs) {
        // an element whose key stands elsewhere on the other side was moved, not changed
        std::unordered_set<std::string_view> in_w(wk.begin(), wk.end()), in_b(bk.begin(), bk.end());
        std::vector<std::pair<std::size_t, std::size_t>> out;
        // nothing came or went: all by position, also where a new value happens to equal a neighbour's. A list by key
        // (\x01, see keys()) may be reordered, so there each key must stay or be new
        bool level = wl.size() == bl.size();
        for (std::size_t k = 0; k < wl.size() && level; ++k)
            level = alike(wl[k], bl[k]) &&
                    (wk[k] == bk[k] || wk[k].find('\x01') == std::string::npos || (!in_b.contains(wk[k]) && !in_w.contains(bk[k])));
        if (level) {
            for (std::size_t k = 0; k < wl.size(); ++k) out.emplace_back(k, k);
            pairs = std::move(out);
            return;
        }
        std::size_t i = 0, j = 0;
        auto fill = [&](std::size_t wi, std::size_t bj) {
            if (wi - i == bj - j)
                for (std::size_t k = 0; k < wi - i; ++k)
                    if (!in_b.contains(wk[i + k]) && !in_w.contains(bk[j + k]) && alike(wl[i + k], bl[j + k])) out.emplace_back(i + k, j + k);
        };
        for (auto& [wi, bj] : pairs) {
            fill(wi, bj);
            out.emplace_back(wi, bj);
            i = wi + 1;
            j = bj + 1;
        }
        fill(wl.size(), bl.size());
        pairs = std::move(out);
    }

    void diff_children(pugi::xml_node w, const pugi::xml_node& b) {
        auto wl = element_children(w);
        auto bl = element_children(b);
        if (wl.empty() && bl.empty()) return;
        auto plan = make_plan(wl, bl);
        // append_new: the child name whose entries are unordered here; the parent's other children keep their order
        const std::string* listed = nullptr;
        if (!unordered_.empty())
            if (auto it = unordered_.find(name_path(w)); it != unordered_.end()) listed = &it->second;
        auto in_list = [&](const pugi::xml_node& n) { return listed && *listed == n.name(); };

        auto wk = keys(wl, plan), bk = keys(bl, plan);
        std::vector<std::pair<std::size_t, std::size_t>> pairs;
        if (!listed) {
            pairs = match_sequences(wk, bk);
            if (opt_.pair_in_place) pair_gaps(wl, bl, wk, bk, pairs);
        } else {
            std::vector<std::size_t> wo, bo;
            std::vector<std::string> wok, bok;
            // entries under one name: the game takes the first of them, so as long as none came or went each is changed
            // where it stands. Out and in again at the end, the unchanged twin would be the first
            const auto twins = [&](const std::vector<pugi::xml_node>& list) {
                std::unordered_map<std::string, std::vector<std::size_t>> out;
                const auto rule = plan.find(*listed);
                if (rule != plan.end() && rule->second.kind == KeyRule::Attr)
                    for (std::size_t i = 0; i < list.size(); ++i)
                        if (auto a = list[i].attribute(rule->second.attr.c_str()); in_list(list[i]) && a && rule->second.doubled.contains(a.value())) out[a.value()].push_back(i);
                return out;
            };
            std::unordered_set<std::size_t> w_twin, b_twin;
            const auto theirs = twins(bl);
            for (auto& [name, at] : twins(wl))
                if (auto it = theirs.find(name); it != theirs.end() && it->second.size() == at.size())
                    for (std::size_t k = 0; k < at.size(); ++k) pairs.emplace_back(at[k], it->second[k]), w_twin.insert(at[k]), b_twin.insert(it->second[k]);
            std::unordered_map<std::string, std::vector<std::size_t>> where;
            for (std::size_t i = wl.size(); i-- > 0;)
                if (in_list(wl[i]) && !w_twin.contains(i)) where[wk[i]].push_back(i);
            for (std::size_t i = 0; i < wl.size(); ++i)
                if (!in_list(wl[i])) { wo.push_back(i); wok.push_back(wk[i]); }
            for (std::size_t j = 0; j < bl.size(); ++j) {
                if (!in_list(bl[j])) { bo.push_back(j); bok.push_back(bk[j]); continue; }
                if (b_twin.contains(j)) continue;
                // order carries no data among the entries: equal keys pair wherever they stand, so a moved entry
                // is no remove + add
                auto it = where.find(bk[j]);
                if (it == where.end() || it->second.empty()) continue;
                pairs.emplace_back(it->second.back(), j);
                it->second.pop_back();
            }
            for (auto& [i, j] : match_sequences(wok, bok)) pairs.emplace_back(wo[i], bo[j]);
        }

        std::vector<char> w_matched(wl.size(), 0);
        for (auto& [i, j] : pairs) w_matched[i] = 1;
        for (std::size_t i = 0; i < wl.size(); ++i) {
            if (w_matched[i]) continue;
            emit("remove", sel(wl[i]));
            counts_.out(wl[i]);
            w.remove_child(wl[i]);
        }

        std::vector<pugi::xml_node> b_to_w(bl.size());
        for (auto& [i, j] : pairs) b_to_w[j] = diff_element(wl[i], bl[j]);

        // the next element that keeps its order (all of them unless append_new lists a name here)
        auto ordered_next = [&](pugi::xml_node n) {
            do n = next_element(n);
            while (n && in_list(n));
            return n;
        };
        std::vector<std::size_t> listed_new;
        pugi::xml_node anchor;
        for (std::size_t j = 0; j < bl.size();) {
            if (in_list(bl[j])) {
                if (!b_to_w[j]) listed_new.push_back(j);
                ++j;
                continue;
            }
            if (b_to_w[j]) {
                anchor = b_to_w[j++];
                continue;
            }
            std::size_t end = j;
            while (end < bl.size() && !b_to_w[end] && !in_list(bl[end])) ++end;
            // append to the parent when the run ends the list: robust against reordering by other mods
            std::string pos;
            pugi::xml_node target = w;
            std::string target_sel;
            if (!anchor) pos = has_element_child(w) ? "prepend" : "";
            else if (auto next = ordered_next(anchor)) {
                // anchor on whichever neighbour has fewer positions: `before` a do_elseif[@value=...] beats
                // `after` do_if[2], which another mod's insertion would shift
                pos = "after";
                target = anchor;
                target_sel = sel(anchor);
                auto next_sel = sel(next);
                auto weight = [](const std::string& x) {
                    std::size_t rel = 0;
                    auto abs = count_positional_steps(x, &rel);
                    return std::pair(abs, rel);
                };
                if (weight(next_sel) < weight(target_sel)) {
                    pos = "before";
                    target = next;
                    target_sel = std::move(next_sel);
                }
            }
            if (target_sel.empty()) target_sel = sel(target);
            auto op = emit("add", target_sel);
            if (!pos.empty()) op.append_attribute("pos").set_value(pos.c_str());
            // mirror the engine on the work copy: the first node goes where `pos` says, the rest follow it
            pugi::xml_node ins;
            for (std::size_t k = j; k < end; ++k) {
                op.append_copy(bl[k]);
                if (ins) ins = w.insert_copy_after(bl[k], ins);
                else if (pos == "before") ins = w.insert_copy_before(bl[k], target);
                else if (pos == "after") ins = w.insert_copy_after(bl[k], anchor);
                else if (pos == "prepend") ins = w.prepend_copy(bl[k]);
                else ins = w.append_copy(bl[k]);
                counts_.in(ins);
                b_to_w[k] = ins;
            }
            anchor = ins;
            j = end;
        }
        // new entries of an unordered list: one plain append, whatever their neighbours are; those put before every other
        // entry are meant to come first (a picture before the pattern that covers its name) and go to the front
        std::size_t first = bl.size();
        for (std::size_t j = bl.size(); j-- > 0;)
            if (in_list(bl[j]) && std::find(listed_new.begin(), listed_new.end(), j) == listed_new.end()) first = j;
        const auto split = !opt_.front_first || first == bl.size() ? listed_new.begin() : std::partition_point(listed_new.begin(), listed_new.end(), [&](auto j) { return j < first; });
        if (split != listed_new.begin()) {
            auto op = emit("add", sel(w));
            op.append_attribute("pos").set_value("prepend");
            pugi::xml_node ins;
            for (auto it = listed_new.begin(); it != split; ++it) {
                op.append_copy(bl[*it]);
                counts_.in(ins = ins ? w.insert_copy_after(bl[*it], ins) : w.prepend_copy(bl[*it]));
            }
            listed_new.erase(listed_new.begin(), split);
        }
        if (!listed_new.empty()) {
            auto op = emit("add", sel(w));
            for (auto j : listed_new) {
                op.append_copy(bl[j]);
                counts_.in(w.append_copy(bl[j]));
            }
        }
    }

    pugi::xml_node replace_whole(pugi::xml_node w, const pugi::xml_node& b) {
        emit("replace", sel(w)).append_copy(b);
        auto parent = w.parent();
        auto n = parent.insert_copy_after(b, w);
        counts_.in(n);
        counts_.out(w);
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

    std::string sel(const pugi::xml_node& n) {
        std::string path;
        for (auto c = n; c && c.type() == pugi::node_element; c = c.parent()) {
            if (c.parent().type() == pugi::node_document) return node_path(c) + path;
            std::string s = anchor_step(c, opt_.key_attributes, counts_);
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
    SiblingCounts counts_;  // of work_
    std::unordered_map<std::string, std::string> unordered_;  // append_new: parent name path -> child name
};

}  // namespace

std::size_t count_positional_steps(std::string_view x, std::size_t* relative) {
    std::size_t n = 0, step = 0;
    char quote = 0;
    int depth = 0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        char c = x[i];
        if (quote) { if (c == quote) quote = 0; continue; }
        if (c == '\'' || c == '"') quote = c;
        else if (c == '[') {
            if (depth++ == 0 && i + 1 < x.size() && x[i + 1] >= '0' && x[i + 1] <= '9') {
                auto s = x.substr(step, i - step);
                // `following-sibling::x[1]` counts from a neighbour, not from the start of the list
                if (s.starts_with("following-sibling::") || s.starts_with("preceding-sibling::")) {
                    if (relative) ++*relative;
                } else ++n;
            }
        } else if (c == ']') --depth;
        else if (c == '/' && depth == 0) step = i + 1;
    }
    return n;
}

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
    keep_spaces(root);
    res.ops = d.ops();
    for (auto op : root.children()) {
        auto n = count_positional_steps(op.attribute("sel").value(), &res.relative_steps);
        res.positional_steps += n;
        res.positional_ops += n != 0;
    }

    // what is written must be what is read again, and what the game can read
    const auto written = to_string(*res.diff);
    if (std::string at; !xml_equal(*parse_xml(written, "diff"), *res.diff, &at))
        throw Error("a value cannot be written as XML text (" + at + ")");
    if (auto fault = xml_fault(written); !fault.empty()) throw Error("the game could not read the patch (" + fault + ")");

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
    if (options.append_new) {
        // the one place the check relaxes: entries of the unordered lists compare in any order (sorted by content on
        // both sides, moved behind their parent's other children, which still compare in order)
        auto target = clone(modified);
        auto lists = unordered_map_of(options.unordered_lists);
        std::function<void(pugi::xml_node)> sort_lists = [&](pugi::xml_node n) {
            for (auto c : n.children())
                if (c.type() == pugi::node_element) sort_lists(c);
            auto it = lists.find(name_path(n));
            if (it == lists.end()) return;
            std::vector<std::pair<std::string, pugi::xml_node>> kids;
            for (auto c : n.children())
                if (c.type() == pugi::node_element && it->second == c.name()) {
                    std::string k;
                    canon(c, k);
                    kids.emplace_back(std::move(k), c);
                }
            std::stable_sort(kids.begin(), kids.end(), [](auto& x, auto& y) { return x.first < y.first; });
            for (auto& [k, c] : kids) n.append_move(c);  // after the parent's other children, which keep their order
        };
        sort_lists(check->document_element());
        sort_lists(target->document_element());
        if (!xml_equal(*check, *target, &where))
            throw Error("internal: generated patch does not reproduce the target: " + where);
        return res;
    }
    if (!xml_equal(*check, modified, &where)) throw Error("internal: generated patch does not reproduce the target: " + where);
    return res;
}

}  // namespace x4
