#pragma once
// Part animations of a component (<source geometry>.ani): where its parts go while a named animation runs (a turret
// unfolds, a barrel recoils). Values are added to the part's place in the component. docs/formats/ani.md
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "x4/mesh.h"

namespace x4 {

struct AniKey {
    std::array<float, 3> value{};                  // metres, or radians round x, y, z
    std::array<std::uint32_t, 3> interpolation{};  // per axis: 1 holds, 2 straight, 5 curved
    float time = 0;                                // seconds
    std::array<std::uint8_t, 100> rest{};          // the curves' handles, as they are
};

struct AniTrack {
    std::array<char, 64> part_raw{}, animation_raw{};  // the names' fields as they are (rests behind the 0 included)
    std::string part, animation;                       // "part_barrel", "gun_firing"
    // without keys the part stays where the component has it: position, rotation, scale and the two scale axes
    std::array<std::vector<AniKey>, 5> keys;
    float duration = 0;  // seconds
    std::array<std::uint32_t, 2> unknown{};  // 0 in every file
};

std::vector<AniTrack> read_ani(std::span<const std::uint8_t> bytes);  // throws Error
std::vector<std::uint8_t> write_ani(const std::vector<AniTrack>& tracks);
AniTrack ani_track(const std::string& part, const std::string& animation, float duration);  // one without keys

// what the first key of a track adds to the part's place; a rotation about more than one axis is not taken
// (research: the angles turn the other way round than the component's quaternions, docs/formats/ani.md)
Transform ani_pose(const AniTrack& track);

}  // namespace x4
