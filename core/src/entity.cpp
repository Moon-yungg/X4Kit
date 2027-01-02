#include "x4/entity.h"
#include "x4/files.h"

#include <algorithm>
#include <atomic>
#include <exception>
#include <thread>
#include <array>
#include <iterator>
#include <optional>
#include <fstream>
#include <sstream>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <format>
#include <numbers>
#include <set>

#include "entities/entities.h"
#include "project_text.h"
#include "x4/base64.h"
#include "x4/diplomacy_event.h"
#include "x4/faction.h"
#include "x4/film.h"
#include "x4/icons.h"
#include "x4/map_edit.h"
#include "x4/model.h"
#include "x4/project.h"
#include "x4/sound_file.h"
#include "x4/voice.h"
#include "x4/ship.h"
#include "x4/ui.h"
#include "x4/error.h"
#include "x4/message.h"
#include "x4/ship_motion.h"
#include "x4/xml_diff.h"
#include "x4/xml_patch.h"

namespace x4 {

const std::vector<EntityKind>& entity_kinds() {
    static const std::vector<EntityKind> kinds = [] {
        std::vector<EntityKind> all;
        for (auto* add : {add_economy_kinds, add_ship_kinds, add_station_kinds, add_job_kinds, add_faction_kinds, add_universe_kinds, add_gamestart_kinds, add_masterdata_kinds, add_world_rule_kinds, add_lookup_kinds, add_interface_kinds, add_detail_kinds, add_look_kinds}) add(all);
        for (auto& k : all)
            for (auto& s : k.sections) add_help(k.id, "*", s.fields);
        return all;
    }();
    return kinds;
}

static constexpr const char* kExists = L("There is a %1 already: choose another id.");
static constexpr const char* kGone = L("There is no %1 any more.");
static constexpr const char* kBackwards = L("The range is the wrong way round: its beginning lies above its end.");

// Lists the game looks up by id or name: what a mod adds goes to their end. Beside a neighbour it would hang on that one, and
// a neighbour of a DLC or another mod is not there for every player: the game then leaves the new entry out
static const std::vector<std::string>& lists_by_name() {
    static const std::vector<std::string> lists = [] {
        std::vector<std::string> out = {"/index/entry", "/language/page", "/language/page/t", "/icons/icon", "/macros/macro", "/components/component",
                                        "/macros/macro/connections/connection", "/components/component/connections/connection", "/materiallibrary/collection", "/materiallibrary/collection/material"};
        for (auto& k : entity_kinds())
            if (k.rows.find_first_of("*[") == std::string::npos) out.push_back(k.rows);
        std::sort(out.begin(), out.end());
        out.erase(std::unique(out.begin(), out.end()), out.end());
        return out;
    }();
    return lists;
}

DiffOptions project_diff_options(std::string_view path) {
    DiffOptions o;
    o.append_new = true;
    o.unordered_lists = lists_by_name();
    // the first entry or pattern that gives a name keeps it (docs/formats/texture.md)
    o.front_first = path == "libraries/icons.xml";
    // scripts are long lists of elements without a key: a changed value must not replace the block around it
    o.pair_in_place = path.starts_with("md/") || path.find("/md/") != std::string_view::npos || path.starts_with("aiscripts/") || path.find("/aiscripts/") != std::string_view::npos;
    // an NPC with another look: whole, so that it also fits after another mod that exchanged its parts
    if (path == "libraries/character_macros.xml") o.replace_over = {{"/macros/macro/properties/models", 2}};
    // a sky without its stars: one op, not one for each of up to 35 000
    if (path.find("assets/environments/") != path.npos) o.replace_over = {{"/components/component/layers/layer/lights", 100}};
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

// "<index>…</index>" as "<diff><add sel="/index">…</add></diff>": the game appends the one's children as the other's
static std::optional<std::string> as_patch(const std::string& text, pugi::xml_node root) {
    const std::string name = root.name();
    const auto from = static_cast<std::size_t>(root.offset_debug()) - 1, close = text.rfind("</" + name);
    if (from >= text.size() || text[from] != '<') return std::nullopt;
    if (!root.first_child()) return text.substr(0, from) + "<diff>\n</diff>\n";
    auto end = from;
    for (char quote = 0; end < text.size() && (quote || text[end] != '>'); ++end)
        if (quote ? text[end] == quote : text[end] == '"' || text[end] == '\'') quote = quote ? 0 : text[end];
    const auto after = close == std::string::npos ? close : text.find('>', close);
    if (after == std::string::npos || end >= close) return std::nullopt;
    return text.substr(0, from) + "<diff><add sel=\"/" + name + "\">" + text.substr(end + 1, close - end - 1) + "</add>\n</diff>" + text.substr(after + 1);
}

static ProjectPatch patch_in(const GameFs& base, const std::filesystem::path& project, const std::string& path, const std::string& file, const pugi::xml_document& edited);

static const std::string kAnyLanguage = "t/0001.xml";

ProjectPatch project_patch(const GameFs& base, const std::filesystem::path& project, const std::string& path,
                           const pugi::xml_document& edited) {
    std::error_code ec;
    const auto neutral = in_folder(project, safe_relative(kAnyLanguage));
    if (!path.starts_with("t/0001-l") || !std::filesystem::is_regular_file(neutral, ec)) return patch_in(base, project, path, path, edited);
    XmlDoc theirs;
    try {
        theirs = load_xml_file(neutral);
    } catch (const Error&) {  // (the game skips it)
        return patch_in(base, project, path, path, edited);
    }
    if (std::filesystem::is_regular_file(in_folder(project, safe_relative(path)), ec)) {
        // the file for this language hides the one for all: it has to have every text itself
        std::set<std::pair<std::string, std::string>> has;
        for (auto p : edited.document_element().children("page"))
            for (auto t : p.children("t")) has.emplace(p.attribute("id").value(), t.attribute("id").value());
        XmlDoc filled;
        const auto shared = texts_alone(*theirs);
        for (auto p : shared->document_element().children("page"))
            for (auto t : p.children("t")) {
                if (has.contains({p.attribute("id").value(), t.attribute("id").value()})) continue;
                if (!filled) filled = clone(edited);
                auto to = filled->document_element().find_child_by_attribute("page", "id", p.attribute("id").value());
                if (!to) {
                    to = filled->document_element().append_child("page");
                    for (auto a : p.attributes()) to.append_copy(a);
                }
                to.append_copy(t);
            }
        return patch_in(base, project, path, path, filled ? *filled : edited);
    }
    const auto merged = read_index_file(base, path);
    auto now = clone(*merged);
    if (is_diff_document(*theirs)) apply_diff(*now, theirs->document_element());
    else append_whole(*now, *theirs);
    if (!make_diff(*now, edited, project_diff_options(path)).ops) return {};
    // Only the mod's own texts, and in English: any other language says something else than the rest, and so does a changed text of the game
    bool own = path == TextDb::path_for(kEnglish);
    if (own) {
        auto a = now->document_element().first_child(), b = edited.document_element().first_child();
        for (auto c = merged->document_element().first_child(); c && own; c = c.next_sibling(), a = a.next_sibling(), b = b.next_sibling()) own = a && b && xml_equal(a, b);
    }
    if (own) try {
            return patch_in(base, project, path, kAnyLanguage, edited);
        } catch (const MessageError&) {  // (a patch of the author's that cannot take it)
        }
    return patch_in(base, project, path, path, edited);
}

static ProjectPatch patch_in(const GameFs& base, const std::filesystem::path& project, const std::string& path, const std::string& file, const pugi::xml_document& edited) {
    auto p = [&]() -> ProjectPatch {
    const auto options = project_diff_options(path);
    const auto dest = in_folder(project, safe_relative(file));
    std::error_code ec;
    const bool there = std::filesystem::is_regular_file(dest, ec);
    auto merged = read_index_file(base, path);
    auto full = make_diff(*merged, edited, options);
    if (!there) {
        if (!full.ops) return {};
        auto all = to_string(*full.diff);
        return {all, full.ops, full.ops, false, all, {}};
    }

    std::ifstream in(dest, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(in)), {});
    XmlDoc mine;
    try {
        mine = parse_xml(text, file);
        // (the game skips such a file, and so does `edited`: a patch from it would take back all the author wrote)
        if (!xml_fault(text).empty()) throw Error(path);
    } catch (const Error&) {
        throw MessageError({L("%1 of the mod is not valid XML: X4Kit does not write over it. Put it right first."), {file}});
    }
    if (!is_diff_document(*mine)) {
        const auto root = mine->document_element();
        auto same = std::string_view(root.name()) == merged->document_element().name() ? as_patch(text, root) : std::nullopt;
        if (!same) throw MessageError({L("The mod has a whole file %1, not a patch: X4Kit leaves it as it is."), {file}});
        text = std::move(*same);
        mine = parse_xml(text, file);
    }
    // the game file as the mod's patch makes it, alone on top of the game: what this edit changes from
    auto now = clone(*merged);
    // operations that miss here (a DLC this game lacks) are the author's too: they stay, and the check below allows
    // exactly as many misses as before
    const auto misses = apply_diff(*now, mine->document_element()).errors();
    // never the whole difference over an author's patch: that would copy everything it changes into new operations
    auto keep_out = [&] { return MessageError({L("X4Kit could not add this change to the mod's own patch %1 without changing what that does. Nothing was written."), {file}}); };
    // a patch X4Kit wrote itself (it would write the very same text) is simply written anew: nothing of an author's
    // to keep, and taking something back then shortens it instead of adding the opposite
    // (up to 0.9.15 it hung new entries on their neighbours: written anew, such a patch loses that)
    auto before = options;
    before.append_new = false;
    if (to_string(*make_diff(*merged, *now, options).diff) == text || to_string(*make_diff(*merged, *now, before).diff) == text) {
        if (!full.ops) return {};
        auto all = to_string(*full.diff);
        return {all, full.ops, full.ops, false, all, {}};
    }
    auto delta = make_diff(*now, edited, options);
    std::size_t count = 0;
    for (auto op : mine->document_element().children()) count += op.type() == pugi::node_element;
    if (!delta.ops) return {text, count, 0, false, {}, {}};
    if (!count && text.rfind("</diff>") == std::string::npos && !mine->find_node([](auto n) { return n.type() == pugi::node_comment; })) {  // <diff/>: nothing of the author's in it
        auto all = to_string(*full.diff);
        return {all, full.ops, full.ops, false, all, {}};
    }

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
        // (where they stand, before one goes: an operation ends where the next one begins)
        std::map<pugi::xml_node, std::pair<std::size_t, std::size_t>> lines, spans;
        for (auto op : ops) {
            if (auto s = patch_op_span(text, op, true)) lines.emplace(op, *s);
            if (auto s = patch_op_span(text, op, false)) spans.emplace(op, *s);
        }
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
            if (!lines.contains(*it) || !spans.contains(*it)) throw keep_out();
            const auto [f, g] = lines.at(*it);
            cuts.push_back({f, g, {}});
            taken.emplace_back(text.substr(spans.at(*it).first, spans.at(*it).second - spans.at(*it).first));
            mine->document_element().remove_child(*it);
            now = std::move(doc);
            delta = std::move(rest);
            --count;
        }
    }

    // a value the mod replaces already takes the new one in place; everything else goes at the end. Where a later operation of the
    // patch changes that place once more, everything goes there
    const auto cuts_before = cuts;
    const auto taken_before = taken;
    for (const bool at_the_end : {false, true}) {
    cuts = cuts_before, taken = taken_before, fresh.clear();
    std::string added;
    std::size_t in_place = 0;
    for (auto op : delta.diff->document_element().children()) {
        if (op.type() != pugi::node_element) continue;
        pugi::xml_node earlier;
        if (!at_the_end && std::string_view(op.name()) == "replace")
            for (auto e : mine->document_element().children("replace"))
                if (std::string_view(e.attribute("sel").value()) == op.attribute("sel").value() && !e.attribute("if")) earlier = e;
        std::ostringstream one;
        if (earlier) {
            ++in_place;
            pugi::xml_document with;
            auto now_there = with.append_copy(op);
            for (auto a : earlier.attributes())  // (silent="1" is the author's)
                if (!now_there.attribute(a.name())) now_there.append_copy(a);
            now_there.print(one, "", pugi::format_raw | pugi::format_no_declaration, pugi::encoding_utf8);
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
    // (no operation is left: the file goes, but not what the author noted in it)
    if (!count && !delta.ops && !mine->find_node([](auto n) { return n.type() == pugi::node_comment; })) return {{}, 0, 0, false, {}, taken};
    auto close = text.rfind("</diff>");
    if (close == std::string::npos) throw keep_out();
    if (text.find("\r\n") != std::string::npos)  // the lines end as the file's others do
        for (std::size_t i = 0; (i = added.find('\n', i)) != std::string::npos; i += 2) added.insert(i, 1, '\r');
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
        auto again = parse_xml(out, file);
        if (apply_diff(*check, again->document_element()).errors() <= misses && !make_diff(*check, edited, options).ops)
            return {out, count + delta.ops - in_place, delta.ops, false, fresh, taken};
    } catch (const Error&) {
    }
    if (!in_place) break;
    }
    throw keep_out();
    }();
    p.file = file;
    return p;
}

// Mods this one has to load after so that its new patches find what they change: what a mod brings that comes later in the game's
// order is not there yet when the project's turn comes. Not one that itself waits for the project
static std::vector<std::string> brought_later(const GameFs& base, const std::filesystem::path& project, const std::vector<std::pair<std::string, ProjectPatch>>& patches) {
    std::vector<std::string> out, warnings;
    const auto mod = parse_extension(project);
    auto all = base.load_order();
    all.push_back(mod);
    const auto order = load_order(all, warnings, nullptr, 0, {normalize_path(mod.id)});
    const auto me = std::find_if(order.begin(), order.end(), [&](auto& e) { return normalize_path(e.id) == normalize_path(mod.id); });
    std::set<std::string> waiting{normalize_path(mod.id)};
    std::vector<std::string> later;
    for (auto e = me; e != order.end() && ++e != order.end();) {
        if (std::any_of(e->dependencies.begin(), e->dependencies.end(), [&](auto& d) { return waiting.contains(normalize_path(d.id)); })) waiting.insert(normalize_path(e->id));
        else later.push_back(e->id);
    }
    if (later.empty()) return out;
    for (auto& [path, p] : patches) {
        const auto vf = p.text.empty() ? nullptr : base.find(path);
        if (!vf || !vf->base) continue;
        auto comes_later = [&](const std::string& id) { return std::find(later.begin(), later.end(), id) != later.end() && std::find(out.begin(), out.end(), id) == out.end(); };
        if (std::none_of(vf->patches.begin(), vf->patches.end(), [&](auto& f) { return comes_later(f.owner); })) continue;
        const auto mine = parse_xml(p.text, path);
        const auto misses = [&](const std::function<bool(const std::string&)>& without) {
            auto doc = base.merge_without(path, without);
            return apply_diff(*doc, mine->document_element()).errors();
        };
        const auto best = misses([](auto&) { return false; });
        for (auto left = misses(comes_later); left > best;) {
            std::string which;
            for (auto& f : vf->patches) {
                if (!comes_later(f.owner)) continue;
                const auto with = misses([&](auto& id) { return id != f.owner && comes_later(id); });
                if (with < left) left = with, which = f.owner;
            }
            if (which.empty()) break;
            out.push_back(which);
        }
    }
    return out;
}

static std::string without_suffix(const std::string& path) { return path.substr(0, path.size() - 4); }

std::vector<WrittenPatch> write_project_files(const GameFs& base, const std::filesystem::path& project, const EditedFiles& files, FileSet* more) {
    // the project's own files are named by its id in the game's file tree and stand at the rest of the path in its folder
    const std::string own = "extensions/" + normalize_path(parse_extension(project).dir) + "/";
    // every patch is made before the first is written: a failure leaves the project as it was
    std::vector<std::pair<std::string, ProjectPatch>> patches;
    std::vector<std::pair<std::filesystem::path, std::vector<std::uint8_t>>> moved;  // no bytes: as the game's again
    std::map<std::string, std::array<std::vector<std::uint8_t>, 4>> spoken;
    for (auto& [path, doc] : files)
        if (path.ends_with(".ani")) {
            if (!doc) throw Error(path + " is not the mod's own file: it cannot be deleted");
            if (path.starts_with(own)) {  // the mod's own model: its file is the only one there is
                const auto file = in_folder(project, safe_relative(path.substr(own.size())));
                std::ifstream in(file, std::ios::binary);
                const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), {});
                moved.emplace_back(file, write_ani(moved_tracks(read_ani(bytes), *doc)));
                continue;
            }
            const auto game = component_tracks(base, without_suffix(path));
            auto bytes = write_ani(moved_tracks(game, *doc));
            if (bytes == write_ani(game)) bytes.clear();
            moved.emplace_back(in_folder(project, std::filesystem::path("subst") / safe_relative(path)), std::move(bytes));
        } else if (const auto line = recorded_line(path)) {
            // (the same recording for every language is made into the game's files once)
            const std::string sound = doc ? doc->document_element().attribute("sound").value() : "";
            auto [made, fresh] = spoken.try_emplace(sound);
            if (fresh && !sound.empty()) made->second = spoken_files(read_recording(from_base64(sound)));
            for (std::size_t i = 0; i < kVoiceKinds.size(); ++i)
                moved.emplace_back(in_folder(project, std::filesystem::path("subst") / utf8_path(voice_path(*line, kVoiceKinds[i]))), made->second[i]);
        } else if (!path.starts_with(own)) {
            if (!doc) throw Error(path + " is not the mod's own file: it cannot be deleted");
            patches.emplace_back(path, ProjectPatch{});
        }
    // each stands alone, and a mod with its texts in every language has sixteen large ones: a few at a time
    {
        std::vector<std::exception_ptr> failed(patches.size());
        std::atomic<std::size_t> next = 0;
        auto work = [&] {
            for (std::size_t i; (i = next++) < patches.size();) try {
                    patches[i].second = project_patch(base, project, patches[i].first, *files.at(patches[i].first));
                } catch (...) {
                    failed[i] = std::current_exception();
                }
        };
        {
            std::vector<std::jthread> helpers;
            const auto most = std::min<std::size_t>(patches.size(), std::clamp(std::thread::hardware_concurrency() / 2, 1u, 4u));
            for (std::size_t i = 1; i < most; ++i) helpers.emplace_back(work);
            work();
        }
        for (auto& e : failed)
            if (e) std::rethrow_exception(e);
    }
    // (another language that says what the file for all says now needs none of its own)
    const auto shared = std::find_if(patches.begin(), patches.end(), [](auto& p) { return p.second.file == kAnyLanguage; });
    if (shared != patches.end()) {
        const auto said = parse_xml(shared->second.text, kAnyLanguage);
        for (auto& [path, p] : patches) {
            if (p.file == kAnyLanguage || !path.starts_with("t/0001-l") || std::filesystem::exists(in_folder(project, safe_relative(path)))) continue;
            auto doc = read_index_file(base, path);
            apply_diff(*doc, said->document_element());
            if (!make_diff(*doc, *files.at(path), project_diff_options(path)).ops) p = {};
        }
    }
    const auto after = brought_later(base, project, patches);
    std::vector<WrittenPatch> out;
    FileSet set;
    auto& put = more ? *more : set;
    for (auto& [path, doc] : files) {
        if (path.ends_with(".ani") || recorded_line(path) || !path.starts_with(own)) continue;
        const auto dest = in_folder(project, safe_relative(path.substr(own.size())));
        if (doc) put.write(dest, to_string(*doc));
        else put.remove(dest);
        out.push_back({path, doc ? std::size_t(1) : 0});
    }
    for (auto& [path, p] : patches) {
        const auto dest = in_folder(project, safe_relative(p.file.empty() ? path : p.file));
        if (p.text.empty()) put.remove(dest);
        else if (p.added || p.whole || !p.taken.empty()) put.write(dest, p.text);  // (else it is there as it should be)
        out.push_back({p.file.empty() ? path : p.file, p.ops});
    }
    for (auto& [file, bytes] : moved) {
        if (bytes.empty()) put.remove(file);
        else put.write(file, std::span<const std::uint8_t>(bytes));
        const auto name = file.lexically_relative(project).generic_u8string();
        out.push_back({std::string(name.begin(), name.end()), bytes.empty() ? std::size_t(0) : 1});
    }
    put.commit();
    for (auto& id : after) load_after(project, id);
    for (auto& [path, doc] : files)  // of the files at one path the game takes the one that comes last: after the extension's own
        if (path.ends_with(".ani") && path.starts_with("extensions/"))
            for (auto& e : base.load_order())
                if (path.starts_with("extensions/" + normalize_path(e.dir) + "/")) load_after(project, e.id);
    for (auto& [file, bytes] : moved) {
        std::error_code ec;  // (folders it leaves empty go, up to the mod's own)
        if (bytes.empty())
            for (auto dir = file.parent_path(); dir != project && std::filesystem::is_empty(dir, ec) && !ec && std::filesystem::remove(dir, ec);) dir = dir.parent_path();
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
    bool has = false;             // [@ware]: has that attribute, whatever it says
    bool ends = false;            // [@name$='_Goal']: the attribute ends so; found, never created
    bool attribute = false;       // "@name"
    bool text = false;            // "text()"
    bool angles = false;          // "angles()"
    bool named = false;           // "name()": the element's own name, where the rows are "*" (an effect of an equipment modification)
    bool deep = false;            // "//name": anywhere below, never created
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

bool has_value(const Step& s, const pugi::xml_node& n) {
    const std::string_view v = n.attribute(s.attr.c_str()).value();
    return s.attr.empty() || (s.has ? bool(n.attribute(s.attr.c_str())) : s.ends ? v.ends_with(s.value) : v == s.value);
}

// the paths of the descriptions only: a/b[@k='v']/@c; a bad one is a programming error in a description
std::vector<Step> parse_steps(std::string_view path) {
    std::vector<Step> steps;
    const bool deep = path.starts_with("//");
    std::size_t i = deep ? 2 : 0;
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
        else if (part == "angles()") s.angles = true;
        else if (part == "name()") s.named = true;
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
            if (part.substr(open, 2) == "[@" && part.ends_with("]") && part.find('=', open) == std::string_view::npos && part.size() > open + 3) {
                s.has = true, s.attr = part.substr(open + 2, part.size() - open - 3);
                s.deep = deep && steps.empty();
                steps.push_back(std::move(s));
                continue;
            }
            auto eq = part.find("='", open);
            auto close = part.rfind("']");
            s.holds = part.substr(open, 2) != "[@" && eq != std::string_view::npos && eq > open + 1;
            if ((part.substr(open, 2) != "[@" && !s.holds) || eq == std::string_view::npos || close == std::string_view::npos || close < eq + 2)
                throw Error("bad path " + std::string(path));
            s.attr = s.holds ? part.substr(open + 1, eq - open - 1) : part.substr(open + 2, eq - open - 2);
            if ((s.ends = s.attr.ends_with('$'))) s.attr.pop_back();
            s.value = part.substr(eq + 2, close - eq - 2);
        } else {
            s.name = part;
        }
        if (s.name.empty() && !s.text && !s.angles && !s.named) throw Error("bad path " + std::string(path));
        s.deep = deep && steps.empty();
        steps.push_back(std::move(s));
    }
    return steps;
}

pugi::xml_node child(const pugi::xml_node& n, const Step& s) {
    if (s.deep)
        return n.find_node([&](const pugi::xml_node& c) {
            return s.name == c.name() && has_value(s, c);
        });
    if (s.attr.empty()) return n.child(s.name.c_str());
    if (s.holds) {
        for (auto c : n.children(s.name.c_str()))
            if (std::string_view(c.child(s.attr.c_str()).attribute("ref").value()).starts_with(s.value)) return c;
        if (s.value == "bridge_")
            for (auto c : n.children(s.name.c_str()))
                if (holds_bridge(c)) return c;
        return {};
    }
    if (s.ends || s.has) {
        for (auto c : n.children(s.name.c_str()))
            if (has_value(s, c)) return c;
        return {};
    }
    return n.find_child_by_attribute(s.name.c_str(), s.attr.c_str(), s.value.c_str());
}

pugi::xml_node make_child(pugi::xml_node n, const Step& s) {
    if (auto c = child(n, s)) return c;
    if (s.deep) throw Error("there is no " + s.name + " " + s.value);
    if (s.holds) throw Error("there is no " + s.name + " with a " + s.attr + " " + s.value + "...");
    if (s.has) throw Error("there is no " + s.name + " with " + s.attr);
    if (s.ends) throw Error("there is no " + s.name + " whose " + s.attr + " ends with " + s.value);
    // (the game writes a connection's offset before its macro)
    auto c = s.name == "offset" ? n.prepend_child("offset") : n.append_child(s.name.c_str());
    if (!s.attr.empty()) c.append_attribute(s.attr.c_str()).set_value(s.value.c_str());
    return c;
}

// whether `n` is one of the rows a path ends in: "entry", "*", "entry[@type='warebasket']" (the others of that name are left alone)
bool is_row(const pugi::xml_node& n, const Step& s) {
    return n.type() == pugi::node_element && (s.name == "*" || s.name == n.name()) && has_value(s, n);
}

std::vector<pugi::xml_node> repeated(const pugi::xml_node& element, std::string_view path) {
    auto steps = parse_steps(path);
    pugi::xml_node n = element;
    for (std::size_t i = 0; i + 1 < steps.size() && n; ++i) n = child(n, steps[i]);
    std::vector<pugi::xml_node> out;
    if (n && !steps.empty())
        for (auto c : n.children())
            if (is_row(c, steps.back())) out.push_back(c);
    return out;
}

// the element a repeated path's rows live in, created when missing
pugi::xml_node rows_parent(pugi::xml_node element, const std::vector<Step>& steps) {
    for (std::size_t i = 0; i + 1 < steps.size(); ++i) element = make_child(element, steps[i]);
    return element;
}

std::array<float, 4> rotation_of(const pugi::xml_node& q) {
    if (!q) return {0, 0, 0, 1};
    return {q.attribute("qx").as_float(), q.attribute("qy").as_float(), q.attribute("qz").as_float(), q.attribute("qw").as_float(1)};
}

}  // namespace

std::string angles_text(const std::array<float, 4>& q) {
    double x = q[0], y = q[1], z = q[2], w = q[3];
    const double n = std::sqrt(x * x + y * y + z * z + w * w);
    if (!std::isfinite(n) || n < 1e-9) return "0 0 0";
    x /= n, y /= n, z /= n, w /= n;
    const double r00 = 1 - 2 * (y * y + z * z), r20 = 2 * (x * z - y * w), r02 = 2 * (x * z + y * w), r22 = 1 - 2 * (x * x + y * y);
    const double r10 = 2 * (x * y + z * w), r11 = 1 - 2 * (x * x + z * z), up = -2 * (y * z - x * w);
    const double level = std::hypot(r02, r22);
    double angle[3];
    angle[1] = std::atan2(-up, level);
    if (level < 1e-4) {  // straight up or down: turning and rolling are the same then
        angle[0] = std::atan2(-r20, r00);
        angle[2] = 0;
    } else {
        angle[0] = std::atan2(r02, r22);
        angle[2] = std::atan2(r10, r11);
    }
    std::string out;
    for (double a : angle) {
        a = std::round(a * 18000 / std::numbers::pi) / 100;
        if (a <= -180) a += 360;
        if (a == 0) a = 0;  // (no -0)
        out += (out.empty() ? "" : " ") + std::format("{}", a);
    }
    return out;
}

std::array<float, 4> angles_rotation(std::string_view text) {
    std::array<double, 3> a{};
    std::size_t n = 0;
    for (const char* p = text.data(), *end = p + text.size(); p != end;) {
        if (*p == ' ') {
            ++p;
            continue;
        }
        double v = 0;
        auto [to, ec] = std::from_chars(p, end, v);
        if (ec != std::errc{} || n == 3 || !(std::abs(v) <= 360) || (to != end && *to != ' ')) throw Error("not three angles in degrees: " + std::string(text.substr(0, 80)));
        a[n++] = v * std::numbers::pi / 360;  // (half of it)
        p = to;
    }
    if (n != 3) throw Error("not three angles in degrees: " + std::string(text.substr(0, 80)));
    // yaw about y, then pitch about x (up is the negative turn), then roll about z
    const double cy = std::cos(a[0]), sy = std::sin(a[0]), cx = std::cos(a[1]), sx = -std::sin(a[1]), cz = std::cos(a[2]), sz = std::sin(a[2]);
    return {static_cast<float>(cy * sx * cz + sy * cx * sz), static_cast<float>(sy * cx * cz - cy * sx * sz),
            static_cast<float>(cy * cx * sz - sy * sx * cz), static_cast<float>(cy * cx * cz + sy * sx * sz)};
}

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
        if (s.angles) return angles_text(rotation_of(n.child("quaternion")));
        if (s.named) return n.name();
        n = s.name == ".." ? n.parent() : child(n, s);  // (only read: what a row stands in is not its to change)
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
        if (s.named) {
            if (v.empty() || !std::all_of(v.begin(), v.end(), [](unsigned char c) { return std::isalpha(c) || c == '_'; })) throw Error("no name of an element: " + v.substr(0, 80));
            n.set_name(v.c_str());
            return;
        }
        if (s.angles) {
            const auto q = angles_rotation(v.empty() ? "0 0 0" : v);  // (nothing there: not turned)
            n.remove_child("quaternion");
            if (angles_text(q) == "0 0 0") return;
            auto at = n.child("position");  // (the game writes the place first)
            auto made = at ? n.insert_child_after("quaternion", at) : n.append_child("quaternion");
            const char* names[] = {"qx", "qy", "qz", "qw"};
            for (std::size_t k = 0; k < 4; ++k) made.append_attribute(names[k]).set_value(std::format("{:.7g}", std::abs(q[k]) < 1e-7f ? 0.0f : q[k]).c_str());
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

static pugi::xml_node macro_in(const pugi::xml_document& doc, std::string_view name, const char* element = "macro") {
    const auto key = lower_ascii(name);
    for (auto m : doc.document_element().children(element))
        if (lower_ascii(m.attribute("name").value()) == key) return m;
    return {};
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
    std::shared_ptr<const pugi::xml_document> doc = key.first == kFilmLibrary ? film_library(fs) : fs.merge_for_edit(key.first);
    std::lock_guard lock(mutex_);
    return documents_.emplace(key, doc).first->second;
}

void EntityStore::take_over(const EntityStore& before) {
    if (&before == this || before.base_ != base_) return;
    std::scoped_lock lock(mutex_, before.mutex_);
    for (auto& [key, doc] : before.documents_)
        // (one the project did not touch is the game's own; when it does now, it is what to compare with)
        if (!key.second) documents_.emplace(key, doc);
        else if (before.same_without_project(key.first)) documents_.emplace(std::pair(key.first, same_without_project(key.first)), doc);
    // (when the other one is still reading them, this one reads them itself)
    std::scoped_lock own(uses_mutex_);
    if (std::unique_lock theirs(before.uses_mutex_, std::try_to_lock); theirs && !uses_)
        for (auto& [path, uses] : before.uses_ ? before.uses_->files : before.known_uses_)
            if (before.same_without_project(path) && same_without_project(path)) known_uses_.emplace(path, uses);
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
    if (kind.rows.ends_with("*") || kind.id_of) {
        for (auto r : rows_of_kind(doc, kind))
            if (id == row_id(kind, r)) return r;
        return {};
    }
    auto slash = kind.rows.rfind('/');
    auto parent = doc.select_node(kind.rows.substr(0, slash).c_str()).node();
    auto row = parent.find_child_by_attribute(kind.rows.substr(slash + 1).c_str(), kind.id_attribute.c_str(), std::string(id).c_str());
    if (row || !kind.alias) return row;
    // names compare without case where the game does (zones and sectors in god.xml, jobs.xml)
    const auto named = [&](const std::string& want) -> pugi::xml_node {
        for (auto r : parent.children(kind.rows.substr(slash + 1).c_str()))
            if (lower_ascii(row_id(kind, r)) == want) return r;
        return {};
    };
    if (auto r = named(lower_ascii(kind.alias(id)))) return r;
    if (kind.id != "sector" || !index_) return {};
    // a mod calls its zones as it likes: the map says where one lies
    const auto zones = sectors_of_zones();
    const auto at = zones->find(lower_ascii(id));
    return at == zones->end() ? pugi::xml_node() : named(at->second);
}

std::shared_ptr<const std::map<std::string, std::string>> EntityStore::sectors_of_zones() const {
    {
        std::lock_guard lock(mutex_);
        if (sectors_of_zones_) return sectors_of_zones_;
    }
    auto out = std::make_shared<std::map<std::string, std::string>>();
    std::set<std::string> files;
    for (auto& e : index_->macros.entries())
        if (e.exists && e.path.find('*') == e.path.npos && e.path.ends_with("sectors.xml")) files.insert(e.path);
    for (auto& path : files) {
        try {
            const auto doc = document(path);
            for (auto m : doc->document_element().children("macro"))
                if (std::string_view(m.attribute("class").value()) == "sector")
                    for (auto c : m.child("connections").children("connection"))
                        if (std::string_view(c.attribute("ref").value()) == "zones") out->emplace(lower_ascii(c.child("macro").attribute("ref").value()), lower_ascii(m.attribute("name").value()));
        } catch (const Error&) {}  // (a map that does not read names nothing)
    }
    std::lock_guard lock(mutex_);
    if (!sectors_of_zones_) sectors_of_zones_ = std::move(out);
    return sectors_of_zones_;
}

bool EntityStore::exists(const std::string& path) const { return game_->opens(path); }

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
    std::ifstream in(in_folder(folder, utf8_path(path)), std::ios::binary);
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
        auto row = doc ? find_row(*doc, kind, id) : pugi::xml_node();
        if (!row && doc && kind.id == "cluster") row = macro_element(*doc, id);  // (the sky stands in its macro)
        if (row) rows.emplace_back(doc, row);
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
            hit = hit || ((row_name == "*" || row_name == c.name()) && std::string_view(row_id(kind, c)) == id);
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

// a mod's ids need not follow the game's "ship_arg_s_..." pattern: then its macro (ships) or component (equipment) says the size
std::string EntityStore::group_told(const EntityKind& kind, const pugi::xml_node& row) const {
    std::string group = kind.group_of(row);
    if (group == "Other" && !kind.macro_ref.empty())
        if (auto of_macro = group_of_macro(kind, row)) return of_macro;
    return group;
}

const char* EntityStore::group_of_macro(const EntityKind& kind, const pugi::xml_node& row) const {
    try {
        const auto path = macro_path(kind, row, nullptr);
        if (path.empty() || !game_->find(normalize_path(path))) return nullptr;
        auto doc = document(path);
        const auto macro = macro_in(*doc, get_path(row, kind.macro_ref).value_or(""));  // (a mod may keep several in a file)
        const std::string_view cls = macro.attribute("class").value();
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
        const std::string ref = macro.child("component").attribute("ref").value();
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
            // classes of a mod's own: "largelight" and "extralargeheavy" in the Star Wars mod
            for (auto& tag : tags)
                if (tag.starts_with("extralarge")) return "Very large (XL)";
                else if (tag.starts_with("large")) return "Large (L)";
                else if (tag.starts_with("medium")) return "Medium (M)";
            return nullptr;
        };
        // the component's own connection says it; a mod's may leave "component" out ("engine yv medium"), so after
        // that any connection that is not one of its parts
        const char* other = nullptr;
        for (auto con : macro_in(*comp, ref, "component").child("connections").children("connection")) {
            std::istringstream words(con.attribute("tags").value());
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

// the file of a macro's component; empty when there is none the index knows
std::string EntityStore::component_path(const pugi::xml_node& macro) const {
    const std::string ref = macro.child("component").attribute("ref").value();
    if (ref.empty()) return {};
    auto c = index_->components.resolve(ref);
    return c && c->exists ? c->path : std::string();
}

// the file of the projectile a gun's macro names, and its name; a launcher's is the missile it is loaded with
std::string EntityStore::shot_path(const pugi::xml_node& macro, std::string* shot) const {
    const std::string name = macro.child("properties").child("bullet").attribute("class").value();
    if (shot) *shot = name;
    if (name.empty()) return {};
    auto m = index_->macros.resolve(name);
    return m && m->exists ? m->path : std::string();
}

static bool has_word(std::string_view words, std::string_view word) {
    while (!words.empty()) {
        const auto end = std::min(words.find(' '), words.size());
        if (words.substr(0, end) == word) return true;
        words.remove_prefix(std::min(words.size(), end + 1));
    }
    return false;
}

// The room inside a ship: a macro of the class dockingbay with <dock storage="1">, hung on one of the ship's connections. Its
// landing pads are docking bays, too, but without `storage`. Its cargo hold is found the same way: a macro of the class storage
constexpr std::string_view kCargoHold = "cargo_hold";  // Field::hangar of the fields that are the hold's
EntityStore::Hangar EntityStore::hangar_of(const pugi::xml_node& ship, std::string_view size, bool with_project, const EditedFiles* files) const {
    for (auto c : ship.child("connections").children("connection")) {
        Hangar h;
        h.name = c.child("macro").attribute("ref").value();
        if (h.name.empty()) continue;
        try {
            if (const auto m = index_->macros.resolve(h.name); m && m->exists) {
                h.path = m->path;
                if (files && files->contains(h.path) && files->at(h.path)) h.macro = macro_element(*files->at(h.path), h.name);
                else if ((with_project ? *game_ : *base_).find(h.path)) h.doc = document(h.path, with_project), h.macro = macro_element(*h.doc, h.name);
            } else if (files)  // made by an earlier change of this edit
                for (auto& [path, doc] : *files)
                    if (doc && own_file(path) && (h.macro = macro_element(*doc, h.name))) {
                        h.path = path;
                        break;
                    }
        } catch (const Error&) {  // (cargo or a pad that does not read is no hangar)
            continue;
        }
        const auto properties = h.macro.child("properties");
        if (size == kCargoHold) {
            if (std::string_view(h.macro.attribute("class").value()) == "storage" && properties.child("cargo")) return h;
        } else if (std::string_view(h.macro.attribute("class").value()) == "dockingbay" && properties.child("dock").attribute("storage").as_bool() &&
            has_word(properties.child("docksize").attribute("tags").value(), size))
            return h;
    }
    return {};
}

static bool has_fields_in(const EntityKind& kind, int part) {
    for (auto& s : kind.sections)
        for (auto& f : s.fields)
            if (f.part == part) return true;
    return false;
}
static bool has_component_fields(const EntityKind& kind) { return has_fields_in(kind, 2); }

static bool is_missile(const pugi::xml_node& shot) { return std::string_view(shot.attribute("class").value()) == "missile"; }

// An imported ship's movements and landing pads are set where it is imported: another import writes them anew. (Its places for equipment are not:
// project_ships and keep_places carry over what was changed)
// "extensions/<folder>", or nothing for the game's own files. A ship imported with X4Kit in another mod has macro and model side by side there; a ship
// that only borrowed an imported cockpit has its macro elsewhere
static std::string_view mod_of(std::string_view path) { return path.starts_with("extensions/") ? path.substr(0, path.find('/', 11)) : std::string_view(); }

// (`ours`: the ship is this project's import; another mod's is changed like any ship)
static bool out_of_reach(const Field& f, std::string_view id, bool ours) { return (f.part == 4 || f.part == 6) && f.fixed_rows && ours && is_own_ware(id); }

// "<source geometry>.ani" where the game has one: its movements are read, and changed, as a document of that name (ship_motion.h)
// Of a model the project brings itself there is only the project's file: it is what is read, compared with and written
const GameFs* EntityStore::motion_files(const std::string& path) const {
    auto has = [&](const GameFs& fs) {
        const auto* vf = fs.find(path);
        return vf && vf->base;
    };
    return has(*base_) ? base_.get() : own_file(path) && has(*game_) ? game_.get() : nullptr;
}

std::shared_ptr<const pugi::xml_document> EntityStore::motions(const pugi::xml_node& component, bool with_project, std::string* path) const {
    const std::string geometry = normalize_path(component.child("source").attribute("geometry").value()), file = geometry + ".ani";
    const auto* fs = geometry.empty() ? nullptr : motion_files(file);
    if (path) *path = fs ? file : "";
    if (!fs) return {};
    with_project |= fs != base_.get();
    const std::pair key(file, with_project);
    {
        std::lock_guard lock(mutex_);
        if (auto it = documents_.find(key); it != documents_.end()) return it->second;
    }
    const auto game = component_tracks(*fs, geometry);
    std::shared_ptr<const pugi::xml_document> doc = motion_document(component, with_project && !same_without_project(file) ? component_tracks(*game_, geometry) : game, game);
    std::lock_guard lock(mutex_);
    return documents_.emplace(key, doc).first->second;
}

std::optional<std::pair<std::string, std::vector<AniTrack>>> EntityStore::motion_tracks(const EntityKind& kind, std::string_view id, const EntityValue& rows, int lang) const {
    for (auto& [path, doc] : edit(kind, id, {{"motions", rows}}, lang))
        if (const auto* fs = doc && path.ends_with(".ani") ? motion_files(path) : nullptr) return std::pair(without_suffix(path), moved_tracks(component_tracks(*fs, without_suffix(path)), *doc));
    return std::nullopt;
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
    for (auto e : {"\\(", "\\)"})  // (written out in the file itself: "TS1 S-Ship \(Test\)")
        for (std::size_t at; (at = name.find(e)) != std::string::npos;) name.erase(at, 1);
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
    return name.empty() ? std::string(row_id(kind, row)) : name;
}

// A number or one of several words as the game takes it: files of mods have "0.75 ", and jobs.xml "class.ship_m" beside "ship_m"
static std::string as_read(const Field& f, std::string raw) {
    if (f.type != FieldType::Number && f.type != FieldType::Integer && f.type != FieldType::Choice) return raw;
    const auto from = raw.find_first_not_of(" \t\r\n");
    if (from == std::string::npos) return {};
    raw = raw.substr(from, raw.find_last_not_of(" \t\r\n") - from + 1);
    const auto known = [&](std::string_view v) { return std::any_of(f.choices.begin(), f.choices.end(), [&](auto& c) { return c.value == v; }); };
    constexpr std::string_view kClass = "class.";
    return raw.starts_with(kClass) && !known(raw) && known(std::string_view(raw).substr(kClass.size())) ? raw.substr(kClass.size()) : raw;
}

std::vector<FieldChoice> EntityStore::choices(const Field& f, int lang) const {
    auto out = f.choices;
    const auto bar = f.found_in.find('|');
    if (bar == std::string::npos) return out;
    const auto path = f.found_in.substr(0, bar);
    if (!game_->find(path)) return out;
    const auto doc = document(path);
    std::map<std::string, std::string> found;  // value -> its name; empty where two places name it otherwise
    for (auto& n : doc->select_nodes(f.found_in.substr(bar + 1).c_str())) {
        const std::string value = as_read(f, n.attribute().value());
        if (value.empty() || std::any_of(out.begin(), out.end(), [&](auto& c) { return c.value == value; })) continue;
        const std::string name = readable(n.parent().attribute("name").value(), lang);
        if (auto [it, fresh] = found.emplace(value, name); !fresh && it->second != name) it->second.clear();
    }
    for (auto& [value, name] : found) out.push_back({value, !name.empty() ? name : value.find('{') != std::string::npos ? readable(value, lang) : value});
    return out;
}

EntityValue EntityStore::value_of(const Field& f, const pugi::xml_node& element, int lang) const {
    EntityValue v;
    if (!element) return v;
    if (f.type == FieldType::Rows) {
        for (auto row : repeated(element, f.path)) {
            if (f.fixed_rows && !f.fixed_rows(row)) continue;
            std::map<std::string, EntityValue> cells;
            for (auto& c : f.columns) cells[c.key] = value_of(c, row, lang);
            v.rows.push_back(std::move(cells));
        }
        v.present = !v.rows.empty();
        return v;
    }
    v.nowhere = !f.within.empty() && repeated(element, f.within).empty();
    auto raw = get_path(element, f.path);
    v.present = raw.has_value();
    v.text = as_read(f, raw.value_or(""));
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

// Rows within a row are not its own: an event holds its answers, a page of settings what other kinds show of its file
bool same_row(const EntityKind& kind, const pugi::xml_node& a, const pugi::xml_node& b) {
    if (!kind.holds_others || !a || !b || same_element(a, b)) return same_element(a, b);
    auto own = [&](const pugi::xml_node& row, pugi::xml_document& out) {
        auto copy = out.append_copy(row);
        const std::string above = (kind.only.empty() ? kind.rows : "/" + std::string(row.name())) + "/";
        for (auto& k : entity_kinds())
            if (k.file == kind.file && k.rows.starts_with(above))
                for (auto& n : copy.select_nodes(k.rows.substr(above.size()).c_str())) n.node().parent().remove_child(n.node());
    };
    pugi::xml_document x, y;
    own(a, x), own(b, y);
    return xml_equal(x.document_element(), y.document_element());
}

}  // namespace

std::shared_ptr<const EntityStore::Bringers> EntityStore::bringers(const EntityKind& kind) const {
    auto element = kind.rows.substr(kind.rows.rfind('/') + 1);
    element = element.substr(0, element.find('['));
    const auto key = std::pair(normalize_path(kind.file), element + "@" + kind.id_attribute);
    {
        std::lock_guard lock(mutex_);
        if (auto it = bringers_.find(key); it != bringers_.end()) return it->second;
    }
    auto out = std::make_shared<Bringers>();
    if (const auto* vf = game_->find(key.first))
        for (auto& p : vf->patches) {
            const auto bytes = game_->read(p);
            pugi::xml_document doc;
            if (!doc.load_buffer(bytes.data(), bytes.size())) continue;
            for (auto add : doc.document_element().children()) {
                if (std::string_view(add.name()) != "add" && std::string_view(doc.document_element().name()) == "diff") continue;  // (<replace> writes one anew that was there)
                const auto take = [&](const pugi::xml_node& n) {
                    if ((element == "*" || element == n.name()) && n.attribute(kind.id_attribute.c_str())) out->emplace(n.attribute(kind.id_attribute.c_str()).value(), p.owner);
                };
                take(add);  // (a file that is no diff: its rows are added)
                for (auto n : add.children()) {
                    take(n);
                    for (auto inner : n.children()) take(inner);
                }
            }
        }
    std::lock_guard lock(mutex_);
    return bringers_.emplace(key, std::move(out)).first->second;
}

bool EntityStore::macro_file(std::string_view path) const {
    return path.ends_with(".xml") && (path.find("/macros/") != path.npos || index_->macros.leads_to(path));
}

bool EntityStore::counts(const EntityKind& kind, const pugi::xml_node& row, const std::string& id) const {
    if (!kind.accept || kind.accept(row)) return true;
    if (!kind.of_mod && kind.classes.empty() && kind.named.empty()) return false;
    const auto from = bringers(kind);
    const auto by = from->find(id);
    if (by == from->end() || by->second.starts_with("ego_dlc_")) return false;
    bool of_another = false;
    for (auto& [file, xpath, among] : kind.named) {
        const auto names = [&](const std::string& what) {
            const auto found = document(file)->select_nodes(what.c_str());
            return std::any_of(found.begin(), found.end(), [&](auto& a) { return id == a.attribute().value(); });
        };
        if (!game_->find(file)) continue;
        if (names(xpath)) return true;
        of_another |= !among.empty() && names(among);
    }
    if (of_another) return false;
    if (kind.of_mod ? kind.of_mod(row) : !kind.named.empty() && by->second == project_) return true;
    if (kind.classes.empty()) return false;
    try {
        const auto at = index_->macros.resolve(id);
        if (!at || !at->exists) return false;
        const auto cls = std::string_view(macro_in(*document(at->path), id).attribute("class").value());
        return std::find(kind.classes.begin(), kind.classes.end(), cls) != kind.classes.end();
    } catch (const Error&) {  // (one that does not read is nothing to pick)
        return false;
    }
}

std::vector<EntitySummary> EntityStore::list(const EntityKind& kind, int lang) const {
    const auto from = bringers(kind);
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
    const EntityKind* above = kind.under.empty() ? nullptr : find_entity_kind(kind.under);
    std::map<std::string, std::string> group_names;
    std::set<std::string> shown;
    std::map<std::string, pugi::xml_node, std::less<>> base_rows;
    if (project)
        for (auto r : rows_of_kind(*base, kind))
            base_rows.emplace(row_id(kind, r), r);
    std::set<std::string> named;  // (what is in use is there to pick, whatever it is called)
    if (const auto* user = kind.first_of.empty() ? nullptr : find_entity_kind(kind.first_of)) {
        std::vector<std::string> keys;
        for (auto& section : user->sections)
            for (auto& f : section.fields)
                if (f.ref == kind.id && f.type == FieldType::Ref) keys.push_back(f.key);
        for (auto& r : table(*user, keys, lang).rows)
            for (auto& v : r.values) named.insert(v.text);
    }
    for (auto row : rows_of_kind(*doc, kind)) {
        std::string id = row_id(kind, row);
        if (id.empty() || (!named.contains(id) && !counts(kind, row, id))) continue;
        EntitySummary s;
        s.id = id;
        s.name = name_of(kind, row, lang);
        if (!kind.group.empty()) s.group = get_path(row, kind.group).value_or("");
        if (kind.group_of) {
            s.group = s.group_name = group_told(kind, row);
        } else if (group_kind && !s.group.empty()) {
            auto [it, fresh] = group_names.try_emplace(s.group);
            if (fresh) {
                auto group_row = referenced(*group_field, *group_kind, s.group);
                if (group_kind->lookup && group_kind->accept && !group_kind->accept(group_row)) it->second = "";  // (a heading without text)
                else it->second = group_row ? name_of(*group_kind, group_row, lang) : s.group;
            }
            s.group_name = it->second;
        } else if (above && !s.group.empty()) {  // (what it stands under, by that one's name)
            auto [it, fresh] = group_names.try_emplace(s.group);
            if (fresh)
                if (const auto parent = find_row(*document(above->file), *above, s.group)) it->second = name_of(*above, parent, lang);
            s.group_name = it->second;
        }
        s.icon = icon_of(kind, row);
        if (const auto& at = kind.macro_ref.empty() ? kind.shows_macro : kind.macro_ref; !at.empty()) s.macro = get_path(row, at).value_or("");
        if (kind.lookup) {
            if (!shown.insert(id).second) continue;  // (gamestarts.xml names its first groups twice)
            for (auto& k : entity_kinds())
                if (!k.lookup && k.file == kind.file && k.rows == kind.rows && (!k.accept || k.accept(row))) {
                    s.kind = k.id;
                    break;
                }
        }
        if (auto it = from->find(id); it != from->end()) s.source = it->second;
        if (project) {
            auto it = base_rows.find(id);
            s.added = it == base_rows.end();
            s.modified = !s.added && !same_row(kind, row, it->second);
        }
        out.push_back(std::move(s));
    }
    if (!kind.first_of.empty()) {
        // then what is called as the game calls them, last what else mods bring
        const auto rest = std::stable_partition(out.begin(), out.end(), [&](auto& s) { return named.contains(s.id); });
        if (kind.accept) {
            std::set<std::string> usual;
            for (auto row : rows_of_kind(*doc, kind))
                if (kind.accept(row)) usual.insert(row_id(kind, row));
            std::stable_partition(rest, out.end(), [&](auto& s) { return usual.contains(s.id); });
        }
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
    else if (kind.group_of) d.summary.group = d.summary.group_name = group_told(kind, row);  // (some choices are for one group; the same as in the list)
    d.summary.added = !base_row;
    d.macro_path = macro_path(kind, row, &d.macro);
    if (!kind.shows_macro.empty()) d.macro = get_path(row, kind.shows_macro).value_or("");
    if (!kind.description.empty())
        if (auto raw = get_path(row, kind.description); raw && !raw->empty()) d.description = readable(*raw, lang);

    std::shared_ptr<const pugi::xml_document> macro_doc, base_macro_doc;
    pugi::xml_node macro, base_macro;
    if (!d.macro_path.empty()) {
        macro_doc = document(d.macro_path);
        macro = macro_element(*macro_doc, d.macro);
        // the project may point the entity at another macro: compare with that macro without the project
        if (base_->opens(d.macro_path)) {
            base_macro_doc = document(d.macro_path, false);
            base_macro = macro_element(*base_macro_doc, d.macro);
        }
    }
    d.summary.icon = icon_of(kind, row);
    std::shared_ptr<const pugi::xml_document> component_doc, base_component_doc;
    pugi::xml_node component, base_component;
    if (macro && has_component_fields(kind))
        try {
            const std::string ref = macro.child("component").attribute("ref").value();
            d.component_path = component_path(macro);
            // (a ship of the game with an imported cockpit: its component belongs to that import)
            if (is_own_ware(ref) && !own_file(d.macro_path) && mod_of(d.macro_path) != mod_of(d.component_path)) d.component_path.clear();
            if (!d.component_path.empty()) {
                component_doc = document(d.component_path);
                component = find_component(*component_doc, ref);
                const auto base_path = component_path(base_macro);
                if (!base_path.empty() && base_->opens(base_path)) {
                    base_component_doc = document(base_path, false);
                    base_component = find_component(*base_component_doc, base_macro.child("component").attribute("ref").value());
                }
            }
        } catch (const Error&) {  // (a component that does not read costs its fields, not the page)
            d.component_path.clear();
        }
    std::shared_ptr<const pugi::xml_document> shot_doc, base_shot_doc;
    pugi::xml_node shot, base_shot;
    if (macro && has_fields_in(kind, 3))
        try {
            d.shot_path = shot_path(macro, &d.shot);
            if (!d.shot_path.empty()) {
                shot_doc = document(d.shot_path);
                shot = macro_element(*shot_doc, d.shot);
                std::string name;
                if (const auto path = shot_path(base_macro, &name); !path.empty() && base_->opens(path)) {
                    base_shot_doc = document(path, false);
                    base_shot = macro_element(*base_shot_doc, name);
                }
            }
        } catch (const Error&) {  // (likewise)
            d.shot_path.clear();
        }
    std::shared_ptr<const pugi::xml_document> motion, base_motion;
    if (component && has_fields_in(kind, 4)) motion = motions(component, true, &d.motion_path), base_motion = motions(component, false);
    std::shared_ptr<const pugi::xml_document> pads, base_pads;
    if (component && has_fields_in(kind, 6)) {
        pads = pads_of(macro, component);
        if (base_component) base_pads = pads_of(base_macro, base_component, false);
    }
    std::map<std::string, std::pair<Hangar, Hangar>> hangars;  // by size: with the project, without
    if (macro)
        for (auto& s : kind.sections)
            for (auto& f : s.fields)
                if (f.part == 5) hangars.try_emplace(f.hangar, hangar_of(macro, f.hangar, true), base_macro ? hangar_of(base_macro, f.hangar, false) : Hangar());
    for (auto& [size, h] : hangars) d.summary.modified |= base_row && base_macro && !same_element(h.first.macro, h.second.macro);
    if (motion && base_motion && base_row && !same_element(motion->document_element(), base_motion->document_element())) d.summary.modified = true;
    d.summary.modified |= base_row && (!same_row(kind, row, base_row) || !same_element(macro, base_macro) || !same_element(component, base_component) || !same_element(shot, base_shot));

    for (auto& s : kind.sections)
        for (auto& f : s.fields) {
            if (out_of_reach(f, id, !base_row)) continue;
            if (f.part == 4) {
                d.values[f.key] = value_of(f, motion ? motion->document_element() : pugi::xml_node(), lang);
                if (base_row) d.game_values[f.key] = value_of(f, base_motion ? base_motion->document_element() : pugi::xml_node(), lang);
                continue;
            }
            if (f.part == 6) {
                d.values[f.key] = value_of(f, pads ? pads->document_element() : pugi::xml_node(), lang);
                if (base_row) d.game_values[f.key] = value_of(f, base_pads ? base_pads->document_element() : pugi::xml_node(), lang);
                continue;
            }
            if (f.part == 5) {
                d.values[f.key] = value_of(f, hangars[f.hangar].first.macro, lang);
                if (base_row) d.game_values[f.key] = value_of(f, hangars[f.hangar].second.macro, lang);
                continue;
            }
            d.values[f.key] = value_of(f, f.part == 3 ? shot : f.part == 2 ? component : f.part == 1 ? macro : row, lang);
            if (base_row) d.game_values[f.key] = value_of(f, f.part == 3 ? base_shot : f.part == 2 ? base_component : f.part == 1 ? base_macro : base_row, lang);
        }
    return d;
}

std::vector<EntitySummary> EntityStore::same_shot(const EntityKind& kind, std::string_view id, int lang) const {
    std::vector<EntitySummary> out;
    if (!has_fields_in(kind, 3)) return out;
    const auto doc = document(kind.file);
    auto shot_of = [&](const pugi::xml_node& row, std::string* file) -> std::string {
        std::string macro, shot;
        const auto path = macro_path(kind, row, &macro);
        if (path.empty()) return {};
        try {
            const auto macro_doc = document(path);
            if (shot_path(macro_element(*macro_doc, macro), &shot).empty()) return {};
        } catch (const Error&) {  // (one that does not read fires nothing)
            return {};
        }
        if (file) *file = path;
        return lower_ascii(shot);
    };
    std::string file;
    const auto mine = shot_of(find_row(*doc, kind, id), &file);
    if (mine.empty()) return out;
    const auto m = index_->macros.resolve(mine);
    if (own_file(file) && m && !own_file(m->path)) {
        const auto shot_doc = document(m->path);
        if (!is_missile(macro_element(*shot_doc, mine))) return out;  // (shot_to_edit)
    }
    for (auto row : rows_of_kind(*doc, kind)) {
        const std::string other = row_id(kind, row);
        if (other.empty() || other == id || (kind.accept && !kind.accept(row)) || shot_of(row, nullptr) != mine) continue;
        EntitySummary s;
        s.id = other;
        s.name = name_of(kind, row, lang);
        out.push_back(std::move(s));
    }
    return out;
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
        std::map<std::string, pugi::xml_node, std::less<>> rows;
        for (auto r : rows_of_kind(d, kind))
            rows.emplace(row_id(kind, r), r);
        return rows;
    };
    const auto doc = document(kind.file), base_doc = document(kind.file, false);
    const auto now = rows_of(*doc), before = rows_of(*base_doc);
    const bool macros = std::any_of(t.fields.begin(), t.fields.end(), [](auto f) { return f->part >= 1; });
    const bool components = std::any_of(t.fields.begin(), t.fields.end(), [](auto f) { return f->part == 2; });
    const bool shots = std::any_of(t.fields.begin(), t.fields.end(), [](auto f) { return f->part == 3; });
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
                if (base != before.end() && base_->opens(path)) {
                    base_macro_doc = document(path, false);
                    base_macro = macro_element(*base_macro_doc, name);
                }
            }
        } catch (const Error&) {
            // a macro file that cannot be read leaves its cells empty, not the table
        }
        std::shared_ptr<const pugi::xml_document> component_docs[2];
        pugi::xml_node component, base_component;
        if (components) try {
            auto load = [&](const pugi::xml_node& m, bool project) {
                const auto path = component_path(m);
                if (path.empty() || !(project ? game_ : base_)->find(path)) return pugi::xml_node();
                component_docs[project] = document(path, project);
                return find_component(*component_docs[project], m.child("component").attribute("ref").value());
            };
            component = load(macro, true);
            base_component = load(base_macro, false);
        } catch (const Error&) {  // (likewise)
        }
        std::shared_ptr<const pugi::xml_document> shot_docs[2];
        pugi::xml_node shot, base_shot;
        if (shots) try {
            auto load = [&](const pugi::xml_node& m, bool project) {
                std::string name;
                const auto path = shot_path(m, &name);
                if (path.empty() || !(project ? game_ : base_)->find(path)) return pugi::xml_node();
                shot_docs[project] = document(path, project);
                return pugi::xml_node(macro_element(*shot_docs[project], name));
            };
            shot = load(macro, true);
            base_shot = load(base_macro, false);
        } catch (const Error&) {  // (likewise)
        }
        if (macro && base_macro && !out.summary.added) out.summary.modified |= !same_element(macro, base_macro) || (shots && !same_element(shot, base_shot));
        for (auto f : t.fields) {
            if (f->part == 5) {
                const auto hangar = hangar_of(macro, f->hangar, true), was = hangar_of(base_macro, f->hangar, false);
                out.values.push_back(value(*f, hangar.macro));
                if (base != before.end()) out.game.push_back(value(*f, was.macro));
                continue;
            }
            out.values.push_back(value(*f, f->part == 3 ? shot : f->part == 2 ? component : f->part == 1 ? macro : row));
            if (base != before.end()) out.game.push_back(value(*f, f->part == 3 ? base_shot : f->part == 2 ? base_component : f->part == 1 ? base_macro : base->second));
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

// the number as the form shows it: "12.5 %" for 0.125 of a Field::percent; empty: no number or no percentage
std::string percent_text(const Field& f, std::string_view text) {
    const auto n = f.percent ? number(text) : std::nullopt;
    return n ? std::format("{} %", std::round(*n * 1e8) / 1e6) : std::string();
}

void check_value(const Field& f, const EntityValue& v) {
    if (v.text.empty()) return;  // cleared: the attribute goes
    const std::string part = percent_text(f, v.text), shown = part.empty() ? v.text.substr(0, 80) : part;
    auto limit = [&](double n) { return f.percent ? percent_text(f, std::format("{}", n)) : std::format("{}", n); };
    auto bad = [&](Message why) { throw MessageError(std::move(why), f.key); };
    if (f.type == FieldType::Number || f.type == FieldType::Integer) {
        auto n = number(v.text);
        if (!n) bad({L("%1 is not a number."), {shown}});
        if (f.type == FieldType::Integer && std::floor(*n) != *n) bad({L("%1 is not a whole number."), {shown}});
        if (*n < f.min) bad({L("%1 is too small: the least is %2."), {shown, limit(f.min)}});
        if (*n > f.max) bad({L("%1 is too large: the most is %2."), {shown, limit(f.max)}});
    } else if (f.type == FieldType::Bool) {
        if (v.text != "0" && v.text != "1" && v.text != "true" && v.text != "false") bad({L("%1 is neither yes nor no."), {shown}});
    } else if (f.quoted && !(v.text.size() > 2 && v.text.front() == '\'' && v.text.find('\'', 1) == v.text.size() - 1)) {
        throw Error(f.key + ": the script writes this name between ': '" + shown + "'");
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
                     const std::function<std::string(const std::string& current, const EntityValue& value)>& name) {
    auto steps = parse_steps(f.path);
    if (steps.empty() || f.columns.empty()) throw Error(f.key + ": bad description");
    if (v.rows.empty() && repeated(element, f.path).empty()) return;
    auto parent = rows_parent(element, steps);
    const std::string tag = steps.back().name;
    auto key_of = [&](const pugi::xml_node& n) { return get_path(n, f.columns[0].path).value_or(""); };
    std::vector<pugi::xml_node> old;
    for (auto c : parent.children())
        if (is_row(c, steps.back())) old.push_back(c);
    std::vector<char> used(old.size(), 0);
    const bool aligned = f.columns[0].type == FieldType::Tags;
    const auto places = aligned ? align_rows(f, old, v.rows) : std::vector<int>();
    pugi::xml_node last;
    for (std::size_t index = 0; index < v.rows.size(); ++index) {
        auto& row = v.rows[index];
        auto key_cell = row.find(f.columns[0].key);
        const std::string key = key_cell == row.end() ? "" : f.columns[0].type == FieldType::Name && !key_cell->second.from.empty() ? key_cell->second.from : key_cell->second.text;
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
            if (key.empty() && !known) throw MessageError({L("The list has a row without an entry: choose one, or take the row out."), {}}, f.key);
            // A key may stand twice (factions.xml: a licence of its own and one of the same type granted to it): the row
            // that is still as it was keeps its element, so that taking out the first does not turn it into the second
            auto unchanged = [&](std::size_t i, auto& r) {
                return key_of(old[i]) == key && std::all_of(f.columns.begin(), f.columns.end(), [&](auto& c) {
                    auto cell = r.find(c.key);
                    return c.type == FieldType::Rows || cell == r.end() || as_read(c, get_path(old[i], c.path).value_or("")) == cell->second.text;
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
        const bool made = !target;
        if (!target) target = last ? parent.insert_child_after(tag.c_str(), last) : insert_in_order(parent, tag.c_str(), kind);
        if (!target) target = parent.append_child(tag.c_str());
        if (made && !steps.back().attr.empty() && !steps.back().has) target.append_attribute(steps.back().attr.c_str()).set_value(steps.back().value.c_str());
        if (made && !f.along.empty())
            if (const auto beside = parent.find_child([&](const pugi::xml_node& n) { return n != target && n.attribute(f.along.c_str()); }))
                target.append_attribute(f.along.c_str()).set_value(beside.attribute(f.along.c_str()).value());
        for (auto& c : f.columns) {
            auto cell = row.find(c.key);
            if (cell == row.end()) continue;
            if (!cleared(c, cell->second)) make_way(target, c, kind);
            if (c.type == FieldType::Rows) set_rows(target, c, cell->second, kind, name);
            else if (c.type == FieldType::Name) {
                // a row's name is shown, not edited here, unless the page sent a new readable text
                if (cell->second.voice.empty() && (!cell->second.display.empty() || cell->second.text.empty())) continue;
                if (!cell->second.voice.empty() || !is_reference(cell->second.text))
                    set_path(target, c.path, name(get_path(target, c.path).value_or(""), cell->second));
            } else {
                // (what stands there already is never refused: a list is sent whole, with rows nobody touched)
                if (as_read(c, get_path(target, c.path).value_or("")) == cell->second.text) continue;
                check_value(c, cell->second);
                set_path(target, c.path, cell->second.text);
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

std::string EntityStore::set_name(EditedFiles& files, const std::string& current, const std::string& text, int lang, const std::vector<pugi::xml_node>& whose) const {
    const DocumentSource source = [this](const std::string& path, bool with_project) { return document(path, with_project); };
    // a copy names the same description as what it was made from, until one of the two gets another
    if (const auto key = parse_text_ref(current); key && !whose.empty() && (key->page == project_text_page(source, project_) || key->page == project_voice_page(source, project_))) {
        TextUses here;
        for (auto& n : whose) count_text_uses(n, here);
        const auto all = project_text_uses(*game_, project_);
        const auto n = all.find(*key);
        return change_project_text(files, source, *game_, project_, current, escape_text(text), lang, n != all.end() && n->second > here[*key]);
    }
    const auto ref = write_project_text(files, source, project_, current, escape_text(text), lang, game_.get());
    // A new text of the mod in place of the game's (or another mod's): it keeps that one's wording in every other
    // language, so that changing the German name leaves the French one as it was. A text of the mod's own keeps its own.
    if (ref != current && texts_)
        if (auto key = parse_text_ref(current))
            for (int other : TextDb::languages(*game_)) {
                if (other == lang) continue;
                // (a mod with one file for every language stays one: files for the others beside it would have to hold all its texts)
                const auto* vf = game_->find(TextDb::path_for(other));
                if (vf && std::any_of(vf->patches.begin(), vf->patches.end(), [&](auto& p) { return p.owner == project_ && GameFs::any_language(p); })) continue;
                auto db = texts_(other);
                if (const std::string* raw = db ? db->raw(*key) : nullptr; raw && !raw->empty())
                    write_project_text(files, source, project_, ref, *raw, other);
            }
    return ref;
}

// The game finds a page's recordings by sounds named after it, "<page>_normal" and "<page>_comm" (docs/formats/text.md): made like
// those of the ships' names. Without them a page of the mod stays silent
static constexpr std::string_view kSoundLibrary = "libraries/sound_library.xml";
static void add_page_sounds(EditedFiles& files, const EntityStore& store, std::uint32_t page) {
    if (!store.exists(std::string(kSoundLibrary))) return;
    auto root = editable(files, store, std::string(kSoundLibrary)).document_element();
    for (const char* kind : {"normal", "comm"}) {
        const auto id = std::format("{}_{}", page, kind);
        if (root.find_child_by_attribute("sound", "id", id.c_str())) continue;
        auto like = root.find_child_by_attribute("sound", "id", (std::string("20101_") + kind).c_str());
        auto s = like ? root.append_copy(like) : root.append_child("sound");
        if (!like) {
            s.append_attribute("id"), s.append_child("sample").append_attribute("start");
            for (auto [name, value] : {std::pair("repeat", "1"), std::pair("is3d", "1"), std::pair("preload", "0")}) s.append_attribute(name).set_value(value);
        }
        s.attribute("id").set_value(id.c_str());
        s.remove_attribute("description");
        for (auto sample : s.children("sample")) sample.attribute("start").set_value(std::format("voice\\{}\\normal", page).c_str());
    }
}

std::string EntityStore::set_spoken(EditedFiles& files, const std::string& current, const EntityValue& value, int lang, const std::vector<pugi::xml_node>& whose, bool in_place) const {
    const DocumentSource source = [this](const std::string& path, bool with_project) { return document(path, with_project); };
    const bool typed = !value.text.empty() && !is_reference(value.text);
    const std::string from = typed ? current : value.text;
    const bool records = std::any_of(value.voice.begin(), value.voice.end(), [](auto& v) { return !v.second.empty(); });
    auto key = parse_text_ref(from);
    // what already is the entity's alone, and what the game says of its own entity, keep their text
    bool stays = false;
    if (key && key->page == project_voice_page(source, project_)) {
        TextUses here;
        for (auto& n : whose) count_text_uses(n, here);
        const auto all = project_text_uses(*game_, project_);
        const auto n = all.find(*key);
        stays = n == all.end() || n->second <= here[*key];
    } else if (key && in_place && !typed && texts_) {
        const auto english = texts_(kEnglish);
        stays = english && english->voiced(key->page);
    }
    std::string ref = value.text;
    if (stays || !records) {
        if (typed) ref = set_name(files, current, value.text, lang, whose);
    } else {
        // (a text put together of several, or on a page the game does not speak, has no recording: the words move to one that has)
        const auto words = typed ? value.text : readable(from, lang);
        if (words.find_first_not_of(" \t\r\n") == std::string::npos) throw MessageError({L("A recording needs a name: the game says it in place of the name."), {}});
        ref = write_project_text(files, source, project_, "", escape_text(words), lang, game_.get(), true);
        if (!from.empty() && texts_)
            for (int other : TextDb::languages(*game_)) {
                if (other == lang) continue;
                const auto* vf = game_->find(TextDb::path_for(other));
                if (vf && std::any_of(vf->patches.begin(), vf->patches.end(), [&](auto& p) { return p.owner == project_ && GameFs::any_language(p); })) continue;
                if (const auto said = readable(from, other); !said.empty()) write_project_text(files, source, project_, ref, escape_text(said), other);
            }
        key = parse_text_ref(ref);
    }
    if (key && (stays || records || !typed))
        for (auto& [spoken, sound] : value.voice) {
            auto doc = std::make_unique<pugi::xml_document>();
            auto n = doc->append_child("voice");
            if (!sound.empty()) n.append_attribute("sound").set_value(to_base64(sound).c_str());
            if (!sound.empty() && key->page == project_voice_page(source, project_)) add_page_sounds(files, *this, key->page);
            files[recording_path({spoken, key->page, key->id})] = std::move(doc);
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
    if (a.text != b.text || a.rows.size() != b.rows.size() || !a.voice.empty() || !b.voice.empty()) return false;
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
    if (!steps.empty() && (f.type == FieldType::Rows || steps.back().attribute || steps.back().text || steps.back().angles || steps.back().named)) steps.pop_back();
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
    auto ours = [&](const pugi::xml_node& n) { return n.type() == pugi::node_element && (tag == "*" || tag == n.name()); };  // ("*": an effect is an element of its own name)
    if (from && from.find_child(ours)) make_way(element, f, kind);
    for (auto& s : way_to(f)) parent = child(parent, s);
    if (!parent) return;
    while (auto n = parent.find_child(ours)) parent.remove_child(n);
    // (the only one of its name is the same element, changed or not: a new price must not send the recipes in front of it)
    auto alone = [](const pugi::xml_node& in, const pugi::xml_node& n) { return in.child(n.name()) == n && !n.next_sibling(n.name()); };
    pugi::xml_node last;
    for (auto b : from.children()) {
        if (ours(b)) {
            last = last ? parent.insert_copy_after(b, last) : parent.prepend_copy(b);
            continue;
        }
        for (auto c = last ? last.next_sibling() : parent.first_child(); c; c = c.next_sibling())
            if (c.type() == b.type() && std::string_view(c.name()) == b.name() && (xml_equal(c, b) || (b.type() == pugi::node_element && alone(from, b) && alone(parent, c)))) {
                last = c;
                break;
            }
    }
}

}  // namespace

// The component element to change for a macro. One the project copied (duplicate) still shares the original's component:
// it gets its own first, named as itself, so that the original stays as it is
pugi::xml_node EntityStore::component_to_edit(EditedFiles& files, const std::string& macro_file, const std::string& macro_name) const {
    auto shown = macro_element(files.contains(macro_file) ? *files.at(macro_file) : *document(macro_file), macro_name);
    std::string ref = shown.child("component").attribute("ref").value();
    const auto found = index_->components.resolve(ref);
    const std::string own = macro_name.ends_with("_macro") ? macro_name.substr(0, macro_name.size() - 6) : macro_name + "_component";
    if (own_file(macro_file) && lower_ascii(ref) != lower_ascii(own)) {
        // (another change of this edit may have made it already)
        std::string path = macro_file.substr(0, macro_file.rfind('/') + 1);
        if (path.ends_with("/macros/")) path.resize(path.size() - 7);
        path += lower_ascii(own) + ".xml";
        if (index_->components.resolve(own) || files.contains(path)) throw MessageError({kExists, {own}});
        if (!found || !found->exists) throw Error(macro_name + " has no component");
        const auto source = document(found->path);
        const auto from = find_component(*source, ref);
        if (!from) throw Error("component " + ref + " is not in " + found->path);
        auto doc = std::make_unique<pugi::xml_document>();
        auto made = doc->append_child("components").append_copy(from);
        made.attribute("name").set_value(own.c_str());
        files[path] = std::move(doc);
        macro_element(editable(files, *this, macro_file), macro_name).child("component").attribute("ref").set_value(own.c_str());
        auto entry = editable(files, *this, "index/components.xml").document_element().append_child("entry");
        entry.append_attribute("name").set_value(own.c_str());
        std::string value = path.substr(0, path.size() - 4);
        std::replace(value.begin(), value.end(), '/', '\\');
        entry.append_attribute("value").set_value(value.c_str());
        return made;
    }
    std::string path = found && found->exists ? found->path : std::string();
    if (path.empty())  // made by an earlier change of this edit
        for (auto& [p, doc] : files)
            if (doc && own_file(p) && find_component(*doc, ref)) return find_component(*doc, ref);
    if (path.empty()) throw Error(macro_name + " has no component");
    if (is_own_ware(ref) && !own_file(macro_file) && mod_of(macro_file) != mod_of(path)) throw MessageError({L("The cockpit of %1 is an imported one: change it there."), {macro_name}});
    auto element = find_component(editable(files, *this, path), ref);
    if (!element) throw Error("component " + ref + " is not in " + path);
    return element;
}

// The projectile to change for a gun's macro. A gun the project copied still fires the original's: it gets its own first.
// A missile stays shared: it is a ware that a launcher is loaded with, not a part of it
pugi::xml_node EntityStore::shot_to_edit(EditedFiles& files, const std::string& macro_file, const std::string& macro_name, bool own_one) const {
    auto shown = macro_element(files.contains(macro_file) ? *files.at(macro_file) : *document(macro_file), macro_name);
    std::string shot;
    const auto path = shot_path(shown, &shot);
    if (path.empty()) throw Error(macro_name + " has no projectile");
    if (own_file(macro_file) && (own_one || !own_file(path))) {
        const auto source = document(path);
        const auto from = macro_element(*source, shot);
        if (!from) throw Error("macro " + shot + " is not in " + path);
        if (!is_missile(from)) {
            const std::string own = "bullet_" + macro_name;
            std::string folder = path.substr(0, path.rfind('/') + 1);
            if (folder.starts_with("extensions/")) folder = folder.substr(std::min(folder.size(), folder.find('/', 11) + 1));
            const std::string file = "extensions/" + normalize_path(project_dir()) + "/" + folder + lower_ascii(own) + ".xml";
            if (index_->macros.resolve(own) || files.contains(file)) throw MessageError({kExists, {own}});
            auto doc = std::make_unique<pugi::xml_document>();
            auto made = doc->append_child("macros").append_copy(from);
            made.attribute("name").set_value(own.c_str());
            files[file] = std::move(doc);
            macro_element(editable(files, *this, macro_file), macro_name).child("properties").child("bullet").attribute("class").set_value(own.c_str());
            auto entry = editable(files, *this, "index/macros.xml").document_element().append_child("entry");
            entry.append_attribute("name").set_value(own.c_str());
            std::string value = file.substr(0, file.size() - 4);
            std::replace(value.begin(), value.end(), '/', '\\');
            entry.append_attribute("value").set_value(value.c_str());
            return made;
        }
    }
    auto element = macro_element(editable(files, *this, path), shot);
    if (!element) throw Error("macro " + shot + " is not in " + path);
    return element;
}

void EntityStore::own_macros(const EditedFiles* files, const std::function<bool(const pugi::xml_node&)>& each) const {
    auto walk = [&](const pugi::xml_document& doc) {
        for (auto m : doc.document_element().children("macro"))
            if (!each(m)) return false;
        return true;
    };
    for (auto& [path, vf] : game_->files()) {
        if (!macro_file(path) || (files && files->contains(path))) continue;
        if (!own_file(path) && std::none_of(vf.patches.begin(), vf.patches.end(), [&](auto& p) { return p.owner == project_; })) continue;
        if (!walk(*document(path))) return;
    }
    if (files)
        for (auto& [path, doc] : *files)
            if (doc && macro_file(path) && !walk(*doc)) return;
}

bool EntityStore::hangar_in_use(std::string_view name, std::string_view but_for_ship) const {
    bool used = false;
    try {
        own_macros(nullptr, [&](const pugi::xml_node& m) {
            if (lower_ascii(m.attribute("name").value()) == lower_ascii(but_for_ship)) return true;
            for (auto c : m.child("connections").children("connection"))
                used |= lower_ascii(c.child("macro").attribute("ref").value()) == lower_ascii(name);
            return !used;
        });
    } catch (const Error&) {  // (who may use it cannot be told: better one file too many)
        return true;
    }
    return used;
}

// A savegame names the macro of each ship's hold, so a hold of its own reaches only ships built afterwards. Changed where it is, it
// reaches all of them, and that is right as long as no other ship has it (215 of the game's 230)
bool EntityStore::hold_shared(const EditedFiles& files, std::string_view name, std::string_view but_for_ship) const {
    const auto hold = lower_ascii(name), ship = lower_ascii(but_for_ship);
    auto has = [&](const pugi::xml_document& doc) {
        for (auto m : doc.document_element().children("macro")) {
            if (!std::string_view(m.attribute("class").value()).starts_with("ship_") || lower_ascii(m.attribute("name").value()) == ship) continue;
            for (auto c : m.child("connections").children("connection"))
                if (lower_ascii(c.child("macro").attribute("ref").value()) == hold) return true;
        }
        return false;
    };
    for (auto& [path, doc] : files)
        if (doc && macro_file(path) && has(*doc)) return true;
    for (auto& [path, vf] : game_->files()) {
        if (!path.ends_with(".xml") || files.contains(path) || (path.find("/macros/ship_") == path.npos && !(macro_file(path) && of_a_mod(*game_, path)))) continue;
        try {
            if (has(*document(path))) return true;
        } catch (const Error&) {  // (one that does not read shares nothing)
        }
    }
    return false;
}

constexpr std::string_view kPadPlace = kOwnPad, kHangarPlace = "con_x4kithangar_";  // (not "con_x4kit_": those are the rows of `mounts`)

// the connection of a hangar that X4Kit gave the ship
static pugi::xml_node given_hangar(const pugi::xml_node& ship, std::string_view hangar) {
    return ship.child("connections").find_child([&](pugi::xml_node c) {
        return std::string_view(c.attribute("ref").value()).starts_with(kHangarPlace) && hangar == c.child("macro").attribute("ref").value();
    });
}

static std::string point_text(const std::array<float, 3>& p) {
    std::string out;
    for (float v : p) out += std::format("{}{}", out.empty() ? "" : " ", std::round(v * 1000) / 1000 + 0.0f);
    return out;
}
static std::array<float, 3> point_of(const std::string& text) {
    std::array<float, 3> p{};
    std::istringstream in(text);
    std::string more;
    in.imbue(std::locale::classic());
    if (!(in >> p[0] >> p[1] >> p[2]) || in >> more || std::any_of(p.begin(), p.end(), [](float v) { return !std::isfinite(v) || std::abs(v) > 10000; }))
        throw Error("\"" + text + "\" is no point: three numbers in metres, up to 10000");
    return p;
}
static std::vector<std::array<float, 3>> path_of(const std::string& text) {
    std::vector<std::array<float, 3>> out;
    std::istringstream in(text);
    for (std::string part; std::getline(in, part, ',');) out.push_back(point_of(part));
    if (out.size() == 1 || out.size() > 50) throw Error("a flight path has 2 to 50 points");
    return out;
}
static std::string path_text(const std::vector<std::array<float, 3>>& path) {
    std::string out;
    for (auto& p : path) out += (out.empty() ? "" : ", ") + point_text(p);
    return out;
}
static std::string trimmed(const std::string& s) {
    const auto a = s.find_first_not_of(" \t\r\n");
    return a == s.npos ? std::string() : s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}
// a cell with an entry for each landing place or path, and back; the empty ones at its end go unsaid
static std::vector<std::string> cell_parts(const std::string& cell, std::size_t count) {
    std::vector<std::string> out;
    for (std::size_t from = 0; from <= cell.size();) {
        const auto end = std::min(cell.find(';', from), cell.size());
        out.push_back(trimmed(cell.substr(from, end - from)));
        from = end + 1;
    }
    while (out.size() > count && out.back().empty()) out.pop_back();
    if (out.size() > count) throw Error(std::format("\"{}\" has {} entries, the pad takes {}", cell, out.size(), count));
    out.resize(count);
    return out;
}
static std::string cell_of(std::vector<std::string> parts) {
    while (!parts.empty() && parts.back().empty()) parts.pop_back();
    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) out += (i ? "; " : "") + parts[i];
    return out;
}
static bool same_spot(const std::array<float, 3>& a, const std::array<float, 3>& b) {  // (turned to and fro, single precision, points a kilometre out)
    for (int k = 0; k < 3; ++k)
        if (std::abs(a[k] - b[k]) > 0.005f) return false;
    return true;
}
static bool same_way(const std::vector<std::array<float, 3>>& a, const std::vector<std::array<float, 3>>& b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), same_spot);
}
// written alike, without what the pad has anyway
static EntityStore::PadPoints tidy_points(const LandingPad& pad, const EntityStore::PadPoints& p) {
    auto line = cell_parts(p.line, pad.bays.size()), leave = cell_parts(p.leave, pad.bays.size()), path = cell_parts(p.path, pad.groups.size());
    for (std::size_t i = 0; i < pad.bays.size(); ++i) {
        auto& bay = pad.bays[i];
        if (!bay.points && !(line[i].empty() && leave[i].empty())) throw Error(pad.macro + std::format(": landing place {} has no points that could be changed", i + 1));
        for (auto [text, was] : {std::pair(&line[i], &bay.from), std::pair(&leave[i], &bay.leave)})
            if (!text->empty()) *text = same_spot(point_of(*text), *was) ? std::string() : point_text(point_of(*text));
    }
    for (std::size_t i = 0; i < path.size(); ++i)
        if (!path[i].empty()) path[i] = i < pad.paths.size() && same_way(path_of(path[i]), pad.paths[i]) ? std::string() : path_text(path_of(path[i]));
    return {cell_of(line), cell_of(leave), cell_of(path)};
}
constexpr std::string_view kPathGroup = "x4kit_path";  // of places without a group that get a path: the scripts look for the one of the bay's group
static pugi::xml_node bay_at(const pugi::xml_node& pad, std::string_view ref) {  // the <macro> that hangs there
    return pad.child("connections").find_child_by_attribute("connection", "ref", std::string(ref).c_str()).child("macro");
}
static pugi::xml_node tagged(const pugi::xml_node& component, std::string_view tag) {
    return component.child("connections").find_child([&](pugi::xml_node c) {
        const auto have = words(c.attribute("tags").value());
        return std::find(have.begin(), have.end(), tag) != have.end();
    });
}

std::shared_ptr<const pugi::xml_document> EntityStore::pads_of(const pugi::xml_node& ship, const pugi::xml_node& component, bool with_project) const {
    auto out = std::make_shared<pugi::xml_document>();
    auto pads = out->append_child("pads");
    const auto places = component.child("connections");
    std::set<std::string> seen;
    for (auto c : ship.child("connections").children("connection")) {
        const std::string name = c.attribute("ref").value(), macro = c.child("macro").attribute("ref").value();
        if (name.empty() || macro.empty()) continue;
        try {
            const auto m = find_macro(*game_, *index_, macro);
            if (!m || m->info.cls != "dockarea") continue;
        } catch (const Error&) {  // (one that does not read is none)
            continue;
        }
        const auto place = places.find_child([&](pugi::xml_node p) { return lower_ascii(p.attribute("name").value()) == lower_ascii(name); });
        if (!place || !seen.insert(lower_ascii(name)).second) continue;
        auto pad = pads.append_child("pad");
        pad.append_attribute("name").set_value(place.attribute("name").value());
        const std::string original = pad_original(macro);
        pad.append_attribute("macro").set_value(original.c_str());
        pad.append_attribute("hung").set_value(macro.c_str());
        if (auto offset = place.child("offset")) pad.append_copy(offset);
        try {
            const auto points = points_of(macro, with_project);
            for (auto& [key, text] : {std::pair("line", &points.line), std::pair("leave", &points.leave), std::pair("path", &points.path)})
                if (!text->empty()) pad.append_attribute(key).set_value(text->c_str());
            if (macro == original && !points.empty()) pad.append_attribute("whole").set_value("1");
        } catch (const Error&) {}  // (one that does not read: as the pad has it)
    }
    return out;
}

// other points stand in copies of the bays, other paths in a copy of the pad's component
EntityStore::PadPoints EntityStore::points_of(const std::string& macro, bool with_project) const {
    const auto at = index_->macros.resolve(macro);
    if (!at || !at->exists || (!with_project && !base_->opens(at->path))) return {};
    const auto doc = document(at->path, with_project);
    const auto hangs = macro_element(*doc, macro);
    const std::string area = hangs.child("component").attribute("ref").value();
    bool copied = area.find(kPadCopy) != area.npos;
    for (auto c : hangs.child("connections").children("connection")) copied |= std::string_view(c.child("macro").attribute("ref").value()).find(kPadCopy) != std::string_view::npos;
    if (!copied) return {};
    const auto known = load_pad(*game_, *index_, pad_original(macro));
    std::vector<std::string> line(known.bays.size()), leave(known.bays.size()), path(known.groups.size());
    for (std::size_t i = 0; i < known.bays.size(); ++i) {
        const std::string bay = bay_at(hangs, known.bays[i].ref).attribute("ref").value();
        const auto bay_file = index_->macros.resolve(bay);
        if (bay.find(kPadCopy) == bay.npos || !bay_file || !bay_file->exists) continue;
        const auto bay_doc = document(bay_file->path);
        const auto element = macro_element(*bay_doc, bay);
        const auto model = document(component_path(element));
        const auto inner = find_component(*model, element.child("component").attribute("ref").value());
        for (auto [text, tag] : {std::pair(&line[i], "todock"), std::pair(&leave[i], "launchpos")}) {
            const auto p = tagged(inner, tag).child("offset").child("position");
            *text = point_text(known.bays[i].frame.apply({p.attribute("x").as_float(), p.attribute("y").as_float(), p.attribute("z").as_float()}));
        }
    }
    if (area.find(kPadCopy) != area.npos) {
        const auto component = document(component_path(hangs));
        for (auto& way : dock_paths(find_component(*component, area))) {
            const std::string group = way[0].attribute("group").value();
            for (std::size_t i = 0; i < path.size(); ++i) {
                if (!path[i].empty() || group != (known.groups[i].empty() && i >= known.paths.size() ? kPathGroup : known.groups[i])) continue;
                auto points = path_points(way);
                for (auto& p : points) p = known.joint.inverse().apply(p);
                path[i] = path_text(points);
                break;
            }
        }
    }
    return tidy_points(known, {cell_of(line), cell_of(leave), cell_of(path)});
}

bool EntityStore::has_pad(const std::string& pad) const { return !load_pad(*game_, *index_, pad).macro.empty(); }

EntityStore::PadPoints EntityStore::pad_points(const std::string& pad) const {
    if (load_pad(*game_, *index_, pad).macro.empty()) throw Error(pad + " is no landing pad");
    return points_of(pad);
}

EditedFiles EntityStore::edit_pad(const std::string& pad, const PadPoints& points) const {
    const auto known = load_pad(*game_, *index_, pad);
    if (known.macro.empty()) throw Error(pad + " is no landing pad");
    if (pad.find(kPadCopy) != pad.npos) throw Error(pad + " is a copy for one ship: its points are in the ship's field pads");
    const auto to = tidy_points(known, points);
    EditedFiles files;
    if (to == points_of(known.macro)) return files;
    restore_bays(files, known.macro);
    if (!to.empty()) point_pad(files, known.macro, to, true, "", {});
    return files;
}

static void drop_own(EditedFiles& files, const EntityStore& store, const char* list, const std::string& name, const std::string& path) {
    auto index = editable(files, store, list).document_element();
    while (auto entry = index.find_child_by_attribute("entry", "name", name.c_str())) index.remove_child(entry);
    if (store.exists(path)) files[path] = nullptr;
    else files.erase(path);
}

void EntityStore::restore_bays(EditedFiles& files, const std::string& pad) const {
    const auto at = index_->macros.resolve(pad);
    if (!at || !at->exists) return;
    auto element = macro_element(editable(files, *this, at->path), pad);
    if (auto area = element.child("component").attribute("ref"); std::string_view(area.value()).find(kPadCopy) != std::string_view::npos) {
        const std::string copy = area.value();
        if (const auto area_at = index_->components.resolve(copy); area_at && own_file(area_at->path)) drop_own(files, *this, "index/components.xml", copy, area_at->path);
        area.set_value(copy.substr(0, copy.find(kPadCopy)).c_str());
    }
    std::set<std::string> gone;  // (places that are alike share one)
    for (auto c : element.child("connections").children("connection")) {
        auto bay = c.child("macro").attribute("ref");
        const std::string copy = bay.value();
        if (copy.find(kPadCopy) == copy.npos) continue;
        bay.set_value(pad_original(copy).c_str());
        const auto bay_file = index_->macros.resolve(copy);
        if (!gone.insert(copy).second || !bay_file || !own_file(bay_file->path)) continue;
        const std::string model = macro_element(*document(bay_file->path), copy).child("component").attribute("ref").value();
        if (const auto model_at = index_->components.resolve(model); model_at && own_file(model_at->path)) drop_own(files, *this, "index/components.xml", model, model_at->path);
        drop_own(files, *this, "index/macros.xml", copy, bay_file->path);
    }
}

void EntityStore::drop_pad(EditedFiles& files, const std::string& pad, const std::string& ship) const {
    const auto at = index_->macros.resolve(pad);
    if (pad.find(kPadCopy) == pad.npos || !at || !own_file(at->path) || !document(at->path) || hangar_in_use(pad, ship)) return;
    restore_bays(files, pad);
    drop_own(files, *this, "index/macros.xml", pad, at->path);
}

std::string EntityStore::point_pad(EditedFiles& files, const std::string& pad, const PadPoints& points, bool whole, const std::string& ship, const std::set<std::string>& taken) const {
    const auto known = load_pad(*game_, *index_, pad);
    const auto line = cell_parts(points.line, known.bays.size()), leave = cell_parts(points.leave, known.bays.size()), path = cell_parts(points.path, known.groups.size());
    auto short_name = [](std::string name) {
        name = lower_ascii(name);
        return name.ends_with("_macro") ? name.substr(0, name.size() - 6) : name;
    };
    auto put = [&](const char* list, const std::string& name, const std::string& folder, std::unique_ptr<pugi::xml_document> doc) {
        const std::string file = "extensions/" + normalize_path(project_dir()) + "/" + folder + name + ".xml";
        files[file] = std::move(doc);
        auto index = editable(files, *this, list).document_element();
        while (auto old = index.find_child_by_attribute("entry", "name", name.c_str())) index.remove_child(old);
        auto entry = index.append_child("entry");
        entry.append_attribute("name").set_value(name.c_str());
        std::string at = file.substr(0, file.size() - 4);
        std::replace(at.begin(), at.end(), '/', '\\');
        entry.append_attribute("value").set_value(at.c_str());
    };
    // called by the pad and the ship it belongs to, a second such pad of the ship "_2"; for all ships by the pad alone
    const std::string stem = short_name(pad), of = std::string(kPadCopy) + (whole ? stem : short_name(ship));
    std::string tail = of;
    if (!whole)
        for (int n = 2; taken.contains(stem + tail + "_macro") || hangar_in_use(stem + tail + "_macro", ship); ++n) tail = of + "_" + std::to_string(n);
    auto set_axes = [](pugi::xml_node to, const std::array<float, 3>& p) {
        const char* axes[] = {"x", "y", "z"};
        for (int k = 0; k < 3; ++k) {
            auto a = to.attribute(axes[k]);
            if (!a) a = to.append_attribute(axes[k]);
            a.set_value(std::format("{}", std::round(p[k] * 1000) / 1000 + 0.0f).c_str());
        }
    };
    // a copy of the bay for each landing place with points of its own; places with the same bay and the same points share one
    std::map<std::string, std::string> copies, own_bays;  // what is in it -> its name; connection -> its name
    for (std::size_t i = 0; i < known.bays.size(); ++i) {
        if (line[i].empty() && leave[i].empty()) continue;
        auto& at = known.bays[i];
        const auto to_bay = at.frame.inverse();
        const auto from = to_bay.apply(line[i].empty() ? at.from : point_of(line[i])), out = to_bay.apply(leave[i].empty() ? at.leave : point_of(leave[i]));
        std::string key = lower_ascii(at.macro);
        for (auto& p : {from, out})
            for (float v : p) key += std::format(" {}", std::lround(v * 100));
        auto [copy, fresh] = copies.try_emplace(key);
        if (fresh) {
            const std::string end = tail + (copies.size() > 1 ? "_place" + std::to_string(copies.size()) : "");
            copy->second = short_name(at.macro) + end + "_macro";
            const auto bay_file = index_->macros.resolve(at.macro);
            if (!bay_file || !bay_file->exists) throw Error("no macro " + at.macro);
            const auto bay_doc = document(bay_file->path);
            const auto bay_element = macro_element(*bay_doc, at.macro);
            const std::string model = bay_element.child("component").attribute("ref").value(), own_model = short_name(model) + end;
            const auto model_doc = document(component_path(bay_element));
            auto doc = std::make_unique<pugi::xml_document>();
            auto made = doc->append_child("components").append_copy(find_component(*model_doc, model));
            made.attribute("name").set_value(own_model.c_str());
            for (auto& [tag, p] : {std::pair("todock", from), std::pair("launchpos", out)}) {
                auto place = tagged(made, tag);
                auto offset = place.child("offset");
                if (!offset) offset = place.prepend_child("offset");
                auto position = offset.child("position");
                if (!position) position = offset.prepend_child("position");
                set_axes(position, p);
            }
            put("index/components.xml", own_model, "assets/structures/dock/", std::move(doc));
            doc = std::make_unique<pugi::xml_document>();
            made = doc->append_child("macros").append_copy(bay_element);
            made.attribute("name").set_value(copy->second.c_str());
            made.child("component").attribute("ref").set_value(own_model.c_str());
            put("index/macros.xml", copy->second, "assets/structures/dock/macros/", std::move(doc));
        }
        own_bays[at.ref] = copy->second;
    }

    const auto pad_at = index_->macros.resolve(pad);
    const auto pad_doc = document(pad_at->path);
    std::string from = macro_element(*pad_doc, pad).child("component").attribute("ref").value();
    from = from.substr(0, from.find(kPadCopy));  // (the pad may be changed for all ships already)
    // the ways in and out stand in the pad's own component
    std::string area;
    if (!points.path.empty()) {
        const auto area_at = index_->components.resolve(from);
        if (!area_at || !area_at->exists) throw Error("no component " + from);
        const auto area_doc = document(area_at->path);
        area = short_name(from) + tail;
        auto doc = std::make_unique<pugi::xml_document>();
        auto made = doc->append_child("components").append_copy(find_component(*area_doc, from));
        made.attribute("name").set_value(area.c_str());
        const auto had = dock_paths(made);
        for (std::size_t n = 0; n < path.size(); ++n) {
            if (path[n].empty()) continue;
            const auto way = path_of(path[n]);
            const pugi::xml_node start = n < had.size() ? had[n][0] : pugi::xml_node();  // the new ones take its place, so the paths keep their order
            std::string group = known.groups[n];
            pugi::xml_node list = start.parent();
            if (!start) {
                if (group.empty()) {
                    group = kPathGroup;
                    for (auto& b : known.bays)
                        if (auto place = made.child("connections").find_child([&](pugi::xml_node c) { return b.group.empty() && lower_ascii(c.attribute("name").value()) == lower_ascii(b.ref); })) {
                            place.remove_attribute("group");
                            place.append_attribute("group").set_value(group.c_str());
                        }
                }
                auto layers = made.child("layers");
                if (!layers) layers = made.child("connections") ? made.insert_child_before("layers", made.child("connections")) : made.append_child("layers");
                auto layer = layers.child("layer");
                if (!layer) layer = layers.append_child("layer");
                list = layer.child("waypoints");
                if (!list) list = layer.prepend_child("waypoints");
            }
            auto called = [&](std::size_t i) { return std::format("x4kit_path{}_{:02}", n ? std::to_string(n + 1) : "", i + 1); };
            for (std::size_t i = 0; i < way.size(); ++i) {
                auto w = start ? list.insert_child_before("waypoint", start) : list.append_child("waypoint");
                w.append_attribute("name").set_value(called(i).c_str());
                w.append_attribute("tags").set_value(i == 0 ? "dockpath start" : i + 1 == way.size() ? "dockpath end" : "dockpath");
                if (!group.empty()) w.append_attribute("group").set_value(group.c_str());
                set_axes(w, known.joint.apply(way[i]));
                for (auto q : {"qx", "qy", "qz"}) w.append_attribute(q).set_value("0");
                w.append_attribute("qw").set_value("1");
                auto links = w.append_child("links");
                if (i + 1 < way.size()) links.append_child("link").append_attribute("ref").set_value(called(i + 1).c_str());
            }
            for (std::size_t i = 0; start && i < had[n].size(); ++i) {  // (two paths may end in the same points)
                bool shared = false;
                for (std::size_t k = 0; k < had.size(); ++k) shared |= k != n && std::find(had[k].begin(), had[k].end(), had[n][i]) != had[k].end();
                if (!shared) had[n][i].parent().remove_child(had[n][i]);
            }
        }
        put("index/components.xml", area, "assets/structures/dock/", std::move(doc));
    }
    // (from the pad as it was: what is not named here stays as the pad has it)
    auto hang = [&](pugi::xml_node element) {
        for (auto c : element.child("connections").children("connection")) {
            auto ref = c.child("macro").attribute("ref");
            const auto own = own_bays.find(c.attribute("ref").value());
            if (own != own_bays.end()) ref.set_value(own->second.c_str());
            else if (std::string_view(ref.value()).find(kPadCopy) != std::string_view::npos) ref.set_value(pad_original(ref.value()).c_str());
        }
        element.child("component").attribute("ref").set_value(area.empty() ? from.c_str() : area.c_str());
    };
    if (whole) {
        hang(macro_element(editable(files, *this, pad_at->path), pad));
        return pad;
    }
    const std::string own_pad = stem + tail + "_macro";
    auto doc = std::make_unique<pugi::xml_document>();
    auto made = doc->append_child("macros").append_copy(macro_element(*pad_doc, pad));
    made.attribute("name").set_value(own_pad.c_str());
    hang(made);
    put("index/macros.xml", own_pad, "assets/structures/dock/macros/", std::move(doc));
    return own_pad;
}

namespace {
void set_fixed_rows(pugi::xml_node element, const pugi::xml_node& base, const Field& f, const EntityValue& v, const EntityKind& kind, const EntityValue* from = nullptr);
}

// A pad stands in two files: the place in the component, which all ships of that hull share, and in the ship's macro what
// lies there. So the places are named by the ship, and another ship that got them with a copy of the macro keeps its own
bool EntityStore::place_in_use(const EditedFiles& files, std::string_view component, std::string_view place) const {
    bool used = false;
    own_macros(&files, [&](const pugi::xml_node& m) {
        if (lower_ascii(m.child("component").attribute("ref").value()) != lower_ascii(component)) return true;
        for (auto c : m.child("connections").children("connection")) used |= lower_ascii(c.attribute("ref").value()) == lower_ascii(place);
        return !used;
    });
    return used;
}

void EntityStore::edit_pads(EditedFiles& files, const Field& f, const EntityValue& value, const std::string& macro_file, const std::string& macro_name, const EntityKind& kind, const EntityValue* from) const {
    auto component = component_to_edit(files, macro_file, macro_name);
    auto shown = macro_element(editable(files, *this, macro_file), macro_name);
    const auto now = pads_of(shown, component);
    std::shared_ptr<const pugi::xml_document> game = std::make_shared<pugi::xml_document>(), doc;
    pugi::xml_node game_ship;
    if (base_->opens(macro_file) && !own_file(macro_file)) {
        doc = document(macro_file, false);
        game_ship = macro_element(*doc, macro_name);
        if (const auto path = component_path(game_ship); !path.empty() && base_->opens(path)) {
            const auto base = document(path, false);
            game = pads_of(game_ship, find_component(*base, game_ship.child("component").attribute("ref").value()), false);
        }
    }
    pugi::xml_document next;
    next.reset(*now);
    auto pads = next.document_element();
    set_fixed_rows(pads, game->document_element(), f, value, kind, from);
    auto places = component.child("connections"), hung = shown.child("connections");
    if (!places) places = component.append_child("connections");
    if (!hung) hung = shown.append_child("connections");
    auto find = [](const pugi::xml_node& in, const char* attribute, std::string_view name) {
        return in.find_child([&](pugi::xml_node c) { return lower_ascii(c.attribute(attribute).value()) == lower_ascii(name); });
    };
    for (auto pad : now->document_element().children()) {
        const std::string name = pad.attribute("name").value();
        if (find(pads, "name", name)) continue;
        while (auto c = find(hung, "ref", name)) hung.remove_child(c);
        // (the game's place stays in the hull its variants share, with nothing at it on this ship)
        if (name.starts_with(kPadPlace) && !place_in_use(files, component.attribute("name").value(), name)) places.remove_child(find(places, "name", name));
        drop_pad(files, pad.attribute("hung").value(), macro_name);
    }
    for (auto pad : pads.children()) {
        const std::string name = pad.attribute("name").value(), macro = pad.attribute("macro").value();
        const auto was = find(now->document_element(), "name", name);
        auto place = find(places, "name", name);
        const bool back = !was && place && !name.starts_with(kPadPlace);  // one that was taken out: its place never went
        if (!was && place && !back) throw MessageError({kExists, {name}});
        if (!place) {
            place = places.append_child("connection");
            place.append_attribute("name").set_value(name.c_str());
            place.append_attribute("tags").set_value("dockarea");
        }
        // (and stands where the ship's variants have it by now)
        const auto stood = was ? was : back ? find(game->document_element(), "name", name) : pugi::xml_node();
        if (!stood || !same_element(stood.child("offset"), pad.child("offset"))) {
            const auto offset = pad.child("offset");
            auto old = place.child("offset");
            if (offset && old) place.insert_copy_after(offset, old);
            else if (offset) place.prepend_copy(offset);
            place.remove_child(old);
        }
        PadPoints points{pad.attribute("line").value(), pad.attribute("leave").value(), pad.attribute("path").value()};
        if (!points.empty()) points = tidy_points(load_pad(*game_, *index_, macro), points);
        const bool pointed = !points.empty(), whole = pointed && pad.attribute("whole").as_bool();
        const std::string was_hung = was.attribute("hung").value();
        const PadPoints were{was.attribute("line").value(), was.attribute("leave").value(), was.attribute("path").value()};
        const bool was_whole = was.attribute("whole").as_bool(), same = was && macro == was.attribute("macro").value();
        if (same && points == were && whole == was_whole) continue;
        if (same) restore_bays(files, was_whole ? macro : was_hung);  // (begins anew from the pad as it was)
        std::string hangs_there = macro;
        if (pointed) {
            std::set<std::string> taken;
            for (auto c : hung.children("connection"))
                if (lower_ascii(c.attribute("ref").value()) != lower_ascii(name)) taken.insert(lower_ascii(c.child("macro").attribute("ref").value()));
            hangs_there = point_pad(files, macro, points, whole, macro_name, taken);
        }
        if (was && was_hung != hangs_there) drop_pad(files, was_hung, macro_name);
        if (was && was_hung == hangs_there) continue;
        if (const auto first = find(game_ship.child("connections"), "ref", name); back && first && lower_ascii(first.child("macro").attribute("ref").value()) == lower_ascii(hangs_there)) {
            pugi::xml_node after;
            for (auto before = first.previous_sibling("connection"); before && !after; before = before.previous_sibling("connection")) after = find(hung, "ref", before.attribute("ref").value());
            after ? hung.insert_copy_after(first, after) : hung.prepend_copy(first);
            continue;
        }
        const auto joint = dockarea_joint(*game_, *index_, macro);
        if (joint.empty()) throw Error(f.key + ": " + macro + " is no landing pad");
        auto hangs = find(hung, "ref", name);
        if (!hangs) hangs = hung.append_child("connection"), hangs.append_attribute("ref").set_value(name.c_str());
        hangs.remove_children();
        auto what = hangs.append_child("macro");
        what.append_attribute("ref").set_value(hangs_there.c_str());
        what.append_attribute("connection").set_value(joint.c_str());
    }
}

// The game's orders to dock let small ships choose stations and ships from size M up as their destination, never one of size S
// (docs/formats/docking.md). So long as an S ship of the project has a pad X4Kit gave it, they take those as well
constexpr const char* kDockScripts[] = {"aiscripts/order.dock.xml", "aiscripts/order.dock.wait.xml"};
constexpr const char* kDockAt = "/aiscript/order/params/param[@name='destination']/input_param[@name='class']/@value";

bool EntityStore::small_ship_has_pad(const EditedFiles* files) const {
    bool wanted = false;
    own_macros(files, [&](const pugi::xml_node& m) {
        if (std::string_view(m.attribute("class").value()) == "ship_s")
            for (auto c : m.child("connections").children("connection")) wanted |= std::string_view(c.attribute("ref").value()).starts_with(kPadPlace);
        return !wanted;
    });
    return wanted;
}

void EntityStore::settle_docking(EditedFiles& files) const {
    const bool wanted = small_ship_has_pad(&files);
    // "if this.ship.isclass.[class.ship_s, ...] then [class.station, class.ship_m, ...] else [...]"
    auto with_small = [](std::string text) {
        for (std::size_t at = text.find("[class.station"); at != text.npos; at = text.find("[class.station", at + 1)) {
            const auto end = text.find(']', at), m = text.find("class.ship_m", at);
            if (end == text.npos || m > end || text.substr(at, end - at).find("class.ship_s") != text.npos) continue;
            return text.insert(m, "class.ship_s, ");
        }
        return text;
    };
    for (const char* path : kDockScripts) {
        if (!exists(path)) continue;
        const auto doc = files.contains(path) && files.at(path) ? nullptr : document(path);
        const std::string now = (doc ? *doc : *files.at(path)).select_node(kDockAt).attribute().value();
        const std::string game = base_->opens(path) ? document(path, false)->select_node(kDockAt).attribute().value() : std::string();
        const std::string to = wanted ? with_small(now) : !game.empty() && now == with_small(game) ? game : now;
        if (to != now) editable(files, *this, path).select_node(kDockAt).attribute().set_value(to.c_str());
    }
}

static std::string own_hangar(const std::string& ship, const std::string& size) {
    const std::string name = lower_ascii(ship);
    return "shipstorage_" + (name.ends_with("_macro") ? name.substr(0, name.size() - 6) : name) + size.substr(size.find('_')) + "_macro";
}

// takes away a hangar X4Kit made for this ship (own_hangar); one the mod's author made stays
void EntityStore::drop_hangar(EditedFiles& files, const Hangar& hangar, const std::string& ship, bool made) const {
    const std::string start = own_hangar(ship, "_");
    if (!own_file(hangar.path) || (!made && !lower_ascii(hangar.name).starts_with(start.substr(0, start.size() - 7) + "_")) || hangar_in_use(hangar.name, ship)) return;
    auto index = editable(files, *this, "index/macros.xml").document_element();
    if (auto entry = index.find_child_by_attribute("entry", "name", hangar.name.c_str())) index.remove_child(entry);
    if (exists(hangar.path)) files[hangar.path] = nullptr;
    else files.erase(hangar.path);
}

// How many ships fit in. The game's hangars are macros that many ships share, so a ship gets one of its own with the first change
void EntityStore::edit_hangar(EditedFiles& files, const Field& f, const EntityValue& value, const std::string& macro_file, const std::string& macro_name, const EntityKind& kind) const {
    auto ship = macro_element(files.contains(macro_file) ? *files.at(macro_file) : *document(macro_file), macro_name);
    const auto now = hangar_of(ship, f.hangar, true, &files);
    // one more file with a macro of the ship's own; one left over from before, that no ship has any more, makes room
    auto add_file = [&](const std::string& own, const std::string& folder, std::unique_ptr<pugi::xml_document> doc) {
        const std::string file = "extensions/" + normalize_path(project_dir()) + "/" + folder + own + ".xml";
        const auto left = index_->macros.resolve(own);
        if (files.contains(file) || (left && (!own_file(left->path) || hangar_in_use(own, macro_name)))) throw MessageError({kExists, {own}});
        files[file] = std::move(doc);
        auto index = editable(files, *this, "index/macros.xml").document_element();
        while (auto old = index.find_child_by_attribute("entry", "name", own.c_str())) index.remove_child(old);
        auto entry = index.append_child("entry");
        entry.append_attribute("name").set_value(own.c_str());
        std::string at = file.substr(0, file.size() - 4);
        std::replace(at.begin(), at.end(), '/', '\\');
        entry.append_attribute("value").set_value(at.c_str());
    };
    if (!now.macro) {
        if (value.text.empty()) return;
        if (f.hangar == kCargoHold) throw Error(f.key + ": " + macro_name + " has no cargo hold");
        check_value(f, value);
        const std::string own = own_hangar(macro_name, f.hangar), place = std::string(kHangarPlace) + own.substr(12, own.size() - 18);
        auto doc = std::make_unique<pugi::xml_document>();
        // (as the game's own: the names are those of its hangars)
        auto made = doc->append_child("macros").append_child("macro");
        made.append_attribute("name").set_value(own.c_str());
        made.append_attribute("class").set_value("dockingbay");
        made.append_child("component").append_attribute("ref").set_value("generic_dockingbay");
        auto properties = made.append_child("properties");
        auto named = properties.append_child("identification");
        named.append_attribute("name").set_value("{20104,79701}");
        named.append_attribute("description").set_value("{20104,79702}");
        auto dock = properties.append_child("dock");
        dock.append_attribute("capacity").set_value(value.text.c_str());
        dock.append_attribute("storage").set_value("1");
        properties.append_child("room").append_attribute("walkable").set_value("0");
        properties.append_child("docksize").append_attribute("tags").set_value(f.hangar.c_str());
        add_file(own, "assets/props/surfaceelements/macros/", std::move(doc));
        auto component = component_to_edit(files, macro_file, macro_name);
        auto places = component.child("connections");
        if (!places) places = component.append_child("connections");
        if (!places.find_child_by_attribute("connection", "name", place.c_str())) {
            auto at = places.append_child("connection");
            at.append_attribute("name").set_value(place.c_str());
            at.append_attribute("tags").set_value("dockingbay");
            at.append_child("offset");
        }
        auto element = macro_element(editable(files, *this, macro_file), macro_name);
        auto hung = element.child("connections");
        if (!hung) hung = element.append_child("connections");
        auto hangs = hung.append_child("connection");
        hangs.append_attribute("ref").set_value(place.c_str());
        auto what = hangs.append_child("macro");
        what.append_attribute("ref").set_value(own.c_str());
        what.append_attribute("connection").set_value("object");
        return;
    }
    Hangar game;
    if (base_->opens(macro_file)) {
        const auto doc = document(macro_file, false);
        game = hangar_of(macro_element(*doc, macro_name), f.hangar, false);
    }
    auto point_at = [&](const std::string& name) {
        auto element = macro_element(editable(files, *this, macro_file), macro_name);
        for (auto c : element.child("connections").children("connection"))
            if (now.name == c.child("macro").attribute("ref").value()) {
                c.child("macro").attribute("ref").set_value(name.c_str());
                return;
            }
    };
    // (a hold has two fields: while the other one is still changed, it stays the ship's own)
    auto rest_is_the_games = [&] {
        for (auto& s : kind.sections)
            for (auto& o : s.fields)
                if (o.part == 5 && o.hangar == f.hangar && o.key != f.key && !same_input(value_of(o, now.macro, kEnglish), value_of(o, game.macro, kEnglish))) return false;
        return true;
    };
    if (game.macro && same_input(value, value_of(f, game.macro, kEnglish))) {
        if (now.name != game.name && rest_is_the_games() && value_of(f, hangar_of(macro_element(*document(macro_file, false), macro_name), f.hangar, true).macro, kEnglish).text == value.text) {
            point_at(game.name);
            drop_hangar(files, now, macro_name);
            return;
        }
        if (now.name == game.name && value_of(f, now.macro, kEnglish).text == value.text) return;
    }
    if (value.text.empty() && !game.macro) {  // one X4Kit gave the ship goes again
        if (const auto hung = given_hangar(ship, now.name)) {
            const std::string place = hung.attribute("ref").value();
            auto in_ship = macro_element(editable(files, *this, macro_file), macro_name).child("connections");
            in_ship.remove_child(in_ship.find_child_by_attribute("connection", "ref", place.c_str()));
            // (a copy that still shares the model gets its own here, so it is asked first whose place this is)
            auto component = component_to_edit(files, macro_file, macro_name);
            if (!place_in_use(files, component.attribute("name").value(), place)) {
                auto places = component.child("connections");
                places.remove_child(places.find_child_by_attribute("connection", "name", place.c_str()));
            }
            drop_hangar(files, now, macro_name, true);
            return;
        }
    }
    check_value(f, value);
    if (value.text.empty()) throw MessageError({f.hangar == kCargoHold ? L("The cargo hold needs a size and at least one kind of ware.") : L("The hangar needs a number. 0 means no limit."), {}}, f.key);
    if (files.contains(now.path) || (own_file(now.path) && !hangar_in_use(now.name, macro_name))) {
        set_path(macro_element(editable(files, *this, now.path), now.name), f.path, value.text);
        return;
    }
    if (f.hangar == kCargoHold && !own_file(now.path) && !hold_shared(files, now.name, macro_name)) {
        const bool back = game.macro && now.name == game.name && same_input(value, value_of(f, game.macro, kEnglish));
        set_path(macro_element(editable(files, *this, now.path), now.name), f.path, back ? value_of(f, game.macro, kEnglish).text : value.text);
        return;
    }
    const std::string own = own_hangar(macro_name, f.hangar);
    std::string folder = now.path.substr(0, now.path.rfind('/') + 1);
    if (folder.starts_with("extensions/")) folder = folder.substr(std::min(folder.size(), folder.find('/', 11) + 1));
    auto doc = std::make_unique<pugi::xml_document>();
    auto made = doc->append_child("macros").append_copy(now.macro);
    made.attribute("name").set_value(own.c_str());
    make_way(made, f, kind);
    set_path(made, f.path, value.text);
    add_file(own, folder, std::move(doc));
    point_at(own);
}

namespace {

// Rows that are a choice of a longer list (Field::fixed_rows): found by their first column, only the columns a form may
// change are written, and only where they differ; what is the game's again gets the game's own spelling
// ... and those that are X4Kit's own (Field::own_rows): made, changed in every column, and gone when `v` has them no more
// `from`: what `wanted` was made of. Only the cells that differ from it count, and only a row it had can be taken away: the rest
// stays as it is by now, saved from another form perhaps (EntityChange::base)
void set_fixed_rows(pugi::xml_node element, const pugi::xml_node& base, const Field& f, const EntityValue& wanted, const EntityKind& kind, const EntityValue* from) {
    auto own = [&](std::string_view key) { return !f.own_rows.empty() && key.starts_with(f.own_rows); };
    auto key_of = [&](const auto& row) {
        auto cell = row.find(f.columns[0].key);
        return cell == row.end() ? std::string() : cell->second.text;
    };
    auto row_of = [&](const EntityValue& in, const std::string& key) {
        const auto it = std::find_if(in.rows.begin(), in.rows.end(), [&](auto& r) { return key_of(r) == key; });
        return it == in.rows.end() ? nullptr : &*it;
    };
    if (!f.own_rows.empty()) {
        std::set<std::string> kept;
        for (auto& row : wanted.rows)
            if (const auto key = key_of(row); own(key) && !kept.insert(key).second) throw Error(f.key + ": " + key + " is there twice");
        for (auto n : repeated(element, f.path))
            if (const auto key = get_path(n, f.columns[0].path).value_or(""); own(key) && !kept.contains(key) && (!from || row_of(*from, key))) n.parent().remove_child(n);
    }
    // (these go into names and word lists of the game's file)
    auto plain = [](std::string_view s, std::string_view more) {
        return s.size() < 200 && std::all_of(s.begin(), s.end(), [&](unsigned char c) { return std::isalnum(c) || c == '_' || more.find(static_cast<char>(c)) != more.npos; });
    };
    auto by_key = [&](const pugi::xml_node& from, const std::string& key) {
        for (auto n : from ? repeated(from, f.path) : std::vector<pugi::xml_node>())
            if (f.fixed_rows(n) && get_path(n, f.columns[0].path).value_or("") == key) return n;
        return pugi::xml_node();
    };
    // The game's own (Field::can_go). One that holds more than a place (a turret's hatch, which is hull) stays under another name, without
    // the words that say what hangs there: so a loadout that names it finds nothing, as with one that is gone, and skips it (X4.exe a2a980
    // and those that ask it). The same in a file of the mod's own, where no game file knows what it was
    auto put_away = [&](const std::string& key) {
        auto n = by_key(element, key);
        if (!n) return;
        const auto more = n.find_child([](const pugi::xml_node& c) { return c.type() == pugi::node_element && std::string_view(c.name()) != "offset"; });
        if (f.part != 2 || (base && !more && !n.attribute("parent"))) return void(n.parent().remove_child(n));
        n.attribute("name").set_value((kPlaceGone + key).c_str());
        for (const char* a : {"tags", "group"}) n.remove_attribute(a);
    };
    auto cell_of = [](const auto& row, const char* column) {
        const auto it = row.find(column);
        return it == row.end() ? std::string() : it->second.text;
    };
    auto bring_back = [&](const std::string& key, const auto& row) {
        const auto game = by_key(base, key);
        if (!game && (base || !plain(key, ""))) return pugi::xml_node();
        auto parent = rows_parent(element, parse_steps(f.path));
        const std::string name = parse_steps(f.path).back().name;
        if (auto away = f.part == 2 ? parent.find_child_by_attribute("name", (kPlaceGone + key).c_str()) : pugi::xml_node()) {
            if (game) {
                const auto made = parent.insert_copy_after(game, away);
                parent.remove_child(away);
                return made;
            }
            away.attribute("name").set_value(key.c_str());
        } else if (game) {
            // behind the nearest one before it that is still there: then nothing of it is left in the patch
            for (auto before = game.previous_sibling(); before; before = before.previous_sibling())
                if (const auto id = before.attribute("name"); id)
                    if (const auto at = parent.find_child_by_attribute(before.name(), "name", id.value())) return parent.insert_copy_after(game, at);
            return parent.prepend_copy(game);
        } else {
            set_path(parent.append_child(name.c_str()), f.columns[0].path, key);
        }
        auto made = parent.find_child_by_attribute(name.c_str(), "name", key.c_str());
        for (auto& c : f.columns) {
            if (!c.readonly || &c == &f.columns[0]) continue;
            const auto text = cell_of(row, c.key.c_str());
            if (!plain(text, " ")) throw Error(f.key + ": " + key + ": bad " + c.key);
            if (!text.empty()) set_path(made, c.path, text);
        }
        if (!f.fixed_rows(made)) throw Error(f.key + ": the tags of " + key + " say nothing that can hang there");
        return made;
    };
    if (f.can_go && from)
        for (auto& row : from->rows)
            if (const auto key = key_of(row); !own(key) && !row_of(wanted, key)) put_away(key);
    EntityValue left;
    for (auto& row : wanted.rows) {
        const std::string key = key_of(row);
        if (f.can_go && !own(key) && cell_of(row, "gone") == "1") {
            put_away(key);
            continue;
        }
        const auto was = from ? row_of(*from, key) : nullptr;
        if (from && !was && own(key) && by_key(element, key)) throw MessageError({kExists, {key}});  // (two forms made one of the same name)
        if (!was) {
            left.rows.push_back(row);
            continue;
        }
        auto changed = row;
        std::erase_if(changed, [&](auto& cell) {
            const auto it = was->find(cell.first);
            return cell.first != f.columns[0].key && same_input(cell.second, it == was->end() ? EntityValue() : it->second);
        });
        if (changed.size() > 1 && (!own(key) || by_key(element, key))) left.rows.push_back(changed);  // (one of its own gone meanwhile stays gone)
    }
    for (auto& row : left.rows) {
        const std::string key = key_of(row);
        auto target = by_key(element, key);
        if (!target && own(key)) {
            if (!plain(key, "")) throw Error(f.key + ": " + key + " is no name for a place");
            target = rows_parent(element, parse_steps(f.path)).append_child(parse_steps(f.path).back().name.c_str());
            set_path(target, f.columns[0].path, key);
        }
        if (!target && f.can_go) target = bring_back(key, row);
        if (!target) throw Error(f.key + ": there is no " + key);
        if (own(key)) {
            for (auto& c : f.columns) {
                auto to = row.find(c.key);
                if (!c.readonly || &c == &f.columns[0] || to == row.end()) continue;
                const std::string& text = to->second.text;
                if (c.type != FieldType::Number && !plain(text, " ")) throw Error(f.key + ": " + key + ": bad " + c.key);
                check_value(c, to->second);
                if (as_read(c, get_path(target, c.path).value_or("")) == text) continue;
                if (!text.empty()) make_way(target, c, kind);
                set_path(target, c.path, text);
            }
            if (!f.fixed_rows(target)) throw Error(f.key + ": the tags of " + key + " say nothing that can hang there");
        }
        const auto game = by_key(base, key);
        for (auto& c : f.columns) {
            auto to = row.find(c.key);
            if (c.readonly || &c == &f.columns[0] || to == row.end()) continue;
            const std::string text = to->second.text;
            const std::string now = as_read(c, get_path(target, c.path).value_or(""));
            const auto steps = parse_steps(c.path);
            const bool angles = steps.back().angles;
            const bool as_game = game && as_read(c, get_path(game, c.path).value_or("")) == text;
            if (now == text && !as_game) continue;
            if (!as_game) check_value(c, to->second);  // (the game's own value is never refused)
            if (!angles) {
                if (now == text) continue;
                if (!text.empty()) make_way(target, c, kind);
                set_path(target, c.path, text);
                continue;
            }
            // (an angle may be written in another way: 190 is -170)
            const std::string same = text.empty() ? "0 0 0" : angles_text(angles_rotation(text));
            const std::string was = game ? get_path(game, c.path).value_or("0 0 0") : "";
            if (game && same == (was.empty() ? "0 0 0" : was)) {
                auto to_offset = target, in_game = game;
                for (std::size_t i = 0; i + 1 < steps.size(); ++i) to_offset = child(to_offset, steps[i]), in_game = child(in_game, steps[i]);
                if (!to_offset) continue;
                to_offset.remove_child("quaternion");
                if (auto q = in_game.child("quaternion")) {
                    if (auto at = to_offset.child("position")) to_offset.insert_copy_after(q, at);
                    else to_offset.append_copy(q);
                }
            } else if (now != same) {
                make_way(target, c, kind);
                set_path(target, c.path, same);
            }
        }
    }
}

// Both ends of how far a turning part goes, or none: one alone is met by its mirror, unless the other was just taken away
void settle_limits(pugi::xml_node component, const std::vector<EntityChange>& changes, const EntityKind& kind) {
    for (auto n : component.select_nodes(".//restriction/limits")) {
        auto limits = n.node();
        auto low = limits.child("min").attribute("value"), high = limits.child("max").attribute("value");
        if (!low && !high) {
            if (!limits.child("min").first_attribute() && !limits.child("max").first_attribute()) limits.parent().remove_child(limits);
            continue;
        }
        if (low && high) {
            if (low.as_double() > high.as_double()) throw MessageError({kBackwards, {}}, limits.parent().attribute("type").value());
            continue;
        }
        const std::string type = limits.parent().attribute("type").value();
        const char* there = low ? "min" : "max";
        const bool given = std::any_of(changes.begin(), changes.end(), [&](auto& c) {
            auto f = find_field(kind, c.key);
            return f && f->part == 2 && !c.value.text.empty() && f->path.find("'" + type + "'") != std::string::npos && f->path.find(std::string("/") + there + "/") != std::string::npos;
        });
        if (!given) {
            limits.parent().remove_child(limits);
            continue;
        }
        const double other = -(low ? low : high).as_double();
        if ((low && other < low.as_double()) || (high && other > high.as_double())) throw MessageError({kBackwards, {}}, type);
        auto made = low ? limits.child("max") : limits.child("min");
        if (!made) made = low ? limits.append_child("max") : limits.prepend_child("min");
        made.append_attribute("value").set_value(std::format("{}", other).c_str());
    }
}

}  // namespace

// Turrets get their targets from the script of the ship's defence officer, and a ship has one when a connection says
// "defence": its own or one of its class in defaults.xml, where ships of size S have none
bool EntityStore::lacks_officer(const pugi::xml_node& component, const std::string& ship_class) const {
    constexpr const char* kDefaults = "libraries/defaults.xml";
    auto any = [](const pugi::xml_node& connections, const char* tag) {
        for (auto c : connections.children("connection")) {
            std::istringstream words(c.attribute("tags").value());
            bool found = false, part = false;
            for (std::string w; words >> w;) found |= w == tag, part |= w == "part";
            if (found && !part) return true;
        }
        return false;
    };
    const auto own = component.child("connections");
    if (!ship_class.starts_with("ship_") || !any(own, "turret") || any(own, "defence") || !exists(kDefaults)) return false;
    const auto defaults = document(kDefaults);
    const auto of_class = defaults->document_element().find_child_by_attribute("dataset", "class", ship_class.c_str());
    return of_class && !any(of_class.child("connections"), "defence");
}

bool EntityStore::turrets_without_officer(const EntityKind& kind, std::string_view id) const {
    const auto rows = document(kind.file);
    std::string name;
    const auto file = macro_path(kind, find_row(*rows, kind, id), &name);
    if (file.empty()) return false;
    const auto macros = document(file);
    const auto macro = macro_element(*macros, name);
    const auto path = component_path(macro);
    if (path.empty()) return false;
    const auto components = document(path);
    return lacks_officer(find_component(*components, macro.child("component").attribute("ref").value()), macro.attribute("class").value());
}

// A cluster comes to lie on a free cell of the map only, also when it goes back to where the game has it. After all moves of an
// edit: two may change places. One that stays where it is may be saved wherever that is (two mods can bring the same cell)
static void check_cell(const EntityStore& store, const EditedFiles& files, const EntityKind& kind, std::string_view id) {
    if (kind.id != "clusterposition") return;
    const auto it = files.find(kind.file);
    if (it == files.end() || !it->second) return;
    auto row = [&](const pugi::xml_document& doc) {
        const auto all = rows_of_kind(doc, kind);
        const auto it = std::find_if(all.begin(), all.end(), [&](auto& r) { return id == row_id(kind, r); });
        return it == all.end() ? pugi::xml_node() : *it;
    };
    const auto here = row(*it->second), there = row(*store.document(kind.file));
    const auto now = here.child("offset").child("position"), before = there.child("offset").child("position");
    const auto x = now.attribute("x").as_double(), z = now.attribute("z").as_double();
    if (!here || (there && before.attribute("x").as_double() == x && before.attribute("z").as_double() == z)) return;
    // back where it was without the project: who shares that cell with it then (two mods, one place) is no reason to refuse
    const auto base = store.document(kind.file, false);
    pugi::xml_document rest;
    rest.append_copy(here.parent());
    if (const auto home = row(*base).child("offset").child("position"); row(*base) && home.attribute("x").as_double() == x && home.attribute("z").as_double() == z)
        for (auto c = rest.first_child().child("connection"); c;) {
            const auto next = c.next_sibling("connection");
            if (const auto same = base->select_node(("//connection[@name='" + std::string(c.attribute("name").value()) + "']").c_str()).node(); same && xml_equal(same.child("offset"), c.child("offset")))
                rest.first_child().remove_child(c);
            c = next;
        }
    check_free_cell(rest.first_child(), x, z, id);
}
// resources of a sector want an asteroid or gas field that holds them
void check_fields(const EntityStore& store, EditedFiles& files, const EntityKind& kind, std::string_view id, const std::vector<EntityChange>& changes) {
    if (kind.id != "sector" || std::none_of(changes.begin(), changes.end(), [](auto& c) { return c.key == "resourceareas" || c.key.starts_with("bounds_") || c.key.starts_with("centre_"); })) return;
    // (one saved as it is keeps its map: some of the game's sectors have resources without a field, and that stays the game's choice)
    if (const auto now = store.read(kind, id, kEnglish); now && std::all_of(changes.begin(), changes.end(), [&](auto& c) {
            const auto v = now->values.find(c.key);
            return !(c.key == "resourceareas" || c.key.starts_with("bounds_") || c.key.starts_with("centre_")) || (v != now->values.end() && v->second == c.value);
        })) return;
    files = settle_fields(store, id, std::move(files));
}

EditedFiles EntityStore::edit(const EntityKind& kind, std::string_view id, const std::vector<EntityChange>& changes, int lang) const {
    EditedFiles files;
    edit_into(files, kind, id, changes, lang);
    check_cell(*this, files, kind, id);
    check_fields(*this, files, kind, id, changes);
    return files;
}

EditedFiles EntityStore::edit(const std::vector<EntityEdit>& edits, int lang) const {
    EditedFiles files;
    for (auto& e : edits) try {
        edit_into(files, *e.kind, e.id, e.changes, lang);
    } catch (const Error& error) {
        auto row = find_row(*document(e.kind->file), *e.kind, e.id);
        const std::string whose = row ? name_of(*e.kind, row, lang) : e.id;
        if (auto m = dynamic_cast<const MessageError*>(&error)) throw MessageError(m->message, whose + (m->about.empty() ? "" : ": " + m->about));
        throw Error(whose + ": " + error.what());
    }
    for (auto& e : edits) check_cell(*this, files, *e.kind, e.id), check_fields(*this, files, *e.kind, e.id, e.changes);
    return files;
}

// Into the tracks, and the times also into the frames of every component on that geometry: the ship's, and copies of it
void EntityStore::edit_motions(EditedFiles& files, const Field& f, const EntityValue& value, const std::string& macro_file, const std::string& macro_name, const EntityKind& kind, const EntityValue* from) const {
    const auto macro = macro_element(files.contains(macro_file) ? *files.at(macro_file) : *document(macro_file), macro_name);
    const std::string ref = macro.child("component").attribute("ref").value();
    const auto found = index_->components.resolve(ref);
    if (!found || !found->exists) throw Error(macro_name + " has no component");
    const auto source = document(found->path);
    std::string path;
    const auto now = motions(find_component(*source, ref), true, &path), game = motions(find_component(*source, ref), false);
    if (!now || !game) throw Error(macro_name + " has no movements");
    auto& doc = files[path];
    if (!doc) doc = std::make_unique<pugi::xml_document>(), doc->reset(*now);
    set_fixed_rows(doc->document_element(), game->document_element(), f, value, kind, from);
    const std::string geometry = without_suffix(path);
    const bool own = motion_files(path) != base_.get();
    const auto tracks = component_tracks(own ? *game_ : *base_, geometry), moved = moved_tracks(tracks, *doc);  // (what it cannot do is said now, not while the files are written)
    // what stands still would be no movement any more when it is read again, and there is no file of the game to ask
    if (own) {
        const auto left = motion_document(find_component(*source, ref), moved, moved);
        for (auto m : now->document_element().children())
            if (!left->document_element().find_child_by_attribute("name", m.attribute("name").value()))
                throw MessageError({L("%1 would no longer move at all. Leave it a little of its way: your mod's own file is the only place that knows it."), {m.attribute("name").value()}});
    }
    // the model's own component stands beside it; a copy's is a file of the project
    std::set<std::string> around{found->path};
    std::string original = geometry.ends_with("_data") ? geometry.substr(0, geometry.size() - 5) + ".xml" : "";
    if (!original.empty() && base_->opens(original)) around.insert(original);
    else original.clear();
    for (auto& e : index_->components.entries())
        if (!e.wildcard && own_file(e.path) && exists(e.path)) around.insert(e.path);
    auto on_it = [&](const pugi::xml_document& d) {
        std::vector<pugi::xml_node> out;
        for (auto c : d.document_element().children("component"))
            if (normalize_path(c.child("source").attribute("geometry").value()) == geometry) out.push_back(c);
        return out;
    };
    for (auto& file : around) {
        try {
            if (on_it(files.contains(file) && files.at(file) ? *files.at(file) : *document(file)).empty()) continue;
        } catch (const Error&) {  // (a broken file elsewhere in the mod is no reason not to change this ship)
            if (file == found->path) throw;
            continue;
        }
        for (auto c : on_it(editable(files, *this, file))) {
            pugi::xml_node before;
            std::shared_ptr<const pugi::xml_document> of;
            if (own) before = find_component(*(of = document(file)), c.attribute("name").value());
            else if (!own_file(file) && base_->opens(file)) before = find_component(*(of = document(file, false)), c.attribute("name").value());
            else if (!original.empty())
                if (auto same = on_it(*(of = document(original, false))); !same.empty()) before = same.front();
            set_motion_frames(c, before, *doc, tracks);
        }
    }
}

void EntityStore::edit_into(EditedFiles& files, const EntityKind& kind, std::string_view id, const std::vector<EntityChange>& changes,
                            int lang) const {
    const bool begun = files.contains(kind.file);  // another entity of the same file changed it already
    auto& doc = editable(files, *this, kind.file);
    auto row = find_row(doc, kind, id);
    if (!row) throw MessageError({kGone, {std::string(id)}});
    std::string macro_name;
    const std::string macro_file = macro_path(kind, row, &macro_name);
    bool row_changed = false;
    const auto base_doc = document(kind.file, false);
    const auto base_row = find_row(*base_doc, kind, id);
    const MacroNames before = names_of(row);
    pugi::xml_node component, base_component;
    std::shared_ptr<const pugi::xml_document> base_component_doc, base_shot_doc, base_macro_doc;
    pugi::xml_node base_macro;
    if (!macro_file.empty() && base_->opens(macro_file) && !own_file(macro_file))
        base_macro_doc = document(macro_file, false), base_macro = macro_element(*base_macro_doc, macro_name);
    auto base_of = [](const EntityChange& c) { return c.base ? &*c.base : nullptr; };
    std::optional<EntityData> shown;  // as it stands before this edit
    pugi::xml_node shot, base_shot;
    auto all = changes;
    // a value that only refines another of the same sort (a start's zone, in its sector) would win over the new one: it goes
    for (auto& change : changes)
        if (const auto f = find_field(kind, change.key); f && f->type == FieldType::Ref && !same_input(change.value, value_of(*f, row, lang)))
            for (auto& s : kind.sections)
                for (auto& other : s.fields)
                    if (other.goes_with == f->key && other.part == f->part && other.type == f->type && other.ref == f->ref && std::none_of(changes.begin(), changes.end(), [&](auto& c) { return c.key == other.key; }))
                        all.push_back({other.key, {}, {}});
    for (auto& change : all) {
        auto f = find_field(kind, change.key);
        if (!f) throw Error("unknown field " + change.key);
        if (f->readonly) throw Error(change.key + " cannot be changed");
        // What is there already: a copy would get files of its own for nothing, and movements would be written anew
        if (f->part >= 2) {
            if (!shown) shown = read(kind, id, lang);
            if (shown)
                if (const auto now = shown->values.find(change.key); now != shown->values.end() && same_input(change.value, now->second)) continue;
        }
        pugi::xml_node element = row;
        if (f->part == 1) {
            if (macro_file.empty()) throw Error(change.key + ": " + std::string(id) + " has no macro file");
            element = macro_element(editable(files, *this, macro_file), macro_name);
            if (!element) throw Error("macro " + macro_name + " is not in " + macro_file);
        } else if (f->part == 2) {
            if (macro_file.empty()) throw Error(change.key + ": " + std::string(id) + " has no macro file");
            if (!component) {
                component = component_to_edit(files, macro_file, macro_name);
                if (const auto c = index_->components.resolve(component.attribute("name").value()); c && c->exists && base_->opens(c->path) && !own_file(c->path)) {
                    base_component_doc = document(c->path, false);
                    base_component = find_component(*base_component_doc, component.attribute("name").value());
                }
            }
            if (f->type == FieldType::Rows) {
                const auto engines = [&] {
                    std::size_t n = 0;
                    for (auto c : component.child("connections").children("connection"))
                        n += f->fixed_rows && f->fixed_rows(c) && (" " + std::string(c.attribute("tags").value()) + " ").find(" engine ") != std::string::npos;
                    return n;
                };
                const auto had = engines();
                set_fixed_rows(component, base_component, *f, change.value, kind, base_of(change));  // (the officer's place, a name of X4Kit's own, went with it)
                if (had && !engines()) throw MessageError({L("A ship needs a place for an engine: without one it cannot fly."), {}});
                const auto macro = macro_element(files.contains(macro_file) ? *files.at(macro_file) : *document(macro_file), macro_name);
                if (!f->own_rows.empty() && lacks_officer(component, macro.attribute("class").value())) {
                    auto place = component.child("connections").append_child("connection");
                    place.append_attribute("name").set_value((f->own_rows + "defence").c_str());
                    place.append_attribute("tags").set_value("defence");
                    place.append_attribute("value").set_value("-1");
                }
            } else {
                if (base_component && same_input(change.value, value_of(*f, base_component, lang))) {
                    restore(component, base_component, *f, kind);
                    prune_way(component, base_component, *f);
                } else {
                    check_value(*f, change.value);
                    if (!change.value.text.empty()) make_way(component, *f, kind);
                    set_path(component, f->path, change.value.text);
                }
            }
            continue;
        } else if (f->part == 4) {
            if (macro_file.empty()) throw Error(change.key + ": " + std::string(id) + " has no macro file");
            if (out_of_reach(*f, id, !find_row(*document(kind.file, false), kind, id))) throw Error(change.key + ": " + std::string(id) + " is imported, with movements of its own");
            edit_motions(files, *f, change.value, macro_file, macro_name, kind, base_of(change));
            continue;
        } else if (f->part == 6) {
            if (macro_file.empty()) throw Error(change.key + ": " + std::string(id) + " has no macro file");
            if (out_of_reach(*f, id, !find_row(*document(kind.file, false), kind, id))) throw Error(change.key + ": " + std::string(id) + " is imported: its docks are set there");
            edit_pads(files, *f, change.value, macro_file, macro_name, kind, base_of(change));
            settle_docking(files);
            component = {};  // (a copy's was perhaps made just now)
            continue;
        } else if (f->part == 5) {
            if (macro_file.empty()) throw Error(change.key + ": " + std::string(id) + " has no macro file");
            edit_hangar(files, *f, change.value, macro_file, macro_name, kind);
            continue;
        } else if (f->part == 3) {
            if (macro_file.empty()) throw Error(change.key + ": " + std::string(id) + " has no macro file");
            if (!shot) {
                shot = shot_to_edit(files, macro_file, macro_name);
                const std::string name = shot.attribute("name").value();
                if (const auto m = index_->macros.resolve(name); m && m->exists && base_->opens(m->path) && !own_file(m->path)) {
                    base_shot_doc = document(m->path, false);
                    base_shot = macro_element(*base_shot_doc, name);
                }
            }
            // (both sorts are fields of one form: a missile has no <bullet>, a bullet no <missile>)
            for (auto [other, there] : {std::pair("properties/bullet/", !is_missile(shot)), std::pair("properties/missile/", is_missile(shot)), std::pair("properties/explosiondamage/", is_missile(shot)), std::pair("properties/damage/", !is_missile(shot))})
                if (f->path.starts_with(other) && !there && !change.value.text.empty()) throw Error(change.key + ": " + shot.attribute("name").value() + " has no such value");
            if (base_shot && same_input(change.value, value_of(*f, base_shot, lang))) {
                restore(shot, base_shot, *f, kind);
                prune_way(shot, base_shot, *f);
            } else {
                check_value(*f, change.value);
                if (!change.value.text.empty()) make_way(shot, *f, kind);
                set_path(shot, f->path, change.value.text);
                if (change.value.text.empty()) prune_way(shot, base_shot, *f);
            }
            continue;
        } else {
            row_changed = true;
        }
        auto name = [&](const std::string& current, const EntityValue& given) {
            std::vector<pugi::xml_node> whose{row};
            if (!macro_file.empty())
                if (const auto m = macro_element(files.contains(macro_file) && files.at(macro_file) ? *files.at(macro_file) : *document(macro_file), macro_name)) whose.push_back(m);
            if (!given.voice.empty()) return set_spoken(files, current, given, lang, whose, f->type == FieldType::Name && (f->part == 0 ? base_row : base_macro));
            return set_name(files, current, given.text, lang, whose);
        };
        const auto game_row = f->part == 0 ? base_row : base_macro;
        if (game_row && same_input(change.value, value_of(*f, game_row, lang))) {
            restore(element, game_row, *f, kind);
            prune_way(element, game_row, *f);
            if (f->with_value && (!change.value.text.empty() || !f->within.empty())) f->with_value(element, change.value.text, *game_, *index_);
            continue;
        }
        if (f->with_value) f->with_value(element, change.value.text, *game_, *index_);
        if (!cleared(*f, change.value)) make_way(element, *f, kind);
        if (f->type == FieldType::Rows) {
            set_rows(element, *f, change.value, kind, name);
            if (f->settle) f->settle(element);
        } else if (f->type == FieldType::Name) {
            auto current = get_path(element, f->path).value_or("");
            // (every ware, ship and faction of the game has a name: one without it is an empty line in the menus)
            if (f->part == 0 && f->path == kind.name && !current.empty() && change.value.text.find_first_not_of(" \t\r\n") == std::string::npos)
                throw MessageError({L("The name cannot be empty: the game would show nothing in its place."), {}}, f->key);
            // a reference is taken as it is (going back to the game's own name); anything else is new readable text
            set_path(element, f->path, change.value.voice.empty() && (change.value.text.empty() || is_reference(change.value.text))
                                           ? change.value.text : name(current, change.value));
        } else {
            check_value(*f, change.value);
            if (!f->within.empty() && repeated(element, f->within).empty()) throw Error(std::string(id) + ": its file has no place for \"" + f->key + "\"");
            // (a copy keeps the game's "  0.10" while the form says 0.10)
            if (change.value.text.empty() || as_read(*f, get_path(element, f->path).value_or("")) != change.value.text) set_path(element, f->path, change.value.text);
        }
        if (cleared(*f, change.value)) prune_way(element, game_row, *f);
    }
    if (component) settle_limits(component, changes, kind);
    // an empty <connections> made for a place that went again goes, too, where neither the game nor the author has one
    auto settle = [&](const std::string& path, auto&& of) {
        const auto it = files.find(path);
        if (it == files.end() || !it->second) return;
        auto element = of(*it->second);
        auto list = element.child("connections");
        if (!list || list.first_child() || list.first_attribute()) return;
        if (!own_file(path) && base_->opens(path) && of(*document(path, false)).child("connections")) return;
        if (const auto old = own_file(path) && exists(path) ? document(path) : nullptr; old && of(*old).child("connections") && !of(*old).child("connections").first_child()) return;
        element.remove_child(list);
    };
    if (!macro_file.empty() && files.contains(macro_file) && files.at(macro_file)) {
        const auto of_macro = [&](const pugi::xml_document& d) { return macro_element(d, macro_name); };
        const std::string ref = of_macro(*files.at(macro_file)).child("component").attribute("ref").value();
        settle(macro_file, of_macro);
        if (const auto at = index_->components.resolve(ref)) settle(at->path, [&](const pugi::xml_document& d) { return find_component(d, ref); });
    }
    if (kind.lower_macros && row_changed)
        for (auto& found : row.select_nodes(".//@macro | .//@sector | .//@zone | .//@galaxy")) {
            auto at = found.attribute();
            if (const std::string is = at.value(), low = lower_ascii(is); is != low) at.set_value(low.c_str());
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
        throw MessageError({L("An id has only letters, digits and _: %1"), {std::string(new_id)}});
    if (kind.no_copy) throw Error("a " + kind.id + " is not copied" + (kind.area == "universe" ? ": new places are made on the map" : ""));
    EditedFiles files;
    auto& doc = editable(files, *this, kind.file);
    auto row = find_row(doc, kind, from);
    if (!row) throw MessageError({kGone, {std::string(from)}});
    if (find_row(doc, kind, new_id)) throw MessageError({kExists, {std::string(new_id)}});
    auto copy = row.parent().append_copy(row);
    if (kind.copied) kind.copied(copy);
    copy.attribute(kind.id_attribute.c_str()).set_value(std::string(new_id).c_str());
    const MacroNames before = names_of(row);
    if (!name.empty() && !kind.name.empty()) set_path(copy, kind.name, set_name(files, "", std::string(name), lang));
    // the copy is the mod's: unless this is off, the game looks for its place only in sectors the mod itself brings (its schema)
    if (auto at = copy.child("location"); at && find_field(kind, "match_extension") && !at.attribute("matchextension"))
        at.append_attribute("matchextension").set_value("false");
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
    if (index_->macros.resolve(new_macro)) throw MessageError({kExists, {new_macro}});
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
    // An original the project itself changed or made (a copy of a copy): this one takes model and projectile as they are now, in files
    // of its own. Shared, it would lose its places once the original's are taken back, while its loadouts still name them
    auto ours = [&](const std::string& file) {
        const auto* vf = game_->find(file);
        return vf && (own_file(file) || std::any_of(vf->patches.begin(), vf->patches.end(), [&](auto& p) { return p.owner == project_; }));
    };
    if (has_component_fields(kind) && ours(component_path(element)) && !is_own_ware(element.child("component").attribute("ref").value())) component_to_edit(files, path, new_macro);
    if (has_fields_in(kind, 3) && ours(shot_path(element, nullptr))) shot_to_edit(files, path, new_macro, true);
    // likewise a hangar X4Kit made for the original: it goes by that one's name, and nothing would take it away with the copy
    for (auto& s : kind.sections)
        for (auto& f : s.fields) {
            if (f.part != 5) continue;
            const auto h = hangar_of(made, f.hangar, true);
            // (a hold of the game's that the project changed for the original alone: taken back there, it would go back here, too)
            const bool changed_hold = f.hangar == kCargoHold && h.macro && !own_file(h.path) && ours(h.path);
            if (!changed_hold && (!h.macro || !own_file(h.path) || lower_ascii(h.name) != own_hangar(macro, f.hangar))) continue;
            std::string folder = h.path.substr(0, h.path.rfind('/') + 1);
            if (changed_hold) {
                if (folder.starts_with("extensions/")) folder = folder.substr(std::min(folder.size(), folder.find('/', 11) + 1));
                folder = "extensions/" + normalize_path(project_dir()) + "/" + folder;
            }
            const std::string hung = own_hangar(new_macro, f.hangar), file = folder + hung;
            if (index_->macros.resolve(hung)) continue;
            auto hangar = std::make_unique<pugi::xml_document>();
            hangar->append_child("macros").append_copy(h.macro).attribute("name").set_value(hung.c_str());
            files[file + ".xml"] = std::move(hangar);
            auto named = editable(files, *this, "index/macros.xml").document_element().append_child("entry");
            named.append_attribute("name").set_value(hung.c_str());
            std::string at = file;
            std::replace(at.begin(), at.end(), '/', '\\');
            named.append_attribute("value").set_value(at.c_str());
            for (auto c : made.child("connections").children("connection"))
                if (h.name == c.child("macro").attribute("ref").value()) c.child("macro").attribute("ref").set_value(hung.c_str());
        }
    if (kind.id == "ship") join_movement(files, *this, macro, new_macro);
    // menus show a macro by the picture of its name ("ship_*", "module_*", "upgrade_*"): the copy borrows the original's
    if (const auto prefix = picture_prefix(kind); !prefix.empty() && exists("libraries/icons.xml")) {
        auto icons = document("libraries/icons.xml");
        const auto pictures = IconIndex::build(*icons, [&](const std::string& p) { return exists(p); });
        const auto found = pictures.find(prefix + macro);
        // (its own entry too: an imported thing's, a copy's)
        if (const auto named = found.entry ? lower_ascii(found.entry->name) : ""; (named == prefix + "*" || named == lower_ascii(prefix + macro)) && !found.file.empty()) {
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
    if (project_.empty() || !exists(TextDb::path_for(kEnglish))) return out;
    // the pages write_project_text made: named after the project, and the one of its spoken texts
    std::set<std::uint32_t> pages;
    const auto english = document(TextDb::path_for(kEnglish));
    const auto voice = project_voice_page([this](const std::string& path, bool with_project) { return document(path, with_project); }, project_);
    for (auto p : english->document_element().children("page"))
        if (const auto id = p.attribute("id").as_uint(); id == voice || (id >= 900000 && std::string_view(p.attribute("title").value()) == project_)) pages.insert(id);
    std::set<TextKey> gone;
    std::optional<TextUses> others;  // what a file these edits do not touch names, a script, a menu or a panel, or another text
    for (const auto page : pages) {
        const std::string lead = std::to_string(page);
        std::set<std::string> was, kept;
        for (auto& [path, doc] : files) {
            if (path.starts_with("t/")) continue;
            if (exists(path)) texts_named(*document(path), lead, was);
            if (doc) texts_named(*doc, lead, kept);
        }
        std::erase_if(was, [&](auto& id) { return kept.contains(id); });
        if (was.empty()) continue;
        if (!others) {
            std::set<std::string> touched;
            for (auto& [path, doc] : files)
                if (!path.starts_with("t/")) touched.insert(path);
            others = project_text_uses(*game_, project_, touched);
        }
        for (auto& id : was)
            if (const TextKey key{page, static_cast<std::uint32_t>(std::strtoul(id.c_str(), nullptr, 10))}; !others->contains(key)) gone.insert(key);
    }
    if (gone.empty()) return out;
    for (auto& [path, vf] : game_->files()) {
        if (!path.starts_with("t/") || std::none_of(vf.patches.begin(), vf.patches.end(), [&](auto& p) { return p.owner == project_; })) continue;
        auto doc = std::make_unique<pugi::xml_document>();
        auto edited = files.find(path);
        if (edited != files.end() && edited->second) {
            doc->reset(*edited->second);
        } else {
            const bool named = std::any_of(vf.patches.begin(), vf.patches.end(), [&](auto& p) {
                if (p.owner != project_) return false;
                const auto patch = parse_xml(game_->read(p), p.origin());
                return std::any_of(gone.begin(), gone.end(), [&](auto& k) { return bool(patch->select_node(("//t[@id='" + std::to_string(k.id) + "']").c_str())); });
            });
            if (!named) continue;  // (not said in this language)
            doc = game_->merge_for_edit(path);  // (not kept: 20 MB for each language)
        }
        auto root = doc->document_element();
        bool changed = false;
        for (const auto page : pages) {
            auto p = root.find_child_by_attribute("page", "id", std::to_string(page).c_str());
            bool here = false;
            for (auto& k : gone)
                if (k.page == page)
                    if (auto t = p.find_child_by_attribute("t", "id", std::to_string(k.id).c_str())) here |= p.remove_child(t);
            if (here && !p.first_child()) root.remove_child(p);
            changed |= here;
        }
        if (changed) out[path] = std::move(doc);
    }
    // its recordings go with a text, and the page's sounds with the last recording
    bool went = false, left = false;
    for (auto& l : project_recordings(project_folder())) {
        if (gone.contains({l.page, l.id})) out[recording_path(l)] = std::make_unique<pugi::xml_document>(), went = true;
        else left |= l.page == voice;
    }
    for (auto& [path, doc] : files)
        if (const auto l = recorded_line(path); l && l->page == voice && !gone.contains({l->page, l->id})) left = true;
    if (const std::string path(kSoundLibrary); went && !left && exists(path)) {
        auto doc = std::make_unique<pugi::xml_document>();
        const auto edited = files.find(path);
        doc->reset(edited != files.end() && edited->second ? *edited->second : *document(path));
        bool any = false;
        for (const char* kind : {"normal", "comm"})
            if (auto s = doc->document_element().find_child_by_attribute("sound", "id", std::format("{}_{}", voice, kind).c_str())) any |= doc->document_element().remove_child(s);
        if (any) out[path] = std::move(doc);
    }
    return out;
}

std::vector<EntitySummary> EntityStore::removed(const EntityKind& kind, int lang) const {
    std::vector<EntitySummary> out;
    if (game_ == base_ || kind.lookup) return out;
    std::set<std::string, std::less<>> there;
    const auto now = document(kind.file), base = document(kind.file, false);
    for (auto row : rows_of_kind(*now, kind)) there.insert(row_id(kind, row));
    for (auto row : rows_of_kind(*base, kind)) {
        const std::string id = row_id(kind, row);
        if (id.empty() || !counts(kind, row, id) || !there.insert(id).second) continue;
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
    if (find_row(doc, kind, id)) throw MessageError({kExists, {std::string(id)}});
    auto slash = kind.rows.rfind('/');
    auto parent = doc.select_node(kind.rows.substr(0, slash).c_str()).node();
    if (kind.rows.find('*') < slash) {  // (modifications stand in groups: weapon, engine ... the first is not the one it came from)
        std::vector<std::string> way;
        for (auto n = old.parent(); n.parent().type() == pugi::node_element; n = n.parent()) way.push_back(n.name());
        parent = doc.document_element();
        // (a DLC may bring such a group a second time: the one it came from is told by its place among them)
        std::vector<int> nth;
        for (auto n = old.parent(); n.parent().type() == pugi::node_element; n = n.parent()) {
            nth.push_back(0);
            for (auto p = n.previous_sibling(n.name()); p; p = p.previous_sibling(n.name())) ++nth.back();
        }
        for (std::size_t i = way.size(); i-- > 0;) {
            auto at = parent.child(way[i].c_str());
            for (int k = 0; k < nth[i] && at.next_sibling(way[i].c_str()); ++k) at = at.next_sibling(way[i].c_str());
            parent = at ? at : parent.append_child(way[i].c_str());
        }
    }
    auto with_it = [&] {
        // its name comes back in its macro, too: that one has kept a name of the mod's, which no field shows any more
        std::string macro;
        if (const auto path = macro_path(kind, old, &macro); !path.empty() && !own_file(path) && base_->opens(path) && exists(path)) {
            const auto name_in = [&](const pugi::xml_document& d) { return macro_element(d, macro).child("properties").child("identification"); };
            const auto was_doc = document(path, false), now_doc = document(path);
            const auto was = name_in(*was_doc), now = name_in(*now_doc);
            for (const char* key : {"name", "description"})
                if (auto a = now.attribute(key), b = was.attribute(key); a && b && std::string_view(a.value()) != b.value())
                    name_in(editable(files, *this, path)).attribute(key).set_value(b.value());
        }
        if (kind.id == "diplomacyevent" && exists("md/diplomacy.xml")) rejoin_event_draw(editable(files, *this, "md/diplomacy.xml"), *document("md/diplomacy.xml", false), id);
        if (kind.id == "gate") put_back_gate_ends(*this, old, files), fit_gates(*this, files);
        if (kind.id == "clusterposition") check_cell(*this, files, kind, id), put_back_with_cluster(*this, old, files), fit_gates(*this, files);
    };
    // at its old place: behind the nearest neighbour before it that is still there
    for (auto n = old.previous_sibling(); n; n = n.previous_sibling()) {
        if (n.type() != pugi::node_element) continue;
        if (auto here = find_row(doc, kind, row_id(kind, n))) {
            here.parent().insert_copy_after(old, here);
            with_it();
            return files;
        }
    }
    // (the first of its list: before the next that is there. Kinds whose rows stand in several lists would else land in the first)
    for (auto n = old.next_sibling(); n; n = n.next_sibling()) {
        if (n.type() != pugi::node_element) continue;
        if (auto here = find_row(doc, kind, row_id(kind, n))) {
            here.parent().insert_copy_before(old, here);
            with_it();
            return files;
        }
    }
    parent.prepend_copy(old);
    with_it();
    return files;
}

EditedFiles EntityStore::create(const EntityKind& kind, std::string_view new_id, std::string_view name, int lang, const pugi::xml_node& like) const {
    if (kind.blank.empty()) throw Error("a new " + kind.id + " begins as a copy of another");
    if (name.empty()) throw Error("a new " + kind.id + " needs a name");
    auto files = duplicate(kind, kind.blank, new_id, name, lang, {"scripts"});
    auto row = find_row(editable(files, *this, kind.file), kind, new_id);
    for (auto& what : kind.blank_without) {
        if (what.starts_with("@")) {
            row.remove_attribute(what.c_str() + 1);
            continue;
        }
        const auto slash = what.rfind('/');
        auto parent = slash == std::string::npos ? row : row.first_element_by_path(what.substr(0, slash).c_str());
        while (parent && parent.remove_child(what.substr(slash + 1).c_str())) {}
    }
    for (auto n : like.children())
        if (n.type() == pugi::node_element) row.append_copy(n);
    if (kind.blank_with) kind.blank_with(row);
    return files;
}

EditedFiles EntityStore::remove(const EntityKind& kind, std::string_view id) const {
    if (!kind.only.empty()) throw Error(kind.id + " is not taken out: its values are");
    if (kind.no_remove) throw Error("a " + kind.id + " is not taken out");
    if (kind.id == "terraformingworld" && find_row(*document(kind.file, false), kind, id)) throw Error("a world to terraform is a step of the game's script that others start: only its values can be changed");
    // places and gates hang together with other files
    if (kind.id == "gate") return remove_gate(*this, id);
    if (kind.id == "cluster" || kind.id == "sector") return remove_place(*this, id);
    EditedFiles files;
    auto& doc = editable(files, *this, kind.file);
    auto row = find_row(doc, kind, id);
    if (!row) throw MessageError({kGone, {std::string(id)}});
    if (kind.id == "colour") release_colour(doc, *document(kind.file, false), id);
    // a duplicate's own macro goes with it
    std::string macro;
    if (auto path = macro_path(kind, row, &macro); own_file(path)) {
        auto index = editable(files, *this, "index/macros.xml").document_element();
        if (auto entry = index.find_child_by_attribute("entry", "name", macro.c_str())) index.remove_child(entry);
        // and the component it got when that was changed (component_to_edit), unless another copy uses it
        const auto element = macro_element(*document(path), macro);
        const std::string ref = element.child("component").attribute("ref").value();
        if (const auto file = component_path(element); own_file(file) && lower_ascii(ref + "_macro") == lower_ascii(macro)) {
            const bool shared = std::any_of(game_->files().begin(), game_->files().end(), [&](auto& f) {
                if (!own_file(f.first) || f.first == path || f.first.find("/macros/") == f.first.npos || !f.first.ends_with(".xml")) return false;
                auto other = document(f.first);
                return static_cast<bool>(other->document_element().find_child([&](pugi::xml_node m) { return lower_ascii(m.child("component").attribute("ref").value()) == lower_ascii(ref); }));
            });
            if (!shared) {
                auto components = editable(files, *this, "index/components.xml").document_element();
                if (auto entry = components.find_child_by_attribute("entry", "name", ref.c_str())) components.remove_child(entry);
                files[file] = nullptr;
            }
        }
        // likewise the projectile (shot_to_edit)
        if (std::string shot; has_fields_in(kind, 3))
            if (const auto file = shot_path(element, &shot); own_file(file) && lower_ascii(shot) == "bullet_" + lower_ascii(macro)) {
                const auto others = same_shot(kind, id, kEnglish);
                if (others.empty()) {
                    if (auto entry = index.find_child_by_attribute("entry", "name", shot.c_str())) index.remove_child(entry);
                    files[file] = nullptr;
                }
            }
        if (has_fields_in(kind, 6))
            for (auto c : element.child("connections").children("connection")) drop_pad(files, c.child("macro").attribute("ref").value(), macro);
        if (kind.id == "ship") join_movement(files, *this, "", macro);
        for (auto& s : kind.sections)
            for (auto& f : s.fields)
                if (f.part == 5)
                    if (const auto h = hangar_of(element, f.hangar, true); h.macro) drop_hangar(files, h, macro, static_cast<bool>(given_hangar(element, h.name)));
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
    // (an event the script still draws would be started without there being one: also when it is the game's)
    if (kind.leave_scripts && (kind.id == "diplomacyevent" || !find_row(*document(kind.file, false), kind, id)))
        for (auto& path : scripts_naming(id)) {
            pugi::xml_document script;
            script.reset(*document(path));
            if (kind.leave_scripts(script, *document(path, false), id)) editable(files, *this, path).reset(script);
        }
    if (kind.id == "diplomacyoption" && std::ranges::distance(row.parent().children("option")) < 2) throw MessageError({L("The last one cannot go: the game always draws one."), {}});
    row.parent().remove_child(row);
    // one of the project's own takes its ships, stations and jobs along; what names one of the game's stays for its return
    if (kind.id == "faction" && !find_row(*document(kind.file, false), kind, id)) drop_faction(*this, id, files);
    if (kind.id == "job" && !find_row(*document(kind.file, false), kind, id)) drop_job_ship(*this, id, files);
    if (has_fields_in(kind, 6)) settle_docking(files);
    return files;
}

std::vector<EntityStore::Contradiction> EntityStore::contradictions(int lang) const {
    std::vector<Contradiction> out;
    std::set<std::pair<std::string, std::string>> seen;
    for (auto& change : project_changes(lang)) {
        auto kind = find_entity_kind(change.kind);
        if (!kind || change.action == "removed" || !seen.emplace(change.kind, change.id).second) continue;
        const auto d = read(*kind, change.id, lang);
        if (!d) continue;
        using Values = std::map<std::string, EntityValue>;
        auto text = [](const Values& v, const std::string& key) {
            auto it = v.find(key);
            return it == v.end() ? std::string() : it->second.text;
        };
        // <name>min, <name>max and, for a price, <name>average among `fields`; a pair the game has just so is its own affair
        auto check = [&](const std::vector<Field>& fields, const Values& now, const std::function<bool(const std::vector<std::string>&)>& as_game) {
            for (auto& f : fields) {
                if (!(f.key == "min" || f.key.ends_with("_min")) || (f.type != FieldType::Number && f.type != FieldType::Integer)) continue;
                const std::string stem = f.key.substr(0, f.key.size() - 3);
                const std::string a = text(now, f.key), b = text(now, stem + "max"), mid = text(now, stem + "average");
                const auto low = number(a), high = number(b), middle = number(mid);
                std::optional<Message> m;
                if (low && high && *low > *high) m = {L("The minimum %1 lies above the maximum %2."), {a, b}};
                else if (middle && ((low && *middle < *low) || (high && *middle > *high))) m = {L("The average price has to lie between the minimum and the maximum."), {}};
                if (m && !as_game({f.key, stem + "max", stem + "average"})) out.push_back({change.kind, change.id, d->summary.name, f.key, f.label, *m});
            }
        };
        for (auto& s : kind->sections) {
            check(s.fields, d->values, [&](auto& keys) {
                return std::all_of(keys.begin(), keys.end(), [&](auto& k) { return !d->game_values.empty() && text(d->game_values, k) == text(d->values, k); });
            });
            for (auto& f : s.fields) {
                if (f.type != FieldType::Rows) continue;
                const auto game = d->game_values.find(f.key);
                const auto now = d->values.find(f.key);
                if (now == d->values.end()) continue;  // (a list the entity has not, as an imported ship)
                for (auto& row : now->second.rows)
                    check(f.columns, row, [&](auto&) { return game != d->game_values.end() && std::find(game->second.rows.begin(), game->second.rows.end(), row) != game->second.rows.end(); });
            }
        }
    }
    return out;
}

// --- what the project changes ---------------------------------------------------------------------------------------------

std::vector<ProjectChange> EntityStore::project_changes(int lang) const {
    std::vector<ProjectChange> out;
    if (project_.empty()) return out;
    // macro files belong to the entity whose macro they hold: ships and equipment, by their linked macro's path
    std::map<std::string, std::vector<std::pair<const EntityKind*, std::string>>> macro_owners;
    std::set<std::string> pads_told;  // a ship's pads stand in its macro and its component: told once
    for (auto& kind : entity_kinds()) {
        if (kind.macro_ref.empty() || kind.lookup) continue;
        auto doc = document(kind.file);
        auto slash = kind.rows.rfind('/');
        for (auto row : doc->select_node(kind.rows.substr(0, slash).c_str()).node().children(kind.rows.substr(slash + 1).c_str())) {
            if (kind.accept && !kind.accept(row)) continue;
            auto path = macro_path(kind, row, nullptr);
            if (!path.empty()) macro_owners[path].emplace_back(&kind, row_id(kind, row));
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
    // the component files belong to whatever has a macro on them: asked for only when the project patches one
    std::map<std::string, std::vector<std::pair<const EntityKind*, std::string>>> component_owners;
    bool components_known = false;
    auto owners_of_component = [&](const std::string& path) {
        if (!components_known) {
            components_known = true;
            for (auto& [file, owners] : macro_owners)
                for (auto& [kind, id] : owners) try {
                    if (!has_component_fields(*kind) || is_own_ware(id)) continue;
                    std::string macro;
                    macro_path(*kind, find_row(*document(kind->file), *kind, id), &macro);
                    if (auto c = component_path(macro_element(*document(file), macro)); !c.empty()) component_owners[c].emplace_back(kind, id);
                } catch (const Error&) {  // (one that does not read owns nothing)
                }
        }
        auto it = component_owners.find(path);
        return it == component_owners.end() ? std::vector<std::pair<const EntityKind*, std::string>>() : it->second;
    };
    // the projectiles likewise, by the guns that fire them
    std::map<std::string, std::vector<std::pair<const EntityKind*, std::string>>> shot_owners;
    bool shots_known = false;
    auto owners_of_shot = [&](const std::string& path) {
        if (!shots_known) {
            shots_known = true;
            for (auto& [file, owners] : macro_owners)
                for (auto& [kind, id] : owners) try {
                    if (!has_fields_in(*kind, 3)) continue;
                    std::string macro;
                    macro_path(*kind, find_row(*document(kind->file), *kind, id), &macro);
                    if (auto s = shot_path(macro_element(*document(file), macro), nullptr); !s.empty()) shot_owners[s].emplace_back(kind, id);
                } catch (const Error&) {  // (likewise)
                }
        }
        auto it = shot_owners.find(path);
        return it == shot_owners.end() ? std::vector<std::pair<const EntityKind*, std::string>>() : it->second;
    };
    // and the cargo holds that stand where the game has them, by the ships
    std::map<std::string, std::vector<std::pair<const EntityKind*, std::string>>> hold_owners;
    std::set<std::string> holds_in_place;  // ids of those ships
    bool holds_known = false;
    auto know_holds = [&] {
        if (std::exchange(holds_known, true)) return;
        for (auto& [file, owners] : macro_owners)
            for (auto& [kind, id] : owners) try {
                if (kind->id != "ship") continue;
                std::string macro;
                macro_path(*kind, find_row(*document(kind->file), *kind, id), &macro);
                if (const auto h = hangar_of(macro_element(*document(file), macro), kCargoHold, true); h.macro && !own_file(h.path)) hold_owners[h.path].emplace_back(kind, id), holds_in_place.insert(id);
            } catch (const Error&) {  // (likewise)
            }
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
        if (auto part = percent_text(f, v.text); !part.empty()) return part;
        return !v.display.empty() ? v.display : v.text;
    };
    auto shown_cell = [](const Field& f, const std::string& key, const EntityValue& cell) {
        for (auto& c : f.columns)
            if (c.key == key)
                if (auto part = percent_text(c, cell.text); !part.empty()) return part;
        return cell.display.empty() ? cell.text : cell.display;
    };
    // the rows of `v` that `other` does not have, as text: "Energy Cells 10, Water 4"
    auto other_rows = [&](const Field& f, const EntityValue& v, const EntityValue& other) {
        std::string out;
        std::size_t listed = 0;
        for (auto& row : v.rows) {
            if (std::find(other.rows.begin(), other.rows.end(), row) != other.rows.end()) continue;
            if (++listed > 4) return out + " ...";
            std::string text;
            for (auto& [key, cell] : row)  // (a slot's path says nothing to a reader)
                if (auto s = shown_cell(f, key, cell); !s.empty() && !s.starts_with("../")) text += (text.empty() ? "" : " ") + s;
            out += (out.empty() ? "" : ", ") + text;
        }
        return out;
    };
    bool sky_told = false;
    auto entity_changes = [&](const EntityKind& kind, const std::string& id, const std::string& path, int part) {
        ProjectChange c;
        c.kind = kind.id;
        c.id = id;
        c.path = path;
        std::optional<EntityData> data;
        try {
            data = read(kind, id, lang);
        } catch (const Error&) {  // one of its files cannot be read: it is told by its own path below, the rest goes on
            auto row = find_row(*document(kind.file), kind, id);
            c.name = row ? name_of(kind, row, lang) : id;
            c.action = "changed";
            out.push_back(c);
            return;
        }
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
            if (const auto in = kind.id == "sector" ? cluster_of_sector(id) : std::string(); !in.empty()) {
                auto cluster = find_entity_kind("cluster");
                told = cluster && find_row(*document(cluster->file), *cluster, in) && !find_row(*document(cluster->file, false), *cluster, in);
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
        // a hangar of its own stands in the ship's macro, a changed hold of the game's in its own file (told as part 5)
        auto stands_in = [&](const Field& f) {
            if (f.part != 5) return f.part;
            if (f.hangar == kCargoHold && differs(f.key)) return know_holds(), holds_in_place.contains(id) ? 5 : 1;
            return 1;
        };
        for (auto& s : kind.sections)
            for (auto& f : s.fields) {
                if (f.part == 6 ? part != 1 && part != 2 : stands_in(f) != part) continue;
                if (!differs(f.key)) continue;
                if (f.part == 6 && !pads_told.insert(id).second) {
                    any = true;
                    continue;
                }
                if (!f.goes_with.empty() && differs(f.goes_with)) continue;
                auto now = data->values.find(f.key);
                auto game = data->game_values.find(f.key);
                ProjectChange fc = c;
                fc.action = "changed";
                fc.field = f.key;
                fc.label = f.label;
                fc.before = describe(f, game->second);
                fc.after = describe(f, now->second);
                if (kind.id == "gate") {  // where it leads: the sectors, not the paths
                    if (any) continue;
                    fc.before = name_of(kind, find_row(*document(kind.file, false), kind, id), lang), fc.after = c.name;
                }
                if (f.fixed_rows) {  // which of them, by name: "con_turret_01 0 0 180"
                    fc.before.clear(), fc.after.clear();
                    std::size_t listed = 0;
                    const auto& name = f.columns[0].key;
                    auto in = [&](const EntityValue& v, const std::string& key) {
                        const auto it = std::find_if(v.rows.begin(), v.rows.end(), [&](auto& x) { return x.at(name).text == key; });
                        return it == v.rows.end() ? nullptr : &*it;
                    };
                    for (auto& a : game->second.rows)
                        if (!in(now->second, a.at(name).text) && ++listed <= 4) fc.after += (fc.after.empty() ? "- " : ", - ") + a.at(name).text;
                    for (const auto& b : now->second.rows) {
                        const auto of_game = in(game->second, b.at(name).text);
                        if (!of_game) {  // a place of X4Kit's own
                            if (++listed <= 4) fc.after += (fc.after.empty() ? "+ " : ", + ") + b.at(name).text;
                            continue;
                        }
                        const auto& a = *of_game;
                        if (a == b) continue;
                        if (++listed > 4) {
                            fc.after += " ...";
                            break;
                        }
                        for (auto [row, text] : {std::pair(&a, &fc.before), std::pair(&b, &fc.after)}) {
                            *text += (text->empty() ? "" : ", ") + row->at(f.columns[0].key).text;
                            for (auto& column : f.columns)
                                if (!column.readonly && &column != &f.columns[0] && (f.part != 4 || a.at(column.key) != b.at(column.key))) *text += " " + row->at(column.key).text;
                        }
                    }
                } else if (f.type == FieldType::Rows && fc.before == fc.after) {  // as many rows as before: which ones differ
                    fc.before = other_rows(f, game->second, now->second);
                    fc.after = other_rows(f, now->second, game->second);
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
        if (kind.id == "cluster" && part == 0 && system_changed(*this, id)) {
            ProjectChange fc = c;
            fc.action = "changed", fc.field = "system", fc.label = L("Star system");
            fc.before = system_text(*this, id, lang, false), fc.after = system_text(*this, id, lang);
            out.push_back(std::move(fc));
            any = true;
        }
        if (!any && kind.id == "cluster" && sky_changed(*this, id)) {  // its picture came with the other sky: that is told by the map's file
            sky_told = true;
            return;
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
    // a component with nothing but places for pads and hangars more: the ship's macro says it
    auto only_docks = [&](const pugi::xml_document& now, const pugi::xml_document& before) {
        pugi::xml_document a;
        a.reset(now);
        for (auto component : a.document_element().children("component"))
            for (auto c = component.child("connections").first_child(); c;) {
                const auto next = c.next_sibling();
                const std::string_view name = c.attribute("name").value();
                if (name.starts_with(kPadPlace) || name.starts_with(kHangarPlace)) c.parent().remove_child(c);
                c = next;
            }
        return xml_equal(a.document_element(), before.document_element());
    };
    auto only_docking = [&](const std::string& path) {
        pugi::xml_document a;
        a.reset(*document(path));
        const auto before = document(path, false);
        a.select_node(kDockAt).attribute().set_value(before->select_node(kDockAt).attribute().value());
        return xml_equal(a.document_element(), before->document_element()) && small_ship_has_pad(nullptr);
    };
    // a component whose animations only have other frames: the ship's movements say it
    auto only_frames = [&](const pugi::xml_document& now, const pugi::xml_document& before) {
        pugi::xml_document a, b;
        a.reset(now), b.reset(before);
        for (auto* d : {&a, &b})
            for (auto n : d->select_nodes("//connection/animations/animation"))
                for (auto key : {"start", "end"}) n.node().remove_attribute(key);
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
        if (path.ends_with(".xml")) try {
            std::string why;
            for (auto& p : vf.patches)
                if (p.owner == project_ && !game_->patch_document(p, why)) throw Error(why);
            if (path.starts_with("t/")) continue;  // the texts of changed names: shown as the name's change
            document(path);
        } catch (const Error& e) {  // no XML, the game cannot read it either: one such file is no reason to hide the rest
            ProjectChange c;
            c.path = c.name = path;
            c.action = "broken";
            c.after = e.what();
            out.push_back(std::move(c));
            continue;
        }
        if (path.starts_with("t/")) continue;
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
        if (path.ends_with("_data.ani") && vf.base->owner == project_ && !own_file(path)) {
            for (auto& [kind, id] : owners_of_component(path.substr(0, path.size() - 9) + ".xml"))
                if (has_fields_in(*kind, 4)) known = true, entity_changes(*kind, id, path, 4);
            if (known) continue;
        }
        for (auto& kind : entity_kinds()) {  // (and so are the scripts it joined)
            if (!kind.leave_scripts || !game_->find(kind.file) || !(path.starts_with("md/") || path.find("/md/") != path.npos) || own_file(path)) continue;
            pugi::xml_document rest;
            rest.reset(*document(path));
            auto now = document(kind.file), before = document(kind.file, false);
            for (auto n : rows_of_kind(*now, kind))
                if (const std::string id = row_id(kind, n); !find_row(*before, kind, id))
                    kind.leave_scripts(rest, *document(path, false), id);
            only_companions |= xml_equal(rest.document_element(), document(path, false)->document_element());
        }
        if (only_companions || (std::find(std::begin(kDockScripts), std::end(kDockScripts), path) != std::end(kDockScripts) && vf.base->owner != project_ && only_docking(path))) continue;
        // the points of a pad for all ships that have it: a page of its own
        if (!own_file(path) && macro_file(path)) {
            pugi::xml_document rest;
            rest.reset(*document(path));
            std::vector<std::string> pointed;
            for (auto m : rest.document_element().children("macro")) {
                if (std::string_view(m.attribute("class").value()) != "dockarea") continue;
                bool any = false;
                for (auto c : m.child("connections").children("connection"))
                    if (auto ref = c.child("macro").attribute("ref"); std::string_view(ref.value()).find(kPadCopy) != std::string_view::npos) ref.set_value(pad_original(ref.value()).c_str()), any = true;
                auto area = m.child("component").attribute("ref");
                if (const std::string name = area.value(); name.find(kPadCopy) != name.npos) area.set_value(name.substr(0, name.find(kPadCopy)).c_str()), any = true;
                if (any) pointed.push_back(m.attribute("name").value());
            }
            for (auto& id : pointed) {
                ProjectChange c;
                c.kind = "padpoints";
                c.id = c.name = id;
                c.path = path;
                c.action = "changed";
                out.push_back(std::move(c));
            }
            if (!pointed.empty() && xml_equal(rest.document_element(), document(path, false)->document_element())) continue;
        }
        const auto before_file = out.size();
        sky_told = false;
        for (auto& kind : entity_kinds()) {
            if (kind.file != path || kind.lookup) continue;
            known = true;
            auto now = document(path), before = document(path, false);
            auto rows = [&](const pugi::xml_document& d) {
                std::map<std::string, pugi::xml_node> r;
                for (auto n : rows_of_kind(d, kind))
                    if (auto id = row_id(kind, n); counts(kind, n, id)) r.emplace(id, n);
                return r;
            };
            auto a = rows(*before), b = rows(*now);
            for (auto& [id, n] : b)
                if (auto it = a.find(id); it == a.end() || !same_row(kind, n, it->second)) entity_changes(kind, id, path, 0);
            for (auto& [id, n] : a)
                if (!b.contains(id)) entity_changes(kind, id, path, 0);
        }
        if (auto it = macro_owners.find(path); it != macro_owners.end()) {
            known = true;
            names_only = !own_file(path) && same_but_names(*document(path), *document(path, false));
            if (!names_only)
                for (auto& [kind, id] : it->second) entity_changes(*kind, id, path, 1);
        }
        bool frames_only = false;  // or its docks
        if (!known && !own_file(path) && path.ends_with(".xml") && std::string_view(document(path)->document_element().name()) == "components")
            for (auto& [kind, id] : owners_of_component(path)) {
                known = true;
                if (frames_only = only_frames(*document(path), *document(path, false)) || only_docks(*document(path), *document(path, false)); frames_only) break;
                entity_changes(*kind, id, path, 2);
            }
        if (frames_only) continue;
        if (!known && macro_file(path))
            for (auto& [kind, id] : owners_of_shot(path)) known = true, entity_changes(*kind, id, path, 3);
        if (!known && !own_file(path) && macro_file(path)) {
            know_holds();
            if (const auto it = hold_owners.find(path); it != hold_owners.end())
                for (auto& [kind, id] : it->second) known = true, entity_changes(*kind, id, path, 5);
        }
        // a copy's own component is part of its being new
        if (own_file(path) && !known && path.ends_with(".xml") && std::string_view(document(path)->document_element().name()) == "components") {
            const auto stem = path.substr(path.rfind('/') + 1, path.size() - path.rfind('/') - 5);
            known = macro_owners.contains(path.substr(0, path.rfind('/') + 1) + "macros/" + stem + "_macro.xml") && !is_own_ware(stem);
        }
        // likewise a ship's own hangar
        if (own_file(path) && !known && path.find("/macros/shipstorage_") != path.npos && path.ends_with("_macro.xml"))
            known = hangar_in_use(path.substr(path.rfind('/') + 1, path.size() - path.rfind('/') - 5), "");
        // and a pad with an approach of its own, which stands in the ship's rows
        if (own_file(path) && path.find("/structures/dock/") != path.npos && path.find(kPadCopy) != path.npos) known = true;
        // what duplicating and renaming bring along is told by the entity already
        if (own_file(path) && known) continue;
        std::vector<std::string> skies;
        if (std::vector<MapAddition> regions; out.size() == before_file && !own_file(path) && only_map_additions(*this, path, regions, skies)) {
            for (auto& cluster : skies) {
                ProjectChange c;
                c.kind = "cluster";
                c.id = cluster;
                c.name = sky_name(*this, cluster, lang);
                c.path = path;
                c.action = "changed";
                c.field = "sky";
                c.label = L("Sky");
                c.before = c.name;
                c.after = sky_name(*this, sky_of(*this, cluster), lang);
                out.push_back(std::move(c));
            }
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
        if ((path == "index/macros.xml" || path == "index/components.xml" || path == "libraries/icons.xml") && only_own_entries(*document(path), *document(path, false))) continue;
        if (known && out.size() == before_file && names_only) continue;
        if (known && out.size() == before_file && sky_told) continue;
        // (a patch without a single operation changes nothing: only an author's notes are left in it)
        auto empty = [&](const FileRef& p) {
            if (p.owner != project_) return true;
            try {
                const auto patch = parse_xml(game_->read(p), p.origin());
                return is_diff_document(*patch) && !patch->document_element().find_child([](auto n) { return n.type() == pugi::node_element; });
            } catch (const Error&) {
                return false;
            }
        };
        if (path.ends_with(".xml") && vf.base && vf.base->owner != project_ && std::all_of(vf.patches.begin(), vf.patches.end(), empty)) continue;
        if (!known || out.size() == before_file) {  // (also a row of a known file that no kind takes)
            ProjectChange c;
            c.path = path;
            c.name = path;
            c.action = vf.base && vf.base->owner == project_ ? "added" : "changed";
            out.push_back(std::move(c));
        }
    }
    // what stands in several files of the map, told by the place
    for (auto& cluster : clusters_with_other_ways(*this)) {
        ProjectChange c;
        c.kind = "cluster", c.id = cluster, c.action = "changed", c.path = "maps/xu_ep2_universe/clusters.xml";
        const auto kind = find_entity_kind("cluster");
        const auto row = find_row(*document(kind->file), *kind, cluster);
        c.name = row ? name_of(*kind, row, lang) : cluster;
        c.field = "ways", c.label = L("Superhighways");
        c.before = ways_text(*this, cluster, lang, false), c.after = ways_text(*this, cluster, lang);
        out.push_back(std::move(c));
    }
    if (game_->files().contains("libraries/highwayconfigurations.xml"))
        for (auto& h : highway_looks(*this, {}, lang)) {
            ProjectChange c;
            c.kind = "highway", c.id = h.id, c.name = highway_name(h), c.action = "changed", c.path = "libraries/highwayconfigurations.xml";
            auto label = [&](const std::string& macro) {
                for (auto& m : highway_models())
                    if (normalize_path(m.macro) == normalize_path(macro)) return m.label;
                for (auto& m : own_highway_models(*this, lang))
                    if (normalize_path(m.macro) == normalize_path(macro)) return m.label;
                return macro;
            };
            for (auto [field, name, was, now] : {std::tuple{"sign", L("Signs"), h.was.sign, h.now.sign}, {"entry", L("Entrance"), h.was.entry, h.now.entry}, {"exit", L("Exit"), h.was.exit, h.now.exit}}) {
                if (normalize_path(was) == normalize_path(now)) continue;
                c.field = field, c.label = name, c.before = label(was), c.after = label(now), c.target = h.sector;
                out.push_back(c);
            }
        }
    for (auto& g : gates_with_other_model(*this)) {
        ProjectChange c;
        c.kind = "gate", c.id = g.connection, c.action = "changed", c.path = "maps/xu_ep2_universe/zones.xml";
        const auto kind = find_entity_kind("gate");
        c.name = name_of(*kind, find_row(*document(kind->file), *kind, g.connection), lang);
        c.field = "model", c.label = L("Model");
        auto label = [&](const std::string& macro) {
            for (auto& m : gate_models())
                if (normalize_path(m.macro) == normalize_path(macro)) return m.label;
            for (auto& m : own_gate_models(*this, lang))
                if (normalize_path(m.macro) == normalize_path(macro)) return m.label;
            return macro;
        };
        c.before = label(g.before), c.after = label(g.after);
        out.push_back(std::move(c));
    }
    return out;
}

}  // namespace x4
