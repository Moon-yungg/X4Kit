#pragma once
// Recordings: a WAV or Ogg Vorbis file read as one channel of samples, and written the way the game's own spoken lines are
// (docs/formats/text.md "Spoken names")
#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace x4 {

struct Recording {
    int rate = 44100;
    std::vector<float> samples;  // one channel, -1 to 1
    double seconds() const { return rate ? static_cast<double>(samples.size()) / rate : 0; }
};
constexpr double kLongestRecording = 60;  // seconds: a name or a sentence, no film. Throws Error for more

Recording read_recording(std::span<const std::uint8_t> file);  // by its first bytes; Error for any other kind
std::vector<std::uint8_t> write_wav(const Recording& r);       // 16 bit
std::vector<std::uint8_t> write_ogg(const Recording& r);       // Vorbis, one channel; the same samples give the same bytes
// Whether a file can be the game's music as it is, by its first bytes: ".ogg" (Vorbis) or ".wav" (PCM), one or two channels,
// and nothing else is looked at. Throws Error for any other
const char* music_ending(std::span<const std::uint8_t> file);
Recording at_rate(const Recording& r, int rate);

// The four kinds the game has of each line, by their folder: as it is, over the radio, an NPC's radio, a broadcast
constexpr std::array<std::string_view, 4> kVoiceKinds{"normal", "comm", "comm_npc", "comm_broadcast"};
// A recording made into these four .ogg files: silence around it cut off, as loud as the game's, 44.1 kHz, and for the radio
// only the frequencies the game's have. Throws Error when nothing is to be heard
std::array<std::vector<std::uint8_t>, 4> spoken_files(const Recording& r);

}  // namespace x4
