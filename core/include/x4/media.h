#pragma once
// Everything a mod brings to look at and to hear, in one list: pictures, recordings, films
#include <cstdint>
#include <string>
#include <vector>

#include "x4/gamefs.h"

namespace x4 {

struct MediaFile {
    std::string kind;                  // "picture", "sound", "film"
    std::string path;                  // in the game's tree
    std::uint64_t size = 0;
    bool replaces = false;             // the game has a file of its own there
    int voice = 0;                     // a spoken text's recording: its language, found by the text's page and id
    std::vector<std::string> used_by;  // the mod's own files that name it
};
std::vector<MediaFile> project_media(const GameFs& with, const GameFs& without, const Extension& project);
// takes one of them out of the mod's folder. Throws Error when it is none, or lies in a catalog
void remove_media(const GameFs& with, const GameFs& without, const Extension& project, std::string_view path);

}  // namespace x4
