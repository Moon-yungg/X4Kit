#include "x4/entity.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <optional>
#include <fstream>
#include <sstream>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <set>

#include "entities/entities.h"
#include "project_text.h"
#include "x4/film.h"
#include "x4/icons.h"
#include "x4/map_edit.h"
#include "x4/ui.h"
#include "x4/error.h"
#include "x4/xml_diff.h"
#include "x4/xml_patch.h"

namespace x4 {

const std::vector<EntityKind>& entity_kinds() {
    static const std::vector<EntityKind> kinds = [] {
        std::vector<EntityKind> all;
        for (auto* add : {add_economy_kinds, add_ship_kinds, add_station_kinds, add_job_kinds, add_faction_kinds, add_universe_kinds, add_gamestart_kinds, add_masterdata_kinds, add_lookup_kinds, add_interface_kinds}) add(all);
        return all;
    }();
    return kinds;
}

DiffOptions project_diff_options(std::string_view path) {
    DiffOptions o;
    // scripts are long lists of elements without a key: a changed value must not replace the block around it
    o.pair_in_place = path.starts_with("md/") || path.find("/md/") != std::string_view::npos;
    // an NPC with another look: whole, so that it also fits after another mod that exchanged its parts
    if (path == "libraries/character_macros.xml") o.replace_over = {{"/macros/macro/properties/models", 2}};
    return o;
}

std::optional<std::pair<std::size_t, std::size_t>> patch_op_span(std::string_view text, pugi::xml_node e, bool whole_line) {
    const std::string_view name = e.name();
    if (e.offset_debug() < 1) return std::nullopt;
    std::size_t from = static_cast<std::size_t>(e.offset_debug()) - 1;
    if (from >= text.size() || text[from] != '<' || text.substr(from + 1, name.size()) != name) return std::nullopt;
    std::size_t limit = text.rfind("</diff>");
    for (auto n = e.next_sibling(); n; n = n.next_sibling())
        if (n.offset_debug() > 0) { limit = static_cast<std::size_t>(n.offset_debug()) - 1; break; }
    if (limit == std::string_view::npos || limit <= from) return std::nullopt;
    const std::string close = "</" + std::string(name) + ">";
    std::size_t to;
    if (auto c = text.substr(0, limit).rfind(close); c != std::string_view::npos && c > from) to = c + close.size();
    else if (auto s = text.find("/>", from); s != std::string_view::npos && s < limit) to = s + 2;
    else return std::nullopt;
    if (whole_line) {  // a line that held only this operation goes with it
        std::size_t f = from, g = to;
        while (f > 0 && (text[f - 1] == ' ' || text[f - 1] == '\t')) --f;
        while (g < text.size() && (text[g] == ' ' || text[g] == '\t' || text[g] == '\r')) ++g;
        if ((f == 0 || text[f - 1] == '\n') && g < text.size() && text[g] == '\n') return std::pair{f, g + 1};
    }
    return std::pair{from, to};
}

ProjectPatch project_patch(const GameFs& base, const std::filesystem::path& project, const std::string& path,
                           const pugi::xml_document& edited) {
    const auto options = project_diff_options(path);
    auto merged = base.merge_xml(path).doc;
    auto full = make_diff(*merged, edited, options);
    if (!full.ops) return {};
    auto whole = [&] { return ProjectPatch{to_string(*full.diff), full.ops, full.ops, true}; };
    const auto dest = project / utf8_path(path);
    std::error_code ec;
    if (!std::filesystem::is_regular_file(dest, ec)) {
        auto all = to_string(*full.diff);
        return {all, full.ops, full.ops, false, all, {}};
    }

    std::ifstream in(dest, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(in)), {});
    XmlDoc mine;
    try {
        mine = parse_xml(text, path);
    } catch (const Error&) {
        throw Error(path + ": the mod's patch here does not parse; X4Kit does not write over it");
    }
    if (!is_diff_document(*mine)) throw Error(path + ": the mod has a whole file here, not a patch; X4Kit leaves it as it is");
    // the game file as the mod's patch makes it, alone on top of the game: what this edit changes from
    auto now = clone(*merged);
    // operations that miss here (a DLC this game lacks) are the author's too: they stay, and the check below allows
    // exactly as many misses as before
    const auto misses = apply_diff(*now, mine->document_element()).errors();
    // never the whole difference over an author's patch: that would copy everything it changes into new operations
    auto keep_out = [&] { return Error(path + ": X4Kit could not add this change to the mod's patch without changing what it does; nothing was written"); };
    // a patch X4Kit wrote itself (it would write the very same text) is simply written anew: nothing of an author's
    // to keep, and taking something back then shortens it instead of adding the opposite
    if (to_string(*make_diff(*merged, *now, options).diff) == text) {
        auto all = to_string(*full.diff);
        return {all, full.ops, full.ops, false, all, {}};
    }
    auto delta = make_diff(*now, edited, options);
    std::size_t count = 0;
    for (auto op : mine->document_element().children()) count += op.type() == pugi::node_element;
    if (!delta.ops) return {text, count, 0, false, {}, {}};

    // Every change goes into the author's text as a cut at one operation's bytes: the rest of the file (indents, blank
    // lines, comments) stays as written. An operation's bytes: from its '<' to the end of its element.
    struct Cut {
        std::size_t from, to;
        std::string with;
    };
    std::vector<Cut> cuts;
    std::vector<std::string> taken;
    std::string fresh;
    auto span = [&](pugi::xml_node e, bool whole_line) -> std::pair<std::size_t, std::size_t> {
        if (auto s = patch_op_span(text, e, whole_line)) return *s;
        throw keep_out();
    };

    // Taking something back: an operation of the patch on the very place this edit changes (an import that goes again,
    // a value set back) goes when the edit is nearer without it; only those, so that a long patch stays cheap to check
    {
        std::vector<std::string> places;  // "…[@id='x']" of each changed element
        for (auto op : delta.diff->document_element().children()) {
            std::string_view sel = op.attribute("sel").value();
            if (auto end = sel.find("]/"); end != std::string_view::npos) places.emplace_back(sel.substr(0, end + 1));
            else places.emplace_back(sel);
        }
        auto touches = [&](std::string_view sel) {
            return std::any_of(places.begin(), places.end(), [&](const std::string& p) { return sel.starts_with(p) || p.starts_with(sel); });
        };
        std::vector<pugi::xml_node> ops;
        for (auto op : mine->document_element().children())
            if (op.type() == pugi::node_element && touches(op.attribute("sel").value())) ops.push_back(op);
        std::size_t best = delta.ops;
        for (auto it = ops.rbegin(); it != ops.rend() && ops.size() <= 64; ++it) {
            pugi::xml_document trial;
            trial.reset(*mine);
            // the same operation in the copy: by its place among the root's children
            std::size_t index = 0;
            for (auto n = mine->document_element().first_child(); n != *it; n = n.next_sibling()) ++index;
            auto victim = trial.document_element().first_child();
            for (std::size_t i = 0; i < index; ++i) victim = victim.next_sibling();
            trial.document_element().remove_child(victim);
            auto doc = clone(*merged);
            if (apply_diff(*doc, trial.document_element()).errors() > misses) continue;
            auto rest = make_diff(*doc, edited, options);
            if (rest.ops >= best) continue;
            best = rest.ops;
            auto [f, g] = span(*it, true);
            cuts.push_back({f, g, {}});
            if (auto s = patch_op_span(text, *it, false)) taken.emplace_back(text.substr(s->first, s->second - s->first));
            mine->document_element().remove_child(*it);
            now = std::move(doc);
            delta = std::move(rest);
            --count;
        }
    }

    // a value the mod replaces already takes the new one in place; everything else goes at the end
    std::string added;
    for (auto op : delta.diff->document_element().children()) {
        if (op.type() != pugi::node_element) continue;
        pugi::xml_node earlier;
        if (std::string_view(op.name()) == "replace")
            for (auto e : mine->document_element().children("replace"))
                if (std::string_view(e.attribute("sel").value()) == op.attribute("sel").value() && !e.attribute("if")) earlier = e;
        std::ostringstream one;
        if (earlier) {
            op.print(one, "", pugi::format_raw | pugi::format_no_declaration, pugi::encoding_utf8);
            auto [f, g] = span(earlier, false);
            cuts.push_back({f, g, one.str()});
            taken.emplace_back(text.substr(f, g - f));
            fresh += one.str() + "\n";
        } else {
            op.print(one, "  ", pugi::format_indent | pugi::format_no_declaration, pugi::encoding_utf8, 1);
            added += one.str();
            std::ostringstream flat;
            op.print(flat, "  ", pugi::format_indent | pugi::format_no_declaration, pugi::encoding_utf8);
            fresh += flat.str();
        }
    }
    auto close = text.rfind("</diff>");
    if (close == std::string::npos) throw keep_out();
    if (!added.empty()) cuts.push_back({close, close, added});
    std::sort(cuts.begin(), cuts.end(), [](const Cut& x, const Cut& y) { return x.from > y.from; });
    std::string out = text;
    std::size_t floor = std::string::npos;
    for (auto& c : cuts) {
        if (c.to > floor) throw keep_out();  // (two cuts over the same bytes)
        out.replace(c.from, c.to - c.from, c.with);
        floor = c.from;
    }
    // the result must be exactly the edit, with no more misses than before; otherwise nothing is written
    auto check = clone(*merged);
    try {
        auto again = parse_xml(out, path);
        if (apply_diff(*check, again->document_element()).errors() > misses || !xml_equal(*check, edited)) throw keep_out();
    } catch (const Error&) {
        throw keep_out();
    }
    return {out, count + delta.ops, delta.ops, false, fresh, taken};
}

std::vector<WrittenPatch> write_project_files(const GameFs& base, const std::filesystem::path& project, const EditedFiles& files) {
    // the project's own files are named by its id in the game's file tree and stand at the rest of the path in its folder
    const std::string own = "extensions/" + normalize_path(parse_extension(project).dir) + "/";
    // every patch is made before the first is written: a failure leaves the project as it was
    std::vector<std::pair<std::string, ProjectPatch>> patches;
    for (auto& [path, doc] : files)
        if (!path.starts_with(own)) patches.emplace_back(path, project_patch(base, project, path, *doc));
    std::vector<WrittenPatch> out;
    for (auto& [path, doc] : files) {
        if (!path.starts_with(own)) continue;
        auto dest = project / utf8_path(path.substr(own.size()));
        if (doc) save_xml(*doc, dest);
        else std::filesystem::remove(dest);
        out.push_back({path, doc ? std::size_t(1) : 0});
    }
    for (auto& [path, p] : patches) {
        auto dest = project / utf8_path(path);
        if (p.text.empty()) {
            std::filesystem::remove(dest);
        } else if (p.added || p.whole || p.ops != 0) {
            std::filesystem::create_directories(dest.parent_path());
            std::ofstream(dest, std::ios::binary) << p.text;
        }
        out.push_back({path, p.ops});
    }
    return out;
}

const EntityKind* find_entity_kind(std::string_view id) {
    for (auto& k : entity_kinds())
        if (k.id == id) return &k;
    return nullptr;
}

const Field* find_field(const EntityKind& kind, std::string_view key) {
    for (auto& s : kind.sections)
        for (auto& f : s.fields)
            if (f.key == key) return &f;
    return nullptr;
}

bool reverts_with(const Field& f, std::string_view key) { return f.key == key || f.goes_with == key; }

bool operator==(const EntityValue& a, const EntityValue& b) {
    return a.present == b.present && a.text == b.text && a.rows == b.rows;
}

// --- simple paths -----------------------------------------------------------------------------------------------------

namespace {

struct Step {
    std::string name;             // element name, or the attribute's
    std::string attr, value;      // [@attr='value']
    bool holds = false;           // [macro='bridge_']: has a <macro> child whose ref starts with the value
    bool attribute = false;       // "@name"
    bool text = false;            // "text()"
    int piece = -1;               // "@name#2": one part of the value, see id_pieces
};

// a resource area's id, "sphere_small_ore_medium_average": size, ware, yield, speed; the size has a "_" itself
using Pieces = std::array<std::string, 4>;
Pieces id_pieces(std::string_view id) {
    Pieces out;
    for (std::size_t i = 3; i > 0; --i) {
        const auto at = id.rfind('_');
        if (at == std::string_view::npos) break;
        out[i] = id.substr(at + 1);
        id = id.substr(0, at);
    }
    out[0] = id;
    return out;
}

// the paths of the descriptions only: a/b[@k='v']/@c; a bad one is a programming error in a description
std::vector<Step> parse_steps(std::string_view path) {
    std::vector<Step> steps;
    std::size_t i = 0;
    while (i < path.size()) {
        std::size_t end = i;
        bool quoted = false;
        while (end < path.size() && (quoted || path[end] != '/')) {
            if (path[end] == '\'') quoted = !quoted;
            ++end;
        }
        std::string_view part = path.substr(i, end - i);
        i = end + 1;
        Step s;
        if (part == "text()") s.text = true;
        else if (part.starts_with("@")) {
            s.attribute = true;
            s.name = part.substr(1);
            if (auto at = s.name.find('#'); at != std::string::npos) {
                if (at + 2 != s.name.size() || s.name[at + 1] < '0' || s.name[at + 1] > '3') throw Error("bad path " + std::string(path));
                s.piece = s.name[at + 1] - '0';
                s.name.resize(at);
            }
        } else if (auto open = part.find('['); open != std::string_view::npos) {
            s.name = part.substr(0, open);
            auto eq = part.find("='", open);
            auto close = part.rfind("']");
            s.holds = part.substr(open, 2) != "[@" && eq != std::string_view::npos && eq > open + 1;
            if ((part.substr(open, 2) != "[@" && !s.holds) || eq == std::string_view::npos || close == std::string_view::npos || close < eq + 2)
                throw Error("bad path " + std::string(path));
            s.attr = s.holds ? part.substr(open + 1, eq - open - 1) : part.substr(open + 2, eq - open - 2);
            s.value = part.substr(eq + 2, close - eq - 2);
        } else {
            s.name = part;
        }
        if (s.name.empty() && !s.text) throw Error("bad path " + std::string(path));
        steps.push_back(std::move(s));
    }
    return steps;
}

pugi::xml_node child(const pugi::xml_node& n, const Step& s) {
    if (s.attr.empty()) return n.child(s.name.c_str());
    if (s.holds) {
        for (auto c : n.children(s.name.c_str()))
            if (std::string_view(c.child(s.attr.c_str()).attribute("ref").value()).starts_with(s.value)) return c;
        return {};
    }
    return n.find_child_by_attribute(s.name.c_str(), s.attr.c_str(), s.value.c_str());
}

pugi::xml_node make_child(pugi::xml_node n, const Step& s) {
    if (auto c = child(n, s)) return c;
    if (s.holds) throw Error("there is no " + s.name + " with a " + s.attr + " " + s.value + "...");
    // (the game writes a connection's offset before its macro)
    auto c = s.name == "offset" ? n.prepend_child("offset") : n.append_child(s.name.c_str());
    if (!s.attr.empty()) c.append_attribute(s.attr.c_str()).set_value(s.value.c_str());
    return c;
}

std::vector<pugi::xml_node> repeated(const pugi::xml_node& element, std::string_view path) {
    auto steps = parse_steps(path);
    pugi::xml_node n = element;
    for (std::size_t i = 0; i + 1 < steps.size() && n; ++i) n = child(n, steps[i]);
    std::vector<pugi::xml_node> out;
    if (n && !steps.empty())
        for (auto c : n.children(steps.back().name.c_str())) out.push_back(c);
    return out;
}

// the element a repeated path's rows live in, created when missing
pugi::xml_node rows_parent(pugi::xml_node element, const std::vector<Step>& steps) {
    for (std::size_t i = 0; i + 1 < steps.size(); ++i) element = make_child(element, steps[i]);
    return element;
}

}  // namespace

std::optional<std::string> get_path(const pugi::xml_node& element, std::string_view path) {
    pugi::xml_node n = element;
    for (auto& s : parse_steps(path)) {
        if (!n) return std::nullopt;
        if (s.attribute) {
            auto a = n.attribute(s.name.c_str());
            if (a && s.piece >= 0) return id_pieces(a.value())[static_cast<std::size_t>(s.piece)];
            return a ? std::optional<std::string>(a.value()) : std::nullopt;
        }
        if (s.text) return direct_text(n);
        n = child(n, s);
    }
    return n ? std::optional<std::string>(direct_text(n)) : std::nullopt;
}

void set_path(pugi::xml_node element, std::string_view path, std::string_view value) {
    auto steps = parse_steps(path);
    const std::string v(value);
    pugi::xml_node n = element;
    for (std::size_t i = 0; i < steps.size(); ++i) {
        auto& s = steps[i];
        if (s.attribute) {
            if (s.piece >= 0) {
                if (v.empty()) return;  // (an id has all its parts)
                auto a = n.attribute(s.name.c_str());
                auto pieces = a ? id_pieces(a.value()) : Pieces{"sphere_small", "ore", "low", "average"};
                pieces[static_cast<std::size_t>(s.piece)] = v;
                if (!a) a = n.append_attribute(s.name.c_str());
                a.set_value((pieces[0] + "_" + pieces[1] + "_" + pieces[2] + "_" + pieces[3]).c_str());
                return;
            }
            if (v.empty()) n.remove_attribute(s.name.c_str());
            else if (auto a = n.attribute(s.name.c_str())) a.set_value(v.c_str());
            else n.append_attribute(s.name.c_str()).set_value(v.c_str());
            return;
        }
        if (s.text) {
            n.text().set(v.c_str());
            return;
        }
        auto next = child(n, s);
        if (!next) {
            if (v.empty()) return;  // clearing what is not there creates nothing
            next = make_child(n, s);
        }
        n = next;
    }
    n.text().set(v.c_str());
}

namespace {

const pugi::xml_node macro_element(const pugi::xml_document& doc, std::string_view name) {
    // the <macro> of that name; names compare without case (docs/formats/index.md)
    auto same = [](std::string_view a, std::string_view b) {
        return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
                   auto l = [](char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; };
                   return l(x) == l(y);
               });
    };
    auto root = doc.document_element();
    if (std::string_view(root.name()) == "macro") return same(root.attribute("name").value(), name) ? root : pugi::xml_node();
    for (auto m : root.children("macro"))
        if (same(m.attribute("name").value(), name)) return m;
    return {};
}

}  // namespace

namespace {

// whether a value is made of text references, in contrast to a text someone typed
bool is_reference(std::string_view s) {
    auto open = s.find('{');
    if (open == std::string_view::npos) return false;
    auto close = s.find('}', open), comma = s.find(',', open);
    return close != std::string_view::npos && comma < close && s.find_first_not_of("0123456789, ", open + 1) == close;
}

}  // namespace

static std::string lower_ascii(std::string_view s) {
    std::string out(s);
    for (auto& c : out)
        if (c >= 'A' && c <= 'Z') c += 32;
    return out;
}

// --- the store ----------------------------------------------------------------------------------------------------------

EntityStore::EntityStore(std::shared_ptr<const GameFs> game, std::shared_ptr<const GameFs> base,
                         std::shared_ptr<const AssetIndex> index, std::string project_id,
                         std::function<std::shared_ptr<const TextDb>(int)> texts)
    : game_(std::move(game)), base_(std::move(base)), index_(std::move(index)), project_(std::move(project_id)),
      texts_(std::move(texts)) {
    auto others = [&](const GameFs& fs) {
        std::vector<std::string> ids;
        for (auto& e : fs.load_order())
            if (e.id != project_) ids.push_back(e.id);
        return ids;
    };
    same_others_ = !project_.empty() && others(*game_) == others(*base_);
}

// a file the project neither brings nor patches: 1500 macro files need not be read a second time to compare with
bool EntityStore::same_without_project(const std::string& path) const {
    if (game_ == base_) return true;
    auto vf = game_->find(path);
    if (!same_others_ || !vf || (vf->base && vf->base->owner == project_)) return false;
    return std::none_of(vf->patches.begin(), vf->patches.end(), [&](auto& p) { return p.owner == project_; });
}

std::shared_ptr<const pugi::xml_document> EntityStore::document(const std::string& path, bool with_project) const {
    auto key = std::pair(normalize_path(path), with_project);
    {
        std::lock_guard lock(mutex_);
        if (auto it = documents_.find(key); it != documents_.end()) return it->second;
    }
    if (!with_project && same_without_project(key.first)) return document(path);
    auto& fs = with_project ? *game_ : *base_;
    std::shared_ptr<const pugi::xml_document> doc = key.first == kFilmLibrary ? film_library(fs) : fs.merge_xml(key.first).doc;
    std::lock_guard lock(mutex_);
    return documents_.emplace(key, doc).first->second;
}

// the rows are plain children of one element ("/wares/ware"), or of several and of any name ("/equipmentmods/*/*")
static std::vector<pugi::xml_node> rows_of_kind(const pugi::xml_document& doc, const EntityKind& kind) {
    std::vector<pugi::xml_node> out;
    if (kind.rows.ends_with("*")) {
        for (auto& n : doc.select_nodes(kind.rows.c_str())) out.push_back(n.node());
        return out;
    }
    const auto slash = kind.rows.rfind('/');
    for (auto r : doc.select_node(kind.rows.substr(0, slash).c_str()).node().children(kind.rows.substr(slash + 1).c_str())) out.push_back(r);
    return out;
}

pugi::xml_node EntityStore::find_row(const pugi::xml_document& doc, const EntityKind& kind, std::string_view id) const {
    if (kind.rows.ends_with("*")) {
        for (auto r : rows_of_kind(doc, kind))
            if (id == r.attribute(kind.id_attribute.c_str()).value()) return r;
        return {};
    }
    auto slash = kind.rows.rfind('/');
    auto parent = doc.select_node(kind.rows.substr(0, slash).c_str()).node();
    auto row = parent.find_child_by_attribute(kind.rows.substr(slash + 1).c_str(), kind.id_attribute.c_str(), std::string(id).c_str());
    if (row || !kind.alias) return row;
    // names compare without case where the game does (zones and sectors in god.xml, jobs.xml)
    const std::string want = lower_ascii(kind.alias(id));
    for (auto r : parent.children(kind.rows.substr(slash + 1).c_str()))
        if (lower_ascii(r.attribute(kind.id_attribute.c_str()).value()) == want) return r;
    return {};
}

bool EntityStore::exists(const std::string& path) const { return game_->find(normalize_path(path)) != nullptr; }

std::string EntityStore::project_dir() const {
    for (auto& e : game_->extensions())
        if (!project_.empty() && e.id == project_) return e.dir;
    return project_;
}

std::filesystem::path EntityStore::project_folder() const {
    for (auto& e : game_->extensions())
        if (!project_.empty() && e.id == project_) return e.folder;
    return {};
}

std::vector<std::string> EntityStore::patch_lines(const EntityKind& kind, std::string_view id, const std::string& path) const {
    const auto folder = project_folder();
    if (folder.empty() || own_file(path)) return {};
    std::ifstream in(folder / utf8_path(path), std::ios::binary);
    if (!in) return {};
    std::string text((std::istreambuf_iterator<char>(in)), {});
    XmlDoc mine;
    try {
        mine = parse_xml(text, path);
    } catch (const Error&) {
        return {};
    }
    if (!is_diff_document(*mine)) return {};
    // the row before and after the mod: a remove finds it only in the first, a change of an added one only in the second
    std::vector<std::pair<std::shared_ptr<const pugi::xml_document>, pugi::xml_node>> rows;
    for (bool with : {false, true}) {
        auto doc = document(path, with);
        if (auto row = doc ? find_row(*doc, kind, id) : pugi::xml_node()) rows.emplace_back(doc, row);
    }
    auto within = [](pugi::xml_node n, pugi::xml_node row) {
        for (; n; n = n.parent())
            if (n == row) return true;
        return false;
    };
    const std::string row_name = kind.rows.substr(kind.rows.rfind('/') + 1);
    std::vector<std::string> out;
    for (auto op : mine->document_element().children()) {
        if (op.type() != pugi::node_element) continue;
        bool hit = false;
        // an add of the row itself
        for (auto c : op.children())
            hit = hit || ((row_name == "*" || row_name == c.name()) && std::string_view(c.attribute(kind.id_attribute.c_str()).value()) == id);
        for (auto& [doc, row] : rows) {
            if (hit) break;
            try {
                for (auto& x : doc->select_nodes(op.attribute("sel").value()))
                    if (within(x.attribute() ? x.parent() : x.node(), row)) { hit = true; break; }
            } catch (...) {  // (a selector pugixml cannot read is no line of this entity)
            }
        }
        if (!hit) continue;
        if (auto s = patch_op_span(text, op, false)) out.emplace_back(text.substr(s->first, s->second - s->first));
    }
    return out;
}

bool EntityStore::own_file(std::string_view path) const {
    return !project_.empty() && path.starts_with("extensions/" + normalize_path(project_dir()) + "/");
}

// the row a reference names, in the game view: by its id, or by what `ref_by` reads (without case, as macros compare)
pugi::xml_node EntityStore::referenced(const Field& f, const EntityKind& kind, const std::string& value) const {
    if (kind.file != kFilmLibrary && !game_->find(kind.file)) return {};  // (an older game may lack the library: the id is shown)
    auto doc = document(kind.file);
    if (f.quoted && value.size() > 2 && value.front() == '\'' && value.back() == '\'') return find_row(*doc, kind, value.substr(1, value.size() - 2));
    if (f.ref_by.empty()) return find_row(*doc, kind, value);
    const std::pair key(kind.id, f.ref_by);
    std::shared_ptr<const RowsByValue> rows;
    {
        std::lock_guard lock(mutex_);
        if (auto it = by_value_.find(key); it != by_value_.end()) rows = it->second;
    }
    if (!rows) {
        auto made = std::make_shared<RowsByValue>();
        for (auto r : rows_of_kind(*doc, kind))
            if (auto v = get_path(r, f.ref_by); v && !v->empty()) made->emplace(lower_ascii(*v), r);
        std::lock_guard lock(mutex_);
        rows = by_value_.emplace(key, std::move(made)).first->second;
    }
    auto it = rows->find(lower_ascii(value));
    return it == rows->end() ? pugi::xml_node() : it->second;
}

const char* EntityStore::group_of_macro(const EntityKind& kind, const pugi::xml_node& row) const {
    try {
        const auto path = macro_path(kind, row, nullptr);
        if (path.empty() || !game_->find(normalize_path(path))) return nullptr;
        auto doc = document(path);
        const std::string_view cls = doc->select_node("/macros/macro").node().attribute("class").value();
        if (cls == "ship_xs") return "Very small (XS)";
        if (cls == "ship_s") return "Small (S)";
        if (cls == "ship_m") return "Medium (M)";
        if (cls == "ship_l") return "Large (L)";
        if (cls == "ship_xl") return "Very large (XL)";
        // station modules: the macro class says what it is ("buildmodule" for the Star Wars mod's wharfs)
        if (cls == "production" || cls == "processingmodule") return "Production";
        if (cls == "storage") return "Storage";
        if (cls == "habitation" || cls == "welfaremodule") return "Habitats";
        if (cls == "connectionmodule") return "Connections";
        if (cls == "dockarea" || cls == "pier") return "Docks and piers";
        if (cls == "defencemodule") return "Defence";
        if (cls == "buildmodule") return "Shipyards and wharfs";
        if (cls.starts_with("ship_") || cls == "radar") return nullptr;
        // equipment: the size is a word of its component's own connection, tags="component weapon small standard"
        const std::string ref = doc->select_node("/macros/macro/component").node().attribute("ref").value();
        if (ref.empty()) return nullptr;
        auto c = index_->components.resolve(ref);
        if (!c || !c->exists) return nullptr;
        auto comp = document(c->path);
        auto size_word = [](const std::set<std::string>& tags) -> const char* {
            if (tags.contains("extrasmall")) return "Very small (XS)";
            if (tags.contains("small")) return "Small (S)";
            if (tags.contains("medium")) return "Medium (M)";
            if (tags.contains("large")) return "Large (L)";
            if (tags.contains("extralarge")) return "Very large (XL)";
            return nullptr;
        };
        // the component's own connection says it; a mod's may leave "component" out ("engine yv medium"), so after
        // that any connection that is not one of its parts
        const char* other = nullptr;
        for (auto con : comp->select_nodes("/components/component/connections/connection")) {
            std::istringstream words(con.node().attribute("tags").value());
            std::set<std::string> tags{std::istream_iterator<std::string>(words), {}};
            if (tags.contains("component")) return size_word(tags);
            if (!other && !tags.contains("part")) other = size_word(tags);
        }
        return other;
    } catch (const Error&) {  // (a macro that does not read leaves the ship under "Other")
    }
    return nullptr;
}

std::string EntityStore::macro_path(const EntityKind& kind, const pugi::xml_node& row, std::string* macro) const {
    if (kind.macro_ref.empty()) return {};
    auto name = get_path(row, kind.macro_ref).value_or("");
    if (macro) *macro = name;
    if (name.empty()) return {};
    auto m = index_->macros.resolve(name);
    return m && m->exists ? m->path : std::string();
}

std::string EntityStore::icon_of(const EntityKind& kind, const pugi::xml_node& row) const {
    try {
        if (kind.icon_of) return kind.icon_of(row);
        std::string macro;
        if (!kind.icon_prefix.empty()) {
            if (kind.name_macro) macro = kind.name_macro(row, [&](const std::string& p) { return document(p); });
            else macro = get_path(row, kind.macro_ref).value_or("");
            return macro.empty() ? std::string() : kind.icon_prefix + macro;
        }
        if (kind.icon.empty()) return {};
        if (kind.icon_part == 0) return get_path(row, kind.icon).value_or("");
        // the macro names it (ships): small files, read once per game view
        auto path = macro_path(kind, row, &macro);
        return path.empty() ? std::string() : get_path(macro_element(*document(path), macro), kind.icon).value_or("");
    } catch (const Error&) {
        return {};  // a macro file that cannot be read costs its icon, not the list
    }
}

std::shared_ptr<const std::vector<OrderInfo>> EntityStore::orders() const {
    {
        std::lock_guard lock(mutex_);
        if (orders_) return orders_;
    }
    auto made = std::make_shared<const std::vector<OrderInfo>>(read_orders(*game_));
    std::lock_guard lock(mutex_);
    if (!orders_) orders_ = std::move(made);
    return orders_;
}

std::string EntityStore::readable(std::string_view raw, int lang, bool forms) const {
    // "{20005,6054}(Goldminer's Dream) {20402,1}(I)": references with comments or several in one are resolved as well
    if (!is_reference(raw)) return std::string(raw);
    auto db = texts_(lang);
    auto english = texts_(kEnglish);
    ResolveOptions opt;
    opt.gender_forms = !forms;
    opt.fallback = english.get();
    return resolve_text(*db, raw, 0, opt);
}

std::string EntityStore::name_of(const EntityKind& kind, const pugi::xml_node& row, int lang) const {
    auto raw = get_path(row, kind.name).value_or("");
    auto name = raw.empty() ? std::string() : readable(raw, lang);
    if (name.empty() && kind.name_text)
        name = kind.name_text(row, [&](const char* other, std::string_view id) {
            auto k = find_entity_kind(other);
            auto r = k && game_->find(k->file) ? find_row(*document(k->file), *k, id) : pugi::xml_node();
            return r ? name_of(*k, r, lang) : std::string(id);
        });
    if (name.starts_with("{") && raw.empty()) name = readable(name, lang);  // (it may name a text)
    if (name.empty() && kind.name_macro)
        try {
            auto macro = kind.name_macro(row, [&](const std::string& p) { return document(p); });
            if (auto m = index_->macros.resolve(macro); m && m->exists)
                name = readable(get_path(macro_element(*document(m->path), macro), "properties/identification/@name").value_or(""), lang);
        } catch (const Error&) {
            // a file that cannot be read costs the readable name, not the list
        }
    if (name.empty() && kind.name_macro) {  // clusters and sectors have their names in the map's defaults
        auto macro = kind.name_macro(row, [&](const std::string& p) { return document(p); });
        if (auto k = find_entity_kind("cluster"); k && !macro.empty() && game_->find(k->file)) {
            auto d = find_row(*document(k->file), *k, macro);
            if (d) name = readable(get_path(d, k->name).value_or(""), lang);
        }
    }
    return name.empty() ? std::string(row.attribute(kind.id_attribute.c_str()).value()) : name;
}

EntityValue EntityStore::value_of(const Field& f, const pugi::xml_node& element, int lang) const {
    EntityValue v;
    if (!element) return v;
    if (f.type == FieldType::Rows) {
        for (auto row : repeated(element, f.path)) {
            std::map<std::string, EntityValue> cells;
            for (auto& c : f.columns) cells[c.key] = value_of(c, row, lang);
            v.rows.push_back(std::move(cells));
        }
        v.present = !v.rows.empty();
        return v;
    }
    auto raw = get_path(element, f.path);
    v.present = raw.has_value();
    v.text = raw.value_or("");
    if (f.type == FieldType::Name && !v.text.empty()) {
        v.display = readable(v.text, lang);
        if (auto whole = readable(v.text, lang, true); whole != v.display) v.source = whole;
    }
    else if (f.type == FieldType::Ref && !v.text.empty()) {
        if (auto kind = find_entity_kind(f.ref)) {
            if (auto row = referenced(f, *kind, v.text)) v.display = name_of(*kind, row, lang);
            else if (!f.ref_by.empty()) {
                try {  // a macro nobody sells (a space suit, a story's weapon) has its name in its own file
                    if (auto m = index_->macros.resolve(v.text); m && m->exists)
                        v.display = readable(get_path(macro_element(*document(m->path), v.text), "properties/identification/@name").value_or(""), lang);
                } catch (const Error&) {
                    // the macro's name is shown instead
                }
            }
        }
    }
    return v;
}

namespace {

// element trees compared as the game reads them; both missing counts as equal
bool same_element(const pugi::xml_node& a, const pugi::xml_node& b) {
    if (!a || !b) return !a && !b;
    return a == b || xml_equal(a, b);
}

}  // namespace

std::vector<EntitySummary> EntityStore::list(const EntityKind& kind, int lang) const {
    auto doc = document(kind.file);
    auto base = document(kind.file, false);
    const bool project = game_ != base_;
    // ids of the base game's own file: everything else came from an extension
    std::vector<EntitySummary> out;
    // a group that is an entity itself (a ware's group, a faction's race) shows that entity's name
    const EntityKind* group_kind = nullptr;
    const Field* group_field = nullptr;
    for (auto& s : kind.sections)
        for (auto& f : s.fields)
            if (!kind.group.empty() && f.path == kind.group && f.type == FieldType::Ref) group_kind = find_entity_kind(f.ref), group_field = &f;
    std::map<std::string, std::string> group_names;
    std::set<std::string> shown;
    std::map<std::string_view, pugi::xml_node> base_rows;
    if (project)
        for (auto r : rows_of_kind(*base, kind))
            base_rows.emplace(r.attribute(kind.id_attribute.c_str()).value(), r);
    for (auto row : rows_of_kind(*doc, kind)) {
        std::string id = row.attribute(kind.id_attribute.c_str()).value();
        if (id.empty() || (kind.accept && !kind.accept(row))) continue;
        EntitySummary s;
        s.id = id;
        s.name = name_of(kind, row, lang);
        if (!kind.group.empty()) s.group = get_path(row, kind.group).value_or("");
        if (kind.group_of) {
            s.group = s.group_name = kind.group_of(row);
            // a mod's ids need not follow the game's "ship_arg_s_..." pattern: then its macro (ships) or component (equipment) says the size
            if (std::string_view(s.group) == "Other" && !kind.macro_ref.empty())
                if (auto group = group_of_macro(kind, row)) s.group = s.group_name = group;
        } else if (group_kind && !s.group.empty()) {
            auto [it, fresh] = group_names.try_emplace(s.group);
            if (fresh) {
                auto group_row = referenced(*group_field, *group_kind, s.group);
                if (group_kind->lookup && group_kind->accept && !group_kind->accept(group_row)) it->second = "";  // (a heading without text)
                else it->second = group_row ? name_of(*group_kind, group_row, lang) : s.group;
            }
            s.group_name = it->second;
        }
        s.icon = icon_of(kind, row);
        if (!kind.macro_ref.empty()) s.macro = get_path(row, kind.macro_ref).value_or("");
        if (kind.lookup) {
            if (!shown.insert(id).second) continue;  // (gamestarts.xml names its first groups twice)
            for (auto& k : entity_kinds())
                if (!k.lookup && k.file == kind.file && k.rows == kind.rows && (!k.accept || k.accept(row))) {
                    s.kind = k.id;
                    break;
                }
        }
        if (project) {
            auto it = base_rows.find(id);
            s.added = it == base_rows.end();
            s.modified = !s.added && !same_element(row, it->second);
        }
        out.push_back(std::move(s));
    }
    return out;
}

std::optional<EntityData> EntityStore::read(const EntityKind& kind, std::string_view id, int lang) const {
    auto doc = document(kind.file);
    auto row = find_row(*doc, kind, id);
    if (!row) return std::nullopt;
    auto base_doc = document(kind.file, false);
    auto base_row = find_row(*base_doc, kind, id);

    EntityData d;
    d.kind = &kind;
    d.summary.id = std::string(id);
    d.summary.name = name_of(kind, row, lang);
    if (!kind.group.empty()) d.summary.group = get_path(row, kind.group).value_or("");
    d.summary.added = !base_row;
    d.macro_path = macro_path(kind, row, &d.macro);
    if (!kind.description.empty())
        if (auto raw = get_path(row, kind.description); raw && !raw->empty()) d.description = readable(*raw, lang);

    std::shared_ptr<const pugi::xml_document> macro_doc, base_macro_doc;
    pugi::xml_node macro, base_macro;
    if (!d.macro_path.empty()) {
        macro_doc = document(d.macro_path);
        macro = macro_element(*macro_doc, d.macro);
        // the project may point the entity at another macro: compare with that macro without the project
        if (base_->find(d.macro_path)) {
            base_macro_doc = document(d.macro_path, false);
            base_macro = macro_element(*base_macro_doc, d.macro);
        }
    }
    d.summary.icon = icon_of(kind, row);
    d.summary.modified = base_row && (!same_element(row, base_row) || !same_element(macro, base_macro));

    for (auto& s : kind.sections)
        for (auto& f : s.fields) {
            d.values[f.key] = value_of(f, f.part == 1 ? macro : row, lang);
            if (base_row) d.game_values[f.key] = value_of(f, f.part == 1 ? base_macro : base_row, lang);
        }
    return d;
}

EntityTable EntityStore::table(const EntityKind& kind, const std::vector<std::string>& fields, int lang) const {
    EntityTable t;
    for (auto& key : fields.empty() ? kind.compare : fields) {
        auto f = find_field(kind, key);
        if (!f) throw Error("unknown field " + key);
        if (f->type == FieldType::Rows) throw Error(key + " is a list: it does not fit into a table");
        t.fields.push_back(f);
    }
    auto rows_of = [&](const pugi::xml_document& d) {
        std::map<std::string_view, pugi::xml_node> rows;
        for (auto r : rows_of_kind(d, kind))
            rows.emplace(r.attribute(kind.id_attribute.c_str()).value(), r);
        return rows;
    };
    const auto doc = document(kind.file), base_doc = document(kind.file, false);
    const auto now = rows_of(*doc), before = rows_of(*base_doc);
    const bool macros = std::any_of(t.fields.begin(), t.fields.end(), [](auto f) { return f->part == 1; });
    // 1000 jobs name a handful of factions: each reference is looked up once
    std::map<std::pair<const Field*, std::string>, std::string> names;
    auto value = [&](const Field& f, const pugi::xml_node& element) {
        if (f.type != FieldType::Ref || !element) return value_of(f, element, lang);
        const auto raw = get_path(element, f.path);
        const std::pair key(&f, raw.value_or(""));
        auto it = names.find(key);
        if (it == names.end()) it = names.emplace(key, value_of(f, element, lang).display).first;
        return EntityValue{.present = raw.has_value(), .text = key.second, .display = it->second};
    };
    for (auto& s : list(kind, lang)) {
        EntityTable::Row out;
        out.summary = std::move(s);
        const auto row = now.at(out.summary.id);
        const auto base = before.find(out.summary.id);
        std::shared_ptr<const pugi::xml_document> macro_doc, base_macro_doc;
        pugi::xml_node macro, base_macro;
        if (macros) try {
            std::string name;
            if (auto path = macro_path(kind, row, &name); !path.empty()) {
                macro_doc = document(path);
                macro = macro_element(*macro_doc, name);
                if (base != before.end() && base_->find(path)) {
                    base_macro_doc = document(path, false);
                    base_macro = macro_element(*base_macro_doc, name);
                }
            }
        } catch (const Error&) {
            // a macro file that cannot be read leaves its cells empty, not the table
        }
        if (macro && base_macro && !out.summary.added) out.summary.modified |= !same_element(macro, base_macro);
        for (auto f : t.fields) {
            out.values.push_back(value(*f, f->part == 1 ? macro : row));
            if (base != before.end()) out.game.push_back(value(*f, f->part == 1 ? base_macro : base->second));
        }
        t.rows.push_back(std::move(out));
    }
    return t;
}

namespace {

std::optional<double> number(std::string_view s) {
    double v = 0;
    auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc{} || p != s.data() + s.size() || !std::isfinite(v)) return std::nullopt;
    return v;
}

void check_value(const Field& f, const EntityValue& v) {
    if (v.text.empty()) return;  // cleared: the attribute goes
    auto bad = [&](const std::string& why) { throw Error(f.key + ": '" + v.text.substr(0, 80) + "' " + why); };
    if (f.type == FieldType::Number || f.type == FieldType::Integer) {
        auto n = number(v.text);
        if (!n) bad("is not a number");
        if (f.type == FieldType::Integer && std::floor(*n) != *n) bad("is not a whole number");
        if (*n < f.min || *n > f.max) bad("is outside the allowed range");
    } else if (f.type == FieldType::Bool) {
        if (v.text != "0" && v.text != "1" && v.text != "true" && v.text != "false") bad("is not yes or no");
    }
}

}  // namespace

static std::vector<std::string> words(std::string_view list) {
    std::vector<std::string> out;
    constexpr std::string_view kBetween = "[], \t\r\n";  // both notations of a tag list
    for (auto i = list.find_first_not_of(kBetween); i != std::string_view::npos;) {
        auto end = std::min(list.find_first_of(kBetween, i), list.size());
        out.emplace_back(list.substr(i, end - i));
        i = list.find_first_not_of(kBetween, end);
    }
    return out;
}

// Rows whose first column is itself an editable list have no key to match by. Old and new rows are aligned in order
// instead: untouched rows stay with their elements, and what lies between two of them pairs by shared words, then by
// place. A row edited beyond recognition thus still keeps its element, a deleted one never lends it to a row elsewhere.
// Gives each new row's old index, -1 for a new element.
static std::vector<int> align_rows(const Field& f, const std::vector<pugi::xml_node>& old,
                                   const std::vector<std::map<std::string, EntityValue>>& rows) {
    using Cells = std::vector<std::string>;
    std::vector<Cells> a, b;
    for (auto& n : old) {
        auto& cells = a.emplace_back();
        for (auto& c : f.columns) cells.push_back(get_path(n, c.path).value_or(""));
    }
    for (auto& row : rows) {
        auto& cells = b.emplace_back();
        for (auto& c : f.columns) {
            auto cell = row.find(c.key);
            cells.push_back(cell == row.end() ? "" : cell->second.text);
        }
    }
    const std::size_t n = a.size(), m = b.size();
    if (n > 1000 || m > 1000) throw Error(f.key + ": too many rows");  // the table below is n * m
    constexpr std::int64_t kSame = 1'000'000'000;
    auto score = [&](const Cells& x, const Cells& y) -> std::int64_t {
        if (x == y) return kSame;
        std::int64_t shared = 0;
        for (std::size_t c = 0; c < x.size(); ++c) {
            auto have = words(x[c]);
            const std::set<std::string> set(have.begin(), have.end());
            for (auto& w : words(y[c])) shared += set.contains(w);
        }
        return 1 + 2 * shared;
    };
    // best[i][j]: the best total for old rows from i on and new rows from j on
    std::vector<std::vector<std::int64_t>> best(n + 1, std::vector<std::int64_t>(m + 1)), pair = best;
    for (std::size_t i = n; i-- > 0;)
        for (std::size_t j = m; j-- > 0;) {
            pair[i][j] = score(a[i], b[j]);
            best[i][j] = std::max({best[i + 1][j], best[i][j + 1], best[i + 1][j + 1] + pair[i][j]});
        }
    std::vector<int> out(m, -1);
    for (std::size_t i = 0, j = 0; i < n && j < m;) {
        if (best[i][j] == best[i + 1][j + 1] + pair[i][j]) out[j++] = static_cast<int>(i++);
        else if (best[i][j] == best[i + 1][j]) ++i;
        else ++j;
    }
    return out;
}

// Rows: existing elements are matched by the first column (align_rows when that is a list) and updated in place, so
// everything a form does not show (a recipe's effects) stays; missing ones go, new ones are appended in the given order.
static bool cleared(const Field& f, const EntityValue& v) { return f.type == FieldType::Rows ? v.rows.empty() : v.text.empty(); }
static void make_way(pugi::xml_node element, const Field& f, const EntityKind& kind);

// a new child before the first sibling that follows it in the schema's order; null when none does (or no order is known)
static pugi::xml_node insert_in_order(pugi::xml_node parent, const char* name, const EntityKind& kind) {
    auto order = kind.order.find(parent.name());
    if (order == kind.order.end()) return {};
    const auto end = order->second.end(), at = std::find(order->second.begin(), end, name);
    if (at != end)
        for (auto c : parent.children())
            if (std::find(at + 1, end, std::string_view(c.name())) != end) return parent.insert_child_before(name, c);
    return {};
}

static void set_rows(pugi::xml_node element, const Field& f, const EntityValue& v, const EntityKind& kind,
                     const std::function<std::string(const std::string& current, const std::string& text)>& name) {
    auto steps = parse_steps(f.path);
    if (steps.empty() || f.columns.empty()) throw Error(f.key + ": bad description");
    if (v.rows.empty() && repeated(element, f.path).empty()) return;
    auto parent = rows_parent(element, steps);
    const std::string tag = steps.back().name;
    auto key_of = [&](const pugi::xml_node& n) { return get_path(n, f.columns[0].path).value_or(""); };
    std::vector<pugi::xml_node> old;
    for (auto c : parent.children(tag.c_str())) old.push_back(c);
    std::vector<char> used(old.size(), 0);
    const bool aligned = f.columns[0].type == FieldType::Tags;
    const auto places = aligned ? align_rows(f, old, v.rows) : std::vector<int>();
    pugi::xml_node last;
    for (std::size_t index = 0; index < v.rows.size(); ++index) {
        auto& row = v.rows[index];
        auto key_cell = row.find(f.columns[0].key);
        const std::string key = key_cell == row.end() ? "" : key_cell->second.text;
        // (the game has rows without the key attribute, modules.xml: they stay as they are)
        pugi::xml_node target;
        if (aligned) {
            const int at = places[index];
            // a row without any value counts as deleted, unless the file itself has it that way
            const bool filled = std::any_of(f.columns.begin(), f.columns.end(), [&](auto& c) {
                auto cell = row.find(c.key);
                return cell != row.end() && !cell->second.text.empty();
            });
            const bool was_filled = at < 0 || std::any_of(f.columns.begin(), f.columns.end(), [&](auto& c) {
                return !get_path(old[at], c.path).value_or("").empty();
            });
            if (!filled && was_filled) continue;
            if (at >= 0) {
                used[at] = 1;
                target = old[at];
            }
        } else {
            bool known = false;
            for (std::size_t i = 0; i < old.size(); ++i) known |= !used[i] && key_of(old[i]) == key;
            if (key.empty() && !known) throw Error(f.key + ": a row needs its " + f.columns[0].key);
            // A key may stand twice (factions.xml: a licence of its own and one of the same type granted to it): the row
            // that is still as it was keeps its element, so that taking out the first does not turn it into the second
            auto unchanged = [&](std::size_t i, auto& r) {
                return key_of(old[i]) == key && std::all_of(f.columns.begin(), f.columns.end(), [&](auto& c) {
                    auto cell = r.find(c.key);
                    return c.type == FieldType::Rows || cell == r.end() || get_path(old[i], c.path).value_or("") == cell->second.text;
                });
            };
            std::size_t pick = old.size();
            for (std::size_t i = 0; i < old.size() && pick == old.size(); ++i)
                if (!used[i] && unchanged(i, row)) pick = i;
            for (std::size_t i = 0; i < old.size() && pick == old.size(); ++i)  // changed: not one that a later row still is
                if (!used[i] && key_of(old[i]) == key &&
                    std::none_of(v.rows.begin() + static_cast<std::ptrdiff_t>(index) + 1, v.rows.end(), [&](auto& later) { return unchanged(i, later); }))
                    pick = i;
            for (std::size_t i = 0; i < old.size() && pick == old.size(); ++i)
                if (!used[i] && key_of(old[i]) == key) pick = i;
            if (pick < old.size()) used[pick] = 1, target = old[pick];
        }
        if (!target) target = last ? parent.insert_child_after(tag.c_str(), last) : insert_in_order(parent, tag.c_str(), kind);
        if (!target) target = parent.append_child(tag.c_str());
        for (auto& c : f.columns) {
            auto cell = row.find(c.key);
            if (cell == row.end()) continue;
            if (!cleared(c, cell->second)) make_way(target, c, kind);
            if (c.type == FieldType::Rows) set_rows(target, c, cell->second, kind, name);
            else if (c.type == FieldType::Name) {
                // a row's name is shown, not edited here, unless the page sent a new readable text
                if (!cell->second.display.empty() || cell->second.text.empty()) continue;
                if (!is_reference(cell->second.text))
                    set_path(target, c.path, name(get_path(target, c.path).value_or(""), cell->second.text));
            } else {
                check_value(c, cell->second);
                if (get_path(target, c.path).value_or("") != cell->second.text) set_path(target, c.path, cell->second.text);
            }
        }
        last = target;
    }
    for (std::size_t i = 0; i < old.size(); ++i)
        if (!used[i]) parent.remove_child(old[i]);
}

// the document of a path to edit: a copy of the game view's, made once per edit
static pugi::xml_document& editable(EditedFiles& files, const EntityStore& store, const std::string& path) {
    auto& doc = files[path];
    if (!doc) {
        doc = std::make_unique<pugi::xml_document>();
        doc->reset(*store.document(path));
    }
    return *doc;
}

std::string EntityStore::set_name(EditedFiles& files, const std::string& current, const std::string& text, int lang) const {
    const DocumentSource source = [this](const std::string& path, bool with_project) { return document(path, with_project); };
    const auto ref = write_project_text(files, source, project_, current, escape_text(text), lang);
    // A new text of the mod in place of the game's (or another mod's): it keeps that one's wording in every other
    // language, so that changing the German name leaves the French one as it was. A text of the mod's own keeps its own.
    if (ref != current && texts_)
        if (auto key = parse_text_ref(current))
            for (int other : TextDb::languages(*game_)) {
                if (other == lang) continue;
                auto db = texts_(other);
                if (const std::string* raw = db ? db->raw(*key) : nullptr; raw && !raw->empty())
                    write_project_text(files, source, project_, ref, *raw, other);
            }
    return ref;
}

// A ware's name and description stand in its macro as well (all 1181 wares of the game with a macro, 3 descriptions
// excepted): the shop shows the one, the ship in space the other. Whoever changes the first changes both.
struct MacroNames {
    std::string name, description;
};
static MacroNames names_of(const pugi::xml_node& ware) { return {ware.attribute("name").value(), ware.attribute("description").value()}; }

static void rename_macro(EditedFiles& files, const EntityStore& store, const std::string& file, const std::string& macro,
                         const MacroNames& before, const pugi::xml_node& ware) {
    const MacroNames now = names_of(ware);
    if (now.name == before.name && now.description == before.description) return;
    auto id = macro_element(editable(files, store, file), macro).child("properties").child("identification");
    auto follow = [&](const char* key, const std::string& from, const std::string& to) {
        auto a = id.attribute(key);
        if (from != to && a && from == a.value()) a.set_value(to.c_str());
    };
    follow("name", before.name, now.name);
    follow("description", before.description, now.description);
}

namespace {

// equal to what a form would write; what is only shown (display) or only known here (present) does not count
bool same_input(const EntityValue& a, const EntityValue& b) {
    if (a.text != b.text || a.rows.size() != b.rows.size()) return false;
    static const EntityValue none;
    for (std::size_t i = 0; i < a.rows.size(); ++i) {
        auto cell = [](const auto& row, const std::string& key) -> const EntityValue& {
            auto it = row.find(key);
            return it == row.end() ? none : it->second;
        };
        for (auto& [key, v] : a.rows[i])
            if (!same_input(v, cell(b.rows[i], key))) return false;
        for (auto& [key, v] : b.rows[i])
            if (!a.rows[i].contains(key) && !same_input(v, none)) return false;
    }
    return true;
}

// the elements on the way to a field's value: without its attribute, and without the repeated element of Rows
std::vector<Step> way_to(const Field& f) {
    auto steps = parse_steps(f.path);
    if (!steps.empty() && (f.type == FieldType::Rows || steps.back().attribute || steps.back().text)) steps.pop_back();
    return steps;
}

}  // namespace

// creates the missing elements on the way, each before the siblings that follow it in the schema's order
static void make_way(pugi::xml_node element, const Field& f, const EntityKind& kind) {
    for (auto& s : way_to(f)) {
        if (!child(element, s))
            if (auto made = insert_in_order(element, s.name.c_str(), kind); made && !s.attr.empty())
                made.append_attribute(s.attr.c_str()).set_value(s.value.c_str());
        element = make_child(element, s);
    }
}

namespace {

// takes away the elements on the way that an edit left empty and the game does not have: going back to the game's
// values then leaves no patch
void prune_way(pugi::xml_node element, pugi::xml_node base, const Field& f) {
    std::vector<std::pair<pugi::xml_node, bool>> way;  // element, in the game too
    for (auto& s : way_to(f)) {
        element = child(element, s);
        if (!element) break;
        base = base ? child(base, s) : base;
        way.emplace_back(element, static_cast<bool>(base));
    }
    const auto steps = way_to(f);
    for (std::size_t i = way.size(); i-- > 0;) {
        auto [n, in_game] = way[i];
        bool bare = !in_game && !n.first_child();
        for (auto a : n.attributes()) bare &= !steps[i].attr.empty() && steps[i].attr == a.name();
        if (!bare) return;
        n.parent().remove_child(n);
    }
}

// the game's own value again, whole: with what the form does not show and at the game's place among the siblings
void restore(pugi::xml_node element, const pugi::xml_node& base, const Field& f, const EntityKind& kind) {
    if (f.type != FieldType::Rows) {
        const auto raw = get_path(base, f.path);
        const auto last = parse_steps(f.path).back();
        if (raw && raw->empty() && last.attribute) {  // description="": there, though empty
            make_way(element, f, kind);
            for (auto& s : way_to(f)) element = child(element, s);
            if (!element.attribute(last.name.c_str())) element.append_attribute(last.name.c_str());
            element.attribute(last.name.c_str()).set_value("");
        } else {
            if (raw) make_way(element, f, kind);
            set_path(element, f.path, raw.value_or(""));
        }
        return;
    }
    auto from = base, parent = element;
    for (auto& s : way_to(f)) from = child(from, s);
    const std::string tag = parse_steps(f.path).back().name;
    if (from && from.child(tag.c_str())) make_way(element, f, kind);
    for (auto& s : way_to(f)) parent = child(parent, s);
    if (!parent) return;
    while (parent.remove_child(tag.c_str())) {}
    pugi::xml_node last;
    for (auto b : from.children()) {
        if (tag == b.name()) {
            last = last ? parent.insert_copy_after(b, last) : parent.prepend_copy(b);
            continue;
        }
        for (auto c = last ? last.next_sibling() : parent.first_child(); c; c = c.next_sibling())
            if (c.type() == b.type() && std::string_view(c.name()) == b.name() && xml_equal(c, b)) {
                last = c;
                break;
            }
    }
}

}  // namespace

EditedFiles EntityStore::edit(const EntityKind& kind, std::string_view id, const std::vector<EntityChange>& changes, int lang) const {
    EditedFiles files;
    edit_into(files, kind, id, changes, lang);
    return files;
}

EditedFiles EntityStore::edit(const std::vector<EntityEdit>& edits, int lang) const {
    EditedFiles files;
    for (auto& e : edits) try {
        edit_into(files, *e.kind, e.id, e.changes, lang);
    } catch (const Error& error) {
        auto row = find_row(*document(e.kind->file), *e.kind, e.id);
        throw Error((row ? name_of(*e.kind, row, lang) : e.id) + ": " + error.what());
    }
    return files;
}

void EntityStore::edit_into(EditedFiles& files, const EntityKind& kind, std::string_view id, const std::vector<EntityChange>& changes,
                            int lang) const {
    const bool begun = files.contains(kind.file);  // another entity of the same file changed it already
    auto& doc = editable(files, *this, kind.file);
    auto row = find_row(doc, kind, id);
    if (!row) throw Error(kind.id + " " + std::string(id) + " does not exist");
    std::string macro_name;
    const std::string macro_file = macro_path(kind, row, &macro_name);
    bool row_changed = false;
    const auto base_doc = document(kind.file, false);
    const auto base_row = find_row(*base_doc, kind, id);
    const MacroNames before = names_of(row);
    for (auto& change : changes) {
        auto f = find_field(kind, change.key);
        if (!f) throw Error("unknown field " + change.key);
        if (f->readonly) throw Error(change.key + " cannot be changed");
        pugi::xml_node element = row;
        if (f->part == 1) {
            if (macro_file.empty()) throw Error(change.key + ": " + std::string(id) + " has no macro file");
            element = macro_element(editable(files, *this, macro_file), macro_name);
            if (!element) throw Error("macro " + macro_name + " is not in " + macro_file);
        } else {
            row_changed = true;
        }
        auto name = [&](const std::string& current, const std::string& text) { return set_name(files, current, text, lang); };
        const auto game_row = f->part == 0 ? base_row : pugi::xml_node();
        if (game_row && same_input(change.value, value_of(*f, game_row, lang))) {
            restore(element, game_row, *f, kind);
            prune_way(element, game_row, *f);
            continue;
        }
        if (f->with_value) f->with_value(element, change.value.text, *game_, *index_);
        if (!cleared(*f, change.value)) make_way(element, *f, kind);
        if (f->type == FieldType::Rows) {
            set_rows(element, *f, change.value, kind, name);
        } else if (f->type == FieldType::Name) {
            auto current = get_path(element, f->path).value_or("");
            // a reference is taken as it is (going back to the game's own name); anything else is new readable text
            set_path(element, f->path, change.value.text.empty() || is_reference(change.value.text)
                                           ? change.value.text : name(current, change.value.text));
        } else {
            check_value(*f, change.value);
            set_path(element, f->path, change.value.text);
        }
        if (f->part == 0 && cleared(*f, change.value)) prune_way(element, game_row, *f);
    }
    // (before the document goes: `row` stands in it)
    if (!macro_file.empty()) rename_macro(files, *this, macro_file, macro_name, before, row);
    if (!row_changed && !begun) files.erase(kind.file);
}

// mission scripts in which 'id' is written, by the bytes of the game's files and of the patches on them
std::vector<std::string> EntityStore::scripts_naming(std::string_view id) const {
    std::vector<std::string> out;
    const std::string a = "'" + std::string(id) + "'", b = "\"" + std::string(id) + "\"";
    auto named = [&](const FileRef& f) {
        const auto bytes = game_->read(f);
        const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        return text.find(a) != text.npos || text.find(b) != text.npos;
    };
    for (auto& [path, vf] : game_->files()) {
        if (!path.ends_with(".xml") || !(path.starts_with("md/") || path.find("/md/") != path.npos)) continue;
        if ((vf.base && named(*vf.base)) || std::any_of(vf.patches.begin(), vf.patches.end(), named)) out.push_back(path);
    }
    return out;
}

// the companions' elements that name `id`
static std::vector<pugi::xml_node> companions_of(const pugi::xml_document& doc, const EntityKind::Companion& c, std::string_view id) {
    std::vector<pugi::xml_node> out;
    for (auto& n : doc.select_nodes(c.elements.c_str()))
        if (id == n.node().attribute(c.attribute.c_str()).value()) out.push_back(n.node());
    return out;
}

static std::string picture_prefix(const EntityKind& kind) {
    return kind.macro_ref.empty() ? "" : kind.id == "ship" ? "ship_" : kind.id == "module" ? "module_" : "upgrade_";
}

EditedFiles EntityStore::duplicate(const EntityKind& kind, std::string_view from, std::string_view new_id,
                                   std::string_view name, int lang, const std::vector<std::string>& without) const {
    if (new_id.empty() || new_id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != std::string_view::npos)
        throw Error("an id holds letters, digits and _ only");
    EditedFiles files;
    auto& doc = editable(files, *this, kind.file);
    auto row = find_row(doc, kind, from);
    if (!row) throw Error(kind.id + " " + std::string(from) + " does not exist");
    if (find_row(doc, kind, new_id)) throw Error(std::string(new_id) + " exists already");
    auto copy = row.parent().append_copy(row);
    copy.attribute(kind.id_attribute.c_str()).set_value(std::string(new_id).c_str());
    const MacroNames before = names_of(row);
    if (!name.empty() && !kind.name.empty()) set_path(copy, kind.name, set_name(files, "", std::string(name), lang));
    for (auto& c : kind.companions) {
        if (!game_->find(c.file) || companions_of(*document(c.file), c, from).empty()) continue;
        for (auto n : companions_of(editable(files, *this, c.file), c, from))
            n.parent().insert_copy_after(n, n).attribute(c.attribute.c_str()).set_value(std::string(new_id).c_str());
    }
    for (auto& key : without)  // ("scripts" is no field)
        if (auto f = find_field(kind, key)) {
            auto at = copy;
            for (auto& s : way_to(*f)) at = child(at, s);
            if (at && at != copy) at.parent().remove_child(at);
        }
    if (kind.join_scripts && std::find(without.begin(), without.end(), "scripts") == without.end())
        for (auto& path : scripts_naming(from)) {
            pugi::xml_document script;
            script.reset(*document(path));
            if (kind.join_scripts(script, from, new_id)) editable(files, *this, path).reset(script);
        }

    std::string macro;
    const std::string macro_file = macro_path(kind, row, &macro);
    if (macro_file.empty()) return files;
    const std::string new_macro = std::string(new_id) + "_macro";
    if (index_->macros.resolve(new_macro)) throw Error("the macro " + new_macro + " exists already");
    auto source = document(macro_file);
    auto element = macro_element(*source, macro);
    if (!element) return files;  // (the ware then shares what the game finds)
    auto own = std::make_unique<pugi::xml_document>();
    auto made = own->append_child("macros").append_copy(element);
    made.attribute("name").set_value(new_macro.c_str());
    // at the original's place, below the project's own folder
    std::string folder = macro_file.substr(0, macro_file.rfind('/') + 1);
    if (folder.starts_with("extensions/")) folder = folder.substr(std::min(folder.size(), folder.find('/', 11) + 1));
    const std::string path = "extensions/" + normalize_path(project_dir()) + "/" + folder + lower_ascii(new_macro) + ".xml";
    files[path] = std::move(own);
    set_path(copy, kind.macro_ref, new_macro);
    rename_macro(files, *this, path, new_macro, before, copy);
    auto entry = editable(files, *this, "index/macros.xml").document_element().append_child("entry");
    entry.append_attribute("name").set_value(new_macro.c_str());
    std::string value = path.substr(0, path.size() - 4);  // (index values are written with backslashes, without .xml)
    std::replace(value.begin(), value.end(), '/', '\\');
    entry.append_attribute("value").set_value(value.c_str());
    // menus show a macro by the picture of its name ("ship_*", "module_*", "upgrade_*"): the copy borrows the original's
    if (const auto prefix = picture_prefix(kind); !prefix.empty() && exists("libraries/icons.xml")) {
        auto icons = document("libraries/icons.xml");
        const auto pictures = IconIndex::build(*icons, [&](const std::string& p) { return exists(p); });
        const auto found = pictures.find(prefix + macro);
        if (found.entry && lower_ascii(found.entry->name) == prefix + "*" && !found.file.empty()) {
            auto icon = editable(files, *this, "libraries/icons.xml").document_element().append_child("icon");
            icon.append_attribute("name").set_value((prefix + new_macro).c_str());
            std::string texture = found.file.substr(0, found.file.rfind('.')) + ".tga";  // (as the game's own entries write it)
            std::replace(texture.begin(), texture.end(), '/', '\\');
            icon.append_attribute("texture").set_value(texture.c_str());
            icon.append_attribute("height").set_value(256);
            icon.append_attribute("width").set_value(256);
        }
    }
    return files;
}

namespace {

// every "{page,id}" of one page in a document's attributes and texts, also as scripts write it: "{page, id}", readtext.{page}.{id}
void texts_named(const pugi::xml_node& n, const std::string& page, std::set<std::string>& out) {
    auto scan = [&](std::string_view s) {
        for (auto at = s.find('{'); at != std::string_view::npos; at = s.find('{', at + 1)) {
            auto rest = s.substr(at + 1);
            auto skip = [&](std::string_view what) {
                while (rest.starts_with(' ')) rest.remove_prefix(1);
                return rest.starts_with(what) ? (rest.remove_prefix(what.size()), true) : false;
            };
            if (!skip(page) || !(skip(",") || (skip("}") && skip(".") && skip("{")))) continue;
            skip("");
            if (const auto end = std::min(rest.find_first_not_of("0123456789"), rest.size())) out.emplace(rest.substr(0, end));
        }
    };
    for (auto a : n.attributes()) scan(a.value());
    scan(n.value());
    for (auto c : n.children()) texts_named(c, page, out);
}

}  // namespace

EditedFiles EntityStore::unused_texts(const EditedFiles& files) const {
    EditedFiles out;
    if (project_.empty()) return out;
    std::uint32_t page = 0;  // the page write_project_text made: titled with the project's id
    const auto english = TextDb::path_for(kEnglish);
    if (!exists(english)) return out;
    for (auto p : document(english)->document_element().children("page"))
        if (std::string_view(p.attribute("title").value()) == project_ && p.attribute("id").as_uint() >= 900000) page = p.attribute("id").as_uint();
    if (!page) return out;
    const std::string lead = std::to_string(page);
    std::set<std::string> gone, kept;
    for (auto& [path, doc] : files) {
        if (path.starts_with("t/")) continue;
        if (exists(path)) texts_named(*document(path), lead, gone);
        if (doc) texts_named(*doc, lead, kept);
    }
    std::erase_if(gone, [&](auto& id) { return kept.contains(id); });
    if (gone.empty()) return out;
    // still named by a file these edits do not touch, or by another text?
    for (auto& [path, vf] : game_->files()) {
        const bool mine = (vf.base && vf.base->owner == project_) ||
                          std::any_of(vf.patches.begin(), vf.patches.end(), [&](auto& p) { return p.owner == project_; });
        if (mine && vf.base && path.ends_with(".xml") && !files.contains(path)) texts_named(*document(path), lead, kept);
    }
    std::erase_if(gone, [&](auto& id) { return kept.contains(id); });
    if (gone.empty()) return out;
    for (auto& [path, vf] : game_->files()) {
        if (!path.starts_with("t/") || std::none_of(vf.patches.begin(), vf.patches.end(), [&](auto& p) { return p.owner == project_; })) continue;
        auto doc = std::make_unique<pugi::xml_document>();
        auto edited = files.find(path);
        doc->reset(edited != files.end() && edited->second ? *edited->second : *document(path));
        auto root = doc->document_element();
        auto p = root.find_child_by_attribute("page", "id", std::to_string(page).c_str());
        bool changed = false;
        for (auto& id : gone)
            if (auto t = p.find_child_by_attribute("t", "id", id.c_str())) changed |= p.remove_child(t);
        if (!changed) continue;
        if (!p.first_child()) root.remove_child(p);
        out[path] = std::move(doc);
    }
    return out;
}

std::vector<EntitySummary> EntityStore::removed(const EntityKind& kind, int lang) const {
    std::vector<EntitySummary> out;
    if (game_ == base_ || kind.lookup) return out;
    std::set<std::string, std::less<>> there;
    const auto now = document(kind.file), base = document(kind.file, false);
    for (auto row : rows_of_kind(*now, kind)) there.insert(row.attribute(kind.id_attribute.c_str()).value());
    for (auto row : rows_of_kind(*base, kind)) {
        const std::string id = row.attribute(kind.id_attribute.c_str()).value();
        if (id.empty() || (kind.accept && !kind.accept(row)) || !there.insert(id).second) continue;
        EntitySummary s;
        s.id = id;
        s.name = name_of(kind, row, lang);
        s.icon = icon_of(kind, row);
        out.push_back(std::move(s));
    }
    return out;
}

EditedFiles EntityStore::put_back(const EntityKind& kind, std::string_view id) const {
    auto base = document(kind.file, false);
    auto old = find_row(*base, kind, id);
    if (!old) throw Error(kind.id + " " + std::string(id) + " is not in the game");
    EditedFiles files;
    auto& doc = editable(files, *this, kind.file);
    if (find_row(doc, kind, id)) throw Error(kind.id + " " + std::string(id) + " is there already");
    auto slash = kind.rows.rfind('/');
    auto parent = doc.select_node(kind.rows.substr(0, slash).c_str()).node();
    // at its old place: behind the nearest neighbour before it that is still there
    for (auto n = old.previous_sibling(); n; n = n.previous_sibling()) {
        if (n.type() != pugi::node_element) continue;
        if (auto here = find_row(doc, kind, n.attribute(kind.id_attribute.c_str()).value())) {
            parent.insert_copy_after(old, here);
            return files;
        }
    }
    parent.prepend_copy(old);
    return files;
}

EditedFiles EntityStore::remove(const EntityKind& kind, std::string_view id) const {
    // places and gates hang together with other files
    if (kind.id == "gate") return remove_gate(*this, id);
    if (kind.id == "cluster" || kind.id == "sector") return remove_place(*this, id);
    EditedFiles files;
    auto& doc = editable(files, *this, kind.file);
    auto row = find_row(doc, kind, id);
    if (!row) throw Error(kind.id + " " + std::string(id) + " does not exist");
    if (kind.id == "colour") release_colour(doc, *document(kind.file, false), id);
    // a duplicate's own macro goes with it
    std::string macro;
    if (auto path = macro_path(kind, row, &macro); own_file(path)) {
        auto index = editable(files, *this, "index/macros.xml").document_element();
        if (auto entry = index.find_child_by_attribute("entry", "name", macro.c_str())) index.remove_child(entry);
        if (const auto picture = picture_prefix(kind) + macro; exists("libraries/icons.xml") &&
            document("libraries/icons.xml")->document_element().find_child_by_attribute("icon", "name", picture.c_str())) {
            auto icons = editable(files, *this, "libraries/icons.xml").document_element();
            icons.remove_child(icons.find_child_by_attribute("icon", "name", picture.c_str()));
        }
        files[path] = nullptr;
    }
    if (!find_row(*document(kind.file, false), kind, id))
        for (auto& c : kind.companions) {
            if (!game_->find(c.file) || companions_of(*document(c.file), c, id).empty()) continue;
            for (auto n : companions_of(editable(files, *this, c.file), c, id)) n.parent().remove_child(n);
        }
    if (kind.leave_scripts && !find_row(*document(kind.file, false), kind, id))
        for (auto& path : scripts_naming(id)) {
            pugi::xml_document script;
            script.reset(*document(path));
            if (kind.leave_scripts(script, *document(path, false), id)) editable(files, *this, path).reset(script);
        }
    row.parent().remove_child(row);
    return files;
}

// --- what the project changes ---------------------------------------------------------------------------------------------

std::vector<ProjectChange> EntityStore::project_changes(int lang) const {
    std::vector<ProjectChange> out;
    if (project_.empty()) return out;
    // macro files belong to the entity whose macro they hold: ships and equipment, by their linked macro's path
    std::map<std::string, std::vector<std::pair<const EntityKind*, std::string>>> macro_owners;
    for (auto& kind : entity_kinds()) {
        if (kind.macro_ref.empty() || kind.lookup) continue;
        auto doc = document(kind.file);
        auto slash = kind.rows.rfind('/');
        for (auto row : doc->select_node(kind.rows.substr(0, slash).c_str()).node().children(kind.rows.substr(slash + 1).c_str())) {
            if (kind.accept && !kind.accept(row)) continue;
            auto path = macro_path(kind, row, nullptr);
            if (!path.empty()) macro_owners[path].emplace_back(&kind, row.attribute(kind.id_attribute.c_str()).value());
        }
    }
    // entities of a list by name, each once: a row often names a race and its faction alike ("Boron")
    auto names = [&](const Field& f, const std::string& list, std::vector<std::string>& into) {
        auto kind = find_entity_kind(f.ref);
        for (auto& w : words(list)) {
            auto row = kind ? find_row(*document(kind->file), *kind, w) : pugi::xml_node();
            auto name = row ? name_of(*kind, row, lang) : w;
            if (std::find(into.begin(), into.end(), name) == into.end()) into.push_back(name);
        }
    };
    auto joined = [](const std::vector<std::string>& list, const char* between) {
        std::string out;
        for (auto& s : list) out += (out.empty() ? "" : between) + s;
        return out;
    };
    auto describe = [&](const Field& f, const EntityValue& v) -> std::string {
        if (f.type == FieldType::Rows) {
            if (f.columns[0].type != FieldType::Tags) return std::to_string(v.rows.size());
            std::vector<std::string> rows;  // "2 -> 2" would say nothing about who came or went
            for (auto& row : v.rows) {
                std::vector<std::string> cells;
                for (auto& c : f.columns)
                    if (auto cell = row.find(c.key); cell != row.end()) names(c, cell->second.text, cells);
                if (!cells.empty()) rows.push_back(joined(cells, ", "));
            }
            return joined(rows, "; ");
        }
        if (f.type == FieldType::Tags && !f.ref.empty()) {
            std::vector<std::string> list;
            names(f, v.text, list);
            return joined(list, ", ");
        }
        if (f.type == FieldType::Bool && !v.text.empty()) return v.text == "1" || v.text == "true" ? L("Yes") : L("No");
        for (auto& c : f.choices)
            if (c.value == v.text) return c.label;
        return !v.display.empty() ? v.display : v.text;
    };
    // the rows of `v` that `other` does not have, as text: "Energy Cells 10, Water 4"
    auto other_rows = [](const EntityValue& v, const EntityValue& other) {
        std::string out;
        std::size_t listed = 0;
        for (auto& row : v.rows) {
            if (std::find(other.rows.begin(), other.rows.end(), row) != other.rows.end()) continue;
            if (++listed > 4) return out + " ...";
            std::string text;
            for (auto& [key, cell] : row)  // (a slot's path says nothing to a reader)
                if (auto& s = cell.display.empty() ? cell.text : cell.display; !s.empty() && !s.starts_with("../")) text += (text.empty() ? "" : " ") + s;
            out += (out.empty() ? "" : ", ") + text;
        }
        return out;
    };
    auto entity_changes = [&](const EntityKind& kind, const std::string& id, const std::string& path, int part) {
        ProjectChange c;
        c.kind = kind.id;
        c.id = id;
        c.path = path;
        auto data = read(kind, id, lang);
        if (!data) {  // removed by the project
            auto base = document(kind.file, false);
            auto row = find_row(*base, kind, id);
            c.name = row ? name_of(kind, row, lang) : id;
            c.action = "removed";
            out.push_back(c);
            return;
        }
        c.name = data->summary.name;
        if (data->summary.added) {
            // a new cluster says it for its place on the map and for its sectors
            bool told = kind.id == "clusterposition";
            if (auto at = lower_ascii(id).find("_sector"); kind.id == "sector" && at != std::string::npos) {
                auto cluster = find_entity_kind("cluster");
                told = cluster && find_row(*document(cluster->file), *cluster, id.substr(0, at) + "_macro") &&
                       !find_row(*document(cluster->file, false), *cluster, id.substr(0, at) + "_macro");
            }
            if (part == 0 && !told) {
                c.action = "added";
                out.push_back(c);
            }
            return;
        }
        auto differs = [&](const std::string& key) {
            auto now = data->values.find(key);
            auto game = data->game_values.find(key);
            return now != data->values.end() && game != data->game_values.end() && now->second != game->second;
        };
        bool any = false;
        for (auto& s : kind.sections)
            for (auto& f : s.fields) {
                if (f.part != part || !differs(f.key)) continue;
                if (!f.goes_with.empty() && differs(f.goes_with)) continue;
                auto now = data->values.find(f.key);
                auto game = data->game_values.find(f.key);
                ProjectChange fc = c;
                fc.action = "changed";
                fc.field = f.key;
                fc.label = f.label;
                fc.before = describe(f, game->second);
                fc.after = describe(f, now->second);
                if (f.type == FieldType::Rows && fc.before == fc.after) {  // as many rows as before: which ones differ
                    fc.before = other_rows(game->second, now->second);
                    fc.after = other_rows(now->second, game->second);
                }
                // the same thing said in another place of the file (a sector, or a zone in it)
                for (auto& other : s.fields)
                    if (other.goes_with == f.key && other.type == f.type && other.ref == f.ref) {
                        if (fc.before.empty()) fc.before = describe(other, data->game_values[other.key]);
                        if (fc.after.empty()) fc.after = describe(other, data->values[other.key]);
                    }
                out.push_back(std::move(fc));
                any = true;
            }
        if (!any) {  // something the form does not show
            c.action = "changed";
            out.push_back(c);
        }
    };

    auto only_own_entries = [&](const pugi::xml_document& now, const pugi::xml_document& before) {
        auto a = now.document_element().first_child(), b = before.document_element().first_child();
        for (; a; a = a.next_sibling()) {
            if (b && xml_equal(a, b)) {
                b = b.next_sibling();
                continue;
            }
            std::string value = a.attribute("value").value();
            if (std::string_view(a.name()) == "icon") {  // the picture of a copy's macro
                std::string_view name = a.attribute("name").value();
                auto m = index_->macros.resolve(std::string(name.substr(std::min(name.size(), name.find('_') + 1))));
                value = m ? m->path + ".xml" : "";
                if (value.ends_with(".xml.xml")) value.resize(value.size() - 4);
            }
            std::replace(value.begin(), value.end(), '\\', '/');
            if (a.type() == pugi::node_element && !own_file(normalize_path(value))) return false;
        }
        return !b;
    };
    // a macro file in which only the names differ: the ware's change says it
    auto same_but_names = [&](const pugi::xml_document& now, const pugi::xml_document& before) {
        pugi::xml_document a, b;
        a.reset(now), b.reset(before);
        for (auto* d : {&a, &b})
            for (auto n : d->select_nodes("//macro/properties/identification"))
                for (auto key : {"name", "description"}) n.node().remove_attribute(key);
        return xml_equal(a.document_element(), b.document_element());
    };
    for (auto& [path, vf] : game_->files()) {
        const bool mine = (vf.base && vf.base->owner == project_) ||
                          std::any_of(vf.patches.begin(), vf.patches.end(), [&](auto& p) { return p.owner == project_; });
        if (!mine) continue;
        if (!vf.base) {  // a patch of a file the game does not have here (a DLC that is not installed): told, not read
            ProjectChange c;
            c.path = c.name = path;
            c.action = "missing";
            out.push_back(std::move(c));
            continue;
        }
        if (path.starts_with("t/")) continue;  // the texts of changed names: shown as the name's change
        bool known = false;
        bool names_only = false, only_companions = false;
        // what a duplicate brought along is part of its being new
        for (auto& kind : entity_kinds())
            for (auto& c : kind.companions) {
                if (c.file != path) continue;
                pugi::xml_document rest;
                rest.reset(*document(path));
                auto now = document(kind.file), before = document(kind.file, false);
                for (auto& n : rest.select_nodes(c.elements.c_str())) {
                    const std::string id = n.node().attribute(c.attribute.c_str()).value();
                    if (!id.empty() && find_row(*now, kind, id) && !find_row(*before, kind, id)) n.node().parent().remove_child(n.node());
                }
                only_companions |= xml_equal(rest.document_element(), document(path, false)->document_element());
            }
        for (auto& kind : entity_kinds()) {  // (and so are the scripts it joined)
            if (!kind.leave_scripts || !(path.starts_with("md/") || path.find("/md/") != path.npos) || own_file(path)) continue;
            pugi::xml_document rest;
            rest.reset(*document(path));
            auto now = document(kind.file), before = document(kind.file, false);
            for (auto n : rows_of_kind(*now, kind))
                if (const std::string id = n.attribute(kind.id_attribute.c_str()).value(); !find_row(*before, kind, id))
                    kind.leave_scripts(rest, *document(path, false), id);
            only_companions |= xml_equal(rest.document_element(), document(path, false)->document_element());
        }
        if (only_companions) continue;
        const auto before_file = out.size();
        for (auto& kind : entity_kinds()) {
            if (kind.file != path || kind.lookup) continue;
            known = true;
            auto now = document(path), before = document(path, false);
            auto rows = [&](const pugi::xml_document& d) {
                std::map<std::string, pugi::xml_node> r;
                for (auto n : rows_of_kind(d, kind))
                    if (!kind.accept || kind.accept(n)) r.emplace(n.attribute(kind.id_attribute.c_str()).value(), n);
                return r;
            };
            auto a = rows(*before), b = rows(*now);
            for (auto& [id, n] : b)
                if (auto it = a.find(id); it == a.end() || !same_element(n, it->second)) entity_changes(kind, id, path, 0);
            for (auto& [id, n] : a)
                if (!b.contains(id)) entity_changes(kind, id, path, 0);
        }
        if (auto it = macro_owners.find(path); it != macro_owners.end()) {
            known = true;
            names_only = !own_file(path) && same_but_names(*document(path), *document(path, false));
            if (!names_only)
                for (auto& [kind, id] : it->second) entity_changes(*kind, id, path, 1);
        }
        // what duplicating and renaming bring along is told by the entity already
        if (own_file(path) && known) continue;
        if (std::vector<MapAddition> regions; out.size() == before_file && !own_file(path) && only_map_additions(*this, path, regions)) {
            // what gates and new sectors put into the game's map files is told by themselves; a region says it here
            for (auto& r : regions) {
                ProjectChange c;
                c.kind = "regionplace";
                c.id = r.cluster + "/" + r.connection;
                c.path = path;
                c.action = "added";
                auto k = find_entity_kind("region");
                auto row = find_row(*document(k->file), *k, r.region);
                c.name = row ? name_of(*k, row, lang) : r.region;
                out.push_back(std::move(c));
            }
            continue;
        }
        if (own_file(path) && path.find("/maps/") != std::string::npos) continue;
        if ((path == "index/macros.xml" || path == "libraries/icons.xml") && only_own_entries(*document(path), *document(path, false))) continue;
        if (known && out.size() == before_file && names_only) continue;
        if (!known || out.size() == before_file) {  // (also a row of a known file that no kind takes)
            ProjectChange c;
            c.path = path;
            c.name = path;
            c.action = vf.base && vf.base->owner == project_ ? "added" : "changed";
            out.push_back(std::move(c));
        }
    }
    return out;
}

}  // namespace x4
