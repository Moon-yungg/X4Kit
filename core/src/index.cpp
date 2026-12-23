// The macro/component index and the macro reader; rules and evidence in docs/formats/index.md
#include "x4/index.h"

#include <algorithm>
#include <unordered_map>

#include "x4/catalog.h"
#include "x4/error.h"
#include "x4/gamefs.h"
#include "x4/xml.h"
#include "x4/xml_patch.h"

namespace x4 {

namespace {

// the longest name or pattern matched; real ones stay under 100 characters, so this only stops hostile input
constexpr std::size_t kMaxName = 1024;
// the star capture of a pattern with several '*' tries every split: kept to names this short (cubic cost)
constexpr std::size_t kMaxCaptureSearch = 256;

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

std::string lower(std::string_view s) {
    std::string out(s);
    for (auto& c : out) c = lower(c);
    return out;
}

bool iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (lower(a[i]) != lower(b[i])) return false;
    return true;
}

// the classic single-backtrack wildcard match: O(pattern * name) at worst
bool glob_plain(std::string_view p, std::string_view n) {
    std::size_t pi = 0, ni = 0, sp = std::string_view::npos, sn = 0;
    while (ni < n.size()) {
        if (pi < p.size() && p[pi] == '*') {
            sp = pi++;
            sn = ni;
        } else if (pi < p.size() && lower(p[pi]) == lower(n[ni])) {
            ++pi;
            ++ni;
        } else if (sp != std::string_view::npos) {
            pi = sp + 1;
            ni = ++sn;
        } else {
            return false;
        }
    }
    while (pi < p.size() && p[pi] == '*') ++pi;
    return pi == p.size();
}

std::size_t literal_chars(std::string_view p) {
    return static_cast<std::size_t>(std::count_if(p.begin(), p.end(), [](char c) { return c != '*'; }));
}

std::string entry_path(std::string_view value) {
    std::string p = normalize_path(value);
    if (!p.ends_with(".xml")) p += ".xml";
    return p;
}

}  // namespace

const char* to_string(IndexKind k) { return k == IndexKind::Macros ? "macros" : "components"; }
std::string index_path(IndexKind k) { return std::string("index/") + to_string(k) + ".xml"; }

bool index_glob(std::string_view pattern, std::string_view name, std::string* star) {
    if (pattern.size() > kMaxName || name.size() > kMaxName) return false;
    if (!glob_plain(pattern, name)) return false;
    if (!star) return true;
    star->clear();
    auto first = pattern.find('*');
    if (first == std::string_view::npos) return true;
    auto rest = pattern.substr(first + 1);
    auto tail = name.substr(first);  // the prefix before '*' matched name's first `first` characters exactly
    if (rest.find('*') == std::string_view::npos) {
        // the part after the star is literal: it is the name's suffix, the star holds what is between
        *star = std::string(tail.substr(0, tail.size() - rest.size()));
    } else if (tail.size() <= kMaxCaptureSearch) {
        // the shortest capture after which the rest still matches
        for (std::size_t k = 0; k <= tail.size(); ++k)
            if (glob_plain(rest, tail.substr(k))) {
                *star = std::string(tail.substr(0, k));
                break;
            }
    }
    return true;
}

void IndexTable::check(IndexEntry& e) const {
    if (e.path.find('*') == std::string::npos) e.exists = exists_ && exists_(e.path);
    else e.exists = any_match_ && any_match_(e.path);
}

void IndexTable::add(std::string_view name, std::string_view value, std::string_view owner) {
    if (name.empty() || value.empty() || name.size() > kMaxName || value.size() > kMaxName) {
        ++skipped_;
        return;
    }
    IndexEntry e;
    e.name = name;
    e.value = value;
    e.path = entry_path(value);
    e.owner = owner;
    e.order = entries_.size();
    e.wildcard = name.find('*') != std::string_view::npos;
    check(e);
    by_key_[lower(name)].push_back(entries_.size());
    if (e.wildcard) patterns_.push_back(entries_.size());
    entries_.push_back(std::move(e));
}

void IndexTable::add(const pugi::xml_node& index_root, std::string_view owner) {
    for (auto e : index_root.children("entry")) add(e.attribute("name").value(), e.attribute("value").value(), owner);
}

void IndexTable::set_file_check(std::function<bool(std::string_view)> exists,
                                std::function<bool(std::string_view)> any_match) {
    exists_ = std::move(exists);
    any_match_ = std::move(any_match);
    for (auto& e : entries_) check(e);
}

std::optional<IndexMatch> IndexTable::resolve(std::string_view name) const {
    if (name.empty() || name.size() > kMaxName) return std::nullopt;
    const IndexEntry* hit = nullptr;
    std::string star;
    if (auto it = by_key_.find(lower(name)); it != by_key_.end() && !entries_[it->second.front()].wildcard)
        hit = &entries_[it->second.front()];
    if (!hit) {
        std::size_t best = 0;
        for (auto i : patterns_) {
            const auto& e = entries_[i];
            std::string s;
            if (!index_glob(e.name, name, &s)) continue;
            auto lit = literal_chars(e.name);
            if (!hit || lit > best) {  // more literal characters win; on a tie the earlier entry
                hit = &e;
                best = lit;
                star = std::move(s);
            }
        }
    }
    if (!hit) return std::nullopt;
    IndexMatch m;
    m.entry = hit;
    m.path = hit->path;
    if (auto p = m.path.find('*'); p != std::string::npos) m.path.replace(p, 1, lower(star));
    if (m.path == hit->path) m.exists = hit->exists;
    else m.exists = exists_ && exists_(m.path);
    return m;
}

std::vector<const IndexEntry*> IndexTable::find(std::string_view text) const {
    std::string needle = lower(text);
    std::vector<const IndexEntry*> out;
    for (auto& [key, idx] : by_key_) {
        const auto& e = entries_[idx.front()];
        if (!e.wildcard && key.find(needle) != std::string::npos) out.push_back(&e);
    }
    std::sort(out.begin(), out.end(), [](auto* a, auto* b) { return a->order < b->order; });
    return out;
}

IndexReport IndexTable::report() const {
    IndexReport r;
    r.entries = entries_.size();
    r.wildcards = patterns_.size();
    r.skipped = skipped_;
    for (auto& e : entries_)
        if (!e.exists) r.dangling.push_back(&e);
    for (auto& [key, idx] : by_key_) {
        if (idx.size() < 2) continue;
        IndexDuplicate d;
        d.key = key;
        d.same_path = true;
        for (auto i : idx) {
            d.entries.push_back(&entries_[i]);
            if (entries_[i].path != entries_[idx.front()].path) d.same_path = false;
        }
        r.duplicates.push_back(std::move(d));
    }
    std::sort(r.duplicates.begin(), r.duplicates.end(),
              [](auto& a, auto& b) { return a.entries.front()->order < b.entries.front()->order; });
    return r;
}

namespace {

// an extension's own whole file for `extensions/<its folder>/<rest>` when the VFS has no file there: its file at the base
// path <rest> (the last one it has, as its later catalogs win); nullopt otherwise
std::optional<FileRef> own_file(const GameFs& fs, std::string_view path) {
    std::string p = normalize_path(path);
    if (!p.starts_with("extensions/")) return std::nullopt;
    auto slash = p.find('/', 11);
    if (slash == std::string::npos) return std::nullopt;
    std::string id = p.substr(11, slash - 11);
    auto vf = fs.find(p.substr(slash + 1));
    if (!vf) return std::nullopt;
    for (auto& e : fs.load_order())  // (files know their owner by its id, which need not be the folder's name: ws_<item>)
        if (normalize_path(e.dir) == id) {
            id = normalize_path(e.id);
            break;
        }
    std::optional<FileRef> out;
    if (vf->base && normalize_path(vf->base->owner) == id) out = *vf->base;
    for (auto& f : vf->patches)
        if (normalize_path(f.owner) == id) out = f;
    return out;
}

}  // namespace

bool index_file_exists(const GameFs& fs, std::string_view path) {
    auto vf = fs.find(path);
    if (vf && vf->base) return true;
    return own_file(fs, path).has_value();
}

XmlDoc read_index_file(const GameFs& fs, std::string_view path, std::string* origin) {
    auto vf = fs.find(path);
    if (vf && vf->base) {
        if (origin) *origin = vf->base->origin();
        return fs.merge_xml(path).doc;
    }
    auto own = own_file(fs, path);
    if (!own) throw Error(std::string(path) + ": no such file");
    if (origin) *origin = own->origin();
    return parse_xml(fs.read(*own), own->origin() + ":" + own->path);
}

AssetIndex AssetIndex::load(const GameFs& fs) {
    AssetIndex ix;
    auto exists = [&fs](std::string_view p) { return index_file_exists(fs, p); };
    auto any_match = [&fs](std::string_view pattern) {
        // every matching path starts with the pattern's literal prefix: scan only that range of the sorted map
        std::string prefix(pattern.substr(0, pattern.find('*')));
        for (auto it = fs.files().lower_bound(prefix); it != fs.files().end() && it->first.starts_with(prefix); ++it)
            if (it->second.base && index_glob(pattern, it->first)) return true;
        return false;
    };
    for (auto kind : {IndexKind::Macros, IndexKind::Components}) {
        auto path = index_path(kind);
        auto vf = fs.find(path);
        if (!vf || !vf->base) throw Error(path + ": not in the game files");
        // the same steps as GameFs::merge_xml (NonDiffMode::Append, what the DLCs' whole index files need), with
        // each <entry> stamped by the step that added it or changed its name/value
        auto doc = parse_xml(fs.read(*vf->base), vf->base->origin() + ":" + path);
        struct Stamp {
            std::string sig, owner;
        };
        std::unordered_map<const void*, Stamp> stamps;
        auto stamp = [&](const std::string& owner) {
            for (auto e : doc->document_element().children("entry")) {
                std::string sig = std::string(e.attribute("name").value()) + '\n' + e.attribute("value").value();
                auto& s = stamps[e.internal_object()];
                if (s.sig != sig) s = {std::move(sig), owner};
            }
        };
        stamp(vf->base->owner);
        for (auto& p : vf->patches) {
            auto pd = parse_xml(fs.read(p), p.origin() + ":" + path);
            auto root = doc->document_element();
            if (is_diff_document(*pd)) {
                ix.merge_errors += apply_diff(*doc, pd->document_element()).errors();
            } else if (std::string_view(pd->document_element().name()) == root.name()) {
                for (auto c : pd->document_element().children()) root.append_copy(c);
            } else {
                continue;
            }
            stamp(p.owner);
        }
        auto& t = ix.table(kind);
        for (auto e : doc->document_element().children("entry"))
            t.add(e.attribute("name").value(), e.attribute("value").value(), stamps[e.internal_object()].owner);
        t.set_file_check(exists, any_match);
    }
    return ix;
}

MacroInfo read_macro(const pugi::xml_node& macro) {
    MacroInfo m;
    m.name = macro.attribute("name").value();
    m.cls = macro.attribute("class").value();
    m.component = macro.child("component").attribute("ref").value();
    auto id = macro.child("properties").child("identification");
    m.ident_name = id.attribute("name").value();
    m.ident_basename = id.attribute("basename").value();
    m.ident_description = id.attribute("description").value();
    for (auto c : macro.child("connections").children("connection")) {
        MacroConnection mc;
        mc.ref = c.attribute("ref").value();
        auto mm = c.child("macro");
        mc.macro = mm.attribute("ref").value();
        mc.connection = mm.attribute("connection").value();
        m.connections.push_back(std::move(mc));
    }
    return m;
}

std::optional<MacroInfo> read_macro(const pugi::xml_document& doc, std::string_view name) {
    auto root = doc.document_element();
    if (std::string_view(root.name()) == "macro")
        return iequals(root.attribute("name").value(), name) ? std::optional(read_macro(root)) : std::nullopt;
    for (auto m : root.children("macro"))
        if (iequals(m.attribute("name").value(), name)) return read_macro(m);
    return std::nullopt;
}

pugi::xml_node find_component(const pugi::xml_document& doc, std::string_view name) {
    auto root = doc.document_element();
    if (std::string_view(root.name()) == "component") return iequals(root.attribute("name").value(), name) ? root : pugi::xml_node();
    for (auto c : root.children("component"))
        if (iequals(c.attribute("name").value(), name)) return c;
    return {};
}

std::optional<ResolvedMacro> find_macro(const GameFs& fs, const AssetIndex& index, std::string_view name,
                                        std::string* error) {
    auto fail = [&](std::string why) -> std::optional<ResolvedMacro> {
        if (error) *error = std::move(why);
        return std::nullopt;
    };
    auto m = index.macros.resolve(name);
    if (!m) return fail(std::string(name) + ": not in index/macros.xml");
    if (!m->exists) return fail(std::string(name) + ": its file " + m->path + " does not exist");
    ResolvedMacro r;
    r.match = *m;
    try {
        auto doc = read_index_file(fs, m->path, &r.origin);
        auto info = read_macro(*doc, name);
        if (!info) {
            // research: live map macros (Boron cluster 606 highways ...) that no entry routes to their file are found
            // by the game anyway, so a loaded file seems to make all its macros known. Search the files the
            // patterns name (library and map files holding many macros), in index order.
            std::vector<std::string> tried{m->path};
            for (auto& e : index.macros.entries()) {
                if (!e.wildcard || !e.exists || e.path.find('*') != std::string::npos) continue;
                if (std::find(tried.begin(), tried.end(), e.path) != tried.end()) continue;
                tried.push_back(e.path);
                std::string origin;
                auto other = read_index_file(fs, e.path, &origin);
                if (auto i = read_macro(*other, name)) {
                    info = std::move(i);
                    r.match.path = e.path;
                    r.origin = std::move(origin);
                    r.colocated = true;
                    break;
                }
            }
        }
        if (!info) return fail(m->path + " has no <macro name=\"" + std::string(name) + "\"> (nor any file a pattern names)");
        r.info = std::move(*info);
    } catch (const Error& e) {
        return fail(e.what());
    }
    if (!r.info.component.empty()) r.component = index.components.resolve(r.info.component);
    return r;
}

std::string macro_display_name(const MacroInfo& m, const TextDb& db, const ResolveOptions& opt) {
    const std::string& raw = !m.ident_name.empty() ? m.ident_name : m.ident_basename;
    return raw.empty() ? std::string() : resolve_text(db, raw, 0, opt);
}

}  // namespace x4
