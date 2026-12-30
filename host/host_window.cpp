#include "host_window.h"

#include <dwmapi.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <wincrypt.h>

#include <algorithm>
#include <charconv>
#include <filesystem>
#include <format>
#include <fstream>

#include "json_text.h"
#include "settings.h"
#include "x4/catalog.h"
#include "x4/edited.h"

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace x4host {

namespace {

constexpr UINT kPostToPage = WM_APP + 1;  // lParam: std::string* with a JSON message, owned by the receiver
constexpr UINT kWork = WM_APP + 3;  // lParam: std::function<void()>* to call, owned by the receiver
constexpr UINT kPick = WM_APP + 2;  // lParam: nlohmann::json* with the request for a folder or file, owned by the receiver
constexpr wchar_t kClass[] = L"X4KitHostWindow";
constexpr wchar_t kVirtualHost[] = L"x4kit.local";
constexpr std::size_t kMaxLent = 800'000'000;  // of answers the page has not fetched yet; the largest one is 160 MB

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

std::string narrow(const wchar_t* w) {
    if (!w || !*w) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s(n - 1, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    return s;
}

std::filesystem::path exe_folder() {
    wchar_t buf[MAX_PATH * 4];
    GetModuleFileNameW(nullptr, buf, DWORD(std::size(buf)));
    return std::filesystem::path(buf).parent_path();
}

// a sentence of the window itself (a native message) in Windows' language, from the page's catalogs
std::wstring said(const std::string& english) {
    wchar_t tag[LOCALE_NAME_MAX_LENGTH] = L"";
    LCIDToLocaleName(MAKELCID(GetUserDefaultUILanguage(), SORT_DEFAULT), tag, static_cast<int>(std::size(tag)), 0);
    // as nearestLanguage in frontend/src/i18n.ts
    std::wstring language(tag, std::wcscspn(tag, L"-"));
    if (language == L"pt") language = L"pt-BR";
    if (language == L"zh") language = std::wstring_view(tag) == L"zh-TW" || std::wstring_view(tag) == L"zh-HK" || std::wstring_view(tag) == L"zh-MO" ? L"zh-TW" : L"zh-CN";
    std::ifstream f(exe_folder() / "web" / "locales" / (language + L".json"));
    const auto catalog = nlohmann::json::parse(f, nullptr, false);
    const auto it = catalog.is_object() ? catalog.find(english) : catalog.end();
    return widen(catalog.is_object() && it != catalog.end() && it->is_string() ? it->get<std::string>() : english);
}

// the page's own addresses; everything else belongs in a browser
bool of_page(const wchar_t* uri) { return uri && std::wstring_view(uri).starts_with(std::wstring(L"https://") + kVirtualHost + L"/"); }

// the title bar in the page's colours; Windows 10 only knows dark or light and refuses the rest
void color_caption(HWND hwnd, bool dark, const std::string& color) {
    const BOOL on = dark;
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &on, sizeof on);
    unsigned rgb = 0;
    if (color.size() != 7 || std::from_chars(color.data() + 1, color.data() + 7, rgb, 16).ptr != color.data() + 7) return;
    const COLORREF c = RGB(rgb >> 16, (rgb >> 8) & 0xff, rgb & 0xff);
    DwmSetWindowAttribute(hwnd, DWMWA_CAPTION_COLOR, &c, sizeof c);
}

}  // namespace

HostWindow::HostWindow(HINSTANCE instance, x4::GameFsOptions options) : instance_(instance), options_(std::move(options)) {}

HostWindow::~HostWindow() {
    pipe_.reset();
    updater_.reset();
    backend_.reset();
}

bool HostWindow::create(int show, bool offscreen) {
    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = proc;
    wc.hInstance = instance_;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(RGB(1, 6, 15));  // the splash picture's edge, until the page paints
    wc.hIcon = LoadIconW(instance_, MAKEINTRESOURCEW(1));
    wc.lpszClassName = kClass;
    RegisterClassExW(&wc);
    // offscreen: a normal, rendering window left of every monitor, without a taskbar button: Chromium keeps painting
    // (screenshots work) and the user sees nothing and keeps the focus
    const int x = offscreen ? GetSystemMetrics(SM_XVIRTUALSCREEN) - 1600 : CW_USEDEFAULT;
    const int y = offscreen ? 0 : CW_USEDEFAULT;
    hwnd_ = CreateWindowExW(offscreen ? WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE : 0, kClass, L"X4Kit", WS_OVERLAPPEDWINDOW, x, y,
                            1500, 950, nullptr, nullptr, instance_, this);
    if (!hwnd_) return false;
    ShowWindow(hwnd_, offscreen ? SW_SHOWNOACTIVATE : show);
    backend_ = std::make_unique<Backend>([this](std::string msg) { post_to_page(std::move(msg)); }, options_);
    backend_->show_film = [this](const std::filesystem::path& file) {
        std::lock_guard lock(films_mutex_);
        auto at = std::find(films_.begin(), films_.end(), file) - films_.begin();
        if (at == static_cast<std::ptrdiff_t>(films_.size())) films_.push_back(file);
        return std::format("https://{}/{}.mkv", kFilmHost, at);
    };
    backend_->lend = [this](std::vector<std::uint8_t> bytes) -> std::string {
        // the copy is made here, on the worker; the window only hands the stream on
        ComPtr<IStream> stream;
        stream.Attach(SHCreateMemStream(bytes.data(), static_cast<UINT>(bytes.size())));
        if (!stream) throw x4::Error("not enough memory to show this");
        std::lock_guard lock(films_mutex_);
        // what a page that was closed or loaded anew never fetched must not stay for good
        std::size_t kept = bytes.size();
        for (auto& [n, l] : lent_) kept += l.size;
        while (!lent_.empty() && (kept > kMaxLent || lent_.size() >= 64)) {
            kept -= lent_.begin()->second.size;
            lent_.erase(lent_.begin());
        }
        lent_[next_lent_] = {std::move(stream), bytes.size()};
        return std::format("https://{}/bytes/{}", kFilmHost, next_lent_++);
    };
    backend_->start();
    pipe_ = std::make_unique<EditorPipe>([this](const std::string& method, const nlohmann::json& params, std::function<void(nlohmann::json)> reply) { ask(method, params, std::move(reply)); });
    updater_ = std::make_unique<UpdateService>([this](nlohmann::json state) { post_to_page(dump_json({{"type", "event"}, {"name", "update"}, {"data", std::move(state)}})); },
                                               [this] { return backend_->update_looked(); }, [this](long long when) { backend_->keep_update_looked(when); });
    create_webview();
    return true;
}

int HostWindow::run() {
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return int(msg.wParam);
}

void HostWindow::create_webview() {
    auto data = data_folder() / "WebView2";
    std::error_code ec;
    std::filesystem::create_directories(data, ec);
    // (asked first: WebView2 answers a folder it cannot write to with a dialog of Edge's and never comes back)
    const auto probe = data / L".x4kit-probe";
    const bool writable = static_cast<bool>(std::ofstream(probe, std::ios::binary));
    std::filesystem::remove(probe, ec);
    if (!writable) return give_up(x4::L("X4Kit cannot write to its own folder for settings, %LOCALAPPDATA%\\X4Kit."), HRESULT_FROM_WIN32(ERROR_WRITE_FAULT));
    HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(
        nullptr, data.c_str(), nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>([this](HRESULT res, ICoreWebView2Environment* env) {
            if (FAILED(res) || !env) return give_up(x4::L("The WebView2 runtime could not start. Install the Microsoft Edge WebView2 Runtime."), res), S_OK;
            environment_ = env;
            env->CreateCoreWebView2Controller(
                hwnd_, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                           [this](HRESULT r, ICoreWebView2Controller* controller) {
                               if (r == E_ABORT) return S_OK;  // (the window was closed meanwhile)
                               if (FAILED(r) || !controller)
                                   return give_up(x4::L("X4Kit could not show its window. Another X4Kit may still be closing: try again in a moment. If that does not help, install the Microsoft Edge WebView2 Runtime again."), r), S_OK;
                               controller_ = controller;
                               controller_->get_CoreWebView2(&webview_);
                               if (ComPtr<ICoreWebView2Controller2> c2; SUCCEEDED(controller_.As(&c2)))
                                   c2->put_DefaultBackgroundColor({255, 1, 6, 15});  // (white otherwise, before the first paint)
                               resize();
                               ComPtr<ICoreWebView2Settings> settings;
                               webview_->get_Settings(&settings);
                               settings->put_AreDefaultContextMenusEnabled(FALSE);
                               settings->put_IsStatusBarEnabled(FALSE);
                               settings->put_AreDevToolsEnabled(TRUE);
                               // F5, Ctrl+R, Ctrl+P, Ctrl+F and the like are the browser's: a reload would lose every unsaved
                               // edit. The page's own shortcuts, F12 among them, and the keys of editing are not touched
                               if (ComPtr<ICoreWebView2Settings3> s3; SUCCEEDED(settings.As(&s3))) s3->put_AreBrowserAcceleratorKeysEnabled(FALSE);
                               // (only the zoom of those keys is worth having)
                               EventRegistrationToken keys;
                               controller_->add_AcceleratorKeyPressed(Callback<ICoreWebView2AcceleratorKeyPressedEventHandler>(
                                                                          [](ICoreWebView2Controller* c, ICoreWebView2AcceleratorKeyPressedEventArgs* args) {
                                                                              COREWEBVIEW2_KEY_EVENT_KIND kind;
                                                                              UINT key = 0;
                                                                              args->get_KeyEventKind(&kind);
                                                                              args->get_VirtualKey(&key);
                                                                              if (kind != COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN || GetKeyState(VK_CONTROL) >= 0 || GetKeyState(VK_MENU) < 0) return S_OK;
                                                                              double zoom = 1;
                                                                              c->get_ZoomFactor(&zoom);
                                                                              if (key == VK_OEM_PLUS || key == VK_ADD) zoom = std::min(zoom * 1.1, 3.0);
                                                                              else if (key == VK_OEM_MINUS || key == VK_SUBTRACT) zoom = std::max(zoom / 1.1, 0.5);
                                                                              else if (key == '0' || key == VK_NUMPAD0) zoom = 1;
                                                                              else return S_OK;
                                                                              c->put_ZoomFactor(zoom);
                                                                              return args->put_Handled(TRUE);
                                                                          }).Get(),
                                                                      &keys);
                               EventRegistrationToken leave;
                               webview_->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(
                                                                    [](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) {  // (a file dropped on the window, too)
                                                                        LPWSTR uri = nullptr;
                                                                        args->get_Uri(&uri);
                                                                        if (!of_page(uri)) args->put_Cancel(TRUE);
                                                                        CoTaskMemFree(uri);
                                                                        return S_OK;
                                                                    }).Get(),
                                                                &leave);
                               webview_->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>(
                                                                    [](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) { return args->put_Handled(TRUE); }).Get(),
                                                                &leave);
                               // the page is served from bin/web under a private host name, never from the network
                               ComPtr<ICoreWebView2_3> wv3;
                               if (SUCCEEDED(webview_.As(&wv3)))
                                   wv3->SetVirtualHostNameToFolderMapping(kVirtualHost, (exe_folder() / "web").c_str(),
                                                                          COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_DENY_CORS);
                               webview_->AddWebResourceRequestedFilter((L"https://" + widen(kFilmHost) + L"/*").c_str(), COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
                               EventRegistrationToken films;
                               webview_->add_WebResourceRequested(Callback<ICoreWebView2WebResourceRequestedEventHandler>(
                                                                      [this](ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* args) { return send_film(args); })
                                                                      .Get(),
                                                                  &films);
                               camera_.attach(webview_.Get(), std::wstring(L"https://") + kVirtualHost + L"/", no_camera_);
                               EventRegistrationToken token;
                               webview_->add_WebMessageReceived(
                                   Callback<ICoreWebView2WebMessageReceivedEventHandler>(
                                       [this](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) {
                                           LPWSTR json = nullptr, source = nullptr;
                                           try {
                                               if (SUCCEEDED(args->get_Source(&source)) && of_page(source) && SUCCEEDED(args->get_WebMessageAsJson(&json))) on_message(narrow(json));
                                           } catch (const std::exception&) {  // (a message that is not as the page writes them)
                                           }
                                           CoTaskMemFree(source);
                                           CoTaskMemFree(json);
                                           return S_OK;
                                       })
                                       .Get(),
                                   &token);
                               webview_->Navigate((std::wstring(L"https://") + kVirtualHost + L"/index.html").c_str());
                               return S_OK;
                           })
                           .Get());
            return S_OK;
        }).Get());
    if (FAILED(hr)) give_up(x4::L("The WebView2 runtime is missing. Install the Microsoft Edge WebView2 Runtime."), hr);
}

void HostWindow::give_up(std::string sentence, HRESULT why) {
    on_window([this, sentence = std::move(sentence), why] {  // (not inside WebView2's handler: a message runs a loop of its own)
        if (!no_dialogs_) MessageBoxW(hwnd_, (said(sentence) + std::format(L"\n\n0x{:08X}", static_cast<unsigned>(why))).c_str(), L"X4Kit", MB_ICONERROR);
        exit_code_ = 1;
        PostMessageW(hwnd_, WM_CLOSE, 1, 0);
    });
}

// A film as the player asks for it: from a byte on ("Range: bytes=N-"), read from the file as it plays. Only files that
// show_film was given; every other address of that host is answered with 404.
HRESULT HostWindow::send_film(ICoreWebView2WebResourceRequestedEventArgs* args) {
    ComPtr<ICoreWebView2WebResourceRequest> request;
    LPWSTR text = nullptr;
    if (FAILED(args->get_Request(&request)) || FAILED(request->get_Uri(&text))) return S_OK;
    const std::string uri = narrow(text), start = std::string("https://") + kFilmHost + "/";
    CoTaskMemFree(text);
    if (!uri.starts_with(start)) return S_OK;
    if (const std::string bytes = start + "bytes/"; uri.starts_with(bytes)) {
        std::uint64_t number = 0;
        Lent lent;
        std::from_chars(uri.data() + bytes.size(), uri.data() + uri.size(), number);
        {
            std::lock_guard lock(films_mutex_);
            if (auto it = lent_.find(number); it != lent_.end()) lent = std::move(it->second), lent_.erase(it);
        }
        ComPtr<ICoreWebView2WebResourceResponse> response;
        const std::wstring allow = std::wstring(L"Access-Control-Allow-Origin: https://") + kVirtualHost;
        if (lent.stream)
            environment_->CreateWebResourceResponse(lent.stream.Get(), 200, L"OK", (allow + widen(std::format("\r\nContent-Type: application/octet-stream\r\nCache-Control: no-store\r\nContent-Length: {}", lent.size))).c_str(), &response);
        else
            environment_->CreateWebResourceResponse(nullptr, 404, L"Not Found", allow.c_str(), &response);
        return args->put_Response(response.Get());
    }
    std::filesystem::path file;
    std::size_t number = 0;
    if (std::from_chars(uri.data() + start.size(), uri.data() + uri.size(), number).ec == std::errc{}) {
        std::lock_guard lock(films_mutex_);
        if (number < films_.size()) file = films_[number];
    }
    std::uint64_t from = 0;
    bool part = false;
    ComPtr<ICoreWebView2HttpRequestHeaders> headers;
    BOOL has = FALSE;
    if (SUCCEEDED(request->get_Headers(&headers)) && SUCCEEDED(headers->Contains(L"Range", &has)) && has && SUCCEEDED(headers->GetHeader(L"Range", &text))) {
        const std::string range = narrow(text);
        CoTaskMemFree(text);
        part = range.starts_with("bytes=") && std::from_chars(range.data() + 6, range.data() + range.size(), from).ec == std::errc{};
        if (!part) from = 0;
    }
    ComPtr<IStream> stream;
    std::error_code ec;
    const std::uint64_t size = file.empty() ? 0 : std::filesystem::file_size(file, ec);
    ComPtr<ICoreWebView2WebResourceResponse> response;
    LARGE_INTEGER at;
    at.QuadPart = static_cast<LONGLONG>(from);
    if (ec || from >= size || FAILED(SHCreateStreamOnFileEx(file.c_str(), STGM_READ | STGM_SHARE_DENY_NONE, 0, FALSE, nullptr, &stream)) || FAILED(stream->Seek(at, STREAM_SEEK_SET, nullptr)))
        environment_->CreateWebResourceResponse(nullptr, 404, L"Not Found", L"", &response);
    else
        environment_->CreateWebResourceResponse(stream.Get(), part ? 206 : 200, part ? L"Partial Content" : L"OK",
            widen(std::format("Content-Type: video/x-matroska\r\nAccept-Ranges: bytes\r\nContent-Length: {}{}", size - from,
                              part ? std::format("\r\nContent-Range: bytes {}-{}/{}", from, size - 1, size) : std::string())).c_str(), &response);
    return args->put_Response(response.Get());
}

void HostWindow::on_message(const std::string& text) {
    // window thread: parse and hand on, nothing more (data work runs in the backend's workers)
    auto msg = nlohmann::json::parse(text, nullptr, false);
    if (!msg.is_object()) return;
    auto type = msg.value("type", std::string());
    // a native dialog runs its own message loop: never inside a WebView2 event handler, so it is posted to the window
    const auto method = type == "request" ? msg.value("method", std::string()) : std::string();
    if (method == "dialog.pickFolder" || method == "dialog.pickFile")
        PostMessageW(hwnd_, kPick, 0, reinterpret_cast<LPARAM>(new nlohmann::json(std::move(msg))));
    else if (method == "capture.allow") {  // the page's button "camera on" or "Record" was pressed (capture.h)
        camera_.allow(msg.value("params", nlohmann::json::object()).value("microphone", false));
        post_to_page(dump_json({{"type", "response"}, {"id", msg.value("id", nlohmann::json())}, {"result", true}}));
    } else if (method.starts_with("update.")) {
        nlohmann::json reply = {{"id", msg.value("id", nlohmann::json())}};
        try {
            reply["result"] = updater_->request(method, msg.value("params", nlohmann::json::object()));
            reply["type"] = "response";
        } catch (const std::exception& e) {
            reply["message"] = e.what();
            reply["type"] = "error";
        }
        post_to_page(dump_json(reply));
    } else if (type == "request") backend_->submit(msg);
    else if (type == "mcpReply") {
        if (auto asked = page_asked_.extract(msg.value("token", std::uint64_t{0}))) {
            msg.erase("token");
            asked.mapped()(std::move(msg));
        }
    } else if (type == "theme") color_caption(hwnd_, msg.value("dark", true), msg.value("caption", std::string()));
    else if (type == "command" && msg.value("name", std::string()) == "closeAsked") close_unanswered_ = false;
    else if (type == "command" && msg.value("name", std::string()) == "close") PostMessageW(hwnd_, WM_CLOSE, 1, 0);
    else if (type == "command" && msg.value("name", std::string()) == "devtools" && webview_ && !no_dialogs_) webview_->OpenDevToolsWindow();
    else if (type == "automationPick" && no_dialogs_) picks_.push_back(msg.value("path", nlohmann::json()));  // docs/EDITOR.md "Automation"
}

void HostWindow::post_to_page(std::string json) {
    auto text = std::make_unique<std::string>(std::move(json));
    if (PostMessageW(hwnd_, kPostToPage, 0, reinterpret_cast<LPARAM>(text.get()))) text.release();
}

void HostWindow::on_window(std::function<void()> work) {
    auto job = std::make_unique<std::function<void()>>(std::move(work));
    if (PostMessageW(hwnd_, kWork, 0, reinterpret_cast<LPARAM>(job.get()))) job.release();
}

void HostWindow::ask(const std::string& method, const nlohmann::json& params, std::function<void(nlohmann::json)> reply) {
    if (!backend_->mcp_allowed()) return reply({{"message", "The user has switched off work by AI programs in X4Kit's settings. x4_connect with to = alone works without the window."}});
    if (method.starts_with("editor.")) {
        on_window([this, method, params, reply = std::move(reply)]() mutable {
            if (!webview_) return reply({{"message", "The X4Kit window is still starting"}});
            if (method == "editor.screenshot") return screenshot(std::move(reply));
            ask_page(method, params, std::move(reply));
        });
        return;
    }
    const auto& known = mcp_methods();
    auto m = std::find_if(known.begin(), known.end(), [&](auto& k) { return method == k.name; });
    if (m == known.end()) return reply({{"message", "no request " + method}});  // (dialogs and the camera belong to the user)
    post_to_page(dump_json({{"type", "event"}, {"name", "mcp"}, {"data", {{"method", method}, {"writes", m->writes}}}}));
    backend_->submit({{"method", method}, {"params", params}}, std::move(reply));
}

void HostWindow::ask_page(const std::string& method, const nlohmann::json& params, std::function<void(nlohmann::json)> reply) {
    const auto token = ++last_asked_;
    page_asked_[token] = std::move(reply);
    post_to_page(dump_json({{"type", "event"}, {"name", "mcp"}, {"data", {{"token", token}, {"method", method}, {"params", params}}}}));
}

bool HostWindow::unsaved() {
    if (!webview_) return false;
    const auto answer = std::make_shared<std::optional<bool>>();
    ask_page("editor.state", nlohmann::json::object(), [answer](nlohmann::json r) {
        const auto state = r.value("result", nlohmann::json::object());
        *answer = state.is_object() && !state.value("unsaved", nlohmann::json::array()).empty();
    });
    // Windows waits inside the window's procedure, five seconds at most; the page answers through the same messages
    const auto until = GetTickCount64() + 2000;
    for (auto now = GetTickCount64(); !*answer && now < until; now = GetTickCount64()) {
        MsgWaitForMultipleObjects(0, nullptr, FALSE, static_cast<DWORD>(until - now), QS_ALLINPUT);
        for (MSG msg; !*answer && PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE);) {
            if (msg.message == WM_QUIT) return PostQuitMessage(static_cast<int>(msg.wParam)), false;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    return answer->value_or(false);
}

void HostWindow::pick(const nlohmann::json& request) {
    nlohmann::json result = nullptr;
    ComPtr<IFileOpenDialog> dlg;
    if (no_dialogs_) {
        if (!picks_.empty()) {
            result = std::move(picks_.front());
            picks_.pop_front();
        }
    } else if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) {
        DWORD opts = 0;
        dlg->GetOptions(&opts);
        const bool file = request.value("method", std::string()) == "dialog.pickFile";
        dlg->SetOptions(opts | (file ? FOS_FILEMUSTEXIST : FOS_PICKFOLDERS) | FOS_FORCEFILESYSTEM);
        auto params = request.value("params", nlohmann::json::object());
        // a file: its kind's name and patterns, "*.glb;*.gltf"
        const auto kind = widen(params.value("kind", std::string())), patterns = widen(params.value("patterns", std::string()));
        if (const COMDLG_FILTERSPEC filter{kind.c_str(), patterns.c_str()}; file && !patterns.empty()) dlg->SetFileTypes(1, &filter);
        auto title = widen(params.value("title", std::string()));
        if (!title.empty()) dlg->SetTitle(title.c_str());
        ComPtr<IShellItem> item;
        PWSTR path = nullptr;
        if (SUCCEEDED(dlg->Show(hwnd_)) && SUCCEEDED(dlg->GetResult(&item)) &&
            SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
            result = narrow(path);
            CoTaskMemFree(path);
        }
    }
    post_to_page(dump_json({{"type", "response"}, {"id", request.value("id", nlohmann::json())}, {"result", result}}));
}

void HostWindow::screenshot(std::function<void(nlohmann::json)> reply) {
    ComPtr<IStream> stream;
    if (IsIconic(hwnd_)) return reply({{"message", "The X4Kit window is minimized"}});
    stream.Attach(SHCreateMemStream(nullptr, 0));
    auto done = std::make_shared<std::function<void(nlohmann::json)>>(std::move(reply));
    const auto taken = [stream, done](HRESULT r) {
        STATSTG size{};
        if (FAILED(r) || FAILED(stream->Stat(&size, STATFLAG_NONAME)) || size.cbSize.QuadPart > 64 * 1024 * 1024) return (*done)({{"message", "no picture of the window"}});
        std::vector<unsigned char> bytes(static_cast<std::size_t>(size.cbSize.QuadPart));
        stream->Seek({}, STREAM_SEEK_SET, nullptr);
        ULONG n = 0;
        stream->Read(bytes.data(), static_cast<ULONG>(bytes.size()), &n);
        DWORD length = 0;
        CryptBinaryToStringA(bytes.data(), n, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr, &length);
        std::string text(length, 0);
        CryptBinaryToStringA(bytes.data(), n, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, text.data(), &length);
        text.resize(length);
        (*done)({{"result", {{"png", text}}}});
    };
    if (FAILED(webview_->CapturePreview(COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG, stream.Get(),
                                        Callback<ICoreWebView2CapturePreviewCompletedHandler>([taken](HRESULT r) { return taken(r), S_OK; }).Get())))
        taken(E_FAIL);
}

void HostWindow::resize() {
    if (!controller_) return;
    RECT r;
    GetClientRect(hwnd_, &r);
    controller_->put_Bounds(r);
}

LRESULT CALLBACK HostWindow::proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        auto self = static_cast<HostWindow*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    }
    auto self = reinterpret_cast<HostWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    return self ? self->handle(msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT HostWindow::handle(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case kPostToPage: {
            std::unique_ptr<std::string> json(reinterpret_cast<std::string*>(lp));
            if (webview_) webview_->PostWebMessageAsJson(widen(*json).c_str());
            return 0;
        }
        case kWork: {
            std::unique_ptr<std::function<void()>> work(reinterpret_cast<std::function<void()>*>(lp));
            try {
                (*work)();
            } catch (const std::exception&) {  // (what an AI program asked for goes without an answer, X4Kit goes on)
            }
            return 0;
        }
        case kPick: {
            std::unique_ptr<nlohmann::json> req(reinterpret_cast<nlohmann::json*>(lp));
            try {
                pick(*req);
            } catch (const std::exception&) {
            }
            return 0;
        }
        case WM_DWMCOLORIZATIONCOLORCHANGED:  // Windows' accent colour changed: the page asks for it again
            post_to_page(R"({"type":"event","name":"systemAccent","data":null})");
            return 0;
        case WM_SIZE:
            resize();
            return 0;
        case WM_CLOSE:
            // the page asks first, it knows what is not saved (wParam 1: it has asked). A page that never came up or does
            // not answer must not keep the window open: the second try closes
            if (wp == 1 || !webview_ || close_unanswered_) break;
            close_unanswered_ = true;
            post_to_page(R"({"type":"event","name":"window.close","data":null})");
            return 0;
        case WM_QUERYENDSESSION: {
            // Windows signs out or shuts down: held up while something is unsaved, with the reason on Windows' own page
            if (ending_) return FALSE;
            ending_ = true;
            const bool hold = unsaved();
            ending_ = false;
            if (!hold) return TRUE;
            ShutdownBlockReasonCreate(hwnd_, said(x4::L("There are changes in X4Kit that are not saved yet.")).c_str());
            post_to_page(R"({"type":"event","name":"window.close","data":null})");  // its question, for whoever goes back
            return FALSE;
        }
        case WM_ENDSESSION:
            ShutdownBlockReasonDestroy(hwnd_);
            if (wp) DestroyWindow(hwnd_);  // (what is being written is finished: the workers are joined)
            return 0;
        case WM_DESTROY:
            pipe_.reset();
            page_asked_.clear();
            updater_.reset();
            backend_.reset();  // join the workers before the window goes (their last posts are dropped)
            controller_.Reset();
            webview_.Reset();
            environment_.Reset();
            PostQuitMessage(exit_code_);
            return 0;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

}  // namespace x4host
