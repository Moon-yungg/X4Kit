#pragma once
// "Open in Blender": a model goes to Blender, and every save there writes it as a .glb again, which X4Kit reads.
// docs/MODELS.md, "Live with Blender"
#include <filesystem>
#include <string>
#include <vector>

namespace x4 {

// Blender's program: in `folder` when one is given (its folder, or one that holds it), else the newest installed one
// (Program Files, Steam, PATH; on Linux also Snap and Flatpak). Empty: none there
std::filesystem::path find_blender(const std::filesystem::path& folder = {});

// where Blender works on `source` (.glb, .gltf, .fbx, .obj): "<name>_x4kit.blend" beside it, and "<name>_x4kit.glb" for
// what it writes. The source itself is never written. A model Blender wrote before leads back to its .blend; one of
// the user's own gets a pair of its own (<name>_x4kit_2 ...) when the first is taken
struct BlenderFiles {
    std::filesystem::path source, blend, model;
};
BlenderFiles blender_files(const std::filesystem::path& source);

struct ProgramStart {
    std::filesystem::path program;
    std::vector<std::string> arguments;  // UTF-8
};
// writes X4Kit's script for Blender into the user's temporary files; `before`: Blender's own arguments to come first
// (--background) and after the script (`then`). Throws MessageError when the model is missing or its folder is read-only
ProgramStart blender_start(const std::filesystem::path& blender, const BlenderFiles& files, const std::vector<std::string>& before = {},
                           const std::vector<std::string>& then = {});

// starts it on its own: it outlives X4Kit. Throws MessageError ("%1 could not be started.")
void start_program(const ProgramStart& s);

}  // namespace x4
