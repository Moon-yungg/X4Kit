#pragma once
// The tasks (orders) ships can have, as the AI scripts declare them: aiscripts/*.xml, <aiscript><order id="Patrol">
// <params><param name="range" type="internal" text="{1041,10094}" comment="..."/>. docs/ENTITIES.md "Jobs"
#include <optional>
#include <string>
#include <vector>

namespace x4 {

class GameFs;

struct OrderParam {
    std::string name, type;       // type: "bool", "number", "length", "time", "internal" ... (aiscripts.xsd)
    std::string text, comment;    // what the player reads (a text reference, or plain English); the authors' note
    std::string fallback;         // default=, a script expression
    std::optional<double> min, max;  // only where the script gives a number
};

struct OrderInfo {
    std::string id, name, description;  // name, description: text references
    std::string path;                   // the script
    std::vector<OrderParam> params;
};

// every order of the merged AI scripts by id; a script that cannot be read is left out
std::vector<OrderInfo> read_orders(const GameFs& fs);

}  // namespace x4
