// What a change does to a game that was begun before it: read from what a savegame holds and what it leaves to the game's files
#pragma once
#include <string>
#include <string_view>

namespace x4 {

enum class InSave {
    Now,      // the savegame holds only the name of the thing: its values come from the files at every start
    Later,    // what is there stays as it was made, what is made from now on has the change
    Unsure,   // neither the data nor the code settles it
    NewGame,  // the savegame holds the value itself, or it is read only while a new game is set up
};

struct SaveReach {
    InSave reach = InSave::Unsure;
    std::string_view why;  // a catalog key
};

// `kind`: of an entity or of a ProjectChange, `field`: its key (a column's: the part before '/'), empty: the whole thing;
// `action`: ProjectChange::action
SaveReach in_save(std::string_view kind, std::string_view field = {}, std::string_view action = "changed");
std::string_view in_save_name(InSave reach);  // "now", "later", "unsure", "newgame"

}  // namespace x4
