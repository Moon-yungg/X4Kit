// construction plans, see x4/station.h
#include "x4/station.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <string>
#include <vector>

#include "x4/error.h"
#include "x4/gamelog.h"
#include "x4/xml.h"

namespace x4 {

Transform plan_place(const pugi::xml_node& entry) {
    auto t = read_offset(entry);
    const auto r = entry.child("offset").child("rotation");
    if (!r) return t;
    // Yaw about y, then pitch about x, then roll about z, both of these negative: so 7510 of the 7533 joints of the game's plans
    // meet within a metre, and in no other order or sign as many
    auto half = [&](const char* name) {
        const double v = r.attribute(name).as_double();
        return std::isfinite(v) ? static_cast<float>(std::remainder(v, 360.0) * std::numbers::pi / 360) : 0.0f;
    };
    const float y = half("yaw"), p = -half("pitch"), z = -half("roll");
    const Transform yaw{{0, 0, 0}, {0, std::sin(y), 0, std::cos(y)}}, pitch{{0, 0, 0}, {std::sin(p), 0, 0, std::cos(p)}}, roll{{0, 0, 0}, {0, 0, std::sin(z), std::cos(z)}};
    t.rot = (yaw * pitch * roll).rot;
    return t;
}

void settle_plan(pugi::xml_node plan) {
    std::vector<pugi::xml_node> all;
    std::map<std::string, std::size_t> by_index;
    for (auto e : plan.children("entry")) {
        by_index.try_emplace(e.attribute("index").value(), all.size());
        all.push_back(e);
    }
    constexpr std::size_t kFree = static_cast<std::size_t>(-1);
    std::vector<std::size_t> hangs(all.size(), kFree);
    auto let_go = [&](std::size_t i) {
        while (all[i].remove_child("predecessor")) {}
        all[i].remove_attribute("connection");
        hangs[i] = kFree;
    };
    for (std::size_t i = 0; i < all.size(); ++i) {
        const auto to = all[i].child("predecessor");
        const auto at = to ? by_index.find(to.attribute("index").value()) : by_index.end();
        if (at == by_index.end() || at->second == i || !*to.attribute("connection").value() || !*all[i].attribute("connection").value()) let_go(i);
        else hangs[i] = at->second;
    }
    // each after the one it hangs at, else in the order they have
    std::vector<std::size_t> order;
    std::vector<char> state(all.size(), 0);  // 0 to do, 1 on the way, 2 done
    for (std::size_t i = 0; i < all.size(); ++i) {
        std::vector<std::size_t> way;
        for (auto at = i; at != kFree && state[at] != 2; at = hangs[at]) {
            if (state[at] == 1) {  // a ring
                let_go(way.back());
                break;
            }
            state[at] = 1;
            way.push_back(at);
        }
        for (; !way.empty(); way.pop_back()) state[way.back()] = 2, order.push_back(way.back());
    }
    std::vector<std::size_t> number(all.size());
    bool moved = false;
    for (std::size_t n = 0; n < order.size(); ++n) number[order[n]] = n + 1, moved |= order[n] != n;
    if (moved) {
        const auto mark = plan.insert_child_before("entry", all[0]);
        auto last = mark;
        for (auto i : order) last = plan.insert_move_after(all[i], last);
        plan.remove_child(mark);
    }
    for (std::size_t i = 0; i < all.size(); ++i) {
        auto set = [](pugi::xml_node n, std::size_t to) {
            auto a = n.attribute("index");
            if (!a) a = n.prepend_attribute("index");
            if (const auto text = std::to_string(to); text != a.value()) a.set_value(text.c_str());
        };
        set(all[i], number[i]);
        auto offset = all[i].child("offset");
        if (hangs[i] != kFree) {
            auto to = all[i].child("predecessor");
            set(to, number[hangs[i]]);
            for (auto n = to.previous_sibling(); n; n = n.previous_sibling())
                if (n == offset) {  // (the game writes the joint first)
                    all[i].insert_move_before(to, offset);
                    break;
                }
        }
        for (auto name : {"rotation", "quaternion"})
            if (auto n = offset.child(name); n && !n.first_attribute()) offset.remove_child(n);
        if (offset && !offset.first_child() && !offset.first_attribute()) all[i].remove_child(offset);  // (at the station's own middle)
        for (auto upgrades = all[i].child("upgrades"); auto name : {"groups", ""}) {
            auto n = *name ? upgrades.child(name) : upgrades;
            if (n && !n.first_child() && !n.first_attribute()) n.parent().remove_child(n);
        }
    }
}

std::vector<std::filesystem::path> saved_plan_files() {
    std::vector<std::filesystem::path> out;
    const auto folder = find_user_folder();
    std::error_code ec;
    if (folder.empty()) return out;
    if (std::filesystem::is_regular_file(folder / "constructionplans.xml", ec)) out.push_back(folder / "constructionplans.xml");
    for (auto& f : std::filesystem::directory_iterator(folder / "constructionplan", ec))
        if (f.is_regular_file(ec) && f.path().extension() == ".xml" && out.size() < 200) out.push_back(f.path());
    return out;
}

namespace {
// (the game reads a list of plans, and an exported file may hold one alone)
std::vector<pugi::xml_node> plans_of(const pugi::xml_document& doc) {
    const auto root = doc.document_element();
    if (std::string_view(root.name()) == "plan") return {root};
    std::vector<pugi::xml_node> out;
    for (auto p : root.children("plan")) out.push_back(p);
    return out;
}
}  // namespace

std::vector<SavedPlan> read_saved_plans(const std::filesystem::path& file, const KnownMacro& known) {
    const auto doc = load_xml_file(file);
    std::vector<SavedPlan> out;
    for (auto p : plans_of(*doc)) {
        SavedPlan s{p.attribute("id").value(), p.attribute("name").value(), 0, {}, {}};
        for (auto e : p.children("entry")) {
            ++s.modules;
            const std::string macro = e.attribute("macro").value();
            if (!known(e.attribute("macro").value()) && std::find(s.missing.begin(), s.missing.end(), macro) == s.missing.end()) s.missing.push_back(macro);
        }
        for (auto x : p.child("patches").children("patch")) s.extensions.emplace_back(x.attribute("name") ? x.attribute("name").value() : x.attribute("extension").value());
        out.push_back(std::move(s));
    }
    return out;
}

std::unique_ptr<pugi::xml_document> known_part_of_plan(const pugi::xml_document& file, std::string_view id, const KnownMacro& known) {
    auto out = std::make_unique<pugi::xml_document>();
    for (auto p : plans_of(file)) {
        if (id != p.attribute("id").value()) continue;
        auto plan = out->append_child("plan");
        for (auto e : p.children("entry")) {
            if (!known(e.attribute("macro").value())) continue;
            auto copy = plan.append_copy(e);
            auto groups = copy.child("upgrades").child("groups");
            for (auto n = groups.first_child(); n;) {
                const auto next = n.next_sibling();
                if (n.attribute("macro") && !known(n.attribute("macro").value())) groups.remove_child(n);
                n = next;
            }
        }
        if (!plan.first_child()) throw Error("none of the modules of this plan is in the game and its mods as they are loaded now");
        settle_plan(plan);
        return out;
    }
    throw Error("no plan " + std::string(id) + " in this file");
}

}  // namespace x4
