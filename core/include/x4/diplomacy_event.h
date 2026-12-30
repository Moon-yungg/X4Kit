#pragma once
// Diplomatic events and answers of one's own (docs/ENTITIES.md, "New events and answers"). The game's script runs every event by its data
// alone; which one comes up it draws from a list per relation, written out in md/diplomacy.xml
#include <map>
#include <string>
#include <string_view>

#include <pugixml.hpp>

#include "x4/edited.h"

namespace x4 {

class EntityStore;

// the relation an event comes up in: "ally", "friend", "neutral", "enemy", "hostile"; events no list has are left out
std::map<std::string, std::string> event_moods(const EntityStore& store);

struct NewEvent {
    std::string id, name, description;  // description may be empty: the name stands there
    std::string like;                   // the event whose relation, answers and costs it begins with
};
EditedFiles add_event(const EntityStore& store, const NewEvent& what, int lang);

struct NewAnswer {
    std::string event, name, description;
};
// the game's menu has three places for answers: the first free one is taken. `id`: how the answer's page is called
constexpr int kMostAnswers = 3;
EditedFiles add_answer(const EntityStore& store, const NewAnswer& what, int lang, std::string* id = nullptr);

// takes an event out of the lists; throws when nothing would be left to draw. True: something changed
bool leave_event_draw(pugi::xml_document& script, const pugi::xml_document& game, std::string_view id);
// and back where the game has it
bool rejoin_event_draw(pugi::xml_document& script, const pugi::xml_document& game, std::string_view id);

}  // namespace x4
