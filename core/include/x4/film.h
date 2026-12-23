#pragma once
// The films of the New Game menu and the timeline: a scene of cutscenes/<key>.xml that shows a video file
#include <filesystem>
#include <string>
#include <string_view>

#include "x4/gamefs.h"
#include "x4/xml.h"

namespace x4 {

// they stand in no library: X4Kit reads them from the scenes as if this file existed
inline constexpr std::string_view kFilmLibrary = "x4kit/films.xml";
// <films><film id="gamestart_1" video="videos/gamestart_1" name="{1021,11}"/>: `name` is the first game start showing it
XmlDoc film_library(const GameFs& fs);
// the video file itself (.mkv), as named by `video`: only one that lies loose in the game's or an extension's folder;
// empty when there is none
std::filesystem::path film_file(const GameFs& fs, std::string_view video);

}  // namespace x4
