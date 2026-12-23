#pragma once
// The face recorder's native side (docs/ANIMATIONS.md "Webcam"): the requests about spoken lines. Who may switch the camera on: camera_guard.h.
// No picture comes through here: the page tracks the face itself.
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <map>

#include <nlohmann/json.hpp>

#include "x4/extension.h"
#include "x4/gamefs.h"
#include "x4/text.h"
#include "x4/voice.h"
#include "x4/xml.h"

namespace x4host {

struct VoiceContext {
    std::shared_ptr<const x4::GameFs> game, base;
    std::optional<x4::Extension> project;
    // a language's readable texts, in key order
    std::function<std::shared_ptr<const std::vector<std::pair<x4::TextKey, std::string>>>(int lang)> texts;
    std::function<void()> reload;
};

// a recording of the game for the page to play: {type, sound (base64)}
nlohmann::json sound_file(const x4::GameFs& fs, const std::string& path);

// "voice.*" and "capture.*"; locks itself
class Voices {
public:
    nlohmann::json handle(const VoiceContext& ctx, const std::string& method, const nlohmann::json& params);
    static std::string words(const VoiceContext& ctx, const x4::VoiceLine& l);

private:
    using Pages = std::shared_ptr<const std::vector<x4::VoicePage>>;
    // a model of a character as the face check needs it: right-handed, the face towards +z
    struct Part {
        std::vector<float> skin;     // x y z of the meshes the sounds of speech move: the face
        std::vector<float> points;   // of every other mesh but collision ones
    };
    std::shared_ptr<const Part> part(const VoiceContext& ctx, const std::string& ref);
    nlohmann::json faces(const VoiceContext& ctx, const nlohmann::json& params);
    std::map<std::string, std::shared_ptr<const Part>> parts_;  // by model path, for fs_
    std::shared_ptr<const x4::XmlDoc> macros_;                    // the merged character macros of fs_
    Pages pages(const VoiceContext& ctx, int lang);
    std::mutex mutex_;
    std::shared_ptr<const x4::GameFs> fs_;  // what pages_ was read from
    std::map<int, Pages> pages_;
};

}  // namespace x4host
