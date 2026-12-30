#pragma once
// Characters: a game actor (.xac) out to glTF with skeleton, weights and textures, and a modder's own glTF model back
// in: bones matched to a game skeleton, the model moved into that skeleton's bind pose, and everything the game needs
// written into a mod project. docs/CHARACTERS.md
#include <cstddef>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "x4/edited.h"
#include "x4/gltf.h"
#include "x4/message.h"
#include "x4/texture.h"
#include "x4/xac.h"
#include "x4/xml.h"

namespace x4 {

class GameFs;

// ---- the game's side ----

struct CharacterModel {
    std::string slot;               // head, torso, hands, props, props1 ...
    std::vector<std::string> refs;  // what the game picks one of: paths without .xac; "none" is nothing
};

struct CharacterMacro {
    std::string name, cls, component, race;
    std::string base;  // ref="...": what it does not say itself comes from there
    bool female = false;
    std::vector<CharacterModel> models;
};

// libraries/character_macros.xml: a macro by name, with what it takes over from its `ref`; nullopt when there is none
std::optional<CharacterMacro> read_character_macro(const pugi::xml_document& macros, std::string_view name);

// "assets/characters/x/bodies/y" -> its virtual path
std::string character_model_path(std::string_view ref);

// one material of libraries/material_library.xml, as far as characters use it; texture paths as written, or empty
struct GameMaterial {
    std::string name;  // "collection.material", as actors name it
    std::string diffuse, normal, smooth, metal, glow;
    float smoothness = 0.5f, metalness = 0;
    bool two_sided = false, alpha = false;
    // the clear shell over an eye (shader p1_eye_cornea.fx): the game draws only its reflections; white and solid it
    // would hide the eye
    bool cornea = false;
};

// "collection.material" -> its data
std::map<std::string, GameMaterial> read_material_library(const pugi::xml_document& library);

// ---- out ----

// the actor as a glTF scene in metres, facing +z: the whole skeleton (its nodes keep their names, which is how an import
// finds them again), one object per mesh, a material per game material under the game's name. `texture` answers a path
// as materials write it with the picture (null: left out)
GltfFile export_character(const XacActor& actor, const std::map<std::string, GameMaterial>& materials,
                          const std::function<std::optional<Image>(const std::string&)>& texture);

// ---- in ----

struct BoneMatch {
    std::string source, target;
    enum class How {
        Given,   // the caller said so
        Same,    // the same name in both
        Known,   // a known rig's name for it (Mixamo, Rigify, Unreal, VRM ...)
        Parent,  // not matched: moves with the nearest matched bone above it
        Root,    // not matched and nothing above it is: moves with the skeleton's root
    } how = How::Same;
    std::size_t vertices = 0;  // weighted to it
    float moved = 0;           // how far its joint is from the game's, in cm, before fitting (0 for Parent and Root)
};
const char* to_string(BoneMatch::How how);

// a face shape (morph target) of a game head: moved by the emotions, by speech (`phonemes`: the sounds it is for) or by
// <facemods>, all by its name
struct GameShape {
    std::string name;
    float min = 0, max = 1;
    std::uint32_t phonemes = 0;
};
std::vector<GameShape> game_shapes(const XacActor& head);

struct ShapeMatch {
    GameShape game;
    std::vector<std::pair<std::size_t, float>> from;  // the model's shapes it is made of, and how much of each
    bool same = false;                                // the model has it under the game's name
};
// which shapes of `game` can be made of a model's: by the game's names, else by those of ARKit, Oculus, VRM and VRoid.
// `unused`: the model's shapes that are in none
std::vector<ShapeMatch> match_shapes(const std::vector<std::string>& model, const std::vector<GameShape>& game, std::vector<std::size_t>& unused);

struct CharacterImportOptions {
    std::string id;                            // names the mesh, the material collection and the files
    std::map<std::string, std::string> bones;  // source bone -> game bone, over the matching
    std::string rigid_bone;                    // game bone that carries meshes without weights and without a bone parent
    bool report = false;                       // only to look at which bone is which: too few matches are no error
    bool fit = true;                           // move the model into the game skeleton's pose; false: only units and axes
    std::vector<GameShape> shapes;             // the face shapes to make, if the model has what they need (character_face)
    const XacActor* head = nullptr;            // the head of the game character it follows, to compare with
    bool drop_head = false;                    // leave out what moves with the head: the game's head takes its place
    // triangles of each level of detail, of all: what the game's own have in the middle (docs/formats/xac.md)
    std::vector<float> lods = {0.66f, 0.34f, 0.26f};
    // is this a material of the game ("collection.material")? such a one is used as it is
    std::function<bool(const std::string&)> game_material;
};

struct ImportedMaterial {
    std::string name;       // "collection.material"
    int source = -1;        // into GltfFile::materials; -1: the model named none
    bool from_game = false;
};

struct CharacterImport {
    XacActor actor;
    std::vector<ImportedMaterial> materials;  // parallel to actor.materials
    std::vector<BoneMatch> bones;             // every bone that has vertices
    bool fitted = false;                      // the model's pose differed from the game's and was moved
    float scale = 1;                          // overall size change of the fit
    std::size_t vertices = 0, triangles = 0;
    std::vector<std::size_t> lod_triangles;   // of each level of detail made
    std::vector<ShapeMatch> shapes;
    std::vector<std::string> model_shapes, unused_shapes;  // all, and those nothing in the game corresponds to
    bool head_close = false;                  // no shapes, but the game's own head has nearly the same form
    std::vector<Message> notes;               // what the modder should know
};

// at most this many bones in one submesh and weights on one vertex: the largest in the game's own actors
constexpr std::size_t kActorSubMeshBones = 50, kActorInfluences = 4;

// the MessageError of a model that no bone moves; naming a rigid_bone helps
extern const char* const kNoWeights;

// a model on `skeleton`'s bones (a game actor: its nodes, bind pose and materials' style are taken, its meshes are not).
// Throws Error when the model cannot be used (no triangles, no weights, no matching bone)
CharacterImport import_character(const GltfFile& model, const XacActor& skeleton, const CharacterImportOptions& options);

// which node of a model is which bone of a game skeleton, by the rules of import_character: `given`, the same name, a
// known rig's name. Bones without a counterpart are not in it. Throws MessageError for a `given` name that is nowhere
struct MatchedBone {
    std::size_t node = 0;  // into GltfFile::nodes
    BoneMatch::How how = BoneMatch::How::Same;
};
std::map<std::uint32_t, MatchedBone> match_skeleton(const GltfFile& model, const XacActor& skeleton, const std::map<std::string, std::string>& given);
// where a bone points: the first of `at` a skeleton has, and what tells its twist (names in lower case; may be null)
struct BoneAim {
    std::vector<std::string> at;
    std::string side_from, side_to;
};
std::optional<BoneAim> bone_aim(const std::string& bone);

// ---- what a character is made of ----

struct CharacterPart {
    std::string ref;    // as macros write it; "none": nothing there
    double weight = 0;  // how often against its neighbours; 0: none is written
};
struct CharacterSlot {
    std::string slot;  // head, torso, hands, legs, props, props1 ... (the numbers mean nothing: hair is in any of them)
    std::vector<CharacterPart> parts;  // the game picks one
};
using CharacterLook = std::vector<CharacterSlot>;

// a macro's own models or those it takes over; empty when there is none
CharacterLook character_look(const pugi::xml_document& macros, std::string_view name);
bool same_look(const CharacterLook& a, const CharacterLook& b);
// head, torso, hands, legs, tentacles; for props what the model's name says: hair, beard, glasses, headwear, gear
std::string part_kind(std::string_view slot, std::string_view ref);
// writes a look into a macro, touching only what differs. One that took its look over gets all of it, as the game's own do
void set_character_look(pugi::xml_node macro, const CharacterLook& look);

// a model another character of the same component (so with the same bones and animations) wears
struct PartOffer {
    std::string ref, slot, kind;
    enum class Proof {
        Together,  // the game wears it with this very head or body
        Alike,     // worn by the same race and gender, but not with these parts
        Other,     // worn by somebody else on the same skeleton
    } proof = Proof::Other;
    std::string like, race;  // a macro that has it, and its race
    std::size_t used = 0;    // how many have it
};
// what could be exchanged for or added to a look of character `name`, best proven first. `game`: whose macros count as
// evidence (without the project); `macros`: where `name` is found
std::vector<PartOffer> part_offers(const pugi::xml_document& game, const pugi::xml_document& macros, std::string_view name, const CharacterLook& look);

// ---- in a mod project ----

// Where a character appears. Together with its files this is all a project holds of it
struct CharacterPlacement {
    std::string id;     // files, materials and the macro character_<id>_macro
    std::string title;  // how the modder calls it; players see it when `random_name` is off
    std::string like;   // game macro it is made from: component (animations), race, gender
    bool random_name = true;  // everyone who wears it is named like the other people of the race
    bool body_only = false;   // the model is a torso: head and props of `like` and of the replaced macros stay
    std::vector<std::string> replace;  // game macros that get this look
    std::vector<std::string> groups;   // libraries/charactergroups.xml: the game may pick the new macro there
    CharacterLook look;                // not empty: no model of one's own, but `like` with these parts (it replaces nobody)
};

// an imported character as the project remembers it (.x4kit/characters/<id>.json; packing leaves dot folders out), so
// that the model can be read again with the same choices when its file has changed
struct ProjectCharacter {
    CharacterPlacement place;
    std::string source;  // the model's file
    std::uint64_t source_size = 0;
    std::int64_t source_time = 0;
    std::string skeleton;  // macro or actor; empty: that of `like`
    std::map<std::string, std::string> bones;
    std::string rigid_bone;
    bool fit = true, two_sided = false;
    std::uint32_t max_texture = 2048;
    bool game_head = false;  // the model's own head is left out: that of the game takes its place
    std::size_t triangles = 0;
    std::vector<std::size_t> lod_triangles;
};
std::string character_macro(std::string_view id);

// every imported character of a project; one whose notes are missing is told from the macro it left
std::vector<ProjectCharacter> project_characters(const std::filesystem::path& project);
std::optional<ProjectCharacter> project_character(const std::filesystem::path& project, std::string_view id);

// the merged document of a path, with the project or without it
using CharacterDocuments = std::function<std::shared_ptr<const pugi::xml_document>(const std::string& path, bool with_project)>;

// what is to be written: documents (x4::write_project_files), and files at paths in the project
struct CharacterFiles {
    EditedFiles documents;
    std::vector<std::pair<std::string, std::vector<std::uint8_t>>> files;
    std::vector<Message> notes;
};

// the macro, the replaced macros and the groups as `place` says; an earlier placement of the same id is taken back
// first; other characters of the project that wear its model keep it. `mod`: the project's id. `actor`: its bones, to look for
// those the animations ask for (null: not looked). `project`: its folder, to find a name given up in every language (else in
// `lang` and English)
CharacterFiles place_character(const CharacterDocuments& documents, const std::string& mod, const CharacterPlacement& place,
                               int lang, const XacActor* actor = nullptr, const std::filesystem::path& project = {});
// actor, textures and materials into `out`, whose documents come from place_character. `progress`: pictures done, of all
void add_character_files(CharacterFiles& out, const CharacterDocuments& documents, const std::string& mod,
                         const CharacterImport& import, const GltfFile& model, const ProjectCharacter& character,
                         const std::function<void(std::size_t, std::size_t)>& progress = {});
// the documents without the character; with `project` (its folder) also without the text of its name, and a MessageError
// when others of the project still wear its model or are based on it
EditedFiles remove_character(const CharacterDocuments& documents, const std::string& mod, const std::string& id,
                             const std::filesystem::path& project = {});

// a character of the game with other parts (null: its own again)
EditedFiles edit_character_look(const CharacterDocuments& documents, std::string_view id, const CharacterLook* look);

// Writes documents as patches against `base` (the game without the project), then the files, then the notes. An earlier
// import's textures that are not among `out.files` go. Returns the paths written
std::vector<std::string> write_character(const GameFs& base, const std::filesystem::path& project, const CharacterFiles& out,
                                         const ProjectCharacter& character);
void delete_character(const GameFs& base, const std::filesystem::path& project, const EditedFiles& documents, const std::string& id);

// ---- from a game folder ----

// the actor a word means: a game path, or a macro's model in `slot` (empty: its torso, else its head). `where`: its path;
// `choices`: how many the game picks from
// the model whose skeleton moves the whole character: the one in the slot `head`, all others copy its bones (X4.exe 9.00, 12a07d0)
XacActor load_skeleton(const GameFs& fs, const pugi::xml_document& macros, const std::string& macro);
XacActor load_actor(const GameFs& fs, const pugi::xml_document& macros, const std::string& spec, const std::string& slot,
                    std::string& where, std::size_t* choices = nullptr);
// The faces of a game character: what its animations may move is told by the heads of every macro of its component (the
// emotions name shapes of several of them); each sound of speech once. `head`: its own first head, if that has shapes,
// else the first that has
struct CharacterFace {
    std::vector<GameShape> shapes;
    std::optional<XacActor> head;
};
CharacterFace character_face(const GameFs& fs, const pugi::xml_document& macros, std::string_view macro);
// both material libraries of the game
std::map<std::string, GameMaterial> load_materials(const GameFs& fs);
// the names of Egosoft's own materials (game and DLCs): what a character may use without another mod
std::set<std::string> egosoft_materials(const GameFs& fs);
// reads a texture as materials name it, null when there is none
std::function<std::optional<Image>(const std::string&)> texture_reader(const GameFs& fs);

// the imported character as it will look: the fitted actor with the model's own materials and pictures, to be shown
// before anything is written. Pictures over `max_side` are made smaller
GltfFile preview_character(const CharacterImport& import, const GltfFile& model, const std::map<std::string, GameMaterial>& materials,
                           const std::function<std::optional<Image>(const std::string&)>& texture, std::uint32_t max_side = 1024);

}  // namespace x4
