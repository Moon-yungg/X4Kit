#include "blender.h"

#include "x4/blender.h"
#include "x4/catalog.h"
#include "x4/error.h"

namespace x4host {

using nlohmann::json;

namespace {

std::string utf8(const std::filesystem::path& p) {
    const auto u = p.u8string();
    return {u.begin(), u.end()};
}

// size and time of a file as one word; empty: not there
std::string stamp(const std::filesystem::path& p) {
    std::error_code ec, ed;
    const auto size = std::filesystem::file_size(p, ec);
    const auto time = std::filesystem::last_write_time(p, ed);
    return ec || ed ? std::string() : std::to_string(size) + "|" + std::to_string(time.time_since_epoch().count());
}

}  // namespace

json handle_blender(const std::filesystem::path& folder, const std::string& method, const json& params) {
    if (method == "blender.look") {
        json out = json::array();
        for (auto& f : params.value("files", json::array()))
            if (out.size() < 100) out.push_back(stamp(x4::utf8_path(f.get<std::string>())));
        return out;
    }
    if (method == "blender.open") {
        auto blender = x4::find_blender(folder);
        if (blender.empty() && !folder.empty()) blender = x4::find_blender();  // (an update moved it since it was chosen)
        if (blender.empty()) return {{"missing", true}};
        const auto files = x4::blender_files(x4::utf8_path(params.value("path", std::string())).make_preferred());
        const auto start = x4::blender_start(blender, files);
        const auto before = stamp(files.model);
        x4::start_program(start);
        return {{"file", utf8(files.model)}, {"stamp", before}};
    }
    throw x4::Error("unknown request " + method);
}

}  // namespace x4host
