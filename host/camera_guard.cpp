#include "camera_guard.h"

#include <string_view>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace x4host {

void CameraGuard::attach(ICoreWebView2* webview, std::wstring origin, bool never) {
    origin_ = std::move(origin);
    never_ = never;
    EventRegistrationToken token;
    webview->add_PermissionRequested(Callback<ICoreWebView2PermissionRequestedEventHandler>([this](ICoreWebView2*, ICoreWebView2PermissionRequestedEventArgs* args) {
        COREWEBVIEW2_PERMISSION_KIND kind{};
        args->get_PermissionKind(&kind);
        if (kind != COREWEBVIEW2_PERMISSION_KIND_CAMERA && kind != COREWEBVIEW2_PERMISSION_KIND_MICROPHONE) return S_OK;
        LPWSTR uri = nullptr;
        args->get_Uri(&uri);
        const bool ours = uri && std::wstring_view(uri).starts_with(origin_);
        CoTaskMemFree(uri);
        const auto until = kind == COREWEBVIEW2_PERMISSION_KIND_CAMERA ? camera_until_ : microphone_until_;
        const bool yes = ours && !never_ && std::chrono::steady_clock::now() < until;
        args->put_State(yes ? COREWEBVIEW2_PERMISSION_STATE_ALLOW : COREWEBVIEW2_PERMISSION_STATE_DENY);
        // not remembered in the profile, neither the yes nor the no
        ComPtr<ICoreWebView2PermissionRequestedEventArgs3> args3;
        if (SUCCEEDED(args->QueryInterface(IID_PPV_ARGS(&args3)))) args3->put_SavesInProfile(FALSE);
        return S_OK;
    }).Get(), &token);
}

}  // namespace x4host
