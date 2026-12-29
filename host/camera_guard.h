#pragma once
// Who may switch the camera or the microphone on (docs/ANIMATIONS.md "Webcam"). On Linux the window's own process asks the same (linux/main.cjs)
#include <chrono>
#include <string>

#include <windows.h>
#include <wrl.h>

#include <WebView2.h>

namespace x4host {

// Window thread only. Each answers to X4Kit's own page, and only for a moment after its own button was pressed; nothing is
// remembered, so each time needs a press. The camera's button does not give the microphone, nor the other way round
class CameraGuard {
public:
    // `origin`: "https://x4kit.local/". `never`: an automated run without a clip in the camera's place
    void attach(ICoreWebView2* webview, std::wstring origin, bool never);
    void allow(bool microphone) {  // the button was pressed
        (microphone ? microphone_until_ : camera_until_) = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    }

private:
    std::wstring origin_;
    bool never_ = false;
    std::chrono::steady_clock::time_point camera_until_{}, microphone_until_{};
};

}  // namespace x4host
