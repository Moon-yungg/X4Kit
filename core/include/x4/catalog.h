#pragma once
// X4 package catalogs: a text index (.cat) beside a blob of concatenated file bodies (.dat). docs/formats/catalog.md
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace x4 {

// the lookup key of a virtual path: lower case, forward slashes, no leading slash (the game is case-insensitive)
std::string normalize_path(std::string_view path);

// a file system path from UTF-8 text (catalog paths, command lines, XML values are UTF-8)
inline std::filesystem::path utf8_path(std::string_view s) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}

struct CatalogEntry {
    std::string path;     // as written in the catalog
    std::string key;      // normalize_path(path)
    std::uint64_t offset = 0;
    std::uint64_t size = 0;
    std::int64_t mtime = 0;  // unix seconds (the md5 of the line is not kept: half a million of them)
};

class Catalog {
public:
    // parses `cat`; the bodies are in the .dat of the same stem. Throws Error on malformed lines or bodies past the .dat.
    static Catalog open(const std::filesystem::path& cat);
    // parses catalog text against a .dat of `dat_size` bytes (no file access; for tests and tools)
    static Catalog parse(std::string_view text, std::uint64_t dat_size, std::filesystem::path cat = {},
                         std::filesystem::path dat = {});

    const std::vector<CatalogEntry>& entries() const { return entries_; }
    // key from normalize_path; the last duplicate wins. Looks through them all: GameFs has the index over every catalog
    const CatalogEntry* find(std::string_view key) const;
    std::vector<std::uint8_t> read(const CatalogEntry& e) const;

    const std::filesystem::path& cat_path() const { return cat_; }
    const std::filesystem::path& dat_path() const { return dat_; }

private:
    std::filesystem::path cat_, dat_;
    std::vector<CatalogEntry> entries_;
};

struct CatalogInput {
    std::string path;              // virtual path as it will be written (forward slashes)
    std::filesystem::path source;  // file on disk
};

// Writes `cat` and the .dat beside it from `files`, in the given order (mtime from the source file, md5 of its bytes).
// Writes to temporary names first so a failure leaves no half catalog; throws Error on bad paths or I/O errors.
void write_catalog(const std::filesystem::path& cat, const std::vector<CatalogInput>& files);

// the data catalogs of a folder with the given prefix ("" for 01.cat.., "ext_", "subst_"), in load order; *_sig.cat
// (signatures) are not data catalogs and are skipped. With `version` (900) also an extension's catalogs for that game:
// ext_NN_diff_vXXX.cat (XXX up to it) after their ext_NN.cat, ext_v900.cat last (docs/formats/catalog.md)
std::vector<std::filesystem::path> list_catalogs(const std::filesystem::path& folder, std::string_view prefix, int version = 0);

}  // namespace x4
