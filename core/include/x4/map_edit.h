#pragma once
// Changes to the galaxy that are more than a value: clusters, sectors and gates of the project's own, and which resource
// regions a sector holds. Each gives edited documents for write_project_files. How Egosoft's DLCs do it, and what the
// generated parts copy from them: docs/MAP.md "Adding to the map"
#include <string>
#include <string_view>

#include "x4/entity.h"

namespace x4 {

struct NewCluster {
    std::string name;          // the name players read, also of its first sector
    double x = 0, z = 0;       // metres, on the grid (map.h kClusterWidth, kClusterHeight)
    std::string like;          // the cluster whose sky, suns, planets and music it gets
    double sunlight = 1, economy = 0.25, security = 0.5;
};

struct NewSector {
    std::string cluster;       // macro
    std::string name;
    double sunlight = 1, economy = 0.25, security = 0.5;
};

struct MapEdit {
    EditedFiles files;
    std::string id;            // what was made: a cluster's or sector's macro, a gate's or region's connection
};

MapEdit add_cluster(const EntityStore& store, const NewCluster& what, int lang);
MapEdit add_sector(const EntityStore& store, const NewSector& what, int lang);
// a pair of gates between sectors of two clusters (macros); inside one the game has superhighways instead
MapEdit add_gate(const EntityStore& store, std::string_view from, std::string_view to);
// a resource region (libraries/region_definitions.xml) at a sector's centre
MapEdit add_region(const EntityStore& store, std::string_view sector, std::string_view region);
// gives one place of a region a definition of its own, so that changing it leaves the other places alone
MapEdit own_region(const EntityStore& store, std::string_view cluster, std::string_view connection, int lang);
EditedFiles remove_region(const EntityStore& store, std::string_view cluster, std::string_view connection);

// Takes out a cluster or sector the project added, with everything that hangs on it: its gates (and their other ends),
// index entries, defaults and the project's stations there. Throws when a station of the game was moved there.
EditedFiles remove_place(const EntityStore& store, std::string_view macro);
// Takes a cluster another mod brings off the map, with the gates to it and the stations placed in it, by a patch of the
// project; that mod stays as it is. `nth`: which of the connections of that name. The project has to load after it
// (load_after). Throws for a cluster of the game or a DLC.
EditedFiles take_out_cluster(const EntityStore& store, std::string_view connection, int nth);
// takes a connection out of the galaxy; the gates themselves stay unless the project made them
EditedFiles remove_gate(const EntityStore& store, std::string_view connection);

// for "My mod": whether a map file differs only by what the project's gates and regions put there, and which regions
struct MapAddition {
    std::string connection, cluster, region;
};
bool only_map_additions(const EntityStore& store, const std::string& path, std::vector<MapAddition>& regions);

}  // namespace x4
