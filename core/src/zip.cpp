#include "x4/zip.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <fstream>

#include <zlib.h>

#include "x4/entity.h"
#include "x4/error.h"
#include "x4/message.h"

namespace x4 {
namespace {

constexpr std::uint64_t kLimit = 0xffff'0000;  // below the 32-bit fields' end, with room for the directory's own fields

void put(std::string& s, std::uint64_t v, int bytes) {
    for (int i = 0; i < bytes; ++i) s += static_cast<char>(v >> (8 * i) & 0xff);
}

struct Entry {
    std::string path;
    std::uint32_t crc = 0, packed = 0, size = 0, at = 0;
};

// the fields a file's header and its line in the directory share
std::string shared_fields(const Entry& e, std::uint32_t stamp) {
    std::string s;
    put(s, 20, 2);     // needs version 2.0 (deflate)
    put(s, 0x800, 2);  // the name is UTF-8
    put(s, 8, 2);      // deflate
    put(s, stamp, 4);
    put(s, e.crc, 4);
    put(s, e.packed, 4);
    put(s, e.size, 4);
    put(s, e.path.size(), 2);
    put(s, 0, 2);
    return s;
}

struct Deflater {
    z_stream z{};
    Deflater() {
        if (deflateInit2(&z, 6, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY) != Z_OK) throw Error("zip: could not start");
    }
    ~Deflater() { deflateEnd(&z); }
};

[[noreturn]] void too_large() { throw MessageError({L("The mod is too large for a ZIP file: 4 GB is the most."), {}}); }

}  // namespace

void write_zip(const std::filesystem::path& to, const std::vector<ZipInput>& files) {
    if (files.size() > 65534) throw Error("zip: too many files");
    const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
    const auto day = std::chrono::floor<std::chrono::days>(now);
    const std::chrono::year_month_day date(day);
    const std::chrono::hh_mm_ss time(now - day);
    const auto stamp = static_cast<std::uint32_t>((int(date.year()) - 1980) << 25 | unsigned(date.month()) << 21 | unsigned(date.day()) << 16 |
                                                  time.hours().count() << 11 | time.minutes().count() << 5 | time.seconds().count() / 2);
    std::ofstream out(to, std::ios::binary | std::ios::trunc);
    if (!out) throw Error("cannot write " + to.string());
    std::vector<Entry> entries;
    std::uint64_t at = 0;
    std::vector<char> in(1 << 18), packed(1 << 18);
    for (auto& f : files) {
        if (f.path.empty() || f.path.size() > 0xffff) throw Error("zip: no name for " + f.source.string());
        Entry e{f.path};
        e.at = static_cast<std::uint32_t>(at);
        // the sizes are known afterwards: written again then
        const auto header = [&] { return std::string("PK\3\4") + shared_fields(e, stamp) + e.path; };
        out << header();
        std::ifstream src(f.source, std::ios::binary);
        if (!src) throw Error("cannot read " + f.source.string());
        Deflater d;
        std::uint64_t size = 0, small = 0;
        uLong crc = crc32(0, nullptr, 0);
        for (bool last = false; !last;) {
            src.read(in.data(), static_cast<std::streamsize>(in.size()));
            const auto got = static_cast<uInt>(src.gcount());
            if (src.bad()) throw Error("cannot read " + f.source.string());
            last = src.eof();
            crc = crc32(crc, reinterpret_cast<const Bytef*>(in.data()), got);
            size += got;
            d.z.next_in = reinterpret_cast<Bytef*>(in.data());
            d.z.avail_in = got;
            do {
                d.z.next_out = reinterpret_cast<Bytef*>(packed.data());
                d.z.avail_out = static_cast<uInt>(packed.size());
                deflate(&d.z, last ? Z_FINISH : Z_NO_FLUSH);
                const auto n = packed.size() - d.z.avail_out;
                out.write(packed.data(), static_cast<std::streamsize>(n));
                small += n;
            } while (d.z.avail_out == 0);
            if (size > kLimit || at + small > kLimit) too_large();
        }
        e.crc = static_cast<std::uint32_t>(crc);
        e.packed = static_cast<std::uint32_t>(small);
        e.size = static_cast<std::uint32_t>(size);
        out.seekp(static_cast<std::streamoff>(at));
        const auto head = header();
        out << head;
        at += head.size() + small;
        out.seekp(static_cast<std::streamoff>(at));
        entries.push_back(std::move(e));
    }
    std::string directory;
    for (auto& e : entries) {
        directory += "PK\1\2";
        put(directory, 20, 2);
        directory += shared_fields(e, stamp);
        put(directory, 0, 2 + 2 + 2 + 4);  // comment, disk, attributes
        put(directory, e.at, 4);
        directory += e.path;
    }
    if (at + directory.size() > kLimit) too_large();
    const auto length = directory.size();
    directory += "PK\5\6";
    put(directory, 0, 4);
    put(directory, entries.size(), 2);
    put(directory, entries.size(), 2);
    put(directory, length, 4);
    put(directory, at, 4);
    put(directory, 0, 2);
    out << directory;
    out.close();
    if (!out) throw Error("cannot write " + to.string());
}

}  // namespace x4
