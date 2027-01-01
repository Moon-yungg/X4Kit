#pragma once
// The films of the New Game menu and the timeline: a scene of cutscenes/<key>.xml that shows a video file
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>

#include "x4/gamefs.h"
#include "x4/ui.h"
#include "x4/xml.h"

namespace x4 {

// they stand in no library: X4Kit reads them from the scenes as if this file existed
inline constexpr std::string_view kFilmLibrary = "x4kit/films.xml";
// <films><film id="gamestart_1" video="videos/gamestart_1" name="{1021,11}"/>: `name` is the first game start showing it
XmlDoc film_library(const GameFs& fs);
// the video file itself (.mkv), as named by `video`: only one that lies loose in the game's or an extension's folder;
// empty when there is none
std::filesystem::path film_file(const GameFs& fs, std::string_view video);

struct FilmFacts {
    bool mp4 = false;                // else Matroska
    std::string picture, sound;      // "h264", "aac"; another one as the file names it; sound empty: silent
    int width = 0, height = 0;
    int profile = 0;                 // of H.264; 0: not said
};
// what a video file holds, by its head alone; throws for anything but an .mp4/.mov or .mkv with a picture
FilmFacts read_film(std::span<const std::uint8_t> file);

// a film of the mod's own: the file as it is to videos/<id>.mkv, and the scene that shows it. The game tells the container by its
// content, so an .mp4 keeps its inside (scripts/re/exe/README.md). Throws for one its video library cannot show
UiPictureFiles add_film(const EntityStore& store, std::string_view id, std::span<const std::uint8_t> file);
// takes one of add_film's out again, by the file's place in the project; false: it is none of those
bool own_film(const EntityStore& store, std::string_view file);
UiPictureFiles remove_film(const EntityStore& store, std::string_view file);
inline constexpr std::uint64_t kLargestFilm = 1'000'000'000;

}  // namespace x4
