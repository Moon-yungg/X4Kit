#pragma once
// the usual fields, as details.cpp and looks.cpp write them down
#include <limits>
#include <string>

#include "entities.h"

namespace x4::shapes {

inline constexpr double kAny = std::numeric_limits<double>::infinity();

inline EntityKind list(const char* id, const char* label, const char* plural, const char* area, const char* glyph, const char* file, const char* rows) {
    EntityKind k;
    k.id = id, k.label = label, k.plural = plural, k.area = area, k.glyph = glyph, k.file = file, k.rows = rows;
    return k;
}
// a list whose rows have no readable name: their id stands for it
inline EntityKind plain(const char* id, const char* label, const char* plural, const char* area, const char* glyph, const char* file, const char* rows, const char* id_attribute = "name") {
    auto k = list(id, label, plural, area, glyph, file, rows);
    k.name = "", k.id_attribute = id_attribute;
    return k;
}
// a whole file as one page of settings
inline EntityKind page(const char* id, const char* label, const char* area, const char* glyph, const char* file) {
    auto k = list(id, label, label, area, glyph, file, "/*");
    k.only = id, k.no_copy = true;
    k.name = "";
    k.name_text = [label](const pugi::xml_node&, const auto&) { return std::string(label); };
    return k;
}

// any number, below 0 as well
inline Field any(const char* key, const char* label, const char* path, const char* help, const char* unit = "") {
    return {.key = key, .label = label, .type = FieldType::Number, .path = path, .unit = unit, .help = help};
}
inline Field number(const char* key, const char* label, const char* path, const char* help, const char* unit = "") {
    auto f = any(key, label, path, help, unit);
    f.min = 0;
    return f;
}
inline Field whole(const char* key, const char* label, const char* path, const char* help, const char* unit = "", double most = kAny) {
    auto f = number(key, label, path, help, unit);
    f.type = FieldType::Integer, f.max = most;
    return f;
}
// 1 in the file is all of it
inline Field share(const char* key, const char* label, const char* path, const char* help) {
    auto f = number(key, label, path, help);
    f.percent = true, f.max = 1, f.bar = true;
    return f;
}
inline Field factor(const char* key, const char* label, const char* path, const char* help) {
    auto f = number(key, label, path, help);
    f.percent = true;
    return f;
}
// a part the file itself counts in percent
inline Field percent(const char* key, const char* label, const char* path, const char* help) {
    auto f = number(key, label, path, help, "%");
    f.max = 100, f.bar = true;
    return f;
}
inline Field name(const char* key, const char* label, const char* path, const char* help) {
    return {.key = key, .label = label, .type = FieldType::Name, .path = path, .help = help};
}
inline Field text(const char* key, const char* label, const char* path, const char* help) { return {.key = key, .label = label, .path = path, .help = help}; }
inline Field yes(const char* key, const char* label, const char* path, const char* help, const char* fallback = "") {
    return {.key = key, .label = label, .type = FieldType::Bool, .path = path, .help = help, .fallback = fallback};
}
inline Field ref(const char* key, const char* label, const char* path, const char* kind, const char* help, bool optional = false) {
    return {.key = key, .label = label, .type = FieldType::Ref, .path = path, .ref = kind, .help = help, .optional = optional};
}
// one of what the file itself has in use
inline Field used(const char* key, const char* label, const char* path, const char* found, const char* help, std::vector<FieldChoice> choices = {}) {
    return {.key = key, .label = label, .type = FieldType::Choice, .path = path, .help = help, .choices = std::move(choices), .found_in = found};
}
inline Field rows(const char* key, const char* label, const char* path, const char* help, std::vector<Field> columns, bool repeats = false) {
    return {.key = key, .label = label, .type = FieldType::Rows, .path = path, .help = help, .repeats = repeats, .columns = std::move(columns)};
}
// the rows the file has, their values to change; none comes or goes
inline Field fixed(Field f) {
    f.fixed_rows = [](const pugi::xml_node&) { return true; };
    f.columns.front().readonly = true;
    return f;
}
// an id for rows that share theirs with a sibling: the second and later ones are counted
inline auto counted(const char* attribute) {
    return [attribute](const pugi::xml_node& n) {
        const std::string_view id = n.attribute(attribute).value();
        int nth = 1;
        for (auto p = n.previous_sibling(n.name()); p; p = p.previous_sibling(n.name())) nth += id == p.attribute(attribute).value();
        return std::string(id) + (nth > 1 ? "." + std::to_string(nth) : "");
    };
}
// metres along the three axes, below `at`
inline void place(std::vector<Field>& to, const std::string& at, const char* help) {
    to.push_back(any("x", "X", (at + "/@x").c_str(), help, "m"));
    to.push_back(any("y", "Y", (at + "/@y").c_str(), help, "m"));
    to.push_back(any("z", "Z", (at + "/@z").c_str(), help, "m"));
}

}  // namespace x4::shapes
