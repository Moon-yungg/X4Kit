#pragma once
// The editor window: a Win32 top-level window filled by one WebView2 that shows the page from bin/web.
#include <windows.h>
#include <wrl.h>

#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <WebView2.h>

#include "backend.h"
#include "editor_pipe.h"
#include "camera_guard.h"
#include "updater.h"

namespace x4host {

class HostWindow {
public:
    HostWindow(HINSTANCE instance, x4::GameFsOptions options);
    ~HostWindow();
    bool create(int show, bool offscreen = false);  // offscreen: automated runs, see main.cpp
    void keep_camera_off() { no_camera_ = true; }   // before create()
    void keep_dialogs_off() { no_dialogs_ = true; }  // before create(); automated runs: nothing of Windows' own on the user's screen
    int run();  // the message loop

private:
    static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT handle(UINT msg, WPARAM wp, LPARAM lp);
    void create_webview();
    void on_message(const std::string& json);
    void post_to_page(std::string json);  // any thread
    void resize();
    // a request of an AI program (editor_pipe.h); called from the pipe's threads
    void ask(const std::string& method, const nlohmann::json& params, std::function<void(nlohmann::json)> reply);
    void ask_page(const std::string& method, const nlohmann::json& params, std::function<void(nlohmann::json)> reply);  // window thread; "editor.*"
    void pick(const nlohmann::json& request);  // dialog.pickFolder, dialog.pickFile
    bool unsaved();  // window thread: whether the page has unsaved changes; false when it does not answer within two seconds
    void give_up(std::string sentence, HRESULT why);  // no page can be shown: says so and closes
    void on_window(std::function<void()> work);  // any thread: done by the window's
    void screenshot(std::function<void(nlohmann::json)> reply);  // window thread
    HRESULT send_film(ICoreWebView2WebResourceRequestedEventArgs* args);

    HINSTANCE instance_;
    HWND hwnd_ = nullptr;
    x4::GameFsOptions options_;
    CameraGuard camera_;
    bool no_camera_ = false;
    bool no_dialogs_ = false;
    std::deque<nlohmann::json> picks_;  // what the automation answers the next dialogs with
    bool ending_ = false;  // asking the page because Windows wants to end the session
    int exit_code_ = 0;
    bool close_unanswered_ = false;  // the page was asked whether to close and has not shown its question yet
    std::unique_ptr<Backend> backend_;
    std::unique_ptr<UpdateService> updater_;  // goes before the backend, whose settings it uses
    std::unique_ptr<EditorPipe> pipe_;  // goes before the backend it asks
    std::map<std::uint64_t, std::function<void(nlohmann::json)>> page_asked_;  // window thread: what the page still has to answer
    std::uint64_t last_asked_ = 0;
    Microsoft::WRL::ComPtr<ICoreWebView2Controller> controller_;
    Microsoft::WRL::ComPtr<ICoreWebView2> webview_;
    Microsoft::WRL::ComPtr<ICoreWebView2Environment> environment_;
    struct Lent {
        Microsoft::WRL::ComPtr<IStream> stream;
        std::size_t size = 0;
    };
    std::mutex films_mutex_;  // guards lent_ and films_
    std::map<std::uint64_t, Lent> lent_;  // by the number in their address; oldest first
    std::uint64_t next_lent_ = 1;
    std::vector<std::filesystem::path> films_;  // the ones the page may play, by the number in their address
};

}  // namespace x4host
