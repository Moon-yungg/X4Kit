#include "x4/catalog.h"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <fstream>
#include <regex>
#include <tuple>

#include "x4/error.h"
#include "x4/md5.h"

#include <chrono>

namespace x4 {

std::string normalize_path(std::string_view path) {
    std::string out;
    out.reserve(path.size());
    for (char c : path) {
        if (c == '\\') c = '/';
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        if (c == '/' && (out.empty() || out.back() == '/')) continue;  // no leading or doubled slashes
        out.push_back(c);
    }
    return out;
}

namespace {

template <typename T>
bool parse_int(std::string_view s, T& out) {
    if (s.empty()) return false;
    auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc{} && p == s.data() + s.size();
}

std::string read_text_file(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) throw Error("cannot open " + p.string());
    return std::string(std::istreambuf_iterator<char>(f), {});
}

}  // namespace

Catalog Catalog::parse(std::string_view text, std::uint64_t dat_size, std::filesystem::path cat,
                       std::filesystem::path dat) {
    Catalog c;
    c.cat_ = std::move(cat);
    c.dat_ = std::move(dat);
    std::uint64_t offset = 0;
    std::size_t line_no = 0;
    while (!text.empty()) {
        auto nl = text.find('\n');
        std::string_view line = text.substr(0, nl);
        text = nl == std::string_view::npos ? std::string_view{} : text.substr(nl + 1);
        ++line_no;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.remove_suffix(1);
        if (line.empty()) continue;
        // "<path with possible spaces> <size> <mtime> <md5>": split the last three fields from the right
        std::string_view fields[3];
        for (int i = 2; i >= 0; --i) {
            auto sp = line.rfind(' ');
            if (sp == std::string_view::npos) throw Error(c.cat_.string() + ":" + std::to_string(line_no) + ": malformed line");
            fields[i] = line.substr(sp + 1);
            line = line.substr(0, sp);
        }
        CatalogEntry e;
        e.path = std::string(line);
        if (e.path.empty() || !parse_int(fields[0], e.size) || !parse_int(fields[1], e.mtime) || fields[2].size() != 32)
            throw Error(c.cat_.string() + ":" + std::to_string(line_no) + ": malformed line");
        if (e.size > dat_size || offset > dat_size - e.size)
            throw Error(c.cat_.string() + ":" + std::to_string(line_no) + ": body past the end of the .dat");
        e.offset = offset;
        offset += e.size;
        e.key = normalize_path(e.path);
        c.entries_.push_back(std::move(e));
    }
    return c;
}

Catalog Catalog::open(const std::filesystem::path& cat) {
    auto dat = cat;
    dat.replace_extension(".dat");
    std::error_code ec;
    auto size = std::filesystem::file_size(dat, ec);
    if (ec) throw Error("missing " + dat.string());
    return parse(read_text_file(cat), size, cat, dat);
}

const CatalogEntry* Catalog::find(std::string_view key) const {
    for (auto e = entries_.rbegin(); e != entries_.rend(); ++e)
        if (e->key == key) return &*e;
    return nullptr;
}

std::vector<std::uint8_t> Catalog::read(const CatalogEntry& e) const {
    std::vector<std::uint8_t> out(static_cast<std::size_t>(e.size));
    if (e.size == 0) return out;
    #ifdef _WIN32
    std::FILE* f = _wfopen(dat_.c_str(), L"rb");
#else
    std::FILE* f = std::fopen(dat_.c_str(), "rb");
    const auto _fseeki64 = [](std::FILE* file, long long at, int from) { return fseeko(file, at, from); };
#endif
    if (!f) throw Error("cannot open " + dat_.string());
    bool ok = _fseeki64(f, static_cast<long long>(e.offset), SEEK_SET) == 0 &&
              std::fread(out.data(), 1, out.size(), f) == out.size();
    std::fclose(f);
    if (!ok) throw Error("short read of " + e.path + " in " + dat_.string());
    return out;
}

void write_catalog(const std::filesystem::path& cat, const std::vector<CatalogInput>& files) {
    auto dat = cat;
    dat.replace_extension(".dat");
    auto cat_tmp = cat, dat_tmp = dat;
    cat_tmp += ".tmp";
    dat_tmp += ".tmp";
    {
        std::ofstream c(cat_tmp, std::ios::binary), d(dat_tmp, std::ios::binary);
        if (!c || !d) throw Error("cannot write " + cat.string());
        for (auto& f : files) {
            // the line format ends a path at the last three spaces; a line break or an empty path cannot be written
            if (f.path.empty() || f.path.find_first_of("\r\n") != std::string::npos || f.path.back() == ' ')
                throw Error("cannot catalog the path '" + f.path + "'");
            std::ifstream in(f.source, std::ios::binary);
            if (!in) throw Error("cannot open " + f.source.string());
            std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), {});
            auto ftime = std::filesystem::last_write_time(f.source);
            auto secs = std::chrono::duration_cast<std::chrono::seconds>(
                            std::chrono::clock_cast<std::chrono::system_clock>(ftime).time_since_epoch())
                            .count();
            d.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            c << f.path << ' ' << bytes.size() << ' ' << secs << ' ' << md5_hex(bytes) << '\n';
        }
        if (!c.flush() || !d.flush()) throw Error("cannot write " + cat.string());
    }
    std::filesystem::rename(dat_tmp, dat);
    std::filesystem::rename(cat_tmp, cat);
}

std::vector<std::filesystem::path> list_catalogs(const std::filesystem::path& folder, std::string_view prefix, int version) {
    // NN.cat / ext_NN.cat / subst_NN.cat; the number decides the order (01 before 02 ... before 10)
    const std::regex re(std::string(prefix) + R"((?:(\d{2,})(?:_diff_v(\d{3,}))?|v(\d{3,}))\.cat)", std::regex::icase);
    struct Found {
        int number, diff;  // diff 0: the catalog itself
        std::filesystem::path path;
    };
    std::vector<Found> found;
    std::vector<std::filesystem::path> whole;  // ext_v900.cat
    std::error_code ec;
    for (auto& de : std::filesystem::directory_iterator(folder, ec)) {
        if (!de.is_regular_file()) continue;
        std::smatch m;
        std::string name = de.path().filename().string();
        int number = 0, diff = 0;  // (one past an int is no catalog of the game)
        if (!std::regex_match(name, m, re)) continue;
        if (m[3].matched) {
            if (version && !prefix.empty() && parse_int(m[3].str(), diff) && diff == version) whole.push_back(de.path());
            continue;
        }
        if (!parse_int(m[1].str(), number)) continue;
        if (m[2].matched && (prefix.empty() || !parse_int(m[2].str(), diff) || diff < 100 || diff > version)) continue;
        found.push_back({number, diff, de.path()});
    }
    std::sort(found.begin(), found.end(), [](auto& a, auto& b) { return std::tie(a.number, a.diff, a.path) < std::tie(b.number, b.diff, b.path); });
    std::vector<std::filesystem::path> out;
    int next = 1;
    for (auto& f : found) {
        // the game counts an extension's catalogs up from 01 and stops at the first that is missing
        if (!prefix.empty() && f.number != (f.diff ? next - 1 : next)) {
            if (f.diff) continue;
            break;
        }
        if (!f.diff) next = f.number + 1;
        out.push_back(f.path);
    }
    out.insert(out.end(), whole.begin(), whole.end());
    return out;
}

}  // namespace x4
