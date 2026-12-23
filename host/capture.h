#pragma once
// The face recorder's native side (docs/ANIMATIONS.md "Webcam"): who may switch the camera on, and the requests about spoken lines.
// No picture comes through here: the page tracks the face itself.
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <map>

#include <windows.h>
#include <wrl.h>

#include <WebView2.h>
#include <nlohmann/json.hpp>

#include "x4/extension.h"
#include "x4/gamefs.h"
#include "x4/text.h"
#include "x4/voice.h"
#include "x4/xml.h"

namespace x4host {

// Window thread only. The camera answers to X4Kit's own page, and only for a moment after its button was pressed; nothing
// is remembered, so each time needs a press. The microphone is never given
class CameraGuard {
public:
    // `origin`: "https://x4kit.local/". `never`: an automated run without a clip in the camera's place
    void attach(ICoreWebView2* webview, std::wstring origin, bool never);
    void allow() { until_ = std::chrono::steady_clock::now() + std::chrono::seconds(5); }  // the button was pressed

private:
    std::wstring origin_;
    bool never_ = false;
    std::chrono::steady_clock::time_point until_{};
};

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
