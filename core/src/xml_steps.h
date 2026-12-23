#pragma once
// Steps of selectors for a document that is being changed (xml_diff.cpp): how many siblings share an attribute's value is
// kept per parent instead of counted for each step, which costs a list of 10,000 changed elements seconds.
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <pugixml.hpp>

namespace x4 {

class SiblingCounts {
public:
    struct Named {  // the children of one name
        std::size_t count = 0;
        std::unordered_map<std::string, std::unordered_map<std::string, std::size_t>> values;  // attribute -> value -> how many
        std::size_t with(const std::string& attribute, const std::string& value) const;
    };
    // null for a short list, which is counted as quickly as looked up
    const Named* of(const pugi::xml_node& parent, const std::string& name);

    // every change to the document says so: an element after it came in and before it goes out, an attribute after it got
    // a value and before it loses it
    void in(const pugi::xml_node& n) { change(n, 1); }
    void out(const pugi::xml_node& n);
    void in(const pugi::xml_node& n, const char* attribute) { change(n, attribute, 1); }
    void out(const pugi::xml_node& n, const char* attribute) { change(n, attribute, -1); }

private:
    void change(const pugi::xml_node& n, int by);
    void change(const pugi::xml_node& n, const char* attribute, int by);
    void forget(const pugi::xml_node& n);  // the element's memory may be another's soon
    std::unordered_map<const void*, std::unordered_map<std::string, Named>> parents_;
};

// anchor_step (x4/xml.h) with the counts kept in `counts`
std::string anchor_step(const pugi::xml_node& n, const std::vector<std::string>& keys, SiblingCounts& counts);

}  // namespace x4
