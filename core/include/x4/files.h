#pragma once
// Writing a mod's files: never half a file, never a silent failure, never outside the folder that is meant. Every place
// that writes into a project, a build or an extensions folder goes through here.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <string_view>
#include <vector>

namespace x4 {

// Writes the whole file or leaves the earlier one as it was: into a new file beside it, checked, then put in its place.
// Makes the folders on the way. Throws Error with the file's name, MessageError for a write-protected file and for one
// another program holds open (after trying for about a second).
void write_file(const std::filesystem::path& file, std::string_view bytes);
void write_file(const std::filesystem::path& file, std::span<const std::uint8_t> bytes);

// The files of one edit: all are written beside their places first, and only commit() puts them there. Whatever can go
// wrong with one of them (no room, write-protected, held open) goes wrong before the first is replaced; an uncommitted
// set leaves nothing behind.
class FileSet {
public:
    FileSet() = default;
    FileSet(const FileSet&) = delete;
    FileSet& operator=(const FileSet&) = delete;
    ~FileSet();
    void write(const std::filesystem::path& file, std::string_view bytes);
    void write(const std::filesystem::path& file, std::span<const std::uint8_t> bytes);
    void remove(const std::filesystem::path& file);  // one that is not there is fine
    void commit();

private:
    struct Change {
        std::filesystem::path file, beside;  // beside: empty, the file goes
    };
    std::vector<Change> changes_;
    std::vector<std::filesystem::path> made_;  // folders this set created
};

// A path that came with a mod or a catalog, as one below some folder: throws Error for "..", a drive, a root, a stream
// ("a:b") and the names Windows keeps for devices (con, nul, com1 ...)
std::filesystem::path safe_relative(std::string_view utf8);

// `rel` below `folder` as the files there spell it: the game's paths know no case, Linux' files do. What is not there keeps
// the spelling given. On Windows simply folder / rel
std::filesystem::path in_folder(const std::filesystem::path& folder, const std::filesystem::path& rel);
// whether a text can be the name of one folder: what an extension is installed under
bool is_folder_name(std::string_view utf8);

// Puts the folder `made` in the place of `dest` (which may be there or not); when that fails, `dest` is as it was.
// Both on the same drive. Throws MessageError when something in `dest` is in use
void replace_folder(const std::filesystem::path& made, const std::filesystem::path& dest);
// whether `inner` is `outer` or lies in it, whatever way the two are written
bool is_inside(const std::filesystem::path& inner, const std::filesystem::path& outer);

// a name beside `path` that nothing has yet, starting with a dot: packing and the game view leave such files out
std::filesystem::path name_beside(const std::filesystem::path& path);

// Every file below a folder; a part of it that cannot be read is an Error, not a file less. `skip` leaves out a file or
// a whole folder
std::vector<std::filesystem::path> files_below(const std::filesystem::path& folder,
                                               const std::function<bool(const std::filesystem::path&)>& skip = {});

}  // namespace x4
