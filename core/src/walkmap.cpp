// The walking map of a dock, reckoned offline (x4/walkmap.h). The steps are Recast's, in the game's order (X4.exe 9.00, 108a210):
// spans, low obstacles, ledges, headroom, the body's width, areas. Heights stay exact here where the game counts them in
// cells of 0.11 m from the lowest point of all: a step is allowed when it is wherever that point lies
#include "x4/walkmap.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

#include "x4/gamefs.h"
#include "x4/entity.h"
#include "x4/message.h"
#include "x4/model.h"

namespace x4 {
namespace {

using V3 = std::array<float, 3>;
constexpr int kTile = 256;
constexpr float kFar = std::numeric_limits<float>::infinity();
constexpr int kSide[4][2] = {{-1, 0}, {0, 1}, {1, 0}, {0, -1}};

V3 sub(V3 a, V3 b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
V3 cross(V3 a, V3 b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }

struct Tri {
    V3 v[3];
    std::uint32_t piece;
    bool floor;  // flat enough, and its upper side
};
struct Span {
    int cell;
    float lo, hi;
    std::uint32_t piece;
    bool floor;
};

// the part of a convex polygon on one side of a line across `axis`; at most one corner more
struct Poly {
    V3 v[10];
    int n = 0;
};
Poly cut(const Poly& in, int axis, float at, bool above) {
    Poly out;
    for (int i = 0, j = in.n - 1; i < in.n; j = i++) {
        const auto k = static_cast<std::size_t>(axis);
        const float a = above ? in.v[j][k] - at : at - in.v[j][k], b = above ? in.v[i][k] - at : at - in.v[i][k];
        if ((a >= 0) != (b >= 0) && out.n < 10) {
            const float s = a / (a - b);
            V3 p;
            for (std::size_t c = 0; c < 3; ++c) p[c] = in.v[j][c] + (in.v[i][c] - in.v[j][c]) * s;
            out.v[out.n++] = p;
        }
        if (b >= 0 && out.n < 10) out.v[out.n++] = in.v[i];
    }
    return out;
}

void rasterize(const Tri& t, int x0, int z0, int width, float cell, std::vector<Span>& out) {
    Poly p;
    p.n = 3;
    for (int k = 0; k < 3; ++k) p.v[k] = t.v[k];
    auto range = [&](const Poly& q, std::size_t axis, int from) {
        float lo = kFar, hi = -kFar;
        for (int i = 0; i < q.n; ++i) lo = std::min(lo, q.v[i][axis]), hi = std::max(hi, q.v[i][axis]);
        return std::pair{std::max(0, static_cast<int>(std::floor(lo / cell)) - from), std::min(width - 1, static_cast<int>(std::floor(hi / cell)) - from)};
    };
    const auto [za, zb] = range(p, 2, z0);
    for (int z = za; z <= zb; ++z) {
        const Poly row = cut(cut(p, 2, static_cast<float>(z0 + z) * cell, true), 2, static_cast<float>(z0 + z + 1) * cell, false);
        if (row.n < 3) continue;
        const auto [xa, xb] = range(row, 0, x0);
        for (int x = xa; x <= xb; ++x) {
            const Poly q = cut(cut(row, 0, static_cast<float>(x0 + x) * cell, true), 0, static_cast<float>(x0 + x + 1) * cell, false);
            if (q.n < 3) continue;
            float lo = kFar, hi = -kFar;
            for (int i = 0; i < q.n; ++i) lo = std::min(lo, q.v[i][1]), hi = std::max(hi, q.v[i][1]);
            out.push_back({z * width + x, lo, hi, t.piece, t.floor});
        }
    }
}

struct Sets {
    std::vector<std::uint32_t> up;
    std::uint32_t root(std::uint32_t i) {
        while (up[i] != i) i = up[i] = up[up[i]];
        return i;
    }
    void join(std::uint32_t a, std::uint32_t b) { up[root(a)] = root(b); }
};

}  // namespace

// surfaces cut into cells, all in all: 6 s of work. 69 of the game's 82 docks and yards stay below it whole; round an own floor all do
constexpr std::size_t kMostSpans = 16'000'000;

float WalkRules::step() const { return std::ceil(climb / height - 1e-4f) * height; }

WalkRules walk_rules(const GameFs& fs) {
    WalkRules r;
    if (!fs.find("libraries/parameters.xml")) return r;
    const auto doc = fs.merge_xml("libraries/parameters.xml");
    auto take = [&](const char* node, const char* key, float& to, float lo, float hi) {
        const float v = doc.doc->select_node((std::string("//platformnavigation/") + node).c_str()).node().attribute(key).as_float(to);
        if (v >= lo && v <= hi) to = v;  // (a mod's odd figure: the game's)
    };
    take("navmesh", "cellwidth", r.cell, 0.02f, 2), take("navmesh", "cellheight", r.height, 0.02f, 2);
    take("navmesh", "maxslope", r.slope, 1, 89), take("navmesh", "maxclimb", r.climb, 0.01f, 5);
    take("navmesh", "minregionarea", r.smallest, 0, 1e6f);
    take("crowd", "maxwidth", r.width, 0, 5), take("crowd", "maxheight", r.tall, 0.1f, 10);
    return r;
}

WalkMap walk_map(std::span<const WalkPiece> pieces, const WalkRules& rules, const std::optional<Bounds>& within) {
    WalkMap map;
    map.rules = rules;
    const float cell = rules.cell, step = rules.step() + 1e-3f, flat = std::cos(rules.slope * 0.01745329252f);
    const int reach = static_cast<int>(std::ceil(rules.width / cell - 1e-4f));
    const float tall = std::ceil(rules.tall / rules.height - 1e-4f) * rules.height;

    std::vector<Tri> tris;
    Bounds all;
    for (std::uint32_t i = 0; i < pieces.size(); ++i) {
        const auto& m = pieces[i].mesh;
        const std::size_t n = m.vertex_count();
        for (std::size_t k = 0; k + 2 < m.indices.size(); k += 3) {
            Tri t;
            bool good = true;
            for (std::size_t c = 0; c < 3 && good; ++c) {
                const std::size_t v = m.indices[k + c];
                if (!(good = v < n)) break;
                t.v[c] = pieces[i].place.apply({m.positions[v * 3], m.positions[v * 3 + 1], m.positions[v * 3 + 2]});
                for (float f : t.v[c]) good &= std::isfinite(f) && std::abs(f) < 1e6f;
            }
            if (!good) continue;
            const V3 up = cross(sub(t.v[2], t.v[0]), sub(t.v[1], t.v[0]));  // (the game's winding: clockwise from outside)
            const float l = std::sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
            if (l <= 0) continue;
            t.piece = i, t.floor = up[1] / l > flat;
            if (within) {
                bool away = false;
                for (std::size_t c = 0; c < 3; ++c)
                    away |= std::min({t.v[0][c], t.v[1][c], t.v[2][c]}) > within->max[c] || std::max({t.v[0][c], t.v[1][c], t.v[2][c]}) < within->min[c];
                if (away) continue;
            }
            for (auto& v : t.v) all.add(v.data());
            tris.push_back(t);
        }
    }
    if (tris.empty()) return map;
    if (within)
        for (std::size_t c = 0; c < 3; ++c) all.min[c] = std::max(all.min[c], within->min[c]), all.max[c] = std::min(all.max[c], within->max[c]);
    const float side = cell * kTile;
    const auto too_much = [] { return MessageError({L("There is too much ground to reckon where people can walk."), {}}); };
    if (all.max[0] - all.min[0] > 2200 || all.max[2] - all.min[2] > 2200) throw too_much();
    const int tx0 = static_cast<int>(std::floor(all.min[0] / side)), tz0 = static_cast<int>(std::floor(all.min[2] / side));
    const int nx = static_cast<int>(std::floor(all.max[0] / side)) - tx0 + 1, nz = static_cast<int>(std::floor(all.max[2] / side)) - tz0 + 1;

    const int border = reach + 3, width = kTile + 2 * border;
    std::vector<std::vector<std::uint32_t>> in_tile(static_cast<std::size_t>(nx) * static_cast<std::size_t>(nz));
    for (std::uint32_t i = 0; i < tris.size(); ++i) {
        const auto& t = tris[i];
        auto from = [&](std::size_t c, int t0) { return std::max(0, static_cast<int>(std::floor((std::min({t.v[0][c], t.v[1][c], t.v[2][c]}) - static_cast<float>(border) * cell) / side)) - t0); };
        auto to = [&](std::size_t c, int t0, int n) { return std::min(n - 1, static_cast<int>(std::floor((std::max({t.v[0][c], t.v[1][c], t.v[2][c]}) + static_cast<float>(border) * cell) / side)) - t0); };
        for (int z = from(2, tz0); z <= to(2, tz0, nz); ++z)
            for (int x = from(0, tx0); x <= to(0, tx0, nx); ++x) in_tile[static_cast<std::size_t>(z * nx + x)].push_back(i);
    }

    Sets sets;
    std::vector<WalkMap::Ground> ground;
    std::size_t work = 0;
    for (int tz = 0; tz < nz; ++tz)
        for (int tx = 0; tx < nx; ++tx) {
            const auto& list = in_tile[static_cast<std::size_t>(tz * nx + tx)];
            if (list.empty()) continue;
            const int x0 = (tx0 + tx) * kTile - border, z0 = (tz0 + tz) * kTile - border;
            std::vector<Span> raw;
            for (auto i : list) {
                rasterize(tris[i], x0, z0, width, cell, raw);
                if (raw.size() > kMostSpans - work) throw too_much();
            }
            work += raw.size();
            std::sort(raw.begin(), raw.end(), [](auto& a, auto& b) { return a.cell != b.cell ? a.cell < b.cell : a.lo != b.lo ? a.lo < b.lo : a.hi < b.hi; });
            std::vector<Span> spans;
            std::vector<std::uint32_t> first(static_cast<std::size_t>(width) * static_cast<std::size_t>(width) + 1, 0);
            for (auto& r : raw) {
                if (!spans.empty() && spans.back().cell == r.cell && r.lo <= spans.back().hi + rules.height) {
                    auto& s = spans.back();
                    if (std::abs(r.hi - s.hi) <= step) {
                        if (r.floor && (!s.floor || r.hi > s.hi)) s.piece = r.piece;
                        s.floor |= r.floor;
                    } else if (r.hi > s.hi) {
                        s.floor = r.floor, s.piece = r.piece;
                    }
                    s.hi = std::max(s.hi, r.hi);
                } else {
                    spans.push_back(r);
                }
            }
            for (auto& s : spans) ++first[static_cast<std::size_t>(s.cell) + 1];
            std::partial_sum(first.begin(), first.end(), first.begin());
            auto over = [&](std::size_t i) { return i + 1 < spans.size() && spans[i + 1].cell == spans[i].cell ? spans[i + 1].lo : kFar; };
            // of a column, the surfaces a person standing at i may meet: those with room above y, up to what is over i
            // (searched, not walked through: a model may stack thousands)
            auto meets = [&](std::size_t i, int column) {
                const std::size_t a = first[static_cast<std::size_t>(column)], b = first[static_cast<std::size_t>(column) + 1];
                const float y = spans[i].hi, top = over(i);
                const auto at = std::partition_point(spans.begin() + static_cast<std::ptrdiff_t>(a), spans.begin() + static_cast<std::ptrdiff_t>(b), [&](auto& s) {
                    return over(static_cast<std::size_t>(&s - spans.data())) <= y;
                });
                std::size_t from = static_cast<std::size_t>(at - spans.begin()), to = from;
                while (to < b && spans[to].hi < top) ++to;
                return std::pair{from, to};
            };
            // something low on a floor is stepped on
            for (std::size_t i = 0, last = ~std::size_t(0); i < spans.size(); ++i) {
                const bool was = spans[i].floor;
                if (!was && last != ~std::size_t(0) && last + 1 == i && spans[last].cell == spans[i].cell && spans[i].hi - spans[last].hi <= step) spans[i].floor = true;
                last = was ? i : ~std::size_t(0);
            }
            // no floor: what drops off further than a step, or climbs more than one from side to side
            std::vector<char> gone(spans.size(), 0);
            auto beside = [&](int c, int d) {
                const int x = c % width + kSide[d][0], z = c / width + kSide[d][1];
                return x < 0 || z < 0 || x >= width || z >= width ? -1 : z * width + x;
            };
            for (std::size_t i = 0; i < spans.size(); ++i) {
                if (!spans[i].floor) continue;
                const float y = spans[i].hi, top = over(i);
                float lowest = 0, lo = y, hi = y;
                for (int d = 0; d < 4; ++d) {
                    const int n = beside(spans[i].cell, d);
                    if (n < 0) continue;  // (the border's own edge, which is cut off)
                    const std::size_t a = first[static_cast<std::size_t>(n)], b = first[static_cast<std::size_t>(n) + 1];
                    if (std::min(top, a < b ? spans[a].lo : kFar) - y > tall) lowest = -kFar;
                    const auto [from, to] = meets(i, n);
                    for (std::size_t k = from; k < to; ++k) {
                        if (std::min(top, over(k)) - std::max(y, spans[k].hi) <= tall) continue;
                        const float dy = spans[k].hi - y;
                        lowest = std::min(lowest, dy);
                        if (std::abs(dy) <= step) lo = std::min(lo, spans[k].hi), hi = std::max(hi, spans[k].hi);
                    }
                }
                gone[i] = lowest < -step || hi - lo > step;
            }
            for (std::size_t i = 0; i < spans.size(); ++i)
                if (gone[i] || over(i) - spans[i].hi < tall) spans[i].floor = false;
            // the open ground, joined to its four sides; then the edge a body cannot stand on goes
            auto next = [&](std::size_t i, int d) -> std::ptrdiff_t {
                const int n = beside(spans[i].cell, d);
                if (n < 0) return -1;
                const auto [from, to] = meets(i, n);
                for (std::size_t k = from; k < to; ++k)
                    if (spans[k].floor && std::abs(spans[k].hi - spans[i].hi) <= step && std::min(over(i), over(k)) - std::max(spans[i].hi, spans[k].hi) >= tall) return static_cast<std::ptrdiff_t>(k);
                return -1;
            };
            std::vector<int> far(spans.size(), 0);
            for (std::size_t i = 0; i < spans.size(); ++i) {
                bool inner = spans[i].floor;
                for (int d = 0; d < 4 && inner; ++d) inner = next(i, d) >= 0;
                far[i] = inner ? 1 << 20 : 0;
            }
            auto pass = [&](std::size_t i, int across, int along) {
                if (!far[i]) return;
                if (const auto a = next(i, across); a >= 0) {
                    far[i] = std::min(far[i], far[static_cast<std::size_t>(a)] + 2);
                    if (const auto b = next(static_cast<std::size_t>(a), along); b >= 0) far[i] = std::min(far[i], far[static_cast<std::size_t>(b)] + 3);
                }
                if (const auto a = next(i, along); a >= 0) {
                    far[i] = std::min(far[i], far[static_cast<std::size_t>(a)] + 2);
                    if (const auto b = next(static_cast<std::size_t>(a), (across + 2) % 4); b >= 0) far[i] = std::min(far[i], far[static_cast<std::size_t>(b)] + 3);
                }
            };
            for (std::size_t i = 0; i < spans.size(); ++i) pass(i, 0, 3);
            for (std::size_t i = spans.size(); i-- > 0;) pass(i, 2, 1);
            std::vector<std::uint32_t> id(spans.size(), ~0u);
            auto kept = [&](std::size_t i) { return spans[i].floor && far[i] >= reach * 2; };
            for (std::size_t i = 0; i < spans.size(); ++i) {
                const int x = spans[i].cell % width, z = spans[i].cell / width;
                if (!kept(i) || x < border || z < border || x >= border + kTile || z >= border + kTile) continue;
                id[i] = static_cast<std::uint32_t>(ground.size());
                sets.up.push_back(id[i]);
                ground.push_back({x0 + x, z0 + z, spans[i].hi, 0, spans[i].piece});
                for (int d : {0, 3})
                    if (const auto k = next(i, d); k >= 0 && id[static_cast<std::size_t>(k)] != ~0u) sets.join(id[i], id[static_cast<std::size_t>(k)]);
            }
        }

    // the tiles joined along their edges
    std::vector<std::uint32_t> order(ground.size());
    std::iota(order.begin(), order.end(), 0u);
    std::sort(order.begin(), order.end(), [&](auto a, auto b) { return std::tie(ground[a].x, ground[a].z, ground[a].y) < std::tie(ground[b].x, ground[b].z, ground[b].y); });
    for (auto i : order) {
        const auto& g = ground[i];
        for (auto [dx, dz] : {std::pair{1, 0}, {0, 1}}) {
            if (((dx ? g.x : g.z) + 1) % kTile) continue;
            const std::pair key{g.x + dx, g.z + dz};
            for (auto it = std::lower_bound(order.begin(), order.end(), key, [&](auto a, auto& k) { return std::pair{ground[a].x, ground[a].z} < k; });
                 it != order.end() && std::pair{ground[*it].x, ground[*it].z} == key; ++it)
                if (std::abs(ground[*it].y - g.y) <= step) sets.join(i, *it);
        }
    }
    std::map<std::uint32_t, std::size_t> count;
    for (std::uint32_t i = 0; i < ground.size(); ++i) ++count[sets.root(i)];
    std::vector<std::pair<std::size_t, std::uint32_t>> large;
    for (auto& [root, n] : count)
        if (static_cast<float>(n) >= rules.smallest) large.push_back({n, root});
    std::sort(large.rbegin(), large.rend());
    std::map<std::uint32_t, int> number;
    for (auto& [n, root] : large) number.emplace(root, static_cast<int>(number.size()));
    map.areas.resize(large.size());
    for (auto i : order) {
        auto g = ground[i];
        const auto it = number.find(sets.root(i));
        if (it == number.end()) continue;
        g.area = it->second;
        auto& a = map.areas[static_cast<std::size_t>(g.area)];
        a.size += cell * cell, a.pieces[g.piece] += cell * cell;
        const V3 at{(static_cast<float>(g.x) + 0.5f) * cell, g.y, (static_cast<float>(g.z) + 0.5f) * cell};
        a.box.add(at.data());
        map.ground.push_back(g);
    }
    return map;
}

int WalkMap::at(const V3& p) const {
    int best = -1;
    float near = kFar;
    const float cell = rules.cell;
    for (int x = static_cast<int>(std::floor((p[0] - 0.5f) / cell)); x <= static_cast<int>(std::floor((p[0] + 0.5f) / cell)); ++x) {
        const std::pair from{x, static_cast<int>(std::floor((p[2] - 0.5f) / cell))};
        for (auto it = std::lower_bound(ground.begin(), ground.end(), from, [](auto& g, auto& k) { return std::pair{g.x, g.z} < k; });
             it != ground.end() && it->x == x && static_cast<float>(it->z) * cell <= p[2] + 0.5f; ++it) {
            if (std::abs(it->y - p[1]) > 0.6f) continue;
            const float dx = (static_cast<float>(it->x) + 0.5f) * cell - p[0], dz = (static_cast<float>(it->z) + 0.5f) * cell - p[2], dy = it->y - p[1];
            if (const float d = dx * dx + dy * dy + dz * dz; d < near) near = d, best = it->area;
        }
    }
    return best;
}

std::optional<WalkMap::Gap> WalkMap::gap(int from, const std::vector<std::size_t>& not_on) const {
    if (from < 0 || from >= static_cast<int>(areas.size())) return {};
    constexpr float reach = 6;
    const float cell = rules.cell;
    const auto& box = areas[static_cast<std::size_t>(from)].box;
    std::map<std::pair<int, int>, std::vector<V3>> near;  // the others, by squares of 6 m
    auto place = [&](const Ground& g) { return V3{(static_cast<float>(g.x) + 0.5f) * cell, g.y, (static_cast<float>(g.z) + 0.5f) * cell}; };
    auto square = [&](const V3& p) { return std::pair{static_cast<int>(std::floor(p[0] / reach)), static_cast<int>(std::floor(p[2] / reach))}; };
    for (auto& g : ground) {
        if (g.area == from || std::find(not_on.begin(), not_on.end(), g.piece) != not_on.end() || (g.x + g.z) % 2) continue;
        const V3 p = place(g);
        bool away = false;
        for (std::size_t k = 0; k < 3; ++k) away |= p[k] < box.min[k] - reach || p[k] > box.max[k] + reach;
        if (!away) near[square(p)].push_back(p);
    }
    std::optional<Gap> best;
    float nearest = reach * reach;
    for (std::size_t i = 0; i < ground.size(); ++i) {
        const auto& g = ground[i];
        if (g.area != from) continue;
        // (only its edge counts: no neighbour behind it in the same row)
        const bool inner = i && i + 1 < ground.size() && ground[i - 1].area == from && ground[i + 1].area == from && ground[i - 1].z == g.z - 1 && ground[i + 1].z == g.z + 1 && g.z % 4;
        if (inner) continue;
        const V3 p = place(g);
        const auto [sx, sz] = square(p);
        for (int x = sx - 1; x <= sx + 1; ++x)
            for (int z = sz - 1; z <= sz + 1; ++z)
                if (const auto it = near.find({x, z}); it != near.end())
                    for (auto& q : it->second) {
                        const V3 d = sub(q, p);
                        if (const float l = d[0] * d[0] + d[1] * d[1] + d[2] * d[2]; l < nearest) nearest = l, best = Gap{std::sqrt(d[0] * d[0] + d[2] * d[2]), d[1], p};
                    }
    }
    return best;
}

std::vector<WalkPiece> walk_pieces(const Model& model) {
    auto has = [](const std::string& tags, std::string_view tag) {
        for (std::size_t at = 0; at < tags.size();) {
            const auto end = std::min(tags.find_first_of(" \t", at), tags.size());
            if (std::string_view(tags).substr(at, end - at) == tag) return true;
            at = end + 1;
        }
        return false;
    };
    // a component's box: its colliding parts and all that hangs on it
    std::map<std::string, Bounds> box;
    std::map<std::string, Transform> frame;
    for (auto& a : model.attachments) frame.emplace(a.slot, a.world);
    for (std::size_t i = 0; i < model.parts.size() && i < model.meshes.size(); ++i) {
        const auto& p = model.parts[i];
        if (has(p.tags, "nocollision") || has(p.tags, "nocollision_jolt") || model.meshes[i].indices.empty()) continue;
        const Bounds b = bounds(model.meshes[i]);
        for (std::string slot = p.slot;; slot = slot.rfind('/') == slot.npos ? "" : slot.substr(0, slot.rfind('/'))) {
            const auto f = frame.find(slot);
            const Transform to = (f == frame.end() ? Transform{} : f->second).inverse() * p.world;
            for (int c = 0; c < 8; ++c) box[slot].add(to.apply({c & 1 ? b.max[0] : b.min[0], c & 2 ? b.max[1] : b.min[1], c & 4 ? b.max[2] : b.min[2]}).data());
            if (slot.empty()) break;
        }
    }
    std::vector<WalkPiece> out;
    for (std::size_t i = 0; i < model.parts.size() && i < model.meshes.size(); ++i) {
        const auto& p = model.parts[i];
        if (has(p.tags, "nocollision") || has(p.tags, "nocollision_jolt") || has(p.tags, "triggerpart") || has(p.tags, "walk_exclude") || has(p.tags, "anim_fence") || model.meshes[i].indices.empty()) continue;
        const auto& b = box[p.slot];
        if (std::max({b.max[0] - b.min[0], b.max[1] - b.min[1], b.max[2] - b.min[2]}) / 2 > kWalkLimit) continue;
        out.push_back({p.slot.empty() ? p.name : p.slot + "/" + p.name, model.meshes[i], p.world});
    }
    return out;
}

}  // namespace x4
