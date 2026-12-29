#pragma once
// What a station of these modules comes to: which run into each other, what building it takes, what it makes and uses.
// docs/MODELS.md, "Station plans"
#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <pugixml.hpp>

#include "x4/model.h"

namespace x4 {

// The room a module takes, as cubes: its collision mesh and what that encloses
struct Solid {
    std::array<float, 3> from{};
    std::array<int, 3> size{0, 0, 0};
    float cell = 0;                    // metres
    std::vector<std::uint8_t> filled;  // size x*y*z, x first; 2: with filled ones all around
    std::vector<std::array<float, 3>> cubes;  // the middles of the filled ones
    int at(const std::array<float, 3>& p) const;  // as `filled`; 0 beside it
};
Solid make_solid(std::span<const Mesh> meshes, std::span<const Transform> places);
Solid load_solid(const GameFs& fs, const AssetIndex& index, std::string_view macro);  // empty: nothing to run into

struct Clash {
    std::size_t a = 0, b = 0;  // a < b
    double volume = 0;         // cubic metres
    double share = 0;          // of the smaller of the two
    double deep = 0;           // of it, behind the outermost cubes of the other
};
// Every pair whose rooms share more than modules of the game's own stations do. A module without a solid (null) is left out
std::vector<Clash> find_clashes(std::span<const Solid* const> solids, std::span<const Transform> places, double least_share = -1);

struct WareAmount {
    std::string ware;
    double amount = 0;
};
struct ModuleProduct {
    std::string ware;
    double per_hour = 0;  // without workers
    double workers = 0;   // so much of it on top with all of them: 0.37
    bool sunlight = false;  // times the sector's sunlight
    std::vector<WareAmount> needs;  // an hour
};
struct ModuleFacts {
    std::string cls, ware;
    std::vector<WareAmount> cost;
    double build_seconds = 0;
    std::vector<ModuleProduct> products;
    double workers = 0, housing = 0;
    std::string race;  // of who lives there
    double cargo = 0;
    std::vector<std::string> cargo_kinds;
};
// `wares`: the root of libraries/wares.xml, merged
class WareBook {
public:
    explicit WareBook(const pugi::xml_node& wares);
    ModuleFacts module(const GameFs& fs, const AssetIndex& index, std::string_view macro) const;
    std::vector<WareAmount> cost(std::string_view macro) const;  // of one piece of equipment
    double price(std::string_view ware) const;                   // the average; 0: none
    std::vector<WareAmount> eaten(std::string_view race) const;  // by one worker an hour
private:
    pugi::xml_node find(std::string_view id) const;
    std::vector<std::pair<std::string, pugi::xml_node>> by_id_, by_macro_;  // sorted
};

struct StationSums {
    std::vector<WareAmount> cost;
    double cost_credits = 0, build_seconds = 0;
    struct Flow {
        std::string ware;
        double made = 0, used = 0, eaten = 0;  // an hour, `eaten` by the workers
        bool sunlight = false;
    };
    std::vector<Flow> flows;
    double workers = 0, housing = 0;
    std::vector<std::pair<std::string, double>> homes;    // race, places
    std::vector<std::pair<std::string, double>> storage;  // "container", cubic metres; a store for several counts for each
};
StationSums station_sums(const WareBook& book, std::span<const ModuleFacts* const> modules, std::span<const std::pair<std::string, double>> equipment);

}  // namespace x4
