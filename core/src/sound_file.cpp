#include "x4/sound_file.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <numbers>
#include <string>

#include <vorbis/vorbisenc.h>
#include <vorbis/vorbisfile.h>

#include "x4/error.h"

extern "C" int x4_vorbis_books_sound(const vorbis_info* info);  // vorbis_check.c

namespace x4 {
namespace {

constexpr int kGameRate = 44100;

std::uint32_t u32(std::span<const std::uint8_t> b, std::size_t at) { return b[at] | b[at + 1] << 8 | b[at + 2] << 16 | static_cast<std::uint32_t>(b[at + 3]) << 24; }
std::uint32_t u16(std::span<const std::uint8_t> b, std::size_t at) { return b[at] | b[at + 1] << 8; }
bool tag(std::span<const std::uint8_t> b, std::size_t at, std::string_view t) { return b.size() >= at + t.size() && std::memcmp(b.data() + at, t.data(), t.size()) == 0; }

void check_length(std::uint64_t frames, int rate) {
    if (static_cast<double>(frames) > kLongestRecording * rate) throw Error("the recording is longer than a minute");
}

Recording read_wav(std::span<const std::uint8_t> b) {
    if (!tag(b, 8, "WAVE")) throw Error("wav: this is no WAV file");
    std::uint32_t format = 0, channels = 0, bits = 0;
    Recording out;
    for (std::size_t at = 12; at + 8 <= b.size();) {
        // (a recorder that was cut off leaves a length past the end: what is there counts)
        const std::size_t size = std::min<std::size_t>(u32(b, at + 4), b.size() - at - 8);
        const auto part = b.subspan(at + 8, size);
        if (tag(b, at, "fmt ") && size >= 16) {
            format = u16(part, 0), channels = u16(part, 2), bits = u16(part, 14);
            const auto rate = u32(part, 4);
            if (format == 0xFFFE && size >= 26) format = u16(part, 24);  // "extensible": the real one stands behind
            if (!channels || channels > 64 || rate < 4000 || rate > 768000) throw Error("wav: bad header");
            if (!(format == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32)) && !(format == 3 && (bits == 32 || bits == 64)))
                throw Error("wav: compressed sound inside; save it as PCM");
            out.rate = static_cast<int>(rate);
        } else if (tag(b, at, "data")) {
            if (!format) throw Error("wav: sound before its header");
            const std::size_t wide = bits / 8, frame = wide * channels, frames = part.size() / frame;
            check_length(frames, out.rate);
            out.samples.resize(frames);
            for (std::size_t i = 0; i < frames; ++i) {
                double sum = 0;
                for (std::size_t c = 0; c < channels; ++c) {
                    const auto* p = part.data() + i * frame + c * wide;
                    double v = 0;
                    if (format == 3 && bits == 32) {
                        float f;
                        std::memcpy(&f, p, 4), v = f;
                    } else if (format == 3) {
                        std::memcpy(&v, p, 8);
                    } else if (bits == 8) {
                        v = (p[0] - 128) / 128.0;
                    } else {
                        std::uint32_t raw = 0;
                        for (std::size_t k = 0; k < wide; ++k) raw |= static_cast<std::uint32_t>(p[k]) << (8 * (4 - wide + k));
                        v = static_cast<std::int32_t>(raw) / 2147483648.0;
                    }
                    if (std::isfinite(v)) sum += std::clamp(v, -8.0, 8.0);
                }
                out.samples[i] = static_cast<float>(sum / channels);
            }
            return out;
        }
        at += 8 + size + (size & 1);
    }
    throw Error("wav: no sound in it");
}

struct Bytes {
    std::span<const std::uint8_t> data;
    std::size_t at = 0;
};
Recording read_ogg(std::span<const std::uint8_t> b) {
    // one sound to a file: the headers of a second one in a row would be used before they could be looked at
    int begins = 0;
    for (std::size_t at = 0; at + 27 <= b.size(); ++at) begins += tag(b, at, "OggS") && (b[at + 5] & 2);
    if (begins > 1) throw Error("ogg: several sounds in one file");
    Bytes source{b};
    ov_callbacks from{};
    from.read_func = [](void* to, std::size_t size, std::size_t count, void* s) -> std::size_t {
        auto& f = *static_cast<Bytes*>(s);
        const auto n = std::min(size * count, f.data.size() - f.at);
        if (n) std::memcpy(to, f.data.data() + f.at, n);  // (no seeking: read once from front to end)
        f.at += n;
        return size ? n / size : 0;
    };
    OggVorbis_File file{};
    if (ov_open_callbacks(&source, &file, nullptr, 0, from)) throw Error("ogg: this is no Vorbis sound");
    const std::unique_ptr<OggVorbis_File, int (*)(OggVorbis_File*)> closing(&file, ov_clear);
    const auto* info = ov_info(&file, -1);
    if (!info || info->channels < 1 || info->rate < 4000 || info->rate > 768000 || !x4_vorbis_books_sound(info)) throw Error("ogg: bad header");
    const int channels = info->channels;
    Recording out;
    out.rate = static_cast<int>(info->rate);
    for (int holes = 0;;) {
        float** pcm = nullptr;
        int now = 0;
        const long n = ov_read_float(&file, &pcm, 4096, &now);
        if (n == 0) break;
        if (n < 0) {
            // only a hole may be read past: after any other error the decoder stands half set up, and going on crashes it
            if (n != OV_HOLE || ++holes > 1000) throw Error("ogg: damaged");
            continue;
        }
        check_length(out.samples.size() + static_cast<std::uint64_t>(n), out.rate);
        for (long i = 0; i < n; ++i) {
            float sum = 0;
            for (int c = 0; c < channels; ++c) sum += pcm[c][i];
            out.samples.push_back(std::isfinite(sum) ? std::clamp(sum / static_cast<float>(channels), -8.0f, 8.0f) : 0.0f);
        }
    }
    if (out.samples.empty()) throw Error("ogg: no sound in it");
    return out;
}

double root_mean_square(const std::vector<float>& s) {
    double sum = 0;
    for (float v : s) sum += static_cast<double>(v) * v;
    return s.empty() ? 0 : std::sqrt(sum / static_cast<double>(s.size()));
}
// to a loudness, but never over the edge
void make_loud(std::vector<float>& s, double loud) {
    const double now = root_mean_square(s);
    double peak = 0;
    for (float v : s) peak = std::max(peak, std::abs(static_cast<double>(v)));
    if (now <= 0 || peak <= 0) return;
    const auto by = static_cast<float>(std::min(loud / now, 0.95 / peak));
    for (float& v : s) v *= by;
}

struct Gain {
    double hz, db;
};
// The sound through a filter of these gains (between two of them along the line of log frequency), without a delay
std::vector<float> filtered(const std::vector<float>& in, std::span<const Gain> gains) {
    constexpr int kHalf = 512;  // 1025 taps: steps of about 90 Hz at 44.1 kHz, as steep as the game's radio is at 400 Hz
    static constexpr int kSteps = 2048;
    std::vector<double> wanted(kSteps + 1);
    for (int i = 0; i <= kSteps; ++i) {
        const double hz = std::max(1.0, static_cast<double>(i) * kGameRate / 2 / kSteps);
        double db = hz < gains.front().hz ? gains.front().db : gains.back().db;
        for (std::size_t g = 1; g < gains.size(); ++g)
            if (hz >= gains[g - 1].hz && hz < gains[g].hz)
                db = gains[g - 1].db + (gains[g].db - gains[g - 1].db) * std::log(hz / gains[g - 1].hz) / std::log(gains[g].hz / gains[g - 1].hz);
        wanted[static_cast<std::size_t>(i)] = std::pow(10.0, db / 20);
    }
    std::vector<float> taps(kHalf + 1);  // (symmetrical: one side)
    for (int k = 0; k <= kHalf; ++k) {
        double sum = 0;
        for (int i = 0; i <= kSteps; ++i) sum += wanted[static_cast<std::size_t>(i)] * std::cos(std::numbers::pi * i * k / kSteps) * (i == 0 || i == kSteps ? 0.5 : 1.0);
        taps[static_cast<std::size_t>(k)] = static_cast<float>(sum / kSteps * (0.5 + 0.5 * std::cos(std::numbers::pi * k / (kHalf + 1))));
    }
    std::vector<float> padded(in.size() + 2 * kHalf);
    std::copy(in.begin(), in.end(), padded.begin() + kHalf);
    std::vector<float> out(in.size());
    for (std::size_t i = 0; i < in.size(); ++i) {
        const float* mid = padded.data() + i + kHalf;
        float v = mid[0] * taps[0];
        for (int k = 1; k <= kHalf; ++k) v += (mid[-k] + mid[k]) * taps[static_cast<std::size_t>(k)];
        out[i] = v;
    }
    return out;
}

// measured on 28 ship names of the game (9.00, English): each kind's bands against "normal"
constexpr Gain kComm[]{{200, -60}, {380, -14}, {430, 0}, {7600, 0}, {8200, -30}, {11000, -46}};
constexpr Gain kNpc[]{{200, -55}, {330, -30}, {450, -20}, {900, -8}, {1300, 3}, {3000, 10}, {4200, 4}, {4600, -45}};
constexpr Gain kBroadcast[]{{200, -60}, {380, -14}, {430, 0}, {1300, 0}, {3800, 6}, {7600, 6}, {8200, -30}, {11000, -46}};
constexpr double kLoud = 0.13;

}  // namespace

Recording read_recording(std::span<const std::uint8_t> file) {
    if (tag(file, 0, "RIFF")) return read_wav(file);
    if (tag(file, 0, "OggS")) return read_ogg(file);
    throw Error("the recording has to be a .wav or .ogg file");
}

std::vector<std::uint8_t> write_wav(const Recording& r) {
    std::vector<std::uint8_t> out;
    auto put = [&](std::uint32_t v, int bytes) {
        for (int i = 0; i < bytes; ++i) out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    };
    auto word = [&](std::string_view t) { out.insert(out.end(), t.begin(), t.end()); };
    const auto size = static_cast<std::uint32_t>(r.samples.size() * 2);
    word("RIFF"), put(36 + size, 4), word("WAVEfmt "), put(16, 4), put(1, 2), put(1, 2);
    put(static_cast<std::uint32_t>(r.rate), 4), put(static_cast<std::uint32_t>(r.rate) * 2, 4), put(2, 2), put(16, 2), word("data"), put(size, 4);
    for (float v : r.samples) put(static_cast<std::uint32_t>(std::lround(std::clamp(v, -1.0f, 1.0f) * 32767)), 2);
    return out;
}

std::vector<std::uint8_t> write_ogg(const Recording& r) {
    struct Encoder {
        vorbis_info info;
        vorbis_comment comment;
        vorbis_dsp_state dsp{};
        vorbis_block block{};
        ogg_stream_state stream{};
        Encoder() { vorbis_info_init(&info), vorbis_comment_init(&comment); }
        ~Encoder() { ogg_stream_clear(&stream), vorbis_block_clear(&block), vorbis_dsp_clear(&dsp), vorbis_comment_clear(&comment), vorbis_info_clear(&info); }
    } e;
    if (vorbis_encode_init_vbr(&e.info, 1, r.rate, 0.4f)) throw Error("ogg: this rate cannot be written");
    if (vorbis_analysis_init(&e.dsp, &e.info) || vorbis_block_init(&e.dsp, &e.block) || ogg_stream_init(&e.stream, 1)) throw Error("ogg: out of memory");
    std::vector<std::uint8_t> out;
    ogg_page page;
    auto take = [&] {
        out.insert(out.end(), page.header, page.header + page.header_len);
        out.insert(out.end(), page.body, page.body + page.body_len);
    };
    ogg_packet first, second, third;
    vorbis_analysis_headerout(&e.dsp, &e.comment, &first, &second, &third);
    for (auto* p : {&first, &second, &third}) ogg_stream_packetin(&e.stream, p);
    while (ogg_stream_flush(&e.stream, &page)) take();
    constexpr std::size_t kStep = 1024;
    for (std::size_t at = 0;; at += kStep) {
        const auto n = at < r.samples.size() ? std::min(kStep, r.samples.size() - at) : 0;
        if (n) {
            auto** to = vorbis_analysis_buffer(&e.dsp, static_cast<int>(n));
            std::copy_n(r.samples.data() + at, n, to[0]);
        }
        vorbis_analysis_wrote(&e.dsp, static_cast<int>(n));  // (none: that was all)
        while (vorbis_analysis_blockout(&e.dsp, &e.block) == 1) {
            vorbis_analysis(&e.block, nullptr);
            vorbis_bitrate_addblock(&e.block);
            for (ogg_packet p; vorbis_bitrate_flushpacket(&e.dsp, &p);) {
                ogg_stream_packetin(&e.stream, &p);
                while (ogg_stream_pageout(&e.stream, &page)) take();
            }
        }
        if (!n) break;
    }
    while (ogg_stream_flush(&e.stream, &page)) take();
    return out;
}

const char* music_ending(std::span<const std::uint8_t> b) {
    if (tag(b, 0, "RIFF") && tag(b, 8, "WAVE")) {
        for (std::size_t at = 12; at + 24 <= b.size(); at += 8 + std::size_t{u32(b, at + 4)} + (u32(b, at + 4) & 1))
            if (tag(b, at, "fmt ")) {
                const auto format = u16(b, at + 8), channels = u16(b, at + 10), rate = u32(b, at + 12), bits = u16(b, at + 22);
                if (format != 1 || bits != 16 || channels < 1 || channels > 2 || rate < 8000 || rate > 96000) throw Error("wav: save it as 16 bit PCM with one or two channels, or as .ogg");
                return ".wav";
            }
        throw Error("wav: bad header");
    }
    // the first page of an Ogg stream holds the identification header alone (Vorbis I, 4.2.2)
    const std::size_t head = b.size() > 27 ? 27 + std::size_t{b[26]} : 0;
    if (!head || !tag(b, 0, "OggS")) throw Error("this is neither an .ogg nor a .wav file");
    if (!tag(b, head, "\x01vorbis") || b.size() < head + 16) throw Error("ogg: this is no Vorbis sound (Opus and FLAC are not played by the game)");
    const auto rate = u32(b, head + 12);
    if (b[head + 11] < 1 || b[head + 11] > 2 || rate < 8000 || rate > 96000) throw Error("ogg: one or two channels, please");
    return ".ogg";
}

Recording at_rate(const Recording& r, int rate) {
    if (r.rate == rate || r.samples.empty()) return r;
    if (r.rate <= 0 || rate <= 0) throw Error("bad sample rate");
    // a windowed sinc, cut at the lower of the two rates' halves
    const double step = static_cast<double>(r.rate) / rate, cut = std::min(1.0, 1 / step);
    const double reach = 24 / cut;
    Recording out;
    out.rate = rate;
    out.samples.resize(static_cast<std::size_t>(static_cast<double>(r.samples.size()) / step));
    for (std::size_t i = 0; i < out.samples.size(); ++i) {
        const double at = static_cast<double>(i) * step;
        const auto from = static_cast<std::ptrdiff_t>(std::max(0.0, std::ceil(at - reach)));
        const auto to = std::min(static_cast<std::ptrdiff_t>(at + reach), static_cast<std::ptrdiff_t>(r.samples.size()) - 1);
        double sum = 0;
        for (auto k = from; k <= to; ++k) {
            const double x = static_cast<double>(k) - at, a = std::numbers::pi * x * cut;
            sum += r.samples[static_cast<std::size_t>(k)] * cut * (std::abs(a) < 1e-9 ? 1 : std::sin(a) / a) * (0.5 + 0.5 * std::cos(std::numbers::pi * x / (reach + 1)));
        }
        out.samples[i] = static_cast<float>(sum);
    }
    return out;
}

std::array<std::vector<std::uint8_t>, 4> spoken_files(const Recording& given) {
    check_length(given.samples.size(), given.rate);
    auto r = at_rate(given, kGameRate);
    // Where the voice begins and ends: windows of 10 ms against the loudest one, 35 dB below it, so that a room's hum counts as silence
    constexpr std::size_t kWindow = kGameRate / 100, kKeep = kWindow * 4;
    std::vector<double> loud;
    double mean = 0;
    for (float v : r.samples) mean += v;
    if (!r.samples.empty()) mean /= static_cast<double>(r.samples.size());  // (a cheap microphone's constant offset)
    for (float& v : r.samples) v -= static_cast<float>(mean);
    for (std::size_t i = 0; i < r.samples.size(); i += kWindow) {
        double sum = 0;
        for (std::size_t k = i; k < std::min(i + kWindow, r.samples.size()); ++k) sum += static_cast<double>(r.samples[k]) * r.samples[k];
        loud.push_back(std::sqrt(sum / kWindow));
    }
    const double most = loud.empty() ? 0 : *std::max_element(loud.begin(), loud.end());
    if (most < 0.0005) throw Error("nothing is to be heard in the recording");
    const auto heard = [&](double v) { return v > most * 0.018; };
    const auto first = static_cast<std::size_t>(std::find_if(loud.begin(), loud.end(), heard) - loud.begin()) * kWindow;
    const auto last = static_cast<std::size_t>(std::find_if(loud.rbegin(), loud.rend(), heard).base() - loud.begin()) * kWindow;
    const auto from = first > kKeep ? first - kKeep : 0, to = std::min(last + kKeep, r.samples.size());
    r.samples = std::vector<float>(r.samples.begin() + static_cast<std::ptrdiff_t>(from), r.samples.begin() + static_cast<std::ptrdiff_t>(to));
    const auto fade = std::min<std::size_t>(kGameRate / 200, r.samples.size() / 2);  // no click at the cuts
    for (std::size_t i = 0; i < fade; ++i) {
        const auto by = static_cast<float>(i) / static_cast<float>(fade);
        r.samples[i] *= by, r.samples[r.samples.size() - 1 - i] *= by;
    }
    make_loud(r.samples, kLoud);
    const auto radio = [&](std::span<const Gain> gains, double by) {
        Recording x{kGameRate, filtered(r.samples, gains)};
        make_loud(x.samples, kLoud * by);
        return write_ogg(x);
    };
    return {write_ogg(r), radio(kComm, 0.96), radio(kNpc, 0.78), radio(kBroadcast, 0.94)};
}

}  // namespace x4
