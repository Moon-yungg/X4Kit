#pragma once
// Writes ZIP archives (deflate, UTF-8 names) that Windows, 7-Zip and the mod managers open.
#include <filesystem>
#include <string>
#include <vector>

namespace x4 {

struct ZipInput {
    std::string path;  // in the archive, with '/'
    std::filesystem::path source;
};

// Files are streamed, never held whole. Without the 64-bit extension: throws Error for a file or an archive of 4 GB and
// more, or more than 65534 files. A failure may leave an unfinished file at `to`
void write_zip(const std::filesystem::path& to, const std::vector<ZipInput>& files);

}  // namespace x4
