#pragma once
// The galaxy as a map: clusters on their hexagonal grid, sectors, gates and superhighways, resources, and who starts
// where. Read from the merged game; edits go through the entity kinds (core/src/entities/universe.cpp). docs/MAP.md
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "x4/index.h"
#include "x4/xml.h"

namespace x4 {

struct MapResource {
    // region: its definition (libraries/region_definitions.xml); empty: an area of the sector itself (mapdefaults.xml), as
    // the game has them since 9.00
    std::string ware, yield, region;
    std::string connection;            // where its cluster places it; empty: by its name alone
    std::string speed;                 // of a sector's area: how fast it is mined
    int amount = 1;                    // likewise: how many of them
    // of one such area (libraries/regionyields.xml); 0: the game does not say
    double holds = 0;    // units of the ware
    double factor = 0;   // of the mining speed, 1: average
    double respawn = 0;  // minutes until a new one takes the place of one mined empty; -1: never
};

struct MapStation {
    std::string id, owner, type;  // id: of the "startstation" entity
    bool placed = false;          // the game's files say where; else the game chooses when it starts
    double x = 0, z = 0;          // metres from the sector's middle
};

struct MapSector {
    std::string macro, name;          // name: as the caller's `readable` gives it
    double x = 0, z = 0;              // metres from the cluster's centre
    double sunlight = 0, economy = 0, security = 0;
    std::string owner;                // the faction with most of the stations placed there at the start; may be empty
    std::vector<MapStation> stations;  // placed there at the start (libraries/god.xml), any owner
    std::vector<MapResource> resources;
};

struct MapCluster {
    std::string connection, macro, name;  // connection: the id of the "clusterposition" entity
    double x = 0, z = 0;                  // metres; neighbours are kClusterWidth / kClusterHeight steps apart
    int system = 0;                       // clusters with the same number are one star system for the game; 0: on its own
    std::vector<MapSector> sectors;
};

struct MapLink {
    std::string name;      // the galaxy's connection (entity "gate"); of a superhighway the first one's
    std::string from, to;  // sector macros
    bool highway = false;  // a superhighway inside a cluster, else a pair of gates
    bool accelerator = false;  // the gates are accelerators, as between the clusters of a star system
    struct End { double x = 0, z = 0; };  // metres from the sector's middle
    End from_at, to_at;
};

struct MapFaction {
    std::string id, name;
    std::uint8_t r = 128, g = 128, b = 128;
};

struct GalaxyMap {
    std::vector<MapCluster> clusters;
    std::vector<MapLink> links;
    std::vector<MapFaction> factions;  // the owners of the sectors
    std::vector<std::string> notes;    // what could not be read or placed
};

// half a column and half a row of the grid: a cluster sits where both counts are even or both are odd
constexpr double kClusterWidth = 15'000'000, kClusterHeight = 8'660'000;
constexpr const char* kGalaxyMacro = "xu_ep2_universe_macro";

using OpenXml = std::function<std::shared_ptr<const pugi::xml_document>(const std::string& path)>;
GalaxyMap load_map(const AssetIndex& index, const OpenXml& open, const std::function<std::string(std::string_view)>& readable,
                   std::string_view galaxy = kGalaxyMacro);

// the galaxies the game starts use, the most used first: a mod may bring its own. Without the tiny ones of the tutorials
struct GalaxyChoice {
    std::string macro;
    int starts = 0;
};
std::vector<GalaxyChoice> galaxies_of(const AssetIndex& index, const OpenXml& open);
// `wanted` if it is one of `all`, else the one most game starts use
std::string chosen_galaxy(const std::vector<GalaxyChoice>& all, std::string_view wanted);

}  // namespace x4
