#pragma once
// Who may switch the camera on (docs/ANIMATIONS.md "Webcam"). On Linux the window's own process asks the same (linux/main.cjs)
#include <chrono>
#include <string>

#include <windows.h>
#include <wrl.h>

#include <WebView2.h>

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

}  // namespace x4host
