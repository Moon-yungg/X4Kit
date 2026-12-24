#include "x4/schema.h"

#include <algorithm>
#include <charconv>
#include <functional>
#include <unordered_set>

#include "x4/entity.h"
#include "x4/error.h"
#include "x4/gamefs.h"

namespace x4 {

namespace {

bool digit(char c) { return c >= '0' && c <= '9'; }
bool letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool word(char c) { return digit(c) || letter(c) || c == '_'; }
std::string_view trim(std::string_view s) {
    while (!s.empty() && s.front() == ' ') s.remove_prefix(1);
    while (!s.empty() && s.back() == ' ') s.remove_suffix(1);
    return s;
}

bool identifier(std::string_view s) {
    return !s.empty() && (letter(s[0]) || s[0] == '_') && std::all_of(s.begin(), s.end(), word);
}
bool variable(std::string_view s) { return s.size() > 1 && s[0] == '$' && std::all_of(s.begin() + 1, s.end(), word); }

// the schemas' pattern of an expression: quoted texts, and outside of them only these characters
bool expression(std::string_view s) {
    while (!s.empty() && s.front() == ' ') s.remove_prefix(1);
    if (s.empty()) return false;
    constexpr std::string_view first = "_$@+-({[", inner = "_$!?@=<>,.+-*/%^(){}[] ";
    for (std::size_t i = 0; i < s.size();) {
        const char c = s[i];
        const bool hash = c == '#' && i + 1 < s.size() && s[i + 1] == '\'';
        if (c == '\'' || hash) {
            for (i += hash ? 2 : 1; i < s.size() && s[i] != '\''; ++i)
                if (s[i] == '\\') ++i;
            if (i >= s.size()) return false;
            ++i;
        } else {
            if (!digit(c) && !letter(c) && (i ? inner : first).find(c) == std::string_view::npos) return false;
            ++i;
        }
    }
    return true;
}

// ... .{value}  ... .$name  ... .last
bool place(std::string_view s) {
    if (!expression(s)) return false;
    s = trim(s);
    if (!letter(s[0]) && s[0] != '_' && s[0] != '$' && s[0] != '(') return false;
    if (s.ends_with(".last")) return true;
    if (s.ends_with("}")) {
        int depth = 0;
        for (std::size_t i = s.size(); i-- > 0;) {
            depth += s[i] == '}' ? 1 : s[i] == '{' ? -1 : 0;
            if (!depth) return i + 2 < s.size() && i > 0 && trim(s.substr(0, i)).ends_with(".");
        }
        return false;
    }
    auto dot = s.rfind('.');
    return dot != std::string_view::npos && variable(trim(s.substr(dot + 1)));
}

// the few patterns the game's schemas use, by hand: std::regex recurses per character and overflows on long values.
// A pattern not known here passes.
bool pattern(std::string_view p, std::string_view v) {
    if (p == "[^']*") return v.find('\'') == std::string_view::npos;
    if (p == "[A-Z][A-Za-z0-9_]+") return v.size() > 1 && v[0] >= 'A' && v[0] <= 'Z' && std::all_of(v.begin(), v.end(), word);
    if (p == "[$][a-zA-Z0-9_]+") return variable(v);
    if (p == " *[$][a-zA-Z0-9_]+ *") return variable(trim(v));
    if (p == "[a-zA-Z_][a-zA-Z0-9_]*") return identifier(v);
    if (p.starts_with(" *\\{[1-9]")) {
        v = trim(v);
        auto comma = v.find(',');
        auto number = [](std::string_view n) {
            n = trim(n);
            return !n.empty() && n[0] != '0' && std::all_of(n.begin(), n.end(), digit);
        };
        return v.size() > 4 && v.front() == '{' && v.back() == '}' && comma != std::string_view::npos && number(v.substr(1, comma - 1)) &&
               number(v.substr(comma + 1, v.size() - comma - 2));
    }
    if (p.starts_with(" *([A-Za-z0-9_$@+")) return expression(v);
    if (p.starts_with(" *[A-Za-z_$(](")) return place(v);
    if (p.starts_with(" *(stat|userdata)")) {
        v = trim(v);
        auto dot = v.find('.');
        auto root = dot == std::string_view::npos ? v : trim(v.substr(0, dot));
        return dot != std::string_view::npos && (root == "stat" || root == "userdata") && identifier(trim(v.substr(dot + 1)));
    }
    return true;
}

bool builtin(std::string_view type, std::string_view v) {
    auto t = trim(v);
    if (type == "boolean") return t == "true" || t == "false" || t == "1" || t == "0";
    if (type == "integer" || type == "nonNegativeInteger" || type == "positiveInteger") {
        const bool sign = !t.empty() && (t[0] == '-' || t[0] == '+');
        if (sign && t[0] == '-' && type != "integer") return false;
        t.remove_prefix(sign);
        return !t.empty() && std::all_of(t.begin(), t.end(), digit);
    }
    if (type == "float" || type == "double" || type == "decimal") {
        double d = 0;
        if (!t.empty() && t[0] == '+') t.remove_prefix(1);
        auto [p, ec] = std::from_chars(t.data(), t.data() + t.size(), d);
        return !t.empty() && ec == std::errc{} && p == t.data() + t.size();
    }
    return true;  // string and what else stands for any text
}

std::string_view local(const pugi::xml_node& n) {
    std::string_view name = n.name();
    return name.starts_with("xs:") ? name.substr(3) : std::string_view();
}

}  // namespace

// one validation: the matched content models are kept, they repeat thousands of times in a script
struct Schema::Check {
    const Schema& s;
    std::vector<SchemaProblem> out;
    std::size_t limit;
    std::unordered_map<std::size_t, Attributes> attributes;
    int depth = 0;

    void problem(const pugi::xml_node& n, std::string key, std::vector<std::string> args = {}) {
        if (out.size() >= limit) return;
        std::string message;
        for (std::size_t i = 0; i < key.size(); ++i) {
            const bool arg = key[i] == '%' && i + 1 < key.size() && digit(key[i + 1]);
            if (arg) message += args.at(static_cast<std::size_t>(key[++i] - '1'));
            else message += key[i];
        }
        out.push_back({node_path(n), std::move(message), std::move(key), std::move(args), n.offset_debug()});
    }

    pugi::xml_node named(const Names& names, std::string_view name) const {
        auto it = names.find(name);
        return it == names.end() ? pugi::xml_node() : it->second;
    }

    // --- values

    bool value_of(std::string_view type, std::string_view v) {
        if (type.empty()) return true;
        if (type.starts_with("xs:")) return builtin(type.substr(3), v);
        auto n = named(s.simple_, type);
        return !n || value(n, v);
    }
    bool value(const pugi::xml_node& simple, std::string_view v) {
        if (++depth > 40) {  // types that name each other
            --depth;
            return true;
        }
        bool ok = true;
        if (auto u = simple.child("xs:union")) {
            ok = false;
            std::string_view members = u.attribute("memberTypes").value();
            while (!members.empty() && !ok) {
                auto space = std::min(members.find(' '), members.size());
                if (space) ok = value_of(members.substr(0, space), v);
                members.remove_prefix(std::min(space + 1, members.size()));
            }
            for (auto m = u.child("xs:simpleType"); m && !ok; m = m.next_sibling("xs:simpleType")) ok = value(m, v);
        } else if (auto l = simple.child("xs:list")) {
            for (std::size_t i = 0; i < v.size() && ok;) {
                auto space = std::min(v.find(' ', i), v.size());
                if (space > i) ok = value_of(l.attribute("itemType").value(), v.substr(i, space - i));
                i = space + 1;
            }
        } else if (auto r = simple.child("xs:restriction")) {
            ok = value_of(r.attribute("base").value(), v);
            bool enumerated = false, listed = false, patterned = false, fits = false;
            for (auto f : r.children()) {
                auto what = local(f);
                std::string_view given = f.attribute("value").value();
                if (what == "enumeration") enumerated = true, listed |= given == v;
                else if (what == "pattern") patterned = true, fits |= pattern(given, v);
                else if (what == "minInclusive" || what == "maxInclusive") {
                    double a = 0, b = 0;
                    std::from_chars(given.data(), given.data() + given.size(), a);
                    auto t = trim(v);
                    std::from_chars(t.data(), t.data() + t.size(), b);
                    ok &= what == "minInclusive" ? b >= a : b <= a;
                }
            }
            ok &= (!enumerated || listed) && (!patterned || fits);
        }
        --depth;
        return ok;
    }

    // --- attributes

    void collect(const pugi::xml_node& type, Attributes& a, int level = 0) {
        if (level > 20) return;
        for (auto n : type.children()) {
            auto what = local(n);
            if (what == "attribute") {
                a.known[n.attribute("name").value()] = n;
                a.order.push_back(n);
                if (std::string_view(n.attribute("use").value()) == "required") a.required.push_back(n.attribute("name").value());
            } else if (what == "attributeGroup") {
                if (auto g = named(s.attribute_groups_, n.attribute("ref").value())) collect(g, a, level + 1);
            } else if (what == "complexContent" || what == "simpleContent") {
                for (auto e : n.children())
                    if (local(e) == "extension") {
                        if (auto base = named(s.complex_, e.attribute("base").value())) collect(base, a, level + 1);
                        collect(e, a, level + 1);
                    }
            }
        }
    }

    // --- content

    // Which elements can begin a particle, and whether it can be empty. The list of actions is a choice of hundreds of
    // elements and sequences: looked up by the name that stands there instead of tried one after the other.
    struct First {
        std::unordered_set<std::string_view> names;
        bool nullable = false;
        std::unordered_map<std::string_view, std::vector<pugi::xml_node>> choice;  // a choice's alternatives by name
        std::vector<pugi::xml_node> empty;                                         // those that can be empty
    };
    std::unordered_map<std::size_t, First> firsts;

    static std::vector<pugi::xml_node> parts(const pugi::xml_node& p) {
        std::vector<pugi::xml_node> list;
        for (auto c : p.children())
            if (auto w = local(c); w == "element" || w == "group" || w == "sequence" || w == "choice" || w == "all") list.push_back(c);
        return list;
    }
    pugi::xml_node group_body(const pugi::xml_node& p) const {
        auto list = parts(named(s.groups_, p.attribute("ref").value()));
        return list.empty() ? pugi::xml_node() : list[0];
    }

    const First& first(const pugi::xml_node& p, int level = 0) {
        const auto key = p.hash_value();
        if (auto it = firsts.find(key); it != firsts.end()) return it->second;
        First f;
        const auto what = local(p);
        if (level > 40) f.nullable = true;
        else if (what == "element") f.names.insert(p.attribute("name") ? p.attribute("name").value() : p.attribute("ref").value());
        else if (what == "group") {
            if (auto body = group_body(p)) {
                f = first(body, level + 1);
                f.choice.clear();
                f.empty.clear();
            } else f.nullable = true;
        } else {
            f.nullable = what != "choice" || parts(p).empty();
            for (auto& c : parts(p)) {
                const First& k = first(c, level + 1);
                if (what == "choice") {
                    for (auto n : k.names) f.choice[n].push_back(c);
                    if (k.nullable) f.empty.push_back(c);
                }
                if (what != "sequence" || f.nullable) f.names.insert(k.names.begin(), k.names.end());
                if (what == "choice") f.nullable |= k.nullable;
                else f.nullable &= k.nullable;
            }
        }
        if (std::string_view(p.attribute("minOccurs").as_string("1")) == "0") f.nullable = true;
        return firsts.emplace(key, std::move(f)).first->second;
    }

    using Positions = std::set<std::size_t>;
    struct Content {
        std::vector<pugi::xml_node> children;
        std::vector<pugi::xml_node> declared;  // which declaration took each child
        std::size_t furthest = 0;
    };

    Positions particle(const pugi::xml_node& p, Content& c, const Positions& from, int level = 0) {
        if (level > 60) return from;
        const auto what = local(p);
        const std::string_view min_text = p.attribute("minOccurs").as_string("1"), max_text = p.attribute("maxOccurs").as_string("1");
        std::size_t min = 1, max = 1;
        std::from_chars(min_text.data(), min_text.data() + min_text.size(), min);
        if (max_text == "unbounded") max = c.children.size() + 1;
        else std::from_chars(max_text.data(), max_text.data() + max_text.size(), max);

        auto once = [&](const Positions& start) -> Positions {
            Positions next;
            if (what == "element") {
                const std::string_view name = p.attribute("name") ? p.attribute("name").value() : p.attribute("ref").value();
                for (auto i : start)
                    if (i < c.children.size() && name == c.children[i].name()) {
                        c.declared[i] = p;
                        c.furthest = std::max(c.furthest, i + 1);
                        next.insert(i + 1);
                    }
            } else if (what == "group") {
                if (auto body = group_body(p)) return particle(body, c, start, level + 1);
                next = start;
            } else if (what == "sequence") {
                next = start;
                for (auto& k : parts(p)) {
                    next = particle(k, c, next, level + 1);
                    if (next.empty()) break;
                }
            } else if (what == "choice") {
                const First& f = first(p);
                if (f.choice.empty() && f.empty.empty()) return start;
                for (auto i : start) {
                    auto alternatives = f.empty;
                    if (i < c.children.size())
                        if (auto it = f.choice.find(c.children[i].name()); it != f.choice.end())
                            for (auto& a : it->second)
                                if (std::find(alternatives.begin(), alternatives.end(), a) == alternatives.end()) alternatives.push_back(a);
                    for (auto& a : alternatives) {
                        auto r = particle(a, c, {i}, level + 1);
                        next.insert(r.begin(), r.end());
                    }
                }
            } else if (what == "all") {
                for (auto i : start) {
                    std::set<std::string_view> seen;
                    std::size_t at = i;
                    for (; at < c.children.size(); ++at) {
                        auto d = std::find_if(p.children("xs:element").begin(), p.children("xs:element").end(),
                                              [&](auto& e) { return std::string_view(e.attribute("name").value()) == c.children[at].name(); });
                        if (d == p.children("xs:element").end() || !seen.insert(c.children[at].name()).second) break;
                        c.declared[at] = *d;
                    }
                    c.furthest = std::max(c.furthest, at);
                    bool complete = true;
                    for (auto e : p.children("xs:element"))
                        complete &= std::string_view(e.attribute("minOccurs").as_string("1")) == "0" || seen.contains(e.attribute("name").value());
                    if (complete) next.insert(at);
                }
            } else {
                next = start;
            }
            return next;
        };

        Positions reached, now = from;
        if (min == 0) reached = from;
        for (std::size_t n = 1; n <= max; ++n) {
            auto next = once(now);
            if (n >= min) {
                const auto before = reached.size();
                reached.insert(next.begin(), next.end());
                if (reached.size() == before && n > min) break;
            }
            if (next.empty()) break;
            now = std::move(next);
        }
        return reached;
    }

    // the content particles of a complex type, its base's first
    void particles(const pugi::xml_node& type, std::vector<pugi::xml_node>& list, int level = 0) {
        if (level > 20) return;
        for (auto n : type.children()) {
            auto what = local(n);
            if (what == "sequence" || what == "choice" || what == "all" || what == "group") list.push_back(n);
            else if (what == "complexContent")
                for (auto e : n.children())
                    if (local(e) == "extension") {
                        if (auto base = named(s.complex_, e.attribute("base").value())) particles(base, list, level + 1);
                        particles(e, list, level + 1);
                    }
        }
    }

    // the global element a declaration refers to, else itself
    pugi::xml_node declared(const pugi::xml_node& declaration) const {
        if (declaration.attribute("ref"))
            if (auto global = named(s.elements_, declaration.attribute("ref").value())) return global;
        return declaration;
    }
    pugi::xml_node type_of(const pugi::xml_node& declaration) const {
        auto type = declaration.child("xs:complexType");
        const std::string_view name = declaration.attribute("type").value();
        return !type && !name.empty() ? named(s.complex_, name) : type;
    }

    // --- describing

    static std::string help_of(const pugi::xml_node& n) {
        std::string out;
        for (char c : std::string_view(n.child("xs:annotation").child("xs:documentation").text().get())) {
            const bool space = c == ' ' || c == '\t' || c == '\r' || c == '\n';
            if (!space) out += c;
            else if (!out.empty() && out.back() != ' ') out += ' ';
        }
        if (!out.empty() && out.back() == ' ') out.pop_back();
        return out;
    }

    // every element that can stand in a content particle, each name once
    void inside(const pugi::xml_node& p, std::vector<pugi::xml_node>& list, std::unordered_set<std::string_view>& seen, int level = 0) {
        if (level > 40) return;
        const auto what = local(p);
        if (what == "element") {
            if (seen.insert(p.attribute("name") ? p.attribute("name").value() : p.attribute("ref").value()).second) list.push_back(p);
        } else if (what == "group") {
            if (auto body = group_body(p)) inside(body, list, seen, level + 1);
        } else {
            for (auto& c : parts(p)) inside(c, list, seen, level + 1);
        }
    }
    std::vector<pugi::xml_node> children_of(const pugi::xml_node& type) {
        std::vector<pugi::xml_node> top, list;
        std::unordered_set<std::string_view> seen;
        particles(type, top);
        for (auto& p : top) inside(p, list, seen);
        return list;
    }

    // (`several`: they are the items of a list)
    void choices(const pugi::xml_node& simple, std::vector<SchemaChoice>& found, bool& several, int level = 0) {
        if (!simple || level > 20) return;
        auto type = [&](std::string_view name) { choices(named(s.simple_, name), found, several, level + 1); };
        if (auto u = simple.child("xs:union")) {
            for (auto m = u.child("xs:simpleType"); m; m = m.next_sibling("xs:simpleType")) choices(m, found, several, level + 1);
            for (std::string_view members = u.attribute("memberTypes").value(); !members.empty();) {
                auto space = std::min(members.find(' '), members.size());
                type(members.substr(0, space));
                members.remove_prefix(std::min(space + 1, members.size()));
            }
        } else if (auto l = simple.child("xs:list")) {
            const auto before = found.size();
            type(l.attribute("itemType").value());
            several |= found.size() > before;
        } else if (auto r = simple.child("xs:restriction")) {
            const auto before = found.size();
            for (auto e : r.children("xs:enumeration")) found.push_back({e.attribute("value").value(), help_of(e)});
            if (found.size() == before) type(r.attribute("base").value());
        }
    }

    SchemaElement describe(const pugi::xml_node& declaration) {
        SchemaElement e;
        const auto d = declared(declaration), type = type_of(d);
        e.name = d.attribute("name").value();
        e.help = help_of(d);
        if (e.help.empty()) e.help = help_of(type);
        Attributes a;
        if (type) collect(type, a);
        for (auto& n : a.order) {
            if (a.known[n.attribute("name").value()] != n) continue;  // (a later declaration of the same name counts)
            SchemaAttribute x;
            x.name = n.attribute("name").value();
            x.type = n.attribute("type").value();
            x.help = help_of(n);
            const auto simple = n.child("xs:simpleType") ? n.child("xs:simpleType") : named(s.simple_, x.type);
            if (x.help.empty()) x.help = help_of(simple);
            x.required = std::string_view(n.attribute("use").value()) == "required";
            x.expression = simple ? value(simple, "$A.{$B} + 1") : false;
            choices(simple, x.choices, x.several);
            const bool flag = simple ? !x.expression && value(simple, "true") && !value(simple, "x") : x.type == "xs:boolean";
            if (x.choices.empty() && flag)
                x.choices = {{"true", ""}, {"false", ""}};
            e.attributes.push_back(std::move(x));
        }
        if (type)
            for (auto& c : children_of(type)) {
                const auto k = declared(c);
                auto help = help_of(k);
                e.children.push_back({k.attribute("name").value(), help.empty() ? help_of(type_of(k)) : help});
            }
        return e;
    }

    void element(const pugi::xml_node& n, pugi::xml_node declaration) {
        if (out.size() >= limit) return;
        declaration = declared(declaration);
        const std::string_view type_name = declaration.attribute("type").value();
        const auto type = type_of(declaration);
        if (!type) {  // a text
            auto simple = declaration.child("xs:simpleType");
            const auto text = direct_text(n);
            if (simple ? !value(simple, text) : !type_name.empty() && !value_of(type_name, text)) problem(n, L("its text has not the form the schema asks for"));
            return;
        }
        auto [a, fresh] = attributes.try_emplace(type.hash_value());
        if (fresh) collect(type, a->second);
        for (auto x : n.attributes()) {
            const std::string_view name = x.name();
            if (is_namespace_decl(x) || name.find(':') != std::string_view::npos) continue;
            auto known = a->second.known.find(name);
            if (known == a->second.known.end()) {
                problem(n, L("has no attribute \"%1\""), {std::string(name)});
                continue;
            }
            auto simple = known->second.child("xs:simpleType");
            if (simple ? !value(simple, x.value()) : !value_of(known->second.attribute("type").value(), x.value())) {
                std::string wrong = x.value();
                if (!simple) simple = named(s.simple_, known->second.attribute("type").value());
                if (auto l = simple.child("xs:list")) {  // (only the words that are wrong: one a script has already stays known when others change)
                    std::string words;
                    for (std::string_view rest = trim(x.value()); !rest.empty(); rest = trim(rest)) {
                        const auto word = rest.substr(0, rest.find(' '));
                        if (!value_of(l.attribute("itemType").value(), word)) words += (words.empty() ? "" : " ") + std::string(word);
                        rest.remove_prefix(word.size());
                    }
                    if (!words.empty()) wrong = std::move(words);
                }
                problem(n, L("%1=\"%2\" is not allowed there"), {std::string(name), wrong.substr(0, 80)});
            }
        }
        for (auto r : a->second.required)
            if (!n.attribute(std::string(r).c_str())) problem(n, L("lacks the attribute \"%1\""), {std::string(r)});

        Content c;
        for (auto k : n.children())
            if (k.type() == pugi::node_element) c.children.push_back(k);
        c.declared.resize(c.children.size());
        std::vector<pugi::xml_node> list;
        particles(type, list);
        Positions at{0};
        for (auto& p : list) at = particle(p, c, at);
        if (!at.contains(c.children.size())) {
            if (c.furthest < c.children.size() && c.furthest)
                problem(n, L("<%1> cannot stand there after <%2>"), {c.children[c.furthest].name(), c.children[c.furthest - 1].name()});
            else if (c.furthest < c.children.size()) problem(n, L("<%1> cannot stand there"), {c.children[0].name()});
            else problem(n, L("something is missing in it"));
            // (told where the element stands that does not fit)
            if (!out.empty() && c.furthest < c.children.size()) out.back().offset = c.children[c.furthest].offset_debug();
        }
        for (std::size_t i = 0; i < c.children.size(); ++i)
            if (c.declared[i]) element(c.children[i], c.declared[i]);
    }
};

Schema::Schema(std::vector<std::shared_ptr<const pugi::xml_document>> files) : files_(std::move(files)) {
    for (auto& f : files_)
        for (auto n : f->document_element().children()) {
            const std::string_view what = local(n), name = n.attribute("name").value();
            if (what == "element") elements_.emplace(name, n);
            else if (what == "complexType") complex_.emplace(name, n);
            else if (what == "simpleType") simple_.emplace(name, n);
            else if (what == "group") groups_.emplace(name, n);
            else if (what == "attributeGroup") attribute_groups_.emplace(name, n);
        }
}

std::shared_ptr<const Schema> Schema::load(const GameFs& fs, std::string_view path) {
    std::vector<std::shared_ptr<const pugi::xml_document>> files;
    std::set<std::string> seen;
    std::function<void(const std::string&)> add = [&](const std::string& p) {
        if (!seen.insert(p).second || seen.size() > 32) return;
        auto vf = fs.find(p);
        if (!vf || !vf->base) throw Error("the game has no " + p);
        std::shared_ptr<const pugi::xml_document> doc = parse_xml(fs.read(*vf->base), p);
        files.push_back(doc);
        for (auto i : doc->document_element().children("xs:include")) {
            // beside the including file; "../libraries/md.xsd" steps out of it
            std::string at = p.substr(0, p.rfind('/') + 1), ref = i.attribute("schemaLocation").value();
            while (ref.starts_with("../")) {
                ref.erase(0, 3);
                if (!at.empty()) at.pop_back();
                at = at.substr(0, at.rfind('/') + 1);
            }
            add(normalize_path(at + ref));
        }
    };
    add(normalize_path(path));
    return std::make_shared<const Schema>(std::move(files));
}

std::vector<SchemaProblem> Schema::validate(const pugi::xml_node& node, std::size_t limit) const {
    Check c{*this, {}, limit, {}, 0, {}};
    auto it = elements_.find(node.name());
    if (it == elements_.end()) return {{node_path(node), "is no element of this schema", L("is no element of this schema"), {}, node.offset_debug()}};
    c.element(node, it->second);
    return std::move(c.out);
}

std::optional<SchemaElement> Schema::describe(const std::vector<std::string>& path) const {
    if (path.empty()) return std::nullopt;
    Check c{*this, {}, 0, {}, 0, {}};
    auto it = elements_.find(path[0]);
    if (it == elements_.end()) return std::nullopt;
    auto at = it->second;
    for (std::size_t i = 1; i < path.size(); ++i) {
        const auto type = c.type_of(c.declared(at));
        pugi::xml_node next;
        if (type)
            for (auto& k : c.children_of(type))
                if (path[i] == (k.attribute("name") ? k.attribute("name").value() : k.attribute("ref").value())) next = k;
        if (!next) return std::nullopt;
        at = next;
    }
    return c.describe(at);
}

bool Schema::knows_element(std::string_view name) const {
    if (elements_.contains(name)) return true;
    for (auto& f : files_)
        for (auto& x : f->select_nodes("//xs:element/@name"))
            if (name == x.attribute().value()) return true;
    return false;
}

}  // namespace x4
