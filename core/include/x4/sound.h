#pragma once
// The recordings behind a sound of libraries/sound_library.xml (a cluster's music)
#include <string>
#include <string_view>
#include <vector>

#include <pugixml.hpp>

#include "x4/gamefs.h"

namespace x4 {

struct SoundTrack {
    std::string path;   // the recording in the game's files ("music/cluster/p1_amb_01.ogg"); empty: it is not there
    std::string title;  // its file name as the library writes it, without folder
    double weight = 1;  // how often the game takes it among the others
};
// the <sample start> of a sound, or each <select start weight> of one that is chosen at random; empty: no such sound
std::vector<SoundTrack> sound_tracks(const GameFs& fs, const pugi::xml_document& library, std::string_view id);

// The lines a voice sequence (libraries/voicesequences.xml) speaks one after the other, in the language if it is spoken
// there, else in English; `title` is each line's text reference, "{10101,99901}"
std::vector<SoundTrack> voice_tracks(const GameFs& fs, const pugi::xml_document& sequences, std::string_view id, int lang);

}  // namespace x4
