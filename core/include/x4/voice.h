#pragma once
// Spoken lines: a text {page,id} with its recorded voice and its lip sync file in each language, and a project's own lip
// sync in the place of the game's. docs/ANIMATIONS.md "Webcam"
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "x4/entity.h"
#include "x4/gamefs.h"
#include "x4/motion.h"
#include "x4/text.h"

namespace x4 {

struct VoiceLine {
    int lang = kEnglish;
    std::uint32_t page = 0, id = 0;
    std::string key() const;  // "l049/10201/1000001"
    static std::optional<VoiceLine> parse(std::string_view key);
    auto operator<=>(const VoiceLine&) const = default;
};
std::string lip_sync_path(const VoiceLine& l);  // "voice-l049/10201/lipsync/1000001.xpm"
std::string voice_path(const VoiceLine& l, std::string_view kind = "normal");  // the clean recording: "voice-l049/10201/normal/1000001.ogg"

// the languages the game speaks: those with recordings (voice-lNNN). It speaks English where there are none (docs/formats/text.md)
std::set<int> spoken_languages(const GameFs& fs);

// a page of lines is one voice; its title says whose ("Argon NPC Male 6 / Dal Busta / Diplomatic Mentor", always English)
struct VoicePage {
    std::uint32_t page = 0;
    std::string title;
    std::vector<std::uint32_t> lines;  // those with a lip sync file, rising
};
std::vector<VoicePage> voice_pages(const GameFs& fs, int lang);

// one curve of a lip sync file: a sound (the engine's bit) or, beyond what the game's own have, a face shape by name
struct LipCurve {
    std::uint32_t sound = 0;
    std::string shape;
    std::vector<float> times, weights;  // seconds rising, 0 to 1
};
std::vector<LipCurve> lip_curves(const Motion& m);
// a file as the game's lip sync files are: a track for the resting mouth and each of the eleven sounds, empty ones too, then
// the named shapes. Keys that lie between their neighbours are dropped. Throws Error on curves that make no sense
Motion lip_motion(const VoiceLine& l, const std::vector<LipCurve>& curves);

// in the project: subst/voice-l049/..., which takes the place of the game's file
std::filesystem::path project_lip_sync(const std::filesystem::path& project, const VoiceLine& l);
void save_lip_sync(const std::filesystem::path& project, const VoiceLine& l, const std::vector<LipCurve>& curves);
bool remove_lip_sync(const std::filesystem::path& project, const VoiceLine& l);  // and the folders it leaves empty
std::vector<VoiceLine> project_lines(const std::filesystem::path& project);

// Own recordings of spoken texts, all four kinds of each (sound_file.h), saved by EntityStore::set_spoken. Among EditedFiles one is
// <voice sound="base64"/> at recording_path; an empty <voice/> takes the mod's four files out
std::string recording_path(const VoiceLine& l);  // "l049/990123/1.voice"
std::optional<VoiceLine> recorded_line(std::string_view path);
std::vector<VoiceLine> project_recordings(const std::filesystem::path& project);
bool remove_recording(const std::filesystem::path& project, const VoiceLine& l);

// "My mod": one entry a text with own recordings ("recording", id "990123/1"), and one a line ("voiceline") in the words that are spoken, instead of its file
std::vector<ProjectChange> with_voice_changes(const std::filesystem::path& project, std::vector<ProjectChange> changes,
                                              const std::function<std::string(const VoiceLine&)>& words);

}  // namespace x4
