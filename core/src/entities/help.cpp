// What the game does with a field's value, the tooltip of its name. Kept apart from the fields: one text often stands for
// many ("weapon.hull module.hull"), and each is translated once per language. A field's own .help wins.
// Names: kind.field, a column of its rows kind.field/column; "*" for the kind: every kind that has the field. Of missions:
// mission.block.field, "mission.*" for every block, "mission.new" for what a new mission itself asks.
#include <algorithm>
#include <map>
#include <string>
#include <string_view>

#include "entities.h"

namespace x4 {
namespace {

struct Tip {
    const char* fields;
    const char* text;
};

const Tip kTips[] = {
#include "help_texts.inc"
};

}  // namespace

void add_help(std::string_view kind, std::string_view any, std::vector<Field>& fields, const std::string& before) {
    static const auto texts = [] {
        std::map<std::string, const char*, std::less<>> all;
        for (auto& tip : kTips)
            for (std::string_view rest = tip.fields; !rest.empty();) {
                const auto end = std::min(rest.find(' '), rest.size());
                all.try_emplace(std::string(rest.substr(0, end)), tip.text);
                rest.remove_prefix(std::min(end + 1, rest.size()));
            }
        return all;
    }();
    for (auto& f : fields) {
        const std::string name = before + f.key;
        if (f.help.empty()) {
            auto it = texts.find(std::string(kind) + "." + name);
            if (it == texts.end()) it = texts.find(std::string(any) + "." + name);
            if (it != texts.end()) f.help = it->second;
        }
        add_help(kind, any, f.columns, name + "/");
    }
}

}  // namespace x4
