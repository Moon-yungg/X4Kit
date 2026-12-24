#pragma once
// Checks XML against the schema files the game ships (libraries/md.xsd with common.xsd, aiscripts.xsd ...): elements in
// their places, attributes, and the forms of values. Not all of XML Schema: what those files use (docs/MISSIONS.md,
// "The schema check"). It says whether a script is well formed for the game, not whether it does what one wants.
#include <cstddef>
#include <map>
#include <memory>
#include <optional>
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
    std::string key;                // the message as a catalog key, with %1 for `args`
    std::vector<std::string> args;
    std::ptrdiff_t offset = -1;  // of the element's name in the text the document was parsed from; -1: not known
    bool operator==(const SchemaProblem& o) const { return path == o.path && message == o.message; }
};

// what the schema says about one element, for forms and completion (docs/SCRIPTS.md)
struct SchemaChoice {
    std::string value, help;
};
struct SchemaAttribute {
    std::string name, type;  // type: the schema's own name for it ("faction", "booleanexpression"), may be empty
    std::string help;
    bool required = false;
    bool expression = false;  // takes any expression beside its choices
    bool several = false;     // a list: any number of its choices, with a space between them
    std::vector<SchemaChoice> choices;
};
struct SchemaChild {
    std::string name, help;
};
struct SchemaElement {
    std::string name, help;
    std::vector<SchemaAttribute> attributes;  // in the schema's order
    std::vector<SchemaChild> children;        // every element that can stand in it, in the schema's order
};

class Schema {
public:
    // `path` and every file it includes, by their place in the game's files; throws Error when one is missing
    static std::shared_ptr<const Schema> load(const GameFs& fs, std::string_view path);
    // one schema document alone (tests)
    explicit Schema(std::vector<std::shared_ptr<const pugi::xml_document>> files);

    // at most `limit` problems of the element and everything under it; `node` is a global element of the schema
    std::vector<SchemaProblem> validate(const pugi::xml_node& node, std::size_t limit = 1000) const;

    // the element reached by these names from a global one ("mdscript", "cues", "cue", "actions"); nullopt: it cannot
    // stand there
    std::optional<SchemaElement> describe(const std::vector<std::string>& path) const;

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
        std::vector<pugi::xml_node> order;  // as declared
    };
    struct Check;

    std::vector<std::shared_ptr<const pugi::xml_document>> files_;
    Names elements_, complex_, simple_, groups_, attribute_groups_;
};

}  // namespace x4
