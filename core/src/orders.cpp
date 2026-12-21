#include "x4/orders.h"

#include <algorithm>
#include <charconv>
#include <string_view>

#include "x4/error.h"
#include "x4/gamefs.h"

namespace x4 {

namespace {

std::optional<double> plain_number(std::string_view s) {
    double v = 0;
    auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc{} || p != s.data() + s.size()) return std::nullopt;
    return v;
}

}  // namespace

std::vector<OrderInfo> read_orders(const GameFs& fs) {
    std::vector<OrderInfo> out;
    for (auto& [path, vf] : fs.files()) {
        if (!path.ends_with(".xml") || !(path.starts_with("aiscripts/") || path.find("/aiscripts/") != path.npos)) continue;
        try {
            // half of the scripts are no order: the bytes tell without a parse
            if (vf.base) {
                const auto bytes = fs.read(*vf.base);
                if (std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()).find("<order ") == std::string_view::npos) continue;
            }
            auto merged = fs.merge_xml(path);
            auto order = merged.doc->document_element().child("order");
            const std::string id = order.attribute("id").value();
            if (id.empty()) continue;
            OrderInfo o{id, order.attribute("name").value(), order.attribute("description").value(), path, {}};
            for (auto p : order.child("params").children("param")) {
                OrderParam q;
                q.name = p.attribute("name").value();
                q.type = p.attribute("type").value();
                q.text = p.attribute("text").value();
                q.comment = p.attribute("comment").value();
                q.fallback = p.attribute("default").value();
                q.min = plain_number(p.find_child_by_attribute("input_param", "name", "min").attribute("value").value());
                q.max = plain_number(p.find_child_by_attribute("input_param", "name", "max").attribute("value").value());
                if (!q.name.empty()) o.params.push_back(std::move(q));
            }
            // a mod's script of the same id is what the game runs: the later one stays
            std::erase_if(out, [&](auto& known) { return known.id == o.id; });
            out.push_back(std::move(o));
        } catch (const Error&) {
            // one broken script costs its own order
        }
    }
    std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.id < b.id; });
    return out;
}

}  // namespace x4
