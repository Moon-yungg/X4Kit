#pragma once
// Changes to the galaxy that are more than a value: clusters, sectors and gates of the project's own, and which resource
// regions a sector holds. Each gives edited documents for write_project_files. How Egosoft's DLCs do it, and what the
// generated parts copy from them: docs/MAP.md "Adding to the map"
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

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
    bool highway = false;      // a superhighway to the nearest sector of the cluster
};

struct MapEdit {
    EditedFiles files;
    std::string id;            // what was made: a cluster's or sector's macro, a gate's or region's connection
    std::string sector;        // of a cluster or sector: the (first) sector's macro
};

MapEdit add_cluster(const EntityStore& store, const NewCluster& what, int lang);

// A new cluster made from one of the map, or from a single sector of it: the sectors with their zones and highways under names of their own.
// Gates never come along, as the other end of each leads to the original. docs/MAP.md "Using a place as a template"
struct CopyPlace {
    std::string name;          // of the cluster; several sectors get "<name> I", "<name> II" ...
    double x = 0, z = 0;
    std::string like;          // the sky, as NewCluster::like; empty: the original's
    bool conditions = true;    // sunlight, economy, security, tags, the licence to build
    bool resources = true;     // resource areas and regions
    bool stations = false;     // those that stand there at the start, but for one-offs
    bool jobs = false;         // NPC ships sent to exactly this place
};
struct PlaceTemplate {
    struct Named {
        std::string id, name;
    };
    std::string cluster, name, sky, sky_name;
    int sectors = 0, regions = 0, areas = 0;
    std::vector<Named> stations, once, jobs;  // once: stations that stay, being one of a kind, a game start's or a story's
};
PlaceTemplate place_template(const EntityStore& store, std::string_view macro, int lang);
MapEdit copy_place(const EntityStore& store, std::string_view macro, const CopyPlace& what, int lang);
// Throws when another cluster lies on the grid's cell at x, z. `connections`: of the galaxy's macro, as edited so far; `but`: the name of
// the connection that is to lie there. After several moves in one edit: ask once all are done, as two may change places
void check_free_cell(const pugi::xml_node& connections, double x, double z, std::string_view but = {});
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
// A cluster (macro) becomes part of the star system `with` is in, or starts one with it; empty: it leaves its system. As in all of the game's
// systems the clusters share one name, and gates between them are accelerators (docs/MAP.md)
EditedFiles set_system(const EntityStore& store, std::string_view cluster, std::string_view with);
// whether the project put a cluster into another system than it is in without it, and back; `start`: files edited already, for one write
bool system_changed(const EntityStore& store, std::string_view cluster);
EditedFiles reset_system(const EntityStore& store, std::string_view cluster, EditedFiles start = {});
// the other clusters of its system by the names of their first sectors; without the project: as it was
std::string system_text(const EntityStore& store, std::string_view cluster, int lang, bool with_project = true);
// after gates came back: those of clusters whose system the project changed are what that asks for
void fit_gates(const EntityStore& store, EditedFiles& files);
MapEdit add_sector(const EntityStore& store, const NewSector& what, int lang);
// a pair of gates between sectors of two clusters (macros); inside one the game has superhighways instead
MapEdit add_gate(const EntityStore& store, std::string_view from, std::string_view to);
// a resource region (libraries/region_definitions.xml) at a sector's centre
MapEdit add_region(const EntityStore& store, std::string_view sector, std::string_view region);
// Since 9.00: a sector's resource areas are only filled where a region of the sector holds the same ware (an asteroid or gas field); without
// one the game says "Could not place resource area" and ships find nothing to mine. docs/MAP.md "Resources need a field"
// The project's sectors with wares that have none: sector macro -> wares, lower case both. `check`: how many were looked at, and which could
// not be (sector -> why): no answer about those is no good news
struct FieldCheck {
    std::size_t sectors = 0;
    std::map<std::string, std::string> skipped;
};
std::map<std::string, std::vector<std::string>> resources_without_field(const EntityStore& store, FieldCheck* check = nullptr);
// whether settle_fields knows a field for it (Kha'ak scrap has none that fits everywhere)
bool has_ready_field(std::string_view ware);
// Places what is missing for a sector, more fields for wider areas; takes out what it placed for wares that are gone, and spreads what lies on
// each other once the bounds leave room. `start`: files edited already, for one write
EditedFiles settle_fields(const EntityStore& store, std::string_view sector, EditedFiles start = {});
// A sector from above, for placing its fields by hand: metres from its middle. docs/MAP.md "Placing fields by hand"
// A belt's course is a curve through its points: from one to the next a Bezier curve, whose handles lie `before` and `after` metres from the
// point along its direction (region_definitions.xml, splineposition: x y z, tx ty tz, inlength, outlength). In the sector's axes, from the
// field's place
struct WayPoint {
    double x = 0, y = 0, z = 0;
    double tx = 0, ty = 0, tz = 1;
    double before = 0, after = 0;
};
// The directions and handles as the game's own belts have them: along the line from the point before to the one after, a sixth of it long
void smooth_way(std::vector<WayPoint>& way);
// what a gate can look like
struct GateModel {
    std::string macro, label;
    bool accelerator = false;
};
const std::vector<GateModel>& gate_models();  // the game's
// what stands on highways: the signs along the road (advertising: a ring round it or a mast beside it), its entry and its exit
struct HighwayModel {
    std::string macro, label;
    std::string part;                   // sign | entry | exit
};
const std::vector<HighwayModel>& highway_models();  // the game's
std::vector<HighwayModel> own_highway_models(const EntityStore& store, int lang);
// those imported from 3D models (x4/ship.h, OwnKind::Gate) by the project or an active mod; `label`: the name they were given
std::vector<GateModel> own_gate_models(const EntityStore& store, int lang);
struct SectorPlan {
    struct Field {
        std::string id, region;         // the cluster's connection; region_definitions.xml
        std::vector<std::string> wares;
        double x = 0, y = 0, z = 0;
        double radius = 0;              // of a tube: how thick it is
        std::vector<WayPoint> way;      // a belt's; empty: no belt
        bool own = false;               // the project placed it
        bool round = false;             // it has a radius that can be changed
        bool moved = false;             // by the project, from where the game or another mod has it
        double was_x = 0, was_y = 0, was_z = 0;
        bool bent = false;              // the project gave a field of the game another course or thickness than:
        std::vector<WayPoint> was_way;  // (empty: it was none)
        double was_radius = 0;
    };
    struct Spot {
        std::string kind, id, name, owner;  // gate | highway: where it leads; station: its type, owner a faction. A gate's id: "<zone>/<gate>", as its path ends
        double x = 0, y = 0, z = 0;
        std::string link;               // a gate: the galaxy's connection that joins it; empty: none does
        std::string to = {};            // a gate: the sector it leads to (macro)
        bool accelerator = false;       // a gate that is one: they join the clusters of a star system
        std::string model = {};         // a gate: its object (macro)
        bool chosen = false;            // it was chosen by hand, or is one of the game's rare ones: a change of the systems leaves it
        bool away = false;              // a superhighway: ships leave here, else they arrive
        bool own = false;               // the project brought it
        bool moved = false;             // by the project, from:
        double was_x = 0, was_y = 0, was_z = 0;
        double yaw = 0;                 // a gate: where its front looks from above, degrees: 0 north, 90 east. The game's look into their sector
        std::optional<double> was_yaw = {};  // the project turned it
    };
    struct Design {                     // a station of the game to make another like it
        std::string station, owner, type;  // god.xml; type: the first of the tags its design is chosen by
    };
    struct Ready {
        std::string region;
        std::vector<std::string> wares;
        double radius = 0;
    };
    std::string cluster, cluster_name;  // its macro
    std::vector<std::pair<std::string, std::string>> planets;  // of the cluster: part, name
    std::vector<Field> fields;
    std::vector<Spot> spots;            // stations without a fixed place are not among them
    std::vector<std::string> everywhere;  // wares the sector holds without a field (its globalregion)
    std::vector<Field> gone;            // those the project took out, where they were
    std::vector<Ready> ready;           // the game's fields that fit everywhere
    std::vector<Design> designs;        // one for each faction and type
    std::vector<std::string> beside, in_system;  // sectors (macros) of the same cluster, this one too, and of the others in its star system
    std::vector<std::pair<double, double>> beside_at;  // where those of the cluster lie from this one: x, z
    std::vector<GateModel> models;      // those this game has, then own ones
    int loose = 0;                      // stations the game finds a place for
    double x = 0, z = 0, wide = 0, deep = 0;  // where the sector lets its resource areas lie; 0: anywhere
    double reach = 0;                   // so far out a field still belongs to this sector
    bool automatic = false;             // X4Kit placed some, and still minds them
};
SectorPlan sector_plan(const EntityStore& store, std::string_view sector, int lang);
struct FieldPlace {
    std::string id, region;             // id: empty for a new one, which begins like this region
    double x = 0, y = 0, z = 0;
    std::vector<std::string> wares;     // what is to be in it, and nothing else; empty: as it is
    double radius = 0;                  // 0: as it is
    std::optional<std::vector<WayPoint>> way = {};  // makes it a belt with this course; empty: a round field again
};
// All fields in the sector, the game's too, as they are to be: what is not in the list goes, one of SectorPlan::gone comes back. From then on
// settle_fields leaves the project's where they are. What a field holds is its region's: one that only this field uses is changed, of any other
// the field gets a version of its own ("<project>_fieldkind<n>")
// (`start`: files edited already, for one write; fields only these have are left alone)
EditedFiles arrange_fields(const EntityStore& store, std::string_view sector, const std::vector<FieldPlace>& fields, EditedFiles start = {});
// All gates, ends of superhighways and stations with a fixed place, the game's too, as they are to be: what is not in the list goes (a gate
// with its other end, a superhighway with both directions, a station from god.xml). They count when a new game begins
struct SpotPlace {
    std::string kind, id;               // gate | highway | station; id: empty for a new one
    std::string what;                   // of a new one: the sector it leads to, SectorPlan::Design::station
    double x = 0, y = 0, z = 0;         // (of a new superhighway: between both directions)
    std::string lead = {};              // one that is there: the sector it leads to from now on; empty: as it is
    std::optional<std::string> model = {};  // a gate: one of gate_models; empty: gate or accelerator as the star systems ask for; none: as it is
    std::optional<double> yaw = {};     // a gate: SectorPlan::Spot::yaw; none: as it is, a new one looks to the sector's middle
};
EditedFiles arrange_spots(const EntityStore& store, std::string_view sector, const std::vector<SpotPlace>& spots, EditedFiles start = {});

// A cluster from above: its sectors and the superhighways between them, metres from its middle
struct ClusterPlan {
    struct Sector {
        std::string macro, name;
        double x = 0, y = 0, z = 0;
    };
    struct Way {                        // both directions
        std::string id, from, to;       // the first one's connection; sectors (macros)
        std::vector<WayPoint> course;   // the middle between both, the ends included
        bool straight = false;
        bool own = false;               // the project made it
        bool changed = false;           // one of the game that the project has otherwise than:
        std::vector<WayPoint> was = {};
        bool was_straight = false;
    };
    std::string cluster;                // its macro
    std::vector<Sector> sectors;
    std::vector<Way> ways;
};
ClusterPlan cluster_plan(const EntityStore& store, std::string_view cluster, int lang);
// a superhighway between two sectors of a cluster, both directions
MapEdit add_way(const EntityStore& store, std::string_view from, std::string_view to);
struct WayChange {
    std::string id;                     // ClusterPlan::Way; empty: a new one
    std::string from, to;               // of a new one
    bool gone = false;
    std::optional<std::vector<WayPoint>> way = {};  // its course, where the ends stay in their places; empty: straight
};
EditedFiles arrange_ways(const EntityStore& store, std::string_view cluster, const std::vector<WayChange>& changes, EditedFiles start = {});
// clusters of the game whose superhighways the project changed; those that differ by their sectors' names, as they are or were; and back
std::vector<std::string> clusters_with_other_ways(const EntityStore& store);
std::string ways_text(const EntityStore& store, std::string_view cluster, int lang, bool with_project = true);
EditedFiles reset_ways(const EntityStore& store, std::string_view cluster, EditedFiles start = {});
// a gate of the game as it is without the project: where it leads ("to"), its "model", or both (empty)
EditedFiles reset_gate(const EntityStore& store, std::string_view connection, std::string_view field, EditedFiles start = {});
// How a highway looks: the signs along its road, its entry and its exit. The game reads them from the configuration a highway's macro names
// (libraries/highwayconfigurations.xml); one with another look gets a configuration of the project's own (docs/MAP.md, "How a highway looks")
struct HighwayLook {
    struct Parts {
        std::string sign, entry, exit;  // macros; a superhighway has no signs
        bool operator==(const Parts&) const = default;
    };
    std::string id;                     // its macro; of a superhighway the first direction's: both look alike
    bool super = false;
    std::string sector, name;           // where it lies; of a superhighway: where it begins
    std::string to, to_name;            // of a superhighway: where it ends
    int number = 1, of = 1;             // which one of its sector, by the file; a sector has up to four
    Parts now, was;                     // was: without a choice of the project
    bool own = false;                   // the project brought it
    std::vector<WayPoint> way;          // its road from the sector's middle; none for a superhighway
};
// of one sector or cluster (macro), with the superhighways that touch it; empty: of the whole map
std::vector<HighwayLook> highway_looks(const EntityStore& store, std::string_view place, int lang);
struct HighwayChoice {
    std::string id;
    std::optional<std::string> sign = {}, entry = {}, exit = {};  // one of highway_models or own_highway_models; empty: as without a choice
};
// (one that is not there any more, as `start` took it out, is passed over)
EditedFiles choose_highway_looks(const EntityStore& store, const std::vector<HighwayChoice>& choices, EditedFiles start = {});
// "Grand Exchange I", "Grand Exchange I (2)", "Grand Exchange I - Grand Exchange III"
std::string highway_name(const HighwayLook& look);
// the highways that have `model`, by name
std::vector<std::string> highways_that_look_like(const EntityStore& store, std::string_view model, int lang);
// takes out what no highway of the map asks for any more
void drop_highway_looks(const EntityStore& store, EditedFiles& files);

// every gate of the map with what it looks like, for a model's own page
struct GateEnd {
    std::string id;                     // "<zone's macro>/<gate>"
    std::string sector, name, to, to_name;  // macros and names: where it stands, where it leads
    std::string model;
    bool chosen = false;                // else it follows the star systems
    bool accelerator = false;           // what it leads to asks for one
};
std::vector<GateEnd> gate_ends(const EntityStore& store, int lang);
// `models`: by id; empty: as its target asks for
EditedFiles choose_gate_models(const EntityStore& store, const std::map<std::string, std::string>& models, EditedFiles start = {});
struct GateChange {
    std::string connection, zone, gate, before, after;  // models
};
std::vector<GateChange> gates_with_other_model(const EntityStore& store);
// the gates of the map that look like `model`, as the lists name them ("Grand Exchange I - Nopileos' Fortune VI")
std::vector<std::string> gates_that_look_like(const EntityStore& store, std::string_view model, int lang);
// takes out the project's fields and lets settle_fields place them again
EditedFiles arrange_fields_anew(const EntityStore& store, std::string_view sector);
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
