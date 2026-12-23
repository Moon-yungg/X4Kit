#include "capture.h"

#include <algorithm>
#include <cctype>
#include <format>
#include <fstream>
#include <array>
#include <cmath>
#include <set>

#include "x4/catalog.h"
#include "x4/character.h"
#include "x4/mesh.h"
#include "x4/xac.h"
#include "x4/xml.h"
#include "x4/error.h"

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
using nlohmann::json;

namespace x4host {
namespace {

constexpr std::size_t kMostRows = 2000, kLongestFile = 64u << 20;

std::string base64(std::span<const std::uint8_t> d) {
    static constexpr char kDigits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((d.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < d.size(); i += 3) {
        const std::uint32_t v = d[i] << 16 | (i + 1 < d.size() ? d[i + 1] : 0) << 8 | (i + 2 < d.size() ? d[i + 2] : 0);
        out += kDigits[v >> 18];
        out += kDigits[v >> 12 & 63];
        out += i + 1 < d.size() ? kDigits[v >> 6 & 63] : '=';
        out += i + 2 < d.size() ? kDigits[v & 63] : '=';
    }
    return out;
}
std::vector<std::uint8_t> from_base64(const std::string& s) {
    std::vector<std::uint8_t> out;
    std::uint32_t v = 0;
    int bits = 0;
    for (char c : s) {
        const int d = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
        if (d < 0) continue;
        v = v << 6 | static_cast<std::uint32_t>(d);
        if ((bits += 6) >= 8) out.push_back(static_cast<std::uint8_t>(v >> (bits -= 8)));
    }
    return out;
}

// ASCII only, as the text search: the rest of UTF-8 is compared as it is
std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

json curves_json(const x4::GameFs& fs, const x4::VoiceLine& l) {
    auto f = fs.find(x4::lip_sync_path(l));
    if (!f || !f->base || !f->base->size) return nullptr;
    json out = json::array();
    for (auto& c : x4::lip_curves(x4::read_motion(fs.read(*f->base)))) out.push_back({{"sound", c.sound}, {"shape", c.shape}, {"times", c.times}, {"weights", c.weights}});
    return out;
}

const x4::Extension& open_project(const VoiceContext& ctx) {
    if (!ctx.project) throw x4::Error("no project is open");
    return *ctx.project;
}

}  // namespace

void CameraGuard::attach(ICoreWebView2* webview, std::wstring origin, bool never) {
    origin_ = std::move(origin);
    never_ = never;
    EventRegistrationToken token;
    webview->add_PermissionRequested(Callback<ICoreWebView2PermissionRequestedEventHandler>([this](ICoreWebView2*, ICoreWebView2PermissionRequestedEventArgs* args) {
        COREWEBVIEW2_PERMISSION_KIND kind{};
        args->get_PermissionKind(&kind);
        if (kind != COREWEBVIEW2_PERMISSION_KIND_CAMERA && kind != COREWEBVIEW2_PERMISSION_KIND_MICROPHONE) return S_OK;
        LPWSTR uri = nullptr;
        args->get_Uri(&uri);
        const bool ours = uri && std::wstring_view(uri).starts_with(origin_);
        CoTaskMemFree(uri);
        const bool yes = kind == COREWEBVIEW2_PERMISSION_KIND_CAMERA && ours && !never_ && std::chrono::steady_clock::now() < until_;
        args->put_State(yes ? COREWEBVIEW2_PERMISSION_STATE_ALLOW : COREWEBVIEW2_PERMISSION_STATE_DENY);
        // not remembered in the profile, neither the yes nor the no
        ComPtr<ICoreWebView2PermissionRequestedEventArgs3> args3;
        if (SUCCEEDED(args->QueryInterface(IID_PPV_ARGS(&args3)))) args3->put_SavesInProfile(FALSE);
        return S_OK;
    }).Get(), &token);
}

Voices::Pages Voices::pages(const VoiceContext& ctx, int lang) {
    std::lock_guard lock(mutex_);
    if (fs_ != ctx.game) {
        pages_.clear();
        parts_.clear();
        macros_.reset();
        fs_ = ctx.game;
    }
    auto& p = pages_[lang];
    if (!p) p = std::make_shared<const std::vector<x4::VoicePage>>(x4::voice_pages(*ctx.game, lang));
    return p;
}

std::shared_ptr<const Voices::Part> Voices::part(const VoiceContext& ctx, const std::string& ref) {
    const auto path = x4::character_model_path(ref);
    {
        std::lock_guard lock(mutex_);
        if (auto it = parts_.find(path); it != parts_.end()) return it->second;
    }
    auto p = std::make_shared<Part>();
    if (auto f = ctx.game->find(path); f && f->base && f->base->size) {
        try {
            const auto actor = x4::read_xac(ctx.game->read(*f->base));
            std::set<std::uint32_t> speaking;  // the nodes whose meshes a sound of speech moves
            for (auto& set : actor.morphs)
                for (auto& t : set.targets)
                    if (t.phonemes)
                        for (auto& d : t.deforms) speaking.insert(d.node);
            for (auto& m : actor.meshes)
                if (!m.collision) {
                    const auto mesh = x4::xac_mesh_right_handed(actor, m);
                    auto& to = speaking.contains(m.node) ? p->skin : p->points;
                    to.insert(to.end(), mesh.positions.begin(), mesh.positions.end());
                }
        } catch (const std::exception&) {  // (a model that cannot be read shows nothing either)
        }
    }
    std::lock_guard lock(mutex_);
    return parts_.emplace(path, std::move(p)).first->second;
}

// The first NPC, of those asked for and then of all, whose face can be seen as the game builds it with every active mod:
// a head that carries the sounds of speech, and nothing else in front of its eyes and mouth (helmets, visors, masks,
// hair over the face). Judged by the geometry of the first model of each slot, as the face recorder shows them
json Voices::faces(const VoiceContext& ctx, const json& params) {
    pages(ctx, x4::kEnglish);  // (forgets what belongs to an earlier game view)
    std::shared_ptr<const x4::XmlDoc> macros;
    {
        std::lock_guard lock(mutex_);
        macros = macros_;
    }
    if (!macros) {
        macros = std::make_shared<const x4::XmlDoc>(ctx.game->merge_xml("libraries/character_macros.xml").doc);
        std::lock_guard lock(mutex_);
        macros_ = macros;
    }
    std::vector<std::string> order;
    for (auto& id : params.value("prefer", json::array()))
        if (id.is_string()) order.push_back(id.get<std::string>());
    // then those the game picks for its crowds and stories (charactergroups.xml), then the rest: technical ones come last
    for (auto g : ctx.game->merge_xml("libraries/charactergroups.xml").doc->document_element().children("character"))
        for (auto s : g.children("select"))
            if (auto m = s.attribute("macro")) order.emplace_back(m.value());
    for (auto m : (*macros)->document_element().children("macro")) order.emplace_back(m.attribute("name").value());
    std::string why;  // for `check`: why the face of that one cannot be seen
    // `heads`: file names (without folder and .xac) of heads the page knows best; first a character with one of them
    std::set<std::string> known;
    for (auto& h : params.value("heads", json::array()))
        if (h.is_string()) known.insert(h.get<std::string>());
    bool only_known = !known.empty();
    auto visible = [&](const std::string& id) {
        const auto look = x4::character_look(**macros, id);
        std::string head;
        std::vector<std::string> others;
        for (auto& s : look) {
            std::string first;
            for (auto& p : s.parts)
                if (!p.ref.empty() && p.ref != "none") {
                    first = p.ref;
                    break;
                }
            if (first.empty()) continue;
            (s.slot == "head" && head.empty() ? head : (others.emplace_back(), others.back())) = first;
        }
        if (head.empty()) return why = "no head", false;
        if (only_known) {
            auto name = x4::character_model_path(head);
            name = name.substr(name.rfind('/') + 1);
            if (!known.contains(name.substr(0, name.size() - 4))) return why = "another head", false;
        }
        const auto h = part(ctx, head);
        if (h->skin.empty()) return why = "the head " + head + " has no face shapes", false;
        // the face: the middle of the skin's width, from the mouth to the brows (the skin reaches down the neck), and how far
        // forward the skin stands there, on a grid of 16 x 16; whatever stands in front of it hides it. Eyes and teeth lie
        // behind; helmets, visors, masks and hair over the face lie in front (the head's own model may hold them, too)
        x4::Bounds b;
        for (std::size_t i = 0; i + 2 < h->skin.size(); i += 3) b.add(&h->skin[i]);
        const float w = b.max[0] - b.min[0], ht = b.max[1] - b.min[1];
        const float x0 = (b.min[0] + b.max[0]) / 2 - w * 0.25f, y0 = b.min[1] + ht * 0.45f, cw = w * 0.5f / 16, ch = ht * 0.4f / 16;
        std::array<float, 256> front;
        front.fill(-1e30f);
        auto cell = [&](const float* p) -> int {
            const int i = static_cast<int>(std::floor((p[0] - x0) / cw)), j = static_cast<int>(std::floor((p[1] - y0) / ch));
            return i >= 0 && i < 16 && j >= 0 && j < 16 ? j * 16 + i : -1;
        };
        for (std::size_t i = 0; i + 2 < h->skin.size(); i += 3)
            if (const int c = cell(&h->skin[i]); c >= 0) front[c] = std::max(front[c], h->skin[i + 2]);
        {
            // the eyes sit in holes of the skin: a cell takes the front of its neighbours, the lids around them
            auto grown = front;
            for (int j = 0; j < 16; ++j)
                for (int i = 0; i < 16; ++i)
                    for (int dj = -1; dj <= 1; ++dj)
                        for (int di = -1; di <= 1; ++di)
                            if (i + di >= 0 && i + di < 16 && j + dj >= 0 && j + dj < 16) grown[j * 16 + i] = std::max(grown[j * 16 + i], front[(j + dj) * 16 + i + di]);
            front = grown;
        }
        const float margin = std::max(0.5f, (b.max[2] - b.min[2]) * 0.02f);  // (centimetres, as the actors have them)
        auto covers = [&](const std::vector<float>& pts, float by) {
            std::size_t hits = 0;
            for (std::size_t i = 0; i + 2 < pts.size(); i += 3)
                if (const int c = cell(&pts[i]); c >= 0 && front[c] > -1e29f && pts[i + 2] > front[c] + by && ++hits > 20) return true;
            return false;
        };
        // (the head's own eyelashes and corneas stand up to a centimetre out; a visor stands several)
        if (covers(h->points, margin * 3)) return why = "the head " + head + " covers its own face", false;
        for (auto& ref : others)
            if (covers(part(ctx, ref)->points, margin)) return why = ref + " covers the face", false;
        return true;
    };
    if (params.contains("check")) {
        const auto id = params.value("check", std::string());
        return visible(id) ? json("visible") : json(why);
    }
    for (int round = 0; round < 2; ++round, only_known = false)
        for (auto& id : order)
            if (id.starts_with("character_") && visible(id)) return id;
    return nullptr;
}

std::string Voices::words(const VoiceContext& ctx, const x4::VoiceLine& l) {
    auto t = ctx.texts(l.lang);
    const x4::TextKey key{l.page, l.id};
    auto it = std::lower_bound(t->begin(), t->end(), key, [](auto& e, const x4::TextKey& k) { return e.first < k; });
    return it != t->end() && it->first == key && !it->second.empty() ? it->second : std::format("{{{},{}}}", l.page, l.id);
}

json sound_file(const x4::GameFs& fs, const std::string& path) {
    const bool wav = path.ends_with(".wav");
    if (!wav && !path.ends_with(".ogg")) throw x4::Error("not a recording: " + path);
    const auto* f = fs.find(path);
    if (!f || !f->base || !f->base->size) throw x4::Error("the game has no " + path);
    if (f->base->size > kLongestFile) throw x4::Error("the recording is too long: " + path);
    return {{"type", wav ? "audio/wav" : "audio/ogg"}, {"sound", base64(fs.read(*f->base))}};
}

json Voices::handle(const VoiceContext& ctx, const std::string& method, const json& params) {
    if (method == "voice.languages") {
        // the languages that are spoken: folders voice-lNNN
        std::set<int> found;
        const auto& files = ctx.game->files();
        for (int lang : x4::TextDb::languages(*ctx.game)) {
            const auto prefix = std::format("voice-l{:03}/", lang);
            if (auto it = files.lower_bound(prefix); it != files.end() && it->first.starts_with(prefix)) found.insert(lang);
        }
        return found;
    }
    if (method == "voice.search") {
        // {query, lang, page?, only?: mine}: every word has to occur in what is said, in whose voice it is, or be the number
        const int lang = params.value("lang", x4::kEnglish);
        const auto page = params.value("page", 0u);
        const bool mine = params.value("mine", false);
        std::vector<std::string> need;
        for (std::string q = lower(params.value("query", std::string())), w; !q.empty();) {
            const auto space = q.find(' ');
            if (w = q.substr(0, space); !w.empty()) need.push_back(w);
            q = space == q.npos ? "" : q.substr(space + 1);
        }
        std::set<x4::VoiceLine> own;
        if (ctx.project)
            for (auto& l : x4::project_lines(ctx.project->folder)) own.insert(l);
        auto texts = ctx.texts(lang);
        auto all = pages(ctx, lang);
        json rows = json::array(), voices = json::array();
        std::size_t total = 0;
        auto at = texts->begin();
        for (auto& p : *all) {
            voices.push_back({{"page", p.page}, {"title", p.title}, {"lines", p.lines.size()}});
            if (page && p.page != page) continue;
            const auto title = lower(p.title);
            for (auto id : p.lines) {
                const x4::VoiceLine l{lang, p.page, id};
                const bool ours = own.contains(l);
                if (mine && !ours) continue;
                at = std::lower_bound(at, texts->end(), x4::TextKey{p.page, id}, [](auto& e, const x4::TextKey& k) { return e.first < k; });
                const std::string text = at != texts->end() && at->first == x4::TextKey{p.page, id} ? at->second : std::string();
                if (!need.empty()) {
                    const auto t = lower(text), number = std::to_string(id);
                    if (!std::all_of(need.begin(), need.end(), [&](auto& w) { return t.find(w) != t.npos || title.find(w) != title.npos || number == w; })) continue;
                }
                if (++total > kMostRows) continue;
                rows.push_back({{"key", l.key()}, {"page", p.page}, {"id", id}, {"text", text}});
                if (ours) rows.back()["mine"] = true;
            }
        }
        return {{"total", total}, {"rows", std::move(rows)}, {"voices", std::move(voices)}};
    }
    if (method == "capture.faces") return faces(ctx, params);
    if (method == "capture.shapes") {
        // a head's face shapes, and of which ARKit shapes (the order of the page's arkit.ts) each is made: the one table of
        // such names is x4::match_shapes. For recordings of other programs (Live Link Face CSV, glTF with ARKit names)
        const auto path = x4::character_model_path(params.value("head", std::string()));
        auto f = ctx.game->find(path);
        if (!f || !f->base || !f->base->size) throw x4::Error("no such head");
        const auto shapes = x4::game_shapes(x4::read_xac(ctx.game->read(*f->base)));
        std::vector<std::string> arkit;
        for (auto& n : params.value("arkit", json::array())) arkit.push_back(n.is_string() ? n.get<std::string>() : "");
        std::vector<std::size_t> unused;
        json out = json::array();
        for (auto& m : x4::match_shapes(arkit, shapes, unused)) {
            json from = json::array();
            for (auto& [i, amount] : m.from) from.push_back({i, amount});
            out.push_back({{"name", m.game.name}, {"sound", m.game.phonemes}, {"from", std::move(from)}});
        }
        return out;
    }
    if (method == "capture.export") {
        // a new file beside whatever is there
        const auto folder = x4::utf8_path(params.value("folder", std::string()));
        const auto name = x4::utf8_path(params.value("name", std::string("recording"))).filename();
        const auto text = params.value("data", std::string());
        if (!std::filesystem::is_directory(folder) || name.empty()) throw x4::Error("no folder to write to");
        if (text.size() / 4 * 3 > kLongestFile) throw x4::Error("the recording is too long");
        auto file = folder / name;
        for (int n = 2; std::filesystem::exists(file); ++n) file = folder / (name.stem().wstring() + L" " + std::to_wstring(n) + name.extension().wstring());
        const auto bytes = from_base64(text);
        std::ofstream f(file, std::ios::binary);
        f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        f.flush();
        const auto u8 = file.u8string();
        if (!f) throw x4::Error("cannot write " + std::string(u8.begin(), u8.end()));
        return {{"file", std::string(u8.begin(), u8.end())}};
    }

    const auto line = x4::VoiceLine::parse(params.value("key", std::string()));
    if (!line) throw x4::Error("no such spoken line");
    if (method == "voice.line") {
        std::string title;
        for (auto& p : *pages(ctx, line->lang))
            if (p.page == line->page) title = p.title;
        json sound = nullptr;
        if (auto f = ctx.game->find(x4::voice_path(*line)); f && f->base && f->base->size && f->base->size < kLongestFile) sound = base64(ctx.game->read(*f->base));
        const bool mine = ctx.project && std::filesystem::exists(x4::project_lip_sync(ctx.project->folder, *line));
        return {{"key", line->key()}, {"page", line->page}, {"id", line->id}, {"text", words(ctx, *line)}, {"title", title}, {"sound", std::move(sound)},
                {"game", curves_json(*ctx.base, *line)}, {"mine", mine ? curves_json(*ctx.game, *line) : json(nullptr)}};
    }
    if (method == "voice.save") {
        std::vector<x4::LipCurve> curves;
        for (auto& c : params.value("curves", json::array())) {
            x4::LipCurve x;
            x.sound = c.value("sound", 0u);
            x.shape = c.value("shape", std::string());
            x.times = c.value("times", std::vector<float>());
            x.weights = c.value("weights", std::vector<float>());
            curves.push_back(std::move(x));
        }
        x4::save_lip_sync(open_project(ctx).folder, *line, curves);
        ctx.reload();
        return true;
    }
    if (method == "voice.remove") {
        const bool gone = x4::remove_lip_sync(open_project(ctx).folder, *line);
        if (gone) ctx.reload();
        return gone;
    }
    throw x4::Error("unknown method " + method);
}

}  // namespace x4host
