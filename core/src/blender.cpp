#include "x4/blender.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <regex>

#include "x4/catalog.h"
#include "x4/entity.h"
#include "x4/files.h"
#include "x4/gamefs.h"
#include "x4/message.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace x4 {

namespace {

std::string utf8_text(const std::filesystem::path& p) {
    const auto u = p.u8string();
    return {u.begin(), u.end()};
}

#ifdef _WIN32
constexpr const char* kProgram = "blender.exe";
#else
constexpr const char* kProgram = "blender";
#endif

bool is_program(const std::filesystem::path& p) {
#ifdef _WIN32
    // (not std::filesystem: the Microsoft Store's Blender is an alias that cannot be opened, only started)
    const DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
#else
    std::error_code ec;
    return std::filesystem::is_regular_file(p, ec) && access(p.c_str(), X_OK) == 0;
#endif
}

std::filesystem::path env_path(const char* name) {
#ifdef _WIN32
    const std::wstring wide(name, name + std::char_traits<char>::length(name));
    const DWORD n = GetEnvironmentVariableW(wide.c_str(), nullptr, 0);
    std::wstring v(n, L'\0');
    if (n) v.resize(GetEnvironmentVariableW(wide.c_str(), v.data(), n));
    return v;
#else
    const char* v = std::getenv(name);
    return v ? std::filesystem::path(v) : std::filesystem::path();
#endif
}

// the folders in `parent` whose name begins with "blender", the highest version first ("Blender 5.3", "blender-4.5.1-linux-x64")
std::vector<std::filesystem::path> versions_in(const std::filesystem::path& parent) {
    std::vector<std::pair<std::vector<int>, std::filesystem::path>> found;
    std::error_code ec;
    if (parent.empty()) return {};
    for (auto it = std::filesystem::directory_iterator(parent, ec); !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
        std::string name = utf8_text(it->path().filename());
        std::transform(name.begin(), name.end(), name.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
        if (!name.starts_with("blender")) continue;
        std::vector<int> version;
        for (std::size_t i = 7; i < name.size();) {
            if (name[i] < '0' || name[i] > '9') {
                if (!version.empty() && name[i] != '.') break;
                ++i;
                continue;
            }
            int v = 0;
            for (; i < name.size() && name[i] >= '0' && name[i] <= '9'; ++i) v = std::min(v * 10 + (name[i] - '0'), 100000);
            version.push_back(v);
        }
        found.emplace_back(std::move(version), it->path());
    }
    std::sort(found.begin(), found.end(), [](auto& a, auto& b) { return a.first > b.first; });
    std::vector<std::filesystem::path> out;
    for (auto& f : found) out.push_back(std::move(f.second));
    return out;
}

constexpr const char* kScript = R"py(# X4Kit, "Open in Blender": brings a model in and writes it as .glb again on every save. X4Kit makes this file anew.
import os
import re
import sys
import time

import bpy
from bpy.app.handlers import persistent

source, blend, model = sys.argv[sys.argv.index("--") + 1:][:3]


def say(text):
    print("X4Kit: " + text)
    if not bpy.app.background:
        bpy.context.window_manager.popup_menu(lambda menu, _: menu.layout.label(text=text), title="X4Kit", icon="ERROR")


# an operator with those of the arguments this version of Blender knows
def call(op, **arguments):
    known = op.get_rna_type().properties
    return op(**{k: v for k, v in arguments.items() if k in known})


def there(op):
    try:
        op.get_rna_type()
        return True
    except KeyError:
        return False


def bring():
    for o in list(bpy.data.objects):  # the start scene's cube, light and camera
        bpy.data.objects.remove(o)
    kind = os.path.splitext(source)[1].lower()
    if kind == ".fbx":
        op = bpy.ops.wm.fbx_import if there(bpy.ops.wm.fbx_import) else bpy.ops.import_scene.fbx
    elif kind == ".obj":
        op = bpy.ops.wm.obj_import
    else:
        op = bpy.ops.import_scene.gltf
    call(op, filepath=source)
    bpy.ops.wm.save_as_mainfile(filepath=blend)


# ships are up to some kilometres long: the views see that far, and look at the model
def show():
    try:
        for window in bpy.context.window_manager.windows:
            for area in window.screen.areas:
                if area.type != "VIEW_3D":
                    continue
                area.spaces.active.clip_end = 100000
                region = next(r for r in area.regions if r.type == "WINDOW")
                with bpy.context.temp_override(window=window, area=area, region=region):
                    bpy.ops.view3d.view_all()
    except Exception as e:
        print("X4Kit: " + str(e))


def write():
    part = model + ".part.glb"
    # (modifiers count as they look; a mesh with shape keys cannot have them applied)
    shapes = any(o.type == "MESH" and o.data.shape_keys for o in bpy.data.objects)
    call(bpy.ops.export_scene.gltf, filepath=part, export_format="GLB", export_yup=True, export_apply=not shapes, export_extras=True,
         export_tangents=False, export_cameras=False, export_lights=False)
    for left in range(40, -1, -1):  # whole or not at all; X4Kit may be reading the one before
        try:
            os.replace(part, model)
            return
        except PermissionError:
            if not left:
                raise
            time.sleep(0.1)


@persistent
def saved(*_):
    # (another file opened in this window, or this one saved under another name, is the user's own affair)
    if os.path.normcase(os.path.abspath(bpy.data.filepath)) != os.path.normcase(os.path.abspath(blend)):
        return
    o = bpy.context.view_layer.objects.active
    mode = o.mode if o else "OBJECT"
    try:
        if mode != "OBJECT":
            bpy.ops.object.mode_set(mode="OBJECT")
        write()
        print("X4Kit: written " + model)
    except Exception as e:
        say("The model could not be written for X4Kit: " + (re.sub(r"\s+", " ", str(e)) or type(e).__name__))
    finally:
        if mode != "OBJECT":
            bpy.ops.object.mode_set(mode=mode)


try:
    if os.path.exists(blend):
        bpy.ops.wm.open_mainfile(filepath=blend)
    else:
        bring()
    bpy.app.handlers.save_post.append(saved)
    if not bpy.app.background:
        bpy.app.timers.register(show, first_interval=0.5)
except Exception as e:
    say("The model could not be opened: " + str(e))
)py";

}  // namespace

std::filesystem::path find_blender(const std::filesystem::path& folder) {
    if (!folder.empty()) {
        if (is_program(folder / kProgram)) return folder / kProgram;
        for (auto& f : versions_in(folder))  // ("Blender Foundation", a Steam library's "common")
            if (is_program(f / kProgram)) return f / kProgram;
        return {};
    }
#ifdef _WIN32
    for (auto name : {"ProgramW6432", "ProgramFiles", "ProgramFiles(x86)"})
        for (auto& f : versions_in(env_path(name) / "Blender Foundation"))
            if (is_program(f / kProgram)) return f / kProgram;
    constexpr wchar_t kBetween = L';';
#else
    constexpr char kBetween = ':';
#endif
    const auto places = env_path("PATH").native();
    for (std::size_t at = 0; at < places.size();) {
        const auto end = std::min(places.find(kBetween, at), places.size());
        if (const std::filesystem::path in = places.substr(at, end - at); in.is_absolute() && is_program(in / kProgram)) return in / kProgram;
        at = end + 1;
    }
    for (auto& lib : steam_library_folders())
        if (const auto p = lib / "steamapps" / "common" / "Blender" / kProgram; is_program(p)) return p;
#ifdef _WIN32
    if (const auto p = env_path("LOCALAPPDATA") / "Microsoft" / "WindowsApps" / kProgram; is_program(p)) return p;
#else
    const auto home = env_path("HOME");
    for (auto& p : {std::filesystem::path("/snap/bin/blender"), std::filesystem::path("/var/lib/flatpak/exports/bin/org.blender.Blender"),
                    home / ".local/share/flatpak/exports/bin/org.blender.Blender"})
        if (is_program(p)) return p;
    for (auto& in : {std::filesystem::path("/opt"), home, home / "Applications"})
        if (!in.empty())
            for (auto& f : versions_in(in))
                if (is_program(f / kProgram)) return f / kProgram;
#endif
    return {};
}

BlenderFiles blender_files(const std::filesystem::path& source) {
    const auto folder = source.parent_path();
    const std::string stem = utf8_text(source.stem());
    auto beside = [&](const std::string& name) { return folder / utf8_path(name); };
    auto there = [](const std::filesystem::path& p) {
        std::error_code ec;
        return std::filesystem::exists(p, ec);
    };
    std::smatch own;
    const bool written = std::regex_match(stem, own, std::regex(R"(([\s\S]+)_x4kit(_\d+)?)"));
    if (written && source.extension() == ".glb" && there(beside(stem + ".blend"))) return {source, beside(stem + ".blend"), source};
    const std::string base = (written ? own[1].str() : stem) + "_x4kit";
    for (int n = 1;; ++n) {
        const std::string name = base + (n > 1 ? "_" + std::to_string(n) : "");
        const auto blend = beside(name + ".blend"), model = beside(name + ".glb");
        if (there(model)) continue;
        if (there(blend)) {  // opened and never saved again (or could not be written): that work goes on, unless the model is newer
            std::error_code ec, ed;
            const auto made = std::filesystem::last_write_time(blend, ec), now = std::filesystem::last_write_time(source, ed);
            if (ec || ed || made < now) continue;
        }
        return {source, blend, model};
    }
}

ProgramStart blender_start(const std::filesystem::path& blender, const BlenderFiles& files, const std::vector<std::string>& before, const std::vector<std::string>& then) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(files.source, ec)) throw MessageError({L("There is no file %1."), {utf8_text(files.source)}});
    const auto probe = files.source.parent_path() / utf8_path("." + utf8_text(files.model.filename()) + ".try");
    const bool writes = std::ofstream(probe, std::ios::binary).good();
    std::filesystem::remove(probe, ec);
    if (!writes) throw MessageError({L("Blender could not save in %1: copy the model into a folder of your own first."), {utf8_text(files.source.parent_path())}});
#ifdef _WIN32
    const auto script = std::filesystem::temp_directory_path() / "X4Kit" / "x4kit_blender.py";
#else
    // (a Flatpak's Blender sees the home folder, not the system's /tmp)
    const auto cache = env_path("XDG_CACHE_HOME");
    const auto script = (cache.is_absolute() ? cache : env_path("HOME") / ".cache") / "x4kit" / "x4kit_blender.py";
#endif
    std::filesystem::create_directories(script.parent_path(), ec);
    write_file(script, std::string_view(kScript));
    ProgramStart s{blender, before};
    s.arguments.insert(s.arguments.end(), {"--python", utf8_text(script)});
    s.arguments.insert(s.arguments.end(), then.begin(), then.end());
    s.arguments.insert(s.arguments.end(), {"--", utf8_text(files.source), utf8_text(files.blend), utf8_text(files.model)});
    return s;
}

#ifdef _WIN32
void start_program(const ProgramStart& s) {
    std::wstring line = L"\"" + s.program.wstring() + L"\"";
    for (auto& a : s.arguments) {
        const std::wstring w = utf8_path(a).wstring();
        if (!w.empty() && w.find_first_of(L" \t\"") == std::wstring::npos) {
            line += L" " + w;
            continue;
        }
        // as CommandLineToArgvW takes it apart: backslashes count double before a quotation mark alone
        line += L" \"";
        std::size_t slashes = 0;
        for (wchar_t c : w) {
            if (c == L'"') line.append(slashes + 1, L'\\');
            slashes = c == L'\\' ? slashes + 1 : 0;
            line += c;
        }
        line.append(slashes, L'\\');
        line += L'"';
    }
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(s.program.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, s.program.parent_path().c_str(), &si, &pi))
        throw MessageError({L("%1 could not be started."), {utf8_text(s.program)}});
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
}
#else
void start_program(const ProgramStart& s) {
    std::vector<std::string> words{s.program.string()};
    words.insert(words.end(), s.arguments.begin(), s.arguments.end());
    std::vector<char*> argv;
    for (auto& w : words) argv.push_back(w.data());
    argv.push_back(nullptr);
    const auto folder = s.program.parent_path().string();
    int said[2];  // closed by a program that starts; holds the error of one that does not
    if (pipe2(said, O_CLOEXEC) != 0) throw MessageError({L("%1 could not be started."), {utf8_text(s.program)}});
    const pid_t first = fork();
    if (first == 0) {  // (twice, so that the program is nobody's child here: it outlives X4Kit and leaves no zombie)
        if (fork() != 0) _exit(0);
        setsid();
        // X4Kit's own libraries (an AppImage's) are not the other program's
        for (auto name : {"LD_LIBRARY_PATH", "LD_PRELOAD", "ELECTRON_RUN_AS_NODE"}) unsetenv(name);
        if (const int nothing = open("/dev/null", O_RDWR); nothing >= 0) dup2(nothing, 0), dup2(nothing, 1), dup2(nothing, 2);
        if (chdir(folder.c_str()) == 0) execv(argv[0], argv.data());
        const int code = errno;
        (void)!write(said[1], &code, sizeof code);
        _exit(1);
    }
    close(said[1]);
    int code = first < 0 ? errno : 0;
    if (first > 0) {
        waitpid(first, nullptr, 0);
        if (read(said[0], &code, sizeof code) != sizeof code) code = 0;
    }
    close(said[0]);
    if (code) throw MessageError({L("%1 could not be started."), {utf8_text(s.program)}});
}
#endif

}  // namespace x4
