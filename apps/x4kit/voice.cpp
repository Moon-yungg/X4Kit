// voice: spoken lines and their lip sync (x4/voice.h)
#include <algorithm>
#include <cmath>
#include <iostream>

#include "commands.h"
#include "x4/error.h"
#include "x4/sound.h"
#include "x4/voice.h"

namespace {

// every lip sync file of the game: made anew of its curves it must move the face the same way, with the same tracks
int check(const x4::GameFs& fs) {
    std::size_t files = 0, bad = 0, before = 0, after = 0;
    double worst = 0;
    for (auto& [path, vf] : fs.files()) {
        if (!path.starts_with("voice-l") || !path.ends_with(".xpm") || !vf.base || !vf.base->size) continue;
        ++files;
        try {
            const auto bytes = fs.read(*vf.base);
            const auto m = x4::read_motion(bytes);
            const auto line = x4::VoiceLine{49, 1, 1};
            const auto made = x4::lip_motion(line, x4::lip_curves(m));
            before += bytes.size();
            after += x4::write_motion(made).size();
            if (made.morphs.size() != m.morphs.size()) throw x4::Error("another number of tracks");
            for (std::size_t i = 0; i < m.morphs.size(); ++i) {
                if (made.morphs[i].phonemes != m.morphs[i].phonemes) throw x4::Error("other sounds");
                auto at = [](const x4::MorphMotion& t, float time) {
                    if (t.keys.empty()) return 0.0f;
                    std::size_t k = 0;
                    while (k + 1 < t.keys.size() && t.keys[k + 1].time < time) ++k;
                    if (k + 1 == t.keys.size() || time <= t.keys[0].time) return t.weight(t.keys[k]);
                    const auto &a = t.keys[k], &b = t.keys[k + 1];
                    return t.weight(a) + (t.weight(b) - t.weight(a)) * (time - a.time) / (b.time - a.time);
                };
                for (auto& k : m.morphs[i].keys) worst = std::max(worst, double(std::abs(at(made.morphs[i], k.time) - m.morphs[i].weight(k))));
            }
        } catch (const x4::Error& e) {
            if (++bad <= 10) std::cout << path << ": " << e.what() << "\n";
        }
    }
    std::cout << files << " lip sync files, " << bad << " problems, largest difference " << worst << ", " << before / 1024 << " KB -> " << after / 1024 << " KB\n";
    return bad ? 1 : 0;
}

}  // namespace

int cmd_voice(const CommandLine& a, x4::GameFs& fs) {
    if (a.has("check")) return check(fs);
    const int lang = a.has("lang") ? static_cast<int>(number_of(a.get("lang"), "--lang", 0, 999)) : x4::kEnglish;
    if (a.pos.size() > 1) {
        auto l = x4::VoiceLine::parse(a.pos[1]);
        if (!l) throw x4::Error("a line is written l049/10201/1000001");
        if (a.has("remove")) {
            if (a.projects.size() != 1) throw x4::Error("--remove needs one --project");
            std::cout << (x4::remove_lip_sync(a.projects[0], *l) ? "removed\n" : "the project has no lip sync for it\n");
            return 0;
        }
        const auto texts = x4::TextDb::load(fs, l->lang);
        std::cout << x4::text(texts, {l->page, l->id}) << "\n";
        const auto* f = fs.find(x4::lip_sync_path(*l));
        if (!f || !f->base) throw x4::Error("no lip sync file");
        std::cout << f->base->origin() << "\n";
        for (auto& c : x4::lip_curves(x4::read_motion(fs.read(*f->base)))) {
            float most = 0;
            for (float w : c.weights) most = std::max(most, w);
            std::cout << (c.shape.empty() ? "sound " + std::to_string(c.sound) : c.shape) << "\t" << c.times.size() << " keys\tto " << c.times.back() << " s\tat most " << most << "\n";
        }
        return 0;
    }
    const auto texts = x4::TextDb::load(fs, lang);
    const auto find = a.get("find");
    for (auto& p : x4::voice_pages(fs, lang)) {
        if (find.empty()) {
            std::cout << p.page << "\t" << p.lines.size() << "\t" << p.title << "\n";
            continue;
        }
        for (auto id : p.lines)
            if (auto t = x4::text(texts, {p.page, id}); t.find(find) != t.npos) std::cout << x4::VoiceLine{lang, p.page, id}.key() << "\t" << p.title << "\t" << t << "\n";
    }
    return 0;
}

int cmd_music(const CommandLine& a, x4::GameFs& fs) {
    const auto library = fs.merge_xml("libraries/sound_library.xml").doc;
    if (a.pos.size() > 1) {
        const auto tracks = x4::sound_tracks(fs, *library, a.pos[1]);
        if (tracks.empty()) throw x4::Error("no sound with a recording: " + a.pos[1]);
        for (auto& t : tracks) std::cout << t.weight << "\t" << t.title << "\t" << (t.path.empty() ? "(missing)" : t.path) << "\n";
        return 0;
    }
    for (auto s : library->document_element().children("sound")) {
        const std::string id = s.attribute("id").value();
        if (!id.starts_with("music")) continue;
        const auto tracks = x4::sound_tracks(fs, *library, id);
        std::cout << id << "\t" << tracks.size() << "\t" << std::count_if(tracks.begin(), tracks.end(), [](auto& t) { return t.path.empty(); }) << " missing\t" << s.attribute("description").value() << "\n";
    }
    return 0;
}
