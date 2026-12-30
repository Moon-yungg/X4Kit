#pragma once
// Reports: tables worked out over the whole game as it is at the start of a game, with the open mod. What is wrong with the
// mod, how its ships and guns compare, what wares cost to make, who holds what, which sector has what, and what another
// version of the game changed. docs/REPORTS.md
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "x4/edited.h"
#include "x4/gamefs.h"
#include "x4/map.h"
#include "x4/message.h"

namespace x4 {

struct ReportColumn {
    enum class Type { Text, Link, Number, Percent };
    std::string key, label, unit;  // label, unit: catalog keys
    Type type = Type::Text;
    bool compared = false;         // cells carry what is usual in their group
    std::string help;              // catalog key
};

struct ReportCell {
    std::string text;              // names as the player reads them
    std::optional<double> number;
    std::optional<double> usual;   // the median of the game's own in the same group
    std::string kind, id;          // Link: the entity
    std::vector<std::string> labels;  // catalog keys, in place of `text`
};

struct ReportRow {
    std::string id;
    std::vector<std::string> group;  // catalog keys: "Medium (M)", "Combat"
    bool mine = false;               // the open mod adds or changes it
    std::vector<ReportCell> cells;   // by column
};

struct Report {
    std::string id;
    std::vector<ReportColumn> columns;
    std::vector<ReportRow> rows;
    std::string galaxy;              // the one it is about; empty: it is not about one
    std::vector<GalaxyChoice> galaxies;
    std::vector<std::string> notes;  // catalog keys: what the numbers mean and leave out
};

// "balance:ship", "balance:weapon", "balance:shield", "balance:engine", "economy", "factions", "universe"
const std::vector<std::string>& report_ids();
// `galaxy`: of factions and universe; empty: the one most game starts use
Report make_report(const EntityStore& store, std::string_view id, int lang, std::string_view galaxy = {});

// --- what is wrong with the mod beyond patches that miss (project.check)

struct Finding {
    bool serious = false;        // else worth a look
    std::string kind, id, name;  // the entity
    Message message;
    std::string label;           // of the field it is about, a catalog key; may be empty
    std::size_t uses = 0;        // of something removed: how many still name it
};
// `scripts`: how many scripts lose something with an entity; without it only the libraries are looked through
using ScriptsNaming = std::function<std::size_t(const std::string& kind, const std::string& id)>;
std::vector<Finding> find_gaps(const EntityStore& store, int lang, const ScriptsNaming& scripts = {});

// two clusters in one place of the map, or one given twice: most often two mods that do not know each other
struct ClusterClash {
    struct Side {
        std::string connection, macro, name;
        std::string owner;  // extension id; empty: the game
        int nth = 0;        // which of the connections of that name, counted from 0
        bool removable = false;  // neither the game's nor a DLC's
    };
    Side a, b;
    bool same_macro = false;  // the same cluster twice, else two at one place
};
std::vector<ClusterClash> cluster_clashes(const EntityStore& store, int lang);

// --- what another version of the game changed

struct Snapshot {
    struct Entity {
        std::string name;
        std::map<std::string, std::string> values;  // field -> text; a list's rows one per line
    };
    std::string version;  // "900"
    std::map<std::string, std::map<std::string, Entity>> kinds;
};
Snapshot take_snapshot(const EntityStore& store);
// the game and its DLCs alone, without any mod; a few seconds
Snapshot snapshot_of_game(GameFsOptions options);
std::string write_snapshot(const Snapshot& s);
Snapshot read_snapshot(std::string_view text);  // throws Error

struct VersionChange {
    std::string kind, id, name;
    std::string action;         // "added", "removed", "changed"
    std::string field, label;   // of a changed one
    std::string before, after;
    bool mine = false;          // the open mod changes the same entity
    bool same_field = false;    // and that very field
};
std::vector<VersionChange> compare_versions(const Snapshot& before, const Snapshot& after, const std::vector<ProjectChange>& mod);


// Whether a ship can be built in the game, point by point: recipe, who sells it, a yard of the right size, price, licence, blueprint
struct BuildCheck {
    enum State { Yes, Look, No } state = Yes;  // Look: built, but not everywhere or not by the player
    std::string id;                            // "recipe", "sellers", "yard", "price", "licence", "blueprint", "engine"
    Message message;
};
std::vector<BuildCheck> ship_buildable(const EntityStore& store, std::string_view ship, int lang);

}  // namespace x4
