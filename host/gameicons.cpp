#include "gameicons.h"

#include <algorithm>
#include <cstdint>
#include <list>
#include <mutex>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

#include "x4/error.h"
#include "x4/icons.h"

namespace x4host {

using nlohmann::json;

namespace {

constexpr std::size_t kMaxNames = 1000, kMaxNameLength = 512;
constexpr int kMaxSize = 1024;
constexpr std::size_t kCacheBytes = 32'000'000;  // of base64 per view: about 5000 icons at 64 pixels

std::string base64(std::span<const std::uint8_t> d) {
    static const char* abc = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out((d.size() + 2) / 3 * 4, '=');
    char* o = out.data();
    for (std::size_t i = 0; i < d.size(); i += 3) {
        const std::size_t n = std::min<std::size_t>(3, d.size() - i);
        const std::uint32_t v = d[i] << 16 | (n > 1 ? d[i + 1] << 8 : 0) | (n > 2 ? d[i + 2] : 0);
        *o++ = abc[v >> 18];
        *o++ = abc[v >> 12 & 63];
        if (n > 1) *o = abc[v >> 6 & 63];
        ++o;
        if (n > 2) *o = abc[v & 63];
        ++o;
    }
    return out;
}

// what one game view answered so far. Holds no reference to the view: the index's file check would dangle once the
// view is gone, so it is only used while a request holds the view
class View {
public:
    explicit View(const std::shared_ptr<const x4::GameFs>& game) : game_(game), key_(game.get()) {}

    bool is(const x4::GameFs* game) const { return key_ == game && !game_.expired(); }
    bool expired() const { return game_.expired(); }

    json get(const x4::GameFs& game, const std::string& name, int size) {
        const std::string key = std::to_string(size) + ":" + name;
        {
            std::lock_guard lock(mutex_);
            if (!index_) index_ = x4::IconIndex::load(game);
            if (auto it = known_.find(key); it != known_.end()) {
                order_.splice(order_.begin(), order_, it->second);  // used again: last to go
                return answer(it->second->png);
            }
        }
        std::string png;  // empty: no picture
        try {
            // (the index never changes once built); a texture itself instead of an icon's name: "texture:assets\..."
            auto icon = name.starts_with("texture:") ? x4::IconMatch{nullptr, name, index_->texture_file(name.substr(8))} : index_->find(name);
            if (!icon.file.empty())
                png = base64(x4::write_png(x4::load_icon(game, icon, static_cast<std::uint32_t>(size))));
        } catch (const x4::Error&) {
            // a broken texture shows as no icon; `x4kit-cli icon --check` names it
        }
        std::lock_guard lock(mutex_);
        if (!known_.contains(key)) {  // (another worker may have made the same one meanwhile)
            order_.push_front({key, png});
            known_[key] = order_.begin();
            bytes_ += cost(order_.front());
            while (bytes_ > kCacheBytes && order_.size() > 1) {
                bytes_ -= cost(order_.back());
                known_.erase(order_.back().key);
                order_.pop_back();
            }
        }
        return answer(png);
    }

private:
    struct Item {
        std::string key, png;
    };
    static std::size_t cost(const Item& i) { return i.png.size() + 2 * i.key.size() + 200; }
    static json answer(const std::string& png) { return png.empty() ? json(nullptr) : json{{"png", png}}; }

    std::weak_ptr<const x4::GameFs> game_;
    const x4::GameFs* key_;
    std::mutex mutex_;
    std::optional<x4::IconIndex> index_;
    std::list<Item> order_;  // most recently used first
    std::unordered_map<std::string, std::list<Item>::iterator> known_;
    std::size_t bytes_ = 0;
};

std::shared_ptr<View> view_of(const std::shared_ptr<const x4::GameFs>& game) {
    static std::mutex mutex;
    static std::vector<std::shared_ptr<View>> views;
    std::lock_guard lock(mutex);
    std::erase_if(views, [](auto& v) { return v->expired(); });
    for (auto& v : views)
        if (v->is(game.get())) return v;
    return views.emplace_back(std::make_shared<View>(game));
}

std::string name_of(const json& v) {
    if (!v.is_string()) throw x4::Error("an icon name must be a text");
    auto s = v.get<std::string>();
    return s.size() > kMaxNameLength ? std::string{} : s;  // (no icon has the empty name)
}

}  // namespace

json handle_icon(const std::shared_ptr<const x4::GameFs>& game, const std::string& method, const json& params) {
    if (method != "icon.get" && method != "icon.many") throw x4::Error("unknown method " + method);
    if (!game) throw x4::Error("no game loaded");
    int size = 64;
    if (auto it = params.find("size"); it != params.end()) {
        if (!it->is_number_integer()) throw x4::Error("size must be a whole number");
        const auto n = it->get<std::int64_t>();
        if (n < 1 || n > kMaxSize) throw x4::Error("size out of range");
        size = static_cast<int>(n);
    }
    auto view = view_of(game);
    if (method == "icon.get") {
        auto it = params.find("name");
        if (it == params.end()) throw x4::Error("icon.get needs a name");
        return view->get(*game, name_of(*it), size);
    }
    auto it = params.find("names");
    if (it == params.end() || !it->is_array()) throw x4::Error("icon.many needs names");
    if (it->size() > kMaxNames) throw x4::Error("too many icon names in one request");
    json icons = json::array();
    for (auto& n : *it) icons.push_back(view->get(*game, name_of(n), size));
    return {{"icons", std::move(icons)}};
}

}  // namespace x4host
