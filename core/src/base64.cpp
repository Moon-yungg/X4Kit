#include "x4/base64.h"

#include "x4/error.h"

namespace x4 {

std::string to_base64(std::span<const std::uint8_t> d) {
    static constexpr char kDigits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((d.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < d.size(); i += 3) {
        const std::uint32_t v = d[i] << 16 | (i + 1 < d.size() ? d[i + 1] : 0) << 8 | (i + 2 < d.size() ? d[i + 2] : 0);
        out += kDigits[v >> 18];
        out += kDigits[v >> 12 & 63];
        out += i + 1 < d.size() ? kDigits[v >> 6 & 63] : '=';
        out += i + 2 < d.size() ? kDigits[v & 63] : '=';
    }
    return out;
}

std::vector<std::uint8_t> from_base64(std::string_view s) {
    auto value = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        return c == '+' || c == '-' ? 62 : c == '/' || c == '_' ? 63 : -1;
    };
    std::vector<std::uint8_t> out;
    out.reserve(s.size() / 4 * 3 + 3);
    std::uint32_t bits = 0;
    int n = 0;
    for (char c : s) {
        if (c == '=') break;
        const int v = value(c);
        if (v < 0) throw Error("bad base64 data");
        bits = bits << 6 | static_cast<std::uint32_t>(v);
        if (++n == 4) {
            for (int k = 16; k >= 0; k -= 8) out.push_back(static_cast<std::uint8_t>(bits >> k));
            n = 0;
        }
    }
    if (n >= 2) out.push_back(static_cast<std::uint8_t>(bits >> (n == 2 ? 4 : 10)));
    if (n == 3) out.push_back(static_cast<std::uint8_t>(bits >> 2));
    return out;
}

}  // namespace x4
