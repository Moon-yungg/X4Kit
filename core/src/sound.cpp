#include "x4/sound.h"

#include <algorithm>
#include <cmath>
#include <format>

#include "x4/voice.h"

namespace x4 {

std::vector<SoundTrack> sound_tracks(const GameFs& fs, const pugi::xml_document& library, std::string_view id) {
    std::vector<SoundTrack> out;
    const auto add = [&](const pugi::xml_node& n) {
        std::string start = n.attribute("start").value();
        if (start.empty()) return;
        std::replace(start.begin(), start.end(), '\\', '/');
        SoundTrack t{{}, start.substr(start.rfind('/') + 1), n.attribute("weight").as_double(1)};
        if (!std::isfinite(t.weight) || t.weight < 0) t.weight = 0;
        for (const char* ending : {".ogg", ".wav"})  // (the library names them without)
            if (auto* f = fs.find(start + ending)) {
                t.path = f->path;
                break;
            }
        out.push_back(std::move(t));
    };
    for (auto sound : library.document_element().children("sound")) {
        if (id != sound.attribute("id").value()) continue;
        for (auto sample : sound.children("sample")) {
            add(sample);
            for (auto select : sample.children("select")) add(select);
        }
        break;
    }
    return out;
}

std::vector<SoundTrack> voice_tracks(const GameFs& fs, const pugi::xml_document& sequences, std::string_view id, int lang) {
    std::vector<SoundTrack> out;
    for (auto s : sequences.document_element().children("voicesequence")) {
        if (id != s.attribute("id").value()) continue;
        for (auto line : s.children("speak")) {
            const auto page = line.attribute("page") ? line.attribute("page").as_uint() : s.attribute("page").as_uint(), number = line.attribute("line").as_uint();
            SoundTrack t{{}, std::format("{{{},{}}}", page, number), 1};
            for (int l : {lang, kEnglish})
                if (auto* f = fs.find(voice_path({l, page, number}))) {
                    t.path = f->path;
                    break;
                }
            out.push_back(std::move(t));
        }
        break;
    }
    return out;
}

}  // namespace x4
