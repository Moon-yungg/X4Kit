// How the game looks, sounds and is steered: effects and what they are made of, fog, reverberation, the camera behind a ship, graphics
// presets, keys, fonts, mouse cursors. docs/ENTITIES.md, "Looks, sound, controls"
#include <cctype>
#include <string>
#include <string_view>
#include <vector>

#include "shapes.h"

namespace x4 {

namespace {

using namespace shapes;

constexpr const char* kArea = "looks";

std::vector<FieldChoice> alignments() {
    return {{"none", L("None")}, {"object", L("With the object")}, {"zone", L("With the zone")}, {"normal", L("Away from the surface")}, {"normalclose", L("Away from the surface, close")}, {"impact", L("Along the hit")}, {"random", L("Random")}};
}

void add_effects(std::vector<EntityKind>& kinds) {
    auto effect = plain("effect", L("Effect"), L("Effects"), kArea, "Sparkle", "libraries/effects.xml", "/effects/effect");
    // (the game's file has some Kha'ak hits twice; it takes the first of a name: X4.exe 9.00 f4e3b0)
    effect.accept = [](const pugi::xml_node& e) {
        const std::string_view name = e.attribute("name").value();
        for (auto p = e.previous_sibling("effect"); p; p = p.previous_sibling("effect"))
            if (name == p.attribute("name").value()) return false;
        return true;
    };
    effect.group_of = [](const pugi::xml_node& e) -> const char* {
        const std::string_view name = e.attribute("name").value();
        const auto has = [&](const char* part) { return name.find(part) != name.npos; };
        return has("impact") ? L("Hits") : has("muzzle") ? L("Muzzle flashes") : has("explosion") ? L("Explosions") : has("engine") ? L("Engines") : has("dmgfx") || has("damage") ? L("Damage") : L("Other");
    };
    // (effects.xsd)
    std::vector<Field> parts{
        whole("id", L("Number"), "@id", L("Tells the parts of the effect apart.")),
        ref("particles", L("Particles"), "@forkeffect", "particleeffect", L("The particles this part shows."), true),
        text("macro", L("Model"), "@ref", L("The model this part shows, or the one that carries its particles.")),
        ref("sound", L("Sound"), "sound/@ref", "sound", L("What is heard with it."), true),
        number("delay", L("Delay"), "@delay", L("Begins so long after the effect."), "s"),
        {.key = "duration", .label = L("Duration"), .type = FieldType::Number, .path = "@duration", .unit = "s", .help = L("How long it stays. -1: for ever."), .min = -1},
        number("fadein", L("Fades in"), "@fadein", L("How long it takes to appear."), "s"),
        number("fadeout", L("Fades out"), "@fadeout", L("How long it takes to vanish."), "s"),
        number("minscale", L("Size, at least"), "@minscale", L("Each time its size is drawn between the two. 1 is as it was made.")),
        number("maxscale", L("Size, at most"), "@maxscale", L("Each time its size is drawn between the two. 1 is as it was made.")),
        share("chance", L("Chance"), "@chance", L("How likely it is shown. Empty: always.")),
        number("harm_range", L("Damage range"), "areadamage/@range", L("So far around it things are damaged."), "m"),
        number("harm", L("Damage"), "areadamage/@value", L("Taken from the shields first, then from the hull. Empty: as the weapon says."), "MJ"),
        share("harm_falloff", L("Damage: less with distance"), "areadamage/@falloff", L("0 %: the same everywhere. 100 %: nothing at the edge.")),
        number("shake_range", L("Shaking range"), "force/@range", L("So far around it the camera shakes and things are pushed."), "m"),
        share("shake_falloff", L("Shaking: less with distance"), "force/@falloff", L("0 %: the same everywhere. 100 %: nothing at the edge.")),
    };
    effect.sections = {
        {"general", L("General"), "", {
            {.key = "alignment", .label = L("Direction"), .type = FieldType::Choice, .path = "@alignment", .help = L("Which way it points."), .fallback = "none", .choices = alignments()},
            number("minscale", L("Size, at least"), "@minscale", L("Each time its size is drawn between the two. 1 is as it was made.")),
            number("maxscale", L("Size, at most"), "@maxscale", L("Each time its size is drawn between the two. 1 is as it was made.")),
            share("chance", L("Chance"), "@chance", L("How likely it is shown. Empty: always.")),
            number("timeout", L("Pause"), "@timeout", L("So long it is not shown again on the same thing. Empty: no pause."), "s"),
        }},
        {"parts", L("Parts"), "", {rows("parts", L("Parts"), "elements/element", L("What the effect consists of."), parts)}},
        {"more", L("Further effects"), "", {rows("more", L("Further effects"), "references/reference", L("Effects that are shown along with it."), {
            ref("effect", L("Effect"), "@effect", "effect", L("The effect shown as well.")), number("delay", L("Delay"), "@delay", L("Begins so long after the effect."), "s")}, true)}},
        {"spread", L("Repetition"), "", {
            whole("number", L("Number"), "propagation/@number", L("So many times it is shown.")), whole("minnumber", L("How often, at least"), "propagation/@minnumber", L("Drawn between the two, when no fixed number is set.")),
            whole("maxnumber", L("How often, at most"), "propagation/@maxnumber", L("Drawn between the two, when no fixed number is set.")), number("spread", L("Spread over"), "propagation/@duration", L("The time all of them are spread over."), "s"),
            any("when", L("Sooner or later"), "propagation/@timefunction", L("Above 0 more at the beginning, below 0 more at the end."))}},
    };
    kinds.push_back(effect);

    auto particles = plain("particleeffect", L("Particles"), L("Particles"), kArea, "Sparkle", "libraries/particle_effects.xml", "/effects/effect");
    particles.first_of = "";
    particles.sections = {{"general", L("General"), "", {
        text("file", L("File"), "@emitterfilename", L("The file that says how the particles fly, without its ending.")),
        used("material", L("Material"), "parameters/material/@name", "libraries/particle_effects.xml|//material/@name", L("What the particles look like."))}}};
    particles.compare = {"material"};
    kinds.push_back(particles);
    auto far = page("particledistance", L("Particles from afar"), kArea, "Eye", "libraries/particle_effects.xml");
    far.holds_others = true;
    far.sections = {{"general", L("General"), "", {fixed(rows("classes", L("Seen from"), "lodclasses/lodclass", L("How far away particles of each class are still shown."), {
        text("name", L("Class"), "@name", L("The class an effect's particles belong to.")), number("distance", L("Up to"), "@distance", L("Beyond this distance it is left out."), "m")}))}}};
    kinds.push_back(far);

    auto trail = plain("trail", L("Engine trail"), L("Engine trails"), kArea, "Engine", "libraries/trail_effects.xml", "/effects/effect");
    trail.sections = {{"general", L("General"), "", {
        number("duration", L("Duration"), "@duration", L("How long the trail is seen."), "s"), number("width", L("Width"), "@width", L("How wide it is."), "m"),
        share("taper", L("Tapers"), "@taper", L("How much narrower it gets towards its end.")), number("fadestart", L("Starts to fade"), "@fadestart", L("When it begins to vanish."), "s"),
        number("maxdistance", L("Seen from, at most"), "@maxdistance", L("Beyond this distance it is left out."), "m"),
        used("material", L("Material"), "parameters/material/@name", "libraries/trail_effects.xml|//material/@name", L("What it looks like, its colour too."))}}};
    trail.compare = {"duration", "width"};
    kinds.push_back(trail);

    auto lens = plain("lenseffect", L("Lens flare"), L("Lens flares"), kArea, "WeatherSunny", "libraries/lens_effects.xml", "/lenseffects/lenseffect");
    lens.sections = {{"general", L("General"), "", {number("scale", L("Scale"), "parameters/@scale", L("The size of all its parts.")), any("hueshift", L("Hue"), "parameters/@hueshift", L("Turns its colours around the colour wheel."), L("°"))}},
                     {"parts", L("Parts"), "", {rows("parts", L("Parts"), "elements/element", L("The glows, rays and rings it consists of."), {
                         text("name", L("Name"), "@name", L("Tells the parts of the effect apart.")),
                         used("part", L("Shape"), "@part", "libraries/lens_effects.xml|//element/@part", L("What is shown.")),
                         any("position", L("Position"), "@position", L("1: at the light. 0: in the middle of the screen. Below 0: on the other side.")),
                         number("minsize", L("Size, at least"), "@minsize", L("The size it shrinks to.")), number("maxsize", L("Size, at most"), "@maxsize", L("The size it grows to.")),
                         any("rotation", L("Rotation"), "@rotation", L("How it is turned.")), yes("behind", L("Seen through things"), "@shinebehind", L("Whether it is seen when something stands before the light."))})}}};
    kinds.push_back(lens);

    auto fog = plain("fogmedium", L("Fog"), L("Fog"), kArea, "WeatherMoon", "libraries/medium_library.xml", "/library/medium");
    const auto light = [](const char* key, const char* label, const char* path, const char* help) {
        auto f = any(key, label, path, help);
        f.min = -1, f.max = 1;
        return f;
    };
    fog.sections = {
        {"general", L("General"), "", {number("scale", L("Density"), "@scale", L("How thick it is. 0: none."))}},
        {"absorption", L("Light it swallows"), "", {light("red", L("Red"), "absorption/@r", L("How much of this colour is lost on the way through.")), light("green", L("Green"), "absorption/@g", L("How much of this colour is lost on the way through.")),
                                                    light("blue", L("Blue"), "absorption/@b", L("How much of this colour is lost on the way through.")), share("absorption", L("Strength"), "absorption/@scale", L("How much of all that counts."))}},
        {"scatter", L("Light it scatters"), "", {rows("scatter", L("Light it scatters"), "phase", L("What makes it bright: the light it throws back to the eye."), {
            {.key = "function", .label = L("Way"), .type = FieldType::Choice, .path = "@function", .help = L("How the light is spread."),
             .choices = {{"MEDIUM_PHASEFUNC_ISOTROPIC", L("Evenly")}, {"MEDIUM_PHASEFUNC_RAYLEIGH", L("Like clear air")}, {"MEDIUM_PHASEFUNC_MIEHAZY", L("Like haze")}, {"MEDIUM_PHASEFUNC_MIEMURKY", L("Like thick fog")}, {"MEDIUM_PHASEFUNC_HG", L("By direction")}}},
            share("red", L("Red"), "@r", L("How much of this colour it throws back.")), share("green", L("Green"), "@g", L("How much of this colour it throws back.")), share("blue", L("Blue"), "@b", L("How much of this colour it throws back.")),
            share("strength", L("Strength"), "@scale", L("How much of all that counts.")), light("shape", L("Direction"), "@shape", L("Above 0 it glows towards the light, below 0 away from it. Counts only by direction."))}, true)}},
    };
    fog.compare = {"scale"};
    kinds.push_back(fog);

    auto cloud = plain("fogvolume", L("Fog cloud"), L("Fog clouds"), kArea, "WeatherMoon", "libraries/volume_library.xml", "/volumes/volume", "id");
    cloud.sections = {
        {"general", L("General"), "", {text("texture", L("Picture"), "@texture", L("The picture its shape is made from.")), number("detail", L("Detail"), "lighting/detail/@strength", L("How clearly its fine structure is seen.")),
                                       any("fade", L("Visibility"), "lighting/@fadefactor", L("How clearly it is seen as a whole."))}},
        {"rays", L("Light through the cloud"), "", {whole("steps", L("Steps"), "lighting/rays/@steps", L("More steps look finer and cost more time.")), number("cutoff", L("Seen from, at most"), "lighting/rays/@cutoff", L("Beyond this distance it is left out."), "m"),
                                                    number("absorption", L("Light it swallows"), "lighting/absorption/@scale", L("How dark it gets inside.")), number("ambient", L("Light from all around"), "lighting/absorption/@ambient_scale", L("How bright its dark side is.")),
                                                    number("density", L("Density"), "lighting/absorption/@densitymultiplier", L("How thick it is. 0: none."))}},
        {"colour", L("Colour"), "", {share("red", L("Red"), "lighting/absorption/@r", L("The colour of the cloud.")), share("green", L("Green"), "lighting/absorption/@g", L("The colour of the cloud.")), share("blue", L("Blue"), "lighting/absorption/@b", L("The colour of the cloud."))}},
        {"animation", L("Movement"), "", {yes("moves", L("Moves"), "animation/@useanim", L("Whether the cloud drifts.")), number("speed", L("Speed"), "animation/@speed", L("How fast it drifts."))}},
    };
    kinds.push_back(cloud);

    auto dust = page("stardust", L("Stardust"), kArea, "Star", "libraries/stardust_library.xml");
    dust.sections = {{"general", L("General"), "", {whole("amount", L("Amount"), "configuration/@amount", L("How many specks fly past the ship.")), number("size", L("Size"), "configuration/@size", L("How large a speck is.")),
                                                    number("distance", L("Distance"), "configuration/@distance", L("How far around the ship they are."), "m"), number("from", L("From speed"), "configuration/@minvel", L("Slower ships see none."), "m/s"),
                                                    number("full", L("Full at speed"), "configuration/@maxvel", L("From this speed on they look the same."), "m/s"),
                                                    number("stretch", L("Streaks when flying"), "configuration/scale/@linear", L("How long the specks get then.")), number("turn", L("Streaks when turning"), "configuration/scale/@angular", L("How long the specks get then."))}}};
    kinds.push_back(dust);

    auto detail = plain("detaildistance", L("Detail from afar"), L("Detail from afar"), kArea, "Eye", "libraries/renderparam_library.xml", "/renderparameters/lodrules/rule");
    detail.no_copy = true;  // (told apart by the tags of the parts, which are the program's)
    detail.no_remove = true;
    detail.id_of = counted("name");  // (the game has two rules for the cockpit under one name)
    std::vector<Field> steps{number("range", L("Seen from, at most"), "@range", L("Beyond this distance it is left out."), "m")};
    steps.push_back(number("near", L("Full detail up to"), "@lodradius0", L("By the size on the screen: the simpler models follow below it.")));
    steps.push_back(number("middle", L("Second model up to"), "@lodradius1", L("By the size on the screen: the simpler models follow below it.")));
    steps.push_back(number("far", L("Third model up to"), "@lodradius2", L("By the size on the screen: the simpler models follow below it.")));
    steps.push_back(number("last", L("Fourth model up to"), "@lodradius3", L("By the size on the screen: the simpler models follow below it.")));
    detail.sections = {{"general", L("General"), "", steps}};
    detail.compare = {"range"};
    kinds.push_back(detail);
}

void add_sound(std::vector<EntityKind>& kinds) {
    EntityKind sound;
    sound.id = "sound", sound.label = L("Sound"), sound.plural = L("Sounds"), sound.glyph = "Speaker", sound.lookup = true;
    sound.file = "libraries/sound_library.xml", sound.rows = "/soundlibrary/sound", sound.name = "";
    kinds.push_back(sound);

    // (the values are those of the sound card's reverberation, I3DL2: levels in hundredths of a decibel)
    auto room = plain("reverb", L("Sound of a room"), L("Sound of rooms"), kArea, "Speaker", "libraries/sound_env_library.xml", "/soundenvironmentlibrary/environment");
    const auto at = [](const char* property) { return std::string("property[@name='") + property + "']/@value"; };
    const auto level = [&](const char* key, const char* label, const char* property, const char* help, double most) {
        auto f = any(key, label, at(property).c_str(), help);
        f.min = -10000, f.max = most;
        return f;
    };
    const auto time = [&](const char* key, const char* label, const char* property, const char* help) { return number(key, label, at(property).c_str(), help, "s"); };
    room.sections = {{"general", L("General"), "", {
        text("description", L("Description"), "@description", L("A note for modders. Players never see it.")),
        percent("wet", L("Reverberation"), at("wetdrymix").c_str(), L("0 %: only the sound itself. 100 %: only what the room makes of it.")),
        level("room", L("Loudness of the room"), "room", L("In hundredths of a decibel: 0 is full, -10000 silent."), 0), level("roomhf", L("Loudness of high sounds"), "roomhf", L("In hundredths of a decibel: 0 is full, -10000 silent."), 0),
        time("decay", L("Echo lasts"), "decaytime", L("How long it takes until the sound has died away.")), number("decayhf", L("Echo of high sounds"), at("decayhfratio").c_str(), L("Below 1 high sounds die away faster than low ones.")),
        level("early", L("First echoes"), "reflections", L("Their loudness in hundredths of a decibel."), 1000), time("early_delay", L("First echoes after"), "reflectionsdelay", L("The larger the room, the longer.")),
        level("late", L("Late echoes"), "reverb", L("Their loudness in hundredths of a decibel."), 2000), time("late_delay", L("Late echoes after"), "reverbdelay", L("So long after the first echoes.")),
        percent("diffusion", L("Echoes run together"), at("diffusion").c_str(), L("0 %: single echoes. 100 %: one smooth sound.")), percent("density", L("Fullness"), at("density").c_str(), L("Lower sounds hollow, like in a pipe.")),
    }}};
    kinds.push_back(room);

    auto space = page("soundspace", L("Sound in space"), kArea, "Speaker", "libraries/sound_env_library.xml");
    space.holds_others = true;
    space.sections = {{"general", L("General"), "", {number("speed", L("Speed of sound"), "global/property[@name='speedofsound']/@value", L("Lower: things that fly past change their pitch more."), "m/s"),
                                                     number("most", L("Highest speed that counts"), "global/property[@name='maximumvelocity']/@value", L("Faster things sound as if they flew at this speed."), "m/s")}}};
    kinds.push_back(space);
}

void add_camera(std::vector<EntityKind>& kinds) {
    const auto sections = [](const std::string& at) {
        const auto path = [&](const char* p) { return at + p; };
        const auto lag = [&](const char* key, const char* label, const char* p, const char* help) { return any(key, label, path(p).c_str(), help); };
        constexpr const char *kSlides = L("How much the camera falls behind then."), *kTurns = L("How much the camera falls behind then.");
        return std::vector<Section>{
            {"place", L("Place"), "", {any("x", L("To the side"), path("position/@x").c_str(), L("How far beside the ship the camera is."), "m"), any("y", L("Height"), path("position/@y").c_str(), L("How far above the ship the camera is."), "m"),
                                       any("z", L("Behind"), path("position/@z").c_str(), L("How far away the camera is. Below 0: behind the ship."), "m")}},
            {"motion", L("Movement"), "", {number("speed", L("Speed"), path("@camspeed").c_str(), L("How fast the camera moves at most.")), number("acceleration", L("Acceleration"), path("@camacc").c_str(), L("How quickly it gets there.")),
                                           share("cap", L("Lags up to speed"), path("@shipspeedcap").c_str(), L("From this part of the ship's top speed on it does not fall behind any further."))}},
            {"lag", L("Falling behind"), "", {lag("lag_x", L("Sideways"), "linear/@x", kSlides), lag("lag_y", L("Up and down"), "linear/@y", kSlides), lag("lag_z", L("Forward"), "linear/@z", L("How much the camera falls behind then.")),
                                              lag("turn_x", L("Pitch"), "angular/@x", kTurns), lag("turn_y", L("Yaw"), "angular/@y", kTurns), lag("turn_z", L("Roll"), "angular/@z", kTurns)}},
        };
    };
    // by the ship's component, else by its size
    auto camera = plain("shipcamera", L("Camera behind the ship"), L("Cameras behind the ship"), "ships", "Camera", "libraries/camerasettings.xml", "/camerasettings/follow/*/*", "id");
    camera.accept = [](const pugi::xml_node& n) { return bool(n.attribute("id")); };
    camera.group_of = [](const pugi::xml_node& n) { return std::string_view(n.name()) == "template" ? L("Single ships") : L("Sizes"); };
    camera.name_text = [](const pugi::xml_node& n, const auto& named) {
        const std::string id = n.attribute("id").value();
        if (std::string_view(n.name()) != "template") return id;
        for (auto end : {"_a", ""})  // (a ship's ware is its component's name and the variant's letter)
            if (std::string name = named("ship", id + end); !name.empty() && name != id + end) return name;
        return id;
    };
    camera.sections = sections("");
    camera.compare = {"y", "z", "speed"};
    kinds.push_back(camera);

    auto usual = page("usualcamera", L("Camera behind other ships"), "ships", "Camera", "libraries/camerasettings.xml");
    usual.holds_others = true;
    usual.sections = sections("follow/default/");
    usual.sections.erase(usual.sections.begin());  // (its place comes from the ship's size)
    kinds.push_back(usual);
}

void add_settings(std::vector<EntityKind>& kinds) {
    const std::vector<FieldChoice> levels{{"low", L("Low")}, {"medium", L("Medium")}, {"high", L("High")}, {"ultra", L("Ultra")}}, probes{{"none", L("Off")}, {"low", L("Low")}, {"medium", L("Medium")}, {"high", L("High")}, {"ultra", L("Ultra")}};
    for (auto& [id, label, file] : {std::tuple("gfxlow", L("Graphics: low"), "libraries/config_gfxpreset_low.xml"), std::tuple("gfxmedium", L("Graphics: medium"), "libraries/config_gfxpreset_medium.xml"),
                                    std::tuple("gfxultra", L("Graphics: ultra"), "libraries/config_gfxpreset_ultra.xml")}) {
        auto preset = page(id, label, "interface", "Desktop", file);
        const auto value = [](const char* name) { return std::string(name) + "/text()"; };
        const auto step = [&](const char* key, const char* name, const char* help) { return whole(key, name, value(key).c_str(), help); };
        const auto on = [&](const char* key, const char* name, const char* help) { return yes(key, name, value(key).c_str(), help); };
        const auto one = [&](const char* key, const char* name, const char* help, const std::vector<FieldChoice>& of) { return Field{.key = key, .label = name, .type = FieldType::Choice, .path = value(key), .help = help, .choices = of}; };
        constexpr const char* kMore = L("What the settings menu of the game sets under the same name.");
        constexpr const char* kSwitch = L("What the settings menu of the game sets under the same name.");
        preset.sections = {
            {"general", L("General"), "", {one("texturequality", L("Texture quality"), kMore, levels), step("shaderquality", L("Shader quality"), kMore), factor("lodfactor", L("Level of detail"), value("lodfactor").c_str(), kMore),
                                           factor("effectdistance", L("Effect distance"), value("effectdistance").c_str(), kMore)}},
            {"light", L("Light and shadow"), "", {step("shadows", L("Shadows"), kMore), on("softshadows", L("Soft shadows"), kSwitch), step("ssao", L("Ambient occlusion"), kMore), step("glow", L("Glow"), kMore),
                                                  step("uiglow", L("Glow of the interface"), kMore), factor("uiglowintensity", L("Strength of the interface's glow"), value("uiglowintensity").c_str(), kMore), step("volumetric", L("Volumetric fog"), kMore)}},
            {"surfaces", L("Surfaces"), "", {on("ssr", L("Reflections"), kSwitch), one("ssrquality", L("Quality of the reflections"), kMore, levels), one("envmapprobes", L("Mirrored surroundings"), kMore, probes),
                                             one("pom", L("Depth of surfaces"), kMore, levels), on("distortion", L("Distortion"), kSwitch), on("chromaticaberration", L("Chromatic aberration"), kSwitch)}},
            {"radar", L("Radar"), "", {step("radarquality", L("Radar quality"), kMore), on("disableradar", L("Radar off"), kSwitch)}},
        };
        kinds.push_back(preset);
    }

    auto font = plain("font", L("Font"), L("Fonts"), "interface", "Edit", "libraries/fonts.xml", "/fonts/*");
    font.no_copy = true;
    font.sections = {{"general", L("General"), "", {
        {.key = "ref", .label = L("Stands for"), .type = FieldType::Choice, .path = "@ref", .help = L("Texts written in this one are shown in that font."), .found_in = "libraries/fonts.xml|/fonts/font/@name", .if_there = true},
        rows("sizes", L("Sizes"), "fontsize", L("The sizes the font is drawn in."), {whole("size", L("Font size"), "@size", L("The size of the letters.")), any("offset", L("Moved down"), "@yoffset", L("So far the letters stand lower."))})}}};
    kinds.push_back(font);

    auto cursor = plain("mousecursor", L("Mouse cursor"), L("Mouse cursors"), "interface", "Move", "libraries/mousecursors.xml", "/index/entry");
    cursor.no_copy = true;
    cursor.sections = {{"general", L("General"), "", {text("file", L("File"), "@value", L("The cursor's file in the game or your mod, without its ending."))}}};
    kinds.push_back(cursor);

    auto language = plain("gamelanguage", L("Game language"), L("Game languages"), "interface", "Translate", "libraries/languages.xml", "/languages/language", "id");
    language.name_text = [](const pugi::xml_node& n, const auto&) { return std::string(n.attribute("name").value()); };
    language.no_copy = true;
    language.sections = {{"general", L("General"), "", {
        text("name", L("Name"), "@name", L("How it is called in the settings.")), text("warning", L("Hint"), "@warning", L("What is said when a player picks it.")),
        yes("voice", L("Has a voice"), "@voice", L("Whether the game has recordings in it.")),
        used("font", L("Font"), "@font", "libraries/fonts.xml|/fonts/font/@name", L("The font for its letters. Empty: the usual one.")),
        number("time", L("Factor: time to read"), "@displaytimefactor", L("How much longer subtitles stay than usual."))}}};
    kinds.push_back(language);
}

// "INPUT_KEYCODE_E_SHIFT_CONTROL": what is pressed, "Ctrl + Shift + E"
std::string key_name(std::string_view code) {
    std::string mods;
    const auto off = [&](std::string_view end, const char* word) {
        if (!code.ends_with(end)) return;
        code.remove_suffix(end.size());
        mods = word + (" + " + mods);
    };
    code = code.substr(code.find('_', 6) + 1);  // behind "INPUT_KEYCODE_"
    off("_CONTROL", "Ctrl"), off("_SHIFT", "Shift");
    std::string out;
    for (std::size_t i = 0; i < code.size(); ++i) out += code[i] == '_' ? ' ' : i && code[i - 1] != '_' ? static_cast<char>(std::tolower(static_cast<unsigned char>(code[i]))) : code[i];
    return mods + out;
}

void add_controls(std::vector<EntityKind>& kinds) {
    constexpr const char* kFile = "libraries/inputmap.xml";
    constexpr const char *kKeyboard = L("Keyboard"), *kPad = L("Gamepad buttons"), *kSticks = L("Gamepad sticks"), *kButtons = L("Mouse buttons"), *kMouse = L("Mouse movement"), *kWheel = L("Compass menu");
    auto key = plain("controlkey", L("Key binding"), L("Key bindings"), "interface", "Keyboard", kFile, "/inputmap/*", "id");
    key.no_remove = true;
    key.accept = [](const pugi::xml_node& n) { return bool(n.attribute("source")); };
    key.no_copy = true;
    // one thing can lie on several keys: the second and later ones are counted
    key.id_of = counted("id");
    key.name_text = [](const pugi::xml_node& n, const auto&) {
        std::string_view id = n.attribute("id").value();
        for (auto part : {"INPUT_ACTION_", "INPUT_STATE_", "INPUT_RANGE_"})
            if (id.starts_with(part)) id.remove_prefix(std::string_view(part).size());
        std::string out;
        for (char c : id) out += c == '_' ? ' ' : out.empty() ? c : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return out;
    };
    key.group_of = [=](const pugi::xml_node& n) -> const char* {
        const std::string_view from = n.attribute("source").value();
        return from.ends_with("KEYBOARD") ? kKeyboard : from.find("JOYBUTTONS") != from.npos ? kPad : from.find("JOYAXES") != from.npos ? kSticks : from.ends_with("MOUSEBUTTONS") ? kButtons : from.ends_with("MOUSEAXES") ? kMouse
             : from.find("COMPASS") != from.npos ? kWheel : L("Other");
    };
    // (the program's own names)
    std::vector<FieldChoice> codes;
    const auto add = [&](std::string start, const char* group, std::initializer_list<const char*> names, bool with_shift) {
        for (auto n : names)
            for (auto mod : {"", "_SHIFT", "_CONTROL", "_SHIFT_CONTROL"}) {
                if (*mod && !with_shift) continue;
                const std::string code = start + n + mod;
                codes.push_back({code, key_name(code), group});
            }
    };
    add("INPUT_KEYCODE_", kKeyboard,
        {"A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z", "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "F1", "F2", "F3", "F4", "F5", "F6", "F7",
         "F8", "F9", "F10", "F11", "F12", "F13", "F14", "F15", "ADD", "APOSTROPHE", "BACK", "BACKSLASH", "CAPITAL", "COMMA", "DECIMAL", "DELETE", "DIVIDE", "DOWN", "END", "EQUALS", "ESCAPE", "GRAVE", "HOME", "INSERT", "LBRACKET", "LCONTROL", "LEFT", "LMENU",
         "LSHIFT", "MINUS", "MULTIPLY", "NEXT", "NUMLOCK", "NUMPAD0", "NUMPAD1", "NUMPAD2", "NUMPAD3", "NUMPAD4", "NUMPAD5", "NUMPAD6", "NUMPAD7", "NUMPAD8", "NUMPAD9", "NUMPADENTER", "OEM_102", "PAUSE", "PERIOD", "PRIOR", "RBRACKET",
         "RCONTROL", "RETURN", "RIGHT", "RMENU", "RSHIFT", "SCROLL", "SEMICOLON", "SLASH", "SPACE", "SUBTRACT", "SYSRQ", "TAB", "UP"}, true);
    add("INPUT_XBUTTON_", kPad, {"A", "B", "X", "Y", "BACK", "START", "DPAD_UP", "DPAD_DOWN", "DPAD_LEFT", "DPAD_RIGHT", "LEFT_SHOULDER", "RIGHT_SHOULDER", "LEFT_THUMB", "RIGHT_THUMB"}, false);
    add("INPUT_JOYAXIS_", kSticks, {"X", "Y", "Z", "RX", "RY", "RZ", "SLIDER1", "SLIDER2"}, false);
    add("INPUT_MOUSEBUTTON_", kButtons, {"LEFT", "RIGHT", "MIDDLE", "LEFT_RIGHT", "SIDE1", "SIDE2", "LEFT_DOUBLECLICK", "RIGHT_DOUBLECLICK", "MIDDLE_DOUBLECLICK"}, true);
    add("INPUT_MOUSEAXIS_", kMouse, {"X", "Y", "Z"}, true);
    add("INPUT_COMPASSMENU_", kWheel, {"1", "2", "3", "4", "5", "6", "7", "8"}, false);
    key.sections = {{"general", L("General"), "", {
        {.key = "code", .label = L("Key"), .type = FieldType::Choice, .path = "@code", .help = L("Counts for new players, and after resetting the controls. Whoever has saved keys of their own keeps them."), .choices = std::move(codes)},
        yes("toggle", L("Switches on and off"), "@toggle", L("On: pressing once is enough, and once more ends it.")),
    }}};
    key.compare = {"code"};
    kinds.push_back(key);

    auto page_ = page("controls", L("Steering"), "interface", "Game", kFile);
    page_.holds_others = true;
    const auto at = [](const char* name) { return std::string("config/param[@name='") + name + "']/@value"; };
    constexpr const char* kNew = L("Counts for new players, and after resetting the controls. Whoever has saved keys of their own keeps them.");
    const auto turned = [&](const char* name, const char* label) { return yes(name, label, at(name).c_str(), kNew); };
    const auto feels = [&](const char* name, const char* label) { return share(name, label, at(name).c_str(), kNew); };
    page_.sections = {
        {"inverted", L("Inverted"), "", {turned("invert_steering_yaw", L("Steering: yaw")), turned("invert_steering_pitch", L("Steering: pitch")), turned("invert_steering_roll", L("Steering: roll")), turned("invert_throttle", L("Throttle")),
                                         turned("invert_strafe_left_right", L("Strafing left and right")), turned("invert_strafe_up_down", L("Strafing up and down")), turned("invert_fp_yaw", L("On foot: look left and right")),
                                         turned("invert_fp_pitch", L("On foot: look up and down")), turned("invert_fp_mouse_yaw", L("On foot, mouse: left and right")), turned("invert_fp_mouse_pitch", L("On foot, mouse: up and down"))}},
        {"feel", L("Sensitivity"), "", {feels("sensitivity_fp_yaw", L("On foot: look left and right")), feels("sensitivity_fp_pitch", L("On foot: look up and down")), feels("sensitivity_fp_mouse_yaw", L("On foot, mouse: left and right")),
                                        feels("sensitivity_fp_mouse_pitch", L("On foot, mouse: up and down"))}},
    };
    kinds.push_back(page_);

    auto told = plain("inputfeedback", L("Message for a key"), L("Messages for keys"), "interface", "Chat", "libraries/inputfeedback.xml", "/inputfeedback/config/*", "id");
    told.no_copy = true;
    told.name_text = key.name_text;
    told.sections = {{"general", L("General"), "", {
        {.key = "text", .label = L("Text"), .type = FieldType::Choice, .path = "@text", .help = L("Where players read what the key did."), .choices = {{"", L("None")}, {"off", L("Off")}, {"ticker", L("Line of text")}, {"controlmessage", L("In the middle of the screen")}}},
        {.key = "voice", .label = L("Voice"), .type = FieldType::Choice, .path = "@voice", .help = L("Whether the ship's computer says it."), .choices = {{"", L("None")}, {"on", L("On")}, {"off", L("Off")}}}}}};
    told.compare = {"text", "voice"};
    kinds.push_back(told);
}

}  // namespace

void add_look_kinds(std::vector<EntityKind>& kinds) {
    add_effects(kinds);
    add_sound(kinds);
    add_camera(kinds);
    add_settings(kinds);
    add_controls(kinds);
}

}  // namespace x4
