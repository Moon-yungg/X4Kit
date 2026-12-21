// shell icons for file and folder entities, by name only (a virtual game path gets its extension's icon)
#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <cstdint>
#include <vector>

#include "backend.h"
#include "x4/catalog.h"

namespace x4host {

namespace {
std::string base64(const std::vector<std::uint8_t>& in) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((in.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < in.size(); i += 3) {
        std::uint32_t v = std::uint32_t(in[i]) << 16;
        if (i + 1 < in.size()) v |= std::uint32_t(in[i + 1]) << 8;
        if (i + 2 < in.size()) v |= in[i + 2];
        out += t[(v >> 18) & 63];
        out += t[(v >> 12) & 63];
        out += i + 1 < in.size() ? t[(v >> 6) & 63] : '=';
        out += i + 2 < in.size() ? t[v & 63] : '=';
    }
    return out;
}
}  // namespace

nlohmann::json file_icon(const std::string& name, bool directory) {
    // SHGFI_USEFILEATTRIBUTES: no disk access, the name's extension decides (folders: the plain folder icon)
    SHFILEINFOW info{};
    auto wide = x4::utf8_path(directory ? "folder" : name).wstring();
    if (!SHGetFileInfoW(wide.c_str(), directory ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL, &info, sizeof info,
                        SHGFI_ICON | SHGFI_SMALLICON | SHGFI_USEFILEATTRIBUTES) ||
        !info.hIcon)
        return nullptr;
    constexpr int n = 16;
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), n, -n, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    HDC screen = GetDC(nullptr);
    HDC dc = CreateCompatibleDC(screen);
    // drawn on black and on white: the difference gives the icon's alpha exactly, whatever its format
    auto draw = [&](COLORREF background, std::vector<std::uint8_t>& out) {
        void* bits = nullptr;
        HBITMAP bitmap = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        HGDIOBJ old = SelectObject(dc, bitmap);
        RECT all{0, 0, n, n};
        HBRUSH brush = CreateSolidBrush(background);
        FillRect(dc, &all, brush);
        DeleteObject(brush);
        DrawIconEx(dc, 0, 0, info.hIcon, n, n, 0, nullptr, DI_NORMAL);
        GdiFlush();
        out.assign(static_cast<const std::uint8_t*>(bits), static_cast<const std::uint8_t*>(bits) + n * n * 4);
        SelectObject(dc, old);
        DeleteObject(bitmap);
    };
    std::vector<std::uint8_t> black, white;
    draw(RGB(0, 0, 0), black);
    draw(RGB(255, 255, 255), white);
    DeleteDC(dc);
    ReleaseDC(nullptr, screen);
    DestroyIcon(info.hIcon);
    std::vector<std::uint8_t> rgba(n * n * 4);
    for (int p = 0; p < n * n; ++p) {
        const int a = 255 - (white[p * 4 + 1] - black[p * 4 + 1]);
        rgba[p * 4 + 3] = static_cast<std::uint8_t>(std::clamp(a, 0, 255));
        for (int c = 0; c < 3; ++c)  // BGRA in the DIB
            rgba[p * 4 + c] = static_cast<std::uint8_t>(std::clamp(a > 0 ? black[p * 4 + 2 - c] * 255 / a : 0, 0, 255));
    }
    return {{"width", n}, {"height", n}, {"rgba", base64(rgba)}};
}

}  // namespace x4host
