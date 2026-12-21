// zlib behind the core's own API: one fixed output size per call, x4::Error for everything that does not fit it
#include "x4/inflate.h"

#include <algorithm>
#include <limits>
#include <string>

#include <zlib.h>

#include "x4/error.h"

namespace x4 {
namespace {

// deflate cannot expand by more than this (258 bytes from 2 bits); a larger claim is refused before allocating
constexpr std::size_t kDeflateRatio = 1032;

struct Stream {
    z_stream z{};
    explicit Stream(int window_bits) {
        if (inflateInit2(&z, window_bits) != Z_OK) throw Error("zlib: could not start the decoder");
    }
    ~Stream() { inflateEnd(&z); }
    Stream(const Stream&) = delete;
    Stream& operator=(const Stream&) = delete;
};

std::vector<std::uint8_t> run(std::span<const std::uint8_t> in, std::size_t expected, int window_bits,
                              std::size_t* consumed) {
    if (expected / kDeflateRatio > in.size()) throw Error("zlib: the declared size cannot come from this stream");
    Stream s(window_bits);
    std::vector<std::uint8_t> out(expected);
    std::uint8_t none = 0;  // zlib wants a valid pointer even with no room behind it
    // avail_in/avail_out are 32-bit: hand over larger buffers piece by piece
    constexpr std::size_t kPiece = std::numeric_limits<uInt>::max();
    std::size_t in_at = 0, out_at = 0;
    for (;;) {
        const auto in_now = static_cast<uInt>(std::min(in.size() - in_at, kPiece));
        const auto out_now = static_cast<uInt>(std::min(expected - out_at, kPiece));
        s.z.next_in = const_cast<Bytef*>(in.data() + in_at);
        s.z.avail_in = in_now;
        s.z.next_out = expected ? out.data() + out_at : &none;
        s.z.avail_out = out_now;
        const int r = inflate(&s.z, Z_NO_FLUSH);
        const std::size_t used = in_now - s.z.avail_in, made = out_now - s.z.avail_out;
        in_at += used;
        out_at += made;
        if (r == Z_STREAM_END) break;
        if (r == Z_NEED_DICT) throw Error("zlib: preset dictionary not supported");
        if (r != Z_OK && r != Z_BUF_ERROR) throw Error(std::string("zlib: ") + (s.z.msg ? s.z.msg : zError(r)));
        if (used == 0 && made == 0)  // no progress: one side ran out before the stream's end
            throw Error(in_at == in.size() ? "zlib: data ends early" : "zlib: more data than the declared size");
    }
    if (out_at != expected) throw Error("zlib: less data than the declared size");
    if (consumed) *consumed = in_at;
    return out;
}

}  // namespace

std::vector<std::uint8_t> raw_inflate(std::span<const std::uint8_t> in, std::size_t expected, std::size_t* consumed) {
    return run(in, expected, -MAX_WBITS, consumed);
}

std::vector<std::uint8_t> zlib_inflate(std::span<const std::uint8_t> in, std::size_t expected) {
    return run(in, expected, MAX_WBITS, nullptr);
}

std::vector<std::uint8_t> zlib_deflate(std::span<const std::uint8_t> data) {
    if (data.size() > 0x7fffffff) throw Error("zlib: too large");
    uLongf size = compressBound(static_cast<uLong>(data.size()));
    std::vector<std::uint8_t> z(size);
    const std::uint8_t none = 0;
    if (compress2(z.data(), &size, data.empty() ? &none : data.data(), static_cast<uLong>(data.size()), Z_BEST_COMPRESSION) != Z_OK)
        throw Error("zlib: could not compress");
    z.resize(size);
    return z;
}

std::vector<std::uint8_t> zlib_store(std::span<const std::uint8_t> data) {
    std::vector<std::uint8_t> z = {0x78, 0x01};
    std::size_t p = 0;
    do {
        std::size_t n = std::min<std::size_t>(data.size() - p, 65535);
        bool last = p + n == data.size();
        z.push_back(last ? 1 : 0);
        z.push_back(static_cast<std::uint8_t>(n));
        z.push_back(static_cast<std::uint8_t>(n >> 8));
        z.push_back(static_cast<std::uint8_t>(~n));
        z.push_back(static_cast<std::uint8_t>(~n >> 8));
        z.insert(z.end(), data.begin() + static_cast<std::ptrdiff_t>(p), data.begin() + static_cast<std::ptrdiff_t>(p + n));
        p += n;
    } while (p < data.size());
    const uLong sum = adler32_z(adler32(0, nullptr, 0), data.data(), data.size());
    for (int sh = 24; sh >= 0; sh -= 8) z.push_back(static_cast<std::uint8_t>(sum >> sh));
    return z;
}

}  // namespace x4
