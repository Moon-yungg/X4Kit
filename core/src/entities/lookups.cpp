// What fields point at without a page of its own: pictures, colours, films, voices, paint themes. Picked by name, picture
// or sound instead of being typed.
#include <format>
#include <map>

#include "entities.h"
#include "x4/film.h"

namespace x4 {

static EntityKind lookup(const char* id, const char* label, const char* plural, const char* glyph, const char* file, const char* rows) {
    EntityKind k;
    k.id = id;
    k.label = label;
    k.plural = plural;
    k.glyph = glyph;
    k.lookup = true;
    k.file = file;
    k.rows = rows;
    return k;
}

// a picture of icons.xml by the start of its name, as the game and mods alike name them; called as what it is made for
static EntityKind pictures(const char* id, const char* label, const char* plural, std::string prefix, const char* of) {
    auto k = lookup(id, label, plural, "Image", "libraries/icons.xml", "/icons/icon");
    k.id_attribute = "name";
    k.name = "";
    k.icon = "@name";
    k.name_text = [prefix, of](const pugi::xml_node& i, const auto& name) { const std::string_view id = i.attribute("name").value(); return id.starts_with(prefix) ? name(of, id.substr(prefix.size())) : std::string(id); };
    k.accept = [prefix](const pugi::xml_node& i) { return std::string_view(i.attribute("name").value()).starts_with(prefix); };
    return k;
}

// a mapping's colour ("faction_argon" -> "azure_dark" -> 0 85 160) as "#0055a0"
std::string mapped_colour(const pugi::xml_node& mapping) {
    const auto map = mapping.root().first_element_by_path("colormap");
    std::string ref = mapping.attribute("ref").value();
    for (int hops = 0; hops < 8; ++hops) {
        if (auto c = map.child("colors").find_child_by_attribute("color", "id", ref.c_str())) return colour_text(c);
        auto next = map.child("mappings").find_child_by_attribute("mapping", "id", ref.c_str());
        if (!next) break;
        ref = next.attribute("ref").value();
    }
    return {};
}

void add_lookup_kinds(std::vector<EntityKind>& kinds) {
    kinds.push_back(pictures("factionicon", L("Symbol"), L("Symbols"), "faction_", "faction"));
    kinds.back().named = {{"libraries/factions.xml", "//icon/@active"}, {"libraries/factions.xml", "//icon/@inactive"}};
    kinds.push_back(pictures("raceicon", L("Symbol"), L("Symbols"), "race_", "race"));
    kinds.back().named = {{"libraries/races.xml", "//icon/@active"}, {"libraries/races.xml", "//icon/@inactive"}};
    kinds.push_back(pictures("factionbanner", L("Banner"), L("Banners"), "diplomacy_banner_", "faction"));
    kinds.back().named = {{"libraries/factions.xml", "//icon/@banner"}};

    auto colour = lookup("factioncolor", L("Faction colour"), L("Faction colours"), "Color", "libraries/colors.xml", "/colormap/mappings/mapping");
    colour.name = "";
    colour.name_text = [](const pugi::xml_node& m, const auto& name) {
        std::string_view id = m.attribute("id").value();
        if (id.starts_with("faction_")) id.remove_prefix(8);  // (a mod may name one otherwise)
        return name("faction", id);
    };
    colour.accept = [](const pugi::xml_node& m) { return std::string_view(m.attribute("id").value()).starts_with("faction_"); };
    colour.named = {{"libraries/factions.xml", "//color/@ref"}};
    colour.icon_of = mapped_colour;
    colour.lookup = false;
    colour.area = "factions";
    colour.sections = {{"general", L("General"), "", {{.key = "colour", .label = L("Colour"), .type = FieldType::Ref, .path = "@ref", .ref = "colour",
                                                       .help = L("One of the game's colours. Its red, green and blue are set at the colour itself.")}}}};
    colour.compare = {"colour"};
    kinds.push_back(colour);

    kinds.push_back(lookup("film", L("Film"), L("Films"), "Video", kFilmLibrary.data(), "/films/film"));

    // What a hit does to a ship for a while (no boost, no weapons), and the pictures of a shot: at the barrel, where it hits
    auto influence = lookup("influence", L("Disruption"), L("Disruptions"), "Power", "libraries/influenceconfigurations.xml", "/influencelistconfigurations/influencelist");
    kinds.push_back(influence);
    auto effect = lookup("shoteffect", L("Effect"), L("Effects"), "Sparkle", "libraries/effects.xml", "/effects/effect");
    effect.id_attribute = "name";
    effect.name = "";
    effect.accept = [](const pugi::xml_node& e) {
        const std::string_view name = e.attribute("name").value();
        return name.starts_with("impact_") || name.starts_with("muzzle_") || name.starts_with("explosion_") || name.starts_with("beam_");
    };
    effect.of_mod = [](const pugi::xml_node&) { return true; };  // (one more to pick from does no harm)
    effect.first_of = "weapon";  // (a mod may bring tens of thousands for other ends)
    kinds.push_back(effect);

    auto voice = lookup("voicesequence", L("Voice"), L("Voices"), "Chat", "libraries/voicesequences.xml", "/voicesequences/voicesequence");
    voice.name = "";
    voice.name_text = [](const pugi::xml_node& s, const auto&) {  // what is said first
        const auto line = s.child("speak");
        const auto page = line.attribute("page") ? line.attribute("page") : s.attribute("page");
        return line ? std::format("{{{},{}}}", page.value(), line.attribute("line").value()) : std::string();
    };
    kinds.push_back(voice);

    auto theme = lookup("painttheme", L("Paint theme"), L("Paint themes"), "Color", "libraries/themes.xml", "/themes/theme");
    theme.accept = [](const pugi::xml_node& x) { return x.attribute("name") && std::string_view(x.attribute("id").value()).starts_with("painttheme_"); };
    theme.of_mod = [](const pugi::xml_node& x) { return x.attribute("name") && !std::string_view(x.attribute("id").value()).starts_with("clothingmod_"); };
    kinds.push_back(theme);

    auto bridge = lookup("bridge", L("Bridge"), L("Bridges"), "Ship", "index/macros.xml", "/index/entry");
    bridge.id_attribute = "name";
    bridge.name = "";
    bridge.accept = [](const pugi::xml_node& e) { return std::string_view(e.attribute("name").value()).starts_with("bridge_"); };
    bridge.classes = {"cockpit"};
    // the game calls them all "Bridge": told apart by the words of the id, "bridge_par_l_expeditionary_01_macro"
    bridge.name_text = [](const pugi::xml_node& e, const auto& name) {
        std::string_view id = e.attribute("name").value();
        if (!id.starts_with("bridge_") || id.starts_with("bridge_own_")) return std::string();  // (it has a name)
        id.remove_prefix(7);
        if (id.ends_with("_macro")) id.remove_suffix(6);
        static const std::map<std::string_view, std::string_view> races = {{"arg", "argon"}, {"bor", "boron"}, {"par", "paranid"}, {"spl", "split"}, {"tel", "teladi"}, {"ter", "terran"}};
        std::string out;
        for (bool first = true; !id.empty(); first = false) {
            const auto end = std::min(id.find('_'), id.size());
            const auto word = id.substr(0, end);
            id.remove_prefix(std::min(end + 1, id.size()));
            if (first && word == "pir") out = name("faction", "loanshark");  // (the ships of Tides of Avarice)
            else if (first && races.contains(word)) out = name("race", races.at(word));
            else if (first) for (char c : word) out += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            else if (word == "l" || word == "xl") out += word == "l" ? " L" : " XL";
            else if (word != "01") out += " " + std::string(word.starts_with("0") ? word.substr(1) : word);
        }
        return out;
    };
    bridge.name_macro = [](const pugi::xml_node& e, const auto&) { return std::string(e.attribute("name").value()); };
    kinds.push_back(bridge);

    auto room = lookup("roommodel", L("Room"), L("Rooms"), "Building", "index/macros.xml", "/index/entry");
    room.id_attribute = "name";
    room.name = "";
    room.accept = [](const pugi::xml_node& e) { return std::string_view(e.attribute("name").value()).starts_with("room_"); };
    room.classes = {"room"};
    room.name_macro = bridge.name_macro;
    kinds.push_back(room);
}

}  // namespace x4
