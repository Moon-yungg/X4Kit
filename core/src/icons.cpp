// libraries/icons.xml: icon name -> texture file (docs/formats/texture.md, "Icons")
#include "x4/icons.h"

#include <algorithm>

#include "x4/catalog.h"
#include "x4/error.h"

namespace x4 {
namespace {

std::string lower(std::string_view s) {
    std::string o(s);
    for (char& c : o)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return o;
}

// `path` without the extension of its last part
std::string stem(const std::string& path) {
    const auto dot = path.rfind('.');
    return dot == path.npos || path.find('/', dot) != path.npos ? path : path.substr(0, dot);
}

}  // namespace

IconIndex IconIndex::load(const GameFs& fs) {
    auto merged = fs.merge_xml("libraries/icons.xml");
    return build(*merged.doc, [&fs](const std::string& p) { return fs.find(p) != nullptr; });
}

IconIndex IconIndex::build(const pugi::xml_document& icons, std::function<bool(const std::string&)> exists) {
    IconIndex x;
    x.exists_ = std::move(exists);
    for (auto n : icons.document_element().children("icon")) {
        IconEntry e;
        e.name = n.attribute("name").value();
        if (e.name.empty()) continue;
        e.texture = n.attribute("texture").value();
        e.active = n.attribute("active").value();
        e.inactive = n.attribute("inactive").value();
        e.selected = n.attribute("selected").value();
        e.width = n.attribute("width").as_uint();
        e.height = n.attribute("height").as_uint();
        e.wildcard = e.name.find('*') != e.name.npos;
        const std::size_t i = x.entries_.size();
        if (e.wildcard) x.patterns_.push_back(i);
        else x.exact_.try_emplace(lower(e.name), i);  // the first of a name given twice, as in index/macros.xml
        x.entries_.push_back(std::move(e));
    }
    return x;
}

std::string IconIndex::texture_file(std::string_view texture) const {
    const std::string path = normalize_path(texture);
    if (path.empty()) return {};
    const std::string base = stem(path);
    // (path + ".gz": a name whose last part holds a dot but no extension, "ware_x.v2")
    for (const std::string& p : {base + ".gz", base + ".dds", path + ".gz", path})
        if (exists_(p)) return p;
    return {};
}

IconMatch IconIndex::find(std::string_view name) const {
    std::string key = lower(name);
    IconMatch m;
    // The game goes through the file once: a pattern stands for every file it covers, and the first to give a name keeps it (f55820, f56080)
    const auto by_pattern = [&](std::size_t before) {
        for (std::size_t i : patterns_) {
            if (i >= before) return false;
            const IconEntry& e = entries_[i];
            const std::string pattern = lower(e.name);
            const auto star = pattern.find('*');
            const std::string head = pattern.substr(0, star), tail = pattern.substr(star + 1);
            if (key.size() <= head.size() + tail.size() || !key.starts_with(head) || !key.ends_with(tail)) continue;
            const std::string part = key.substr(head.size(), key.size() - head.size() - tail.size());
            if (part.find_first_of("/\\:") != part.npos) continue;  // a name cannot leave the pattern's folder
            std::string path = stem(normalize_path(e.texture));     // ("logos\*.*" loses its second '*' here)
            const auto at = path.find('*');
            if (at == path.npos) continue;
            path.replace(at, 1, part);
            std::string file;
            for (const char* ext : {".gz", ".dds"})
                if (file.empty() && exists_(path + ext)) file = path + ext;
            if (file.empty()) continue;
            m.entry = &e;
            m.wanted = std::move(path);
            m.file = std::move(file);
            return true;
        }
        return false;
    };
    for (int step = 0; step < 4; ++step) {  // an entry of states names another icon; a circle must end
        auto it = exact_.find(key);
        if (it == exact_.end()) break;
        if (by_pattern(it->second)) return m;
        const IconEntry& e = entries_[it->second];
        m.entry = &e;
        if (!e.texture.empty()) {
            m.wanted = stem(normalize_path(e.texture));
            m.file = texture_file(e.texture);
            return m;
        }
        if (e.active.empty()) return m;
        key = lower(e.active);
    }
    by_pattern(entries_.size());
    return m;
}

std::string icon_fallback(std::string_view name) {
    const std::string key = lower(name);
    // (ship_s_fighter_01 is a class symbol; ship_<macro> is a picture)
    if (key.starts_with("ship_") && key.ends_with("_macro")) return "ship_notfound";
    if (key.starts_with("module_")) return "module_notfound";
    if (key.starts_with("upgrade_")) return "upgrade_notfound";
    if (key.starts_with("ware_")) return "ware_default";
    return "solid";
}

std::vector<std::uint8_t> read_whole(const GameFs& fs, std::string_view path) {
    auto* vf = fs.find(path);
    if (!vf || (!vf->base && vf->patches.empty())) throw Error("no such file: " + std::string(path));
    return fs.read(vf->base ? *vf->base : vf->patches.back());
}

Image load_icon(const GameFs& fs, const IconMatch& icon, std::uint32_t max_side) {
    if (icon.file.empty())
        throw Error(icon.entry ? "the icon's texture is missing: " + icon.wanted : std::string("no such icon"));
    // from a mip at least twice the wanted size, so the visible reduction is ours and the same for every icon
    return shrink(read_texture(read_whole(fs, icon.file), max_side > 0x7fffffff ? max_side : max_side * 2), max_side);
}

}  // namespace x4
