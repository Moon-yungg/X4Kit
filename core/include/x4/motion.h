#pragma once
// EMotionFX motions: skeletal ones (*.xsm: a track per bone) and morph ones (*.xpm: face shapes and sounds of speech, the
// lip sync of every spoken line among them). Every byte is kept, so write_motion(read_motion(f)) == f for every file the
// game has. Then: a motion at a moment, on a skeleton, and to and from other programs. docs/formats/xsm.md
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

#include "x4/character.h"
#include "x4/gltf.h"
#include "x4/message.h"
#include "x4/xac.h"

namespace x4 {

// chunk types (EMotionFX's ids)
enum MotionChunk : std::int32_t {
    kXpmSubMotion = 100, kXpmInfo = 101, kXpmSubMotions = 102, kXsmSubMotion = 200, kXsmInfo = 201, kXsmSubMotions = 202,
};

struct VectorKey {
    std::array<float, 3> value{};
    float time = 0;  // seconds
};
struct TurnKey {
    std::array<float, 4> value{0, 0, 0, 1};  // x y z w; 16 bits each in the newer files, exact as float
    float time = 0;
};

// one bone: relative to its parent, in centimetres. A part without keys keeps its pose value all the time
struct BoneMotion {
    std::string name;
    std::array<float, 4> pose_rotation{0, 0, 0, 1}, bind_rotation{0, 0, 0, 1};
    std::array<float, 4> pose_scale_rotation{0, 0, 0, 1}, bind_scale_rotation{0, 0, 0, 1};
    std::array<float, 3> pose_position{}, pose_scale{1, 1, 1}, bind_position{}, bind_scale{1, 1, 1};
    float max_error = 3.4028234663852886e38f;  // what the exporter's key reduction allowed
    std::vector<VectorKey> positions, scales;
    std::vector<TurnKey> rotations, scale_rotations;
};

struct MorphKey {
    float time = 0;
    std::uint16_t value = 0;  // of 65535 over [min, max]
    std::uint16_t padding = 0;
};
// one face shape, or the sounds of speech `phonemes` stands for (then the name may be empty)
struct MorphMotion {
    std::string name;
    float pose = 0, min = 0, max = 1;
    std::uint32_t phonemes = 0;
    std::vector<MorphKey> keys;
    float weight(const MorphKey& k) const { return min + (max - min) * (static_cast<float>(k.value) / 65535.0f); }
};

struct MotionChunkInfo {
    std::int32_t type = 0, version = 0;
    std::uint32_t length = 0;       // as declared: wrong for skeletal submotions (docs/formats/xsm.md)
    std::size_t first = 0, count = 0;  // which of the motion's bones or morphs it holds
    std::vector<std::uint8_t> raw;  // an unknown chunk's body, or what followed the fields read
};

struct Motion {
    bool skeletal = true;  // .xsm, else .xpm
    std::uint8_t major = 1, minor = 0, big_endian = 0, multiply_order = 1;
    // info chunk
    float importance = 1, max_error = 1e8f;  // skeletal ones only
    std::uint32_t fps = 30;
    std::array<std::uint8_t, 4> exporter{3, 28, 0, 0};
    std::string source_app, original_file, export_date, motion_name;
    std::vector<BoneMotion> bones;
    std::vector<MorphMotion> morphs;
    std::vector<MotionChunkInfo> chunks;  // in file order

    float duration() const;  // the last key's time
};

// throws Error on anything that does not fit
Motion read_motion(std::span<const std::uint8_t> file);
std::vector<std::uint8_t> write_motion(const Motion& m);
// the chunk list the game's newer files have, for a motion made by hand
void set_motion_chunks(Motion& m);

// ---- as other programs and the editor's page want it ----

// Tracks in glTF's space (right-handed, y up, metres; characters face +z), a bone relative to its parent. The page's
// MotionClip (frontend/src/animation/clip.ts) is the same
struct MotionClip {
    struct Bone {
        std::string bone;
        std::vector<float> rotation_times, rotations;  // x y z w
        std::vector<float> position_times, positions;  // x y z
    };
    struct Morph {
        std::string morph;
        std::vector<float> times, weights;
    };
    std::string name;
    float fps = 30, duration = 0;
    std::vector<Bone> bones;
    std::vector<Morph> morphs;
    std::size_t skipped = 0;  // tracks of bones that are mirrored or scaled (finger tips, helpers): nothing visible hangs on them
};

// `head`: whose shapes the sounds of speech move, which a motion names by a number only (null: they are left out)
// `body`: who plays it. The game fits a motion's bone lengths to them, each bone moved by its rest there less the rest the
// motion was made on (X4.exe 9.00, 15b9040); null, or retargetanim="false" in the game: the motion's own lengths
MotionClip clip_of(const Motion& m, const XacActor* head = nullptr, const XacActor* body = nullptr);

// Back into the game's space. `skeleton`: the bones' resting places. `only`: write these bones alone (lower case); empty:
// every bone of the skeleton that carries weights or stands above one that does, resting ones too, as the game's own do
Motion skeletal_motion(const MotionClip& c, const XacActor& skeleton, const std::set<std::string>& only = {});
Motion morph_motion(const MotionClip& c);

// a motion's tracks and a clip's compared at `rate` moments a second: the largest differences
struct MotionDifference {
    double turn = 0;      // degrees
    double place = 0;     // centimetres
    double weight = 0;
    std::size_t missing = 0;  // moving tracks that are not in `b`
    std::string example;      // one of them
};
MotionDifference compare_clips(const MotionClip& a, const MotionClip& b, double rate = 60);

// several models of one person (torso, head, hair) as one scene: bones of the same name become one
GltfFile join_characters(std::vector<GltfFile> parts);
// the clip as an animation of the scene; what the scene has no bone or face shape for is left out. Returns how many
std::size_t add_clip(GltfFile& g, const MotionClip& c);

// ---- an animation from another program onto a game skeleton ----

struct ClipOptions {
    std::size_t clip = 0;                       // which of the file's
    std::map<std::string, std::string> bones;  // source bone -> game bone, over the matching
    std::vector<GameShape> shapes;             // the face shapes to make, if the file has what they need
};
struct ClipBone {
    std::string source, target;  // no target: it moves, and nothing in the game does so
    BoneMatch::How how = BoneMatch::How::Same;
};
struct ClipImport {
    MotionClip clip;
    bool fitted = false;          // another rig: moved over, else taken as it is
    float scale = 1;              // the game's legs against the file's
    std::vector<ClipBone> bones;  // every bone that moves in the file
    std::vector<std::string> unused_shapes;
    double slide = 0;             // cm a second a foot moves over the floor while it stands still in the file; 0: not fitted
    std::vector<Message> notes;
};
// Throws MessageError when nothing in the file moves a bone or shape the skeleton has. The file must be read with its clips
ClipImport import_clip(const GltfFile& file, const XacActor& skeleton, const ClipOptions& options);

// ---- changes to a clip ----

void trim_clip(MotionClip& c, float from, float to, float speed);  // seconds of the clip; speed 2: twice as fast
void loop_clip(MotionClip& c, float seconds);  // the last seconds lead over to the beginning
struct Travel {
    std::array<float, 2> total{};  // how far the whole body goes over the floor, metres (x, z)
    float speed = 0;               // metres a second
};
Travel clip_travel(const MotionClip& c, const XacActor& skeleton);
// straight-line travel exchanged for this one: `metres` over the whole clip in the direction it (or the character) goes
void set_travel(MotionClip& c, const XacActor& skeleton, float metres);
// the body starts where `like` does, over the floor
void align_start(MotionClip& c, const MotionClip& like);
// drops keys that lie on the line between their neighbours, within a fiftieth of a degree and a hundredth of a cm
void reduce_clip(MotionClip& c);

}  // namespace x4
