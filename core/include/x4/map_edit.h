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
// the cluster whose sky it has in the game (macro; itself, where the project did not change that; empty: none has it), or an own sky
std::string sky_of(const EntityStore& store, std::string_view cluster);
// whether the project gave a cluster of the game (or of another mod) another sky than it has there
bool sky_changed(const EntityStore& store, std::string_view cluster);
// The name of a sky_of: the cluster's, or the title of the own sky
std::string sky_name(const EntityStore& store, std::string_view like, int lang);
// Another sky for a cluster: its scenery, and its picture where that came with the old one; for a cluster of the project also the planets the
// encyclopedia lists and the music, which for one of the game stay (terraforming, stories and the workforce count on them). `like`: a cluster (the sky it has in the game) or an own sky; a cluster of the game with itself gets its own back. All sectors of a
// cluster share it. `start`: files edited already, for one write
EditedFiles set_sky(const EntityStore& store, std::string_view cluster, std::string_view like, EditedFiles start = {});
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
// Takes a cluster of the game, a DLC or another mod off the map by a patch of the project, with the gates to it (at both ends;
// a gate of the game stays where another mod's connection used it), the stations placed in it and what the project itself put
// there. `nth`: which of the connections of that name. What else names it stays: cluster_uses
struct TakenOut {
    EditedFiles files;
    std::vector<std::string> after;  // the mods whose cluster or gates went: the project has to load after them
};
TakenOut take_out_cluster(const EntityStore& store, std::string_view connection, int nth);

// What hangs on a cluster and breaks or goes with it: told before take_out_cluster
// a cluster's or sector's macro and those of the sectors and zones in it, lower case
std::vector<std::string> map_places(const EntityStore& store, std::string_view macro);

struct ClusterUses {
    struct Named {
        std::string id, name, kind;
    };
    std::string connection, macro, name;
    std::string owner;                  // the extension that brings it; empty: the game
    int gates = 0;                      // connections to other clusters
    std::vector<Named> neighbours;      // where these lead, a cluster once
    std::vector<Named> own;             // sectors, gates and stations of the project there: nothing puts these back
    std::vector<Named> cut_off;         // clusters whose only connection it is
    std::vector<Named> stations, jobs;  // at the start of a game
    std::vector<Named> begin;           // game starts that begin there
    std::vector<Named> starts;          // further ones that name it
    std::vector<std::string> keys;      // how scripts write it and its sectors and zones (ScriptStore::naming)
};
ClusterUses cluster_uses(const EntityStore& store, std::string_view connection_or_macro, int lang);
// a cluster's connection is put back (EntityStore::put_back): so are the gates to the clusters that are there, and the stations
void put_back_with_cluster(const EntityStore& store, const pugi::xml_node& connection, EditedFiles& files);
// takes a connection out of the galaxy with the gates it joins, unless they are the game's own or lead elsewhere, too
EditedFiles remove_gate(const EntityStore& store, std::string_view connection);

// a gate's connection is put back (EntityStore::put_back): so are the gates it joins, where take_out_cluster or remove_gate took them
void put_back_gate_ends(const EntityStore& store, const pugi::xml_node& connection, EditedFiles& files);

// for "My mod": whether a map file differs only by what the project's gates and regions put there, and which regions
struct MapAddition {
    std::string connection, cluster, region;
};
bool only_map_additions(const EntityStore& store, const std::string& path, std::vector<MapAddition>& regions, std::vector<std::string>& skies);

}  // namespace x4
