#include "host_window.h"

#include <dwmapi.h>
#include <shobjidl.h>

#include <charconv>
#include <filesystem>

#include "settings.h"
#include "x4/catalog.h"

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace x4host {

namespace {

constexpr UINT kPostToPage = WM_APP + 1;  // lParam: std::string* with a JSON message, owned by the receiver
constexpr UINT kPick = WM_APP + 2;  // lParam: nlohmann::json* with the request for a folder or file, owned by the receiver
constexpr wchar_t kClass[] = L"X4KitHostWindow";
constexpr wchar_t kVirtualHost[] = L"x4kit.local";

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

HostWindow::~HostWindow() { backend_.reset(); }

bool HostWindow::create(int show, bool offscreen) {
    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = proc;
    wc.hInstance = instance_;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(RGB(32, 32, 32));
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
    backend_->start();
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
    std::filesystem::create_directories(data);
    HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(
        nullptr, data.c_str(), nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>([this](HRESULT res, ICoreWebView2Environment* env) {
            if (FAILED(res) || !env) {
                MessageBoxW(hwnd_, L"The WebView2 runtime could not start. Install the Microsoft Edge WebView2 Runtime.",
                            L"X4Kit", MB_ICONERROR);
                return S_OK;
            }
            env->CreateCoreWebView2Controller(
                hwnd_, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                           [this](HRESULT r, ICoreWebView2Controller* controller) {
                               if (FAILED(r) || !controller) return S_OK;
                               controller_ = controller;
                               controller_->get_CoreWebView2(&webview_);
                               resize();
                               ComPtr<ICoreWebView2Settings> settings;
                               webview_->get_Settings(&settings);
                               settings->put_AreDefaultContextMenusEnabled(FALSE);
                               settings->put_IsStatusBarEnabled(FALSE);
                               settings->put_AreDevToolsEnabled(TRUE);
                               // the page is served from bin/web under a private host name, never from the network
                               ComPtr<ICoreWebView2_3> wv3;
                               if (SUCCEEDED(webview_.As(&wv3)))
                                   wv3->SetVirtualHostNameToFolderMapping(kVirtualHost, (exe_folder() / "web").c_str(),
                                                                          COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_DENY_CORS);
                               camera_.attach(webview_.Get(), std::wstring(L"https://") + kVirtualHost + L"/", no_camera_);
                               EventRegistrationToken token;
                               webview_->add_WebMessageReceived(
                                   Callback<ICoreWebView2WebMessageReceivedEventHandler>(
                                       [this](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) {
                                           LPWSTR json = nullptr;
                                           if (SUCCEEDED(args->get_WebMessageAsJson(&json))) on_message(narrow(json));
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
    if (FAILED(hr))
        MessageBoxW(hwnd_, L"The WebView2 runtime is missing. Install the Microsoft Edge WebView2 Runtime.", L"X4Kit",
                    MB_ICONERROR);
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
    else if (method == "capture.allow") {  // the page's button "camera on" was pressed (capture.h)
        camera_.allow();
        post_to_page(nlohmann::json{{"type", "response"}, {"id", msg.value("id", nlohmann::json())}, {"result", true}}.dump());
    } else if (type == "request") backend_->submit(msg);
    else if (type == "theme") color_caption(hwnd_, msg.value("dark", true), msg.value("caption", std::string()));
    else if (type == "command" && msg.value("name", std::string()) == "devtools" && webview_) webview_->OpenDevToolsWindow();
}

void HostWindow::post_to_page(std::string json) {
    PostMessageW(hwnd_, kPostToPage, 0, reinterpret_cast<LPARAM>(new std::string(std::move(json))));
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
        case kPick: {
            std::unique_ptr<nlohmann::json> req(reinterpret_cast<nlohmann::json*>(lp));
            nlohmann::json result = nullptr;
            ComPtr<IFileOpenDialog> dlg;
            if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) {
                DWORD opts = 0;
                dlg->GetOptions(&opts);
                const bool file = req->value("method", std::string()) == "dialog.pickFile";
                dlg->SetOptions(opts | (file ? FOS_FILEMUSTEXIST : FOS_PICKFOLDERS) | FOS_FORCEFILESYSTEM);
                auto params = req->value("params", nlohmann::json::object());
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
            nlohmann::json reply = {{"type", "response"}, {"id", req->value("id", nlohmann::json())}, {"result", result}};
            if (webview_) webview_->PostWebMessageAsJson(widen(reply.dump()).c_str());
            return 0;
        }
        case WM_DWMCOLORIZATIONCOLORCHANGED:  // Windows' accent colour changed: the page asks for it again
            post_to_page(R"({"type":"event","name":"systemAccent","data":null})");
            return 0;
        case WM_SIZE:
            resize();
            return 0;
        case WM_DESTROY:
            backend_.reset();  // join the workers before the window goes (their last posts are dropped)
            controller_.Reset();
            webview_.Reset();
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

}  // namespace x4host
