#pragma once
// The editor window: a Win32 top-level window filled by one WebView2 that shows the page from bin/web.
#include <windows.h>
#include <wrl.h>

#include <memory>
#include <string>

#include <WebView2.h>

#include "backend.h"
#include "capture.h"

namespace x4host {

class HostWindow {
public:
    HostWindow(HINSTANCE instance, x4::GameFsOptions options);
    ~HostWindow();
    bool create(int show, bool offscreen = false);  // offscreen: automated runs, see main.cpp
    void keep_camera_off() { no_camera_ = true; }   // before create()
    int run();  // the message loop

private:
    static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT handle(UINT msg, WPARAM wp, LPARAM lp);
    void create_webview();
    void on_message(const std::string& json);
    void post_to_page(std::string json);  // any thread
    void resize();

    HINSTANCE instance_;
    HWND hwnd_ = nullptr;
    x4::GameFsOptions options_;
    CameraGuard camera_;
    bool no_camera_ = false;
    std::unique_ptr<Backend> backend_;
    Microsoft::WRL::ComPtr<ICoreWebView2Controller> controller_;
    Microsoft::WRL::ComPtr<ICoreWebView2> webview_;
};

}  // namespace x4host
