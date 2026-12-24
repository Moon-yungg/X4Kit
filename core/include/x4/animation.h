#pragma once
// The game's animations by what they are for, and one's own in a mod project: what they replace or how scripts start
// them, their files and patches, and taking them out again. docs/ANIMATIONS.md
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "x4/character.h"
#include "x4/motion.h"

namespace x4 {

class GameFs;

// ---- the game's ----

// one name a kind of character (a component of libraries/character_components.xml) has for an animation
struct AnimationUse {
    std::string component, name;
    bool emotion = false;  // <emotion>: laid over what the body does, by scripts and spoken lines
    bool mix = false;      // moves only the bones it has
    bool fitted = true;    // the game fits its bone lengths to the character (retargetanim, on unless said otherwise)
    // <sequence>s that play it: type ("idle"), behavior ("stand"). This is what the game and scripts ask for
    std::vector<std::pair<std::string, std::string>> sequences;
};
struct GameAnimation {
    std::string path;   // virtual path of the file, lower case, with its ending
    bool face = false;  // .xpm: face shapes
    // walk, stand, sit, change (from one posture to another), talk, gesture, work, face, other
    std::string group;
    std::vector<AnimationUse> uses;
    bool mix() const;  // laid over other animations wherever it is used
    bool fitted(std::string_view component) const;  // (a file no component names: yes)
};
// every animation some component names, by path; `exists` tells whether a virtual file is there. A missing file is left out
std::vector<GameAnimation> game_animations(const pugi::xml_document& components, const std::function<bool(const std::string&)>& exists);

// ---- one's own ----

struct ProjectAnimation {
    std::string id, title;
    std::string like;     // the game macro it is made for: skeleton, face, kind of character
    std::string source;   // the .glb; empty: made in the page (`recorded`)
    std::uint64_t source_size = 0;
    std::int64_t source_time = 0;
    std::size_t clip = 0;  // which animation of the file
    std::map<std::string, std::string> bones;
    bool face = false;       // take the face shapes, not the bones
    float from = 0, to = 0;  // seconds of the source; to 0: its end
    float speed = 1;
    float loop = 0;          // the last seconds lead over to the beginning
    enum class Way { Keep, Stay, Game } way = Way::Keep;  // over the floor: as in the source, on the spot, as far as the game's
    std::vector<std::string> replace;  // virtual paths of the game's files
    std::string name;      // a name of its own for scripts; empty: none
    bool gesture = false;  // that name is an emotion (upper body over what the body does), not a sequence
    std::optional<MotionClip> recorded;
};
const char* to_string(ProjectAnimation::Way w);
ProjectAnimation::Way animation_way(std::string_view s);

struct AnimationMade {
    ClipImport import;
    MotionClip clip;     // as it goes into the mod
    float whole = 0;     // seconds of the source before trimming
    Travel travel, game_travel;
    std::vector<Message> notes;  // the import's, and what the replaced animation asks for
};
// `file`: read with its clips, null for a recorded one. `game`: the animation it takes the place of, if any;
// `game_mix`: that one is laid over others
AnimationMade make_animation(const ProjectAnimation& a, const GltfFile* file, const XacActor& skeleton, const CharacterFace& face, const Motion* game, bool game_mix);
// the .xsm or .xpm. Bones that only the game's animation moves (something held in a hand) go on as they do there
std::vector<std::uint8_t> animation_file(const ProjectAnimation& a, const AnimationMade& made, const XacActor& skeleton, const Motion* game, bool game_mix);

std::string animation_file_path(const std::string& id, bool face);  // in the project
// how the components name it: "extensions/<mod>/assets/..."
std::string animation_ref(const std::string& mod, const std::string& id);

// the component document with it in place; whatever an earlier version of the id did there is taken back first. Throws
// MessageError when another animation of the mod already replaces the same one, or the name is taken
EditedFiles place_animation(const CharacterDocuments& documents, const std::string& mod, const ProjectAnimation& a, const std::vector<ProjectAnimation>& others);
EditedFiles remove_animation(const CharacterDocuments& documents, const std::string& mod, const std::string& id);

// as the notes (.x4kit/animations/<id>.json) and the editor's page have it; a damaged one throws Error
std::string animation_to_json(const ProjectAnimation& a);
ProjectAnimation animation_from_json(std::string_view text);

std::vector<ProjectAnimation> project_animations(const std::filesystem::path& project);
std::vector<std::string> write_animation(const GameFs& base, const std::filesystem::path& project, const EditedFiles& documents, const ProjectAnimation& a, const std::vector<std::uint8_t>& file);
void delete_animation(const GameFs& base, const std::filesystem::path& project, const EditedFiles& documents, const std::string& id);

// "My mod": one entry an animation ("animation") with what it replaces (paths) and its name for scripts, instead of its
// file and the patch of the components
std::vector<ProjectChange> with_animation_changes(const EntityStore& store, const std::filesystem::path& project, const std::string& mod,
                                                  std::vector<ProjectChange> changes);

// what a script writes to start it on an actor (Mission Director and AI scripts alike); empty without a name
std::string animation_script(const ProjectAnimation& a);

}  // namespace x4
