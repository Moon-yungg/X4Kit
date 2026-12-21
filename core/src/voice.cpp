#include "x4/voice.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <fstream>
#include <map>

#include "x4/catalog.h"
#include "x4/error.h"

namespace x4 {
namespace {

constexpr std::uint32_t kRest = 1, kLastSound = 2048;  // the resting mouth, then a bit for each sound
constexpr float kLongest = 600;                       // seconds; the game's longest line has under a minute
constexpr std::size_t kMostKeys = 100000;

// digits only, the whole text
template <class T>
bool number(std::string_view s, T& out) {
    auto r = std::from_chars(s.data(), s.data() + s.size(), out);
    return !s.empty() && r.ec == std::errc() && r.ptr == s.data() + s.size();
}

// "voice-l049/10201/lipsync/1000001.xpm"
std::optional<VoiceLine> line_of(std::string_view path) {
    constexpr std::string_view head = "voice-l", part = "/lipsync/", end = ".xpm";
    if (!path.starts_with(head) || !path.ends_with(end)) return {};
    path.remove_prefix(head.size());
    path.remove_suffix(end.size());
    const auto a = path.find('/'), b = path.find(part);
    VoiceLine l;
    if (a == path.npos || b == path.npos || b <= a || !number(path.substr(0, a), l.lang) || !number(path.substr(a + 1, b - a - 1), l.page) ||
        !number(path.substr(b + part.size()), l.id))
        return {};
    return l;
}

// without keys that lie on the line between their neighbours (a 500th of the whole): the game's files, too, have none
// where nothing moves
std::vector<MorphKey> keys_of(const LipCurve& c) {
    std::vector<MorphKey> out;
    const std::size_t n = c.times.size();
    auto put = [&](std::size_t i) {
        MorphKey k;
        k.time = c.times[i];
        k.value = static_cast<std::uint16_t>(std::lround(std::clamp(c.weights[i], 0.0f, 1.0f) * 65535.0f));
        out.push_back(k);
    };
    for (std::size_t from = 0; from < n;) {
        put(from);
        std::size_t to = from + 1;
        for (std::size_t end = from + 2; end < n && end - from < 300; ++end) {
            bool straight = true;
            for (std::size_t i = from + 1; straight && i < end; ++i) {
                const float part = (c.times[i] - c.times[from]) / (c.times[end] - c.times[from]);
                straight = std::abs(c.weights[from] + (c.weights[end] - c.weights[from]) * part - c.weights[i]) <= 0.002f;
            }
            if (!straight) break;
            to = end;
        }
        from = to;
    }
    return out;
}

}  // namespace

std::string VoiceLine::key() const { return std::format("l{:03}/{}/{}", lang, page, id); }
std::optional<VoiceLine> VoiceLine::parse(std::string_view key) {
    const auto a = key.find('/');
    if (a == key.npos || !key.starts_with("l")) return {};
    const auto b = key.find('/', a + 1);
    VoiceLine l;
    if (b == key.npos || !number(key.substr(1, a - 1), l.lang) || l.lang < 0 || l.lang > 999 || !number(key.substr(a + 1, b - a - 1), l.page) || !number(key.substr(b + 1), l.id)) return {};
    return l;
}
std::string lip_sync_path(const VoiceLine& l) { return std::format("voice-l{:03}/{}/lipsync/{}.xpm", l.lang, l.page, l.id); }
std::string voice_path(const VoiceLine& l) { return std::format("voice-l{:03}/{}/normal/{}.ogg", l.lang, l.page, l.id); }

std::vector<VoicePage> voice_pages(const GameFs& fs, int lang) {
    std::map<std::uint32_t, VoicePage> pages;
    const auto prefix = std::format("voice-l{:03}/", lang);
    for (auto it = fs.files().lower_bound(prefix); it != fs.files().end() && it->first.starts_with(prefix); ++it)
        if (auto l = it->second.base ? line_of(it->first) : std::nullopt) pages[l->page].lines.push_back(l->id);
    if (pages.empty()) return {};
    for (auto p : fs.merge_xml(TextDb::path_for(lang)).doc->child("language").children("page"))
        if (auto it = pages.find(p.attribute("id").as_uint()); it != pages.end() && it->second.title.empty()) it->second.title = p.attribute("title").value();
    std::vector<VoicePage> out;
    for (auto& [id, p] : pages) {
        p.page = id;
        std::sort(p.lines.begin(), p.lines.end());
        out.push_back(std::move(p));
    }
    return out;
}

std::vector<LipCurve> lip_curves(const Motion& m) {
    if (m.skeletal) throw Error("this motion moves bones, not a face");
    std::vector<LipCurve> out;
    for (auto& t : m.morphs) {
        if (t.keys.empty() || (t.phonemes == kRest && t.name.empty())) continue;
        LipCurve c;
        c.sound = t.phonemes;
        c.shape = t.name;
        for (auto& k : t.keys) {
            c.times.push_back(k.time);
            c.weights.push_back(t.weight(k));
        }
        out.push_back(std::move(c));
    }
    return out;
}

Motion lip_motion(const VoiceLine& l, const std::vector<LipCurve>& curves) {
    Motion m;
    m.skeletal = false;
    m.fps = 30;
    m.exporter = {3, 0, 0, 0};
    m.source_app = "X4Kit";
    m.motion_name = std::format("{}#{}", l.page, l.id);
    std::map<std::uint32_t, const LipCurve*> sounds;
    std::vector<const LipCurve*> shapes;
    std::size_t keys = 0;
    for (auto& c : curves) {
        if (c.times.size() != c.weights.size()) throw Error("a curve needs a weight for every moment");
        if ((keys += c.times.size()) > kMostKeys) throw Error("the recording is too long");
        for (std::size_t i = 0; i < c.times.size(); ++i)
            if (!std::isfinite(c.times[i]) || !std::isfinite(c.weights[i]) || c.times[i] < 0 || c.times[i] > kLongest || (i && c.times[i] <= c.times[i - 1]))
                throw Error("a curve's moments have to rise");
        if (!c.shape.empty()) {
            if (c.shape.size() > 200) throw Error("a face shape's name is too long");
            if (!c.times.empty()) shapes.push_back(&c);
            continue;
        }
        if (c.sound <= kRest || c.sound > kLastSound || (c.sound & (c.sound - 1)) || !sounds.emplace(c.sound, &c).second) throw Error("a curve names no sound of speech");
    }
    m.chunks.push_back({kXpmInfo, 1, 0, 0, 0, {}});
    auto add = [&](MorphMotion t) {
        MotionChunkInfo c{kXpmSubMotion, 1, 0, m.morphs.size(), 1, {}};
        c.length = static_cast<std::uint32_t>(24 + t.name.size() + t.keys.size() * 8);
        m.chunks.push_back(std::move(c));
        m.morphs.push_back(std::move(t));
    };
    for (std::uint32_t s = kRest; s <= kLastSound; s <<= 1) {
        MorphMotion t;
        t.phonemes = s;
        t.max = 0;  // (a sound that does not occur is there, without keys and with nothing as its range)
        if (auto it = sounds.find(s); it != sounds.end() && std::any_of(it->second->weights.begin(), it->second->weights.end(), [](float w) { return w > 0.002f; })) {
            t.max = 1;
            t.keys = keys_of(*it->second);
        }
        add(std::move(t));
    }
    for (auto* c : shapes) {
        MorphMotion t;
        t.name = c->shape;
        t.keys = keys_of(*c);
        add(std::move(t));
    }
    return m;
}

std::filesystem::path project_lip_sync(const std::filesystem::path& project, const VoiceLine& l) { return project / "subst" / utf8_path(lip_sync_path(l)); }

void save_lip_sync(const std::filesystem::path& project, const VoiceLine& l, const std::vector<LipCurve>& curves) {
    const auto bytes = write_motion(lip_motion(l, curves));
    const auto file = project_lip_sync(project, l);
    std::filesystem::create_directories(file.parent_path());
    // (beside it first: a full disk leaves the earlier one as it was)
    auto beside = file;
    beside += ".new";
    {
        std::ofstream f(beside, std::ios::binary);
        f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        f.flush();
        if (!f) {
            f.close();
            std::error_code ec;
            std::filesystem::remove(beside, ec);
            throw Error("cannot write " + file.string());
        }
    }
    std::filesystem::rename(beside, file);
}

bool remove_lip_sync(const std::filesystem::path& project, const VoiceLine& l) {
    const auto file = project_lip_sync(project, l);
    if (!std::filesystem::remove(file)) return false;
    // lipsync, the page, the language, subst: whatever is empty now (remove refuses a folder that is not)
    auto dir = file.parent_path();
    std::error_code ec;
    for (int i = 0; i < 4 && std::filesystem::is_empty(dir, ec) && !ec && std::filesystem::remove(dir, ec); ++i) dir = dir.parent_path();
    return true;
}

std::vector<VoiceLine> project_lines(const std::filesystem::path& project) {
    std::vector<VoiceLine> out;
    std::error_code ec;
    const auto root = project / "subst";
    for (auto it = std::filesystem::recursive_directory_iterator(root, ec); !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        std::error_code e;
        if (!it->is_regular_file(e)) continue;
        auto u8 = std::filesystem::relative(it->path(), root, e).generic_u8string();
        if (auto l = line_of(normalize_path(std::string(u8.begin(), u8.end())))) out.push_back(*l);
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<ProjectChange> with_voice_changes(const std::filesystem::path& project, std::vector<ProjectChange> changes, const std::function<std::string(const VoiceLine&)>& words) {
    for (auto& l : project_lines(project)) {
        const auto path = lip_sync_path(l);
        std::erase_if(changes, [&](auto& c) { return c.kind.empty() && (normalize_path(c.path) == path || normalize_path(c.path) == "subst/" + path); });
        ProjectChange p;
        p.kind = "voiceline";
        p.id = l.key();
        p.name = words(l);
        p.path = path;
        p.action = "changed";
        changes.push_back(std::move(p));
    }
    return changes;
}

}  // namespace x4
