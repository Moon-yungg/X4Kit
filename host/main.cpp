// X4Kit.exe: the editor (docs/EDITOR.md)
//   --game <folder>        the X4 folder (else as the CLI finds it)
//   --project <dir>        open a project at start
//   --data <folder>        settings.json, builds and the WebView2 profile go there instead of %LOCALAPPDATA%\\X4Kit: tests
//                          and a second editor leave the user's alone
//   --automation <port>    WebView2's DevTools protocol on 127.0.0.1:<port> for scripts/ui/drive.mjs (tests and agents
//                          drive and capture the page without mouse, keyboard or focus); off unless given
//   --test-bench <folder>  "Test in the game" installs into <folder>/extensions, reads <folder>/user and starts nothing
//   --fake-camera <file>   only with --automation: this clip (.y4m, .mjpeg) stands in for the camera. Without it an automated
//                          run gets no camera at all, so no test ever switches the user's on
//   --wait-for <pid>       first wait until that X4Kit is gone: it has just installed an update (updater.h)
//   --no-activate          show the window without taking the focus from the user's window
//   --minimized            start minimized without activation (the page works but does not paint: no screenshots)
//   --offscreen            a window outside every monitor, no taskbar button, never activated: automated runs
//   With --automation or --offscreen no dialog of Windows opens either: a choice of a file or folder counts as cancelled,
//   unless the script has given the path (the step "pick" of drive.mjs)
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>

#include <filesystem>
#include <string>
#include <vector>

#include "host_window.h"
#include "gametest.h"
#include "settings.h"
#include "updater.h"

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);  // WebView2 needs an STA on the window thread
    x4::GameFsOptions options;
    int automation_port = 0;
    bool offscreen = false;
    std::wstring fake_camera;
    std::vector<std::wstring> arguments;  // for the X4Kit an update starts
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; i < argc; ++i) {
        if (std::wstring_view(argv[i]) == L"--wait-for") ++i;
        else arguments.push_back(argv[i]);
    }
    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        if (a == L"--wait-for") {
            if (i + 1 < argc)
                if (HANDLE before = OpenProcess(SYNCHRONIZE, FALSE, wcstoul(argv[++i], nullptr, 10))) {
                    WaitForSingleObject(before, 60000);
                    CloseHandle(before);
                    Sleep(800);  // its WebView2 processes let go of the profile a moment later
                }
            continue;
        }
        if (a == L"--no-activate") show = SW_SHOWNOACTIVATE;
        else if (a == L"--minimized") show = SW_SHOWMINNOACTIVE;  // on the taskbar only; the page does not paint
        else if (a == L"--offscreen") offscreen = true;
        else if (i + 1 >= argc) break;
        else if (a == L"--game") options.game = argv[++i];
        else if (a == L"--project") options.extension_folders.emplace_back(argv[++i]);
        else if (a == L"--data") x4host::set_data_folder(argv[++i]);
        else if (a == L"--test-bench") x4host::set_test_bench(argv[++i]);
        else if (a == L"--fake-camera") fake_camera = argv[++i];
        else if (a == L"--automation") automation_port = _wtoi(argv[++i]);
    }
    LocalFree(argv);
    if (automation_port > 0) x4host::keep_game_off();
    if (automation_port > 0 && automation_port < 65536) {
        // read by the WebView2 runtime when the environment is created; the port listens on loopback only
        // (and no throttling of a window nobody looks at: an offscreen or covered editor keeps painting for screenshots)
        auto args = L"--remote-debugging-port=" + std::to_wstring(automation_port) +
                    L" --remote-debugging-address=127.0.0.1 --disable-features=CalculateNativeWinOcclusion"
                    L" --disable-backgrounding-occluded-windows --disable-renderer-backgrounding";
        // (the fake device takes the place of every real one, camera and microphone)
        args += L" --use-fake-device-for-media-stream";
        if (!fake_camera.empty()) args += L" --use-file-for-fake-video-capture=\"" + fake_camera + L"\"";
        SetEnvironmentVariableW(L"WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS", args.c_str());
    }
    int code = 1;
    {
        x4host::HostWindow window(instance, options);
        if (automation_port > 0 && fake_camera.empty()) window.keep_camera_off();
        if (automation_port > 0 || offscreen) window.keep_dialogs_off();
        if (window.create(show, offscreen)) code = window.run();
    }
    x4host::UpdateService::install_prepared(arguments);
    CoUninitialize();
    return code;
}
