#pragma once
// Checks XML against the schema files the game ships (libraries/md.xsd with common.xsd, aiscripts.xsd ...): elements in
// their places, attributes, and the forms of values. Not all of XML Schema: what those files use (docs/MISSIONS.md,
// "The schema check"). It says whether a script is well formed for the game, not whether it does what one wants.
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "x4/xml.h"

namespace x4 {

class GameFs;

struct SchemaProblem {
    std::string path;     // the element, by anchored steps (node_path)
    std::string message;
    bool operator==(const SchemaProblem&) const = default;
};

class Schema {
public:
    // `path` and every file it includes, by their place in the game's files; throws Error when one is missing
    static std::shared_ptr<const Schema> load(const GameFs& fs, std::string_view path);
    // one schema document alone (tests)
    explicit Schema(std::vector<std::shared_ptr<const pugi::xml_document>> files);

    // at most `limit` problems of the element and everything under it; `node` is a global element of the schema
    std::vector<SchemaProblem> validate(const pugi::xml_node& node, std::size_t limit = 1000) const;

    // the attributes an element of this name may have where the schema declares it first (for the CLI and tests)
    bool knows_element(std::string_view name) const;

private:
    struct Declaration {
        pugi::xml_node node;  // xs:element
    };
    using Names = std::unordered_map<std::string_view, pugi::xml_node>;
    struct Attributes {
        std::unordered_map<std::string_view, pugi::xml_node> known;
        std::vector<std::string_view> required;
    };
    struct Check;

    std::vector<std::shared_ptr<const pugi::xml_document>> files_;
    Names elements_, complex_, simple_, groups_, attribute_groups_;
};

}  // namespace x4
