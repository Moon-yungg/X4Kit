#include <exception>
#include <string_view>

#include "check.h"

int main(int argc, char** argv) {
    std::string only = argc > 1 ? argv[1] : "";
    int ran = 0;
    for (auto& c : t::cases()) {
        if (std::string_view(c.name).find(only) == std::string_view::npos) continue;  // (a name or a part of it)
        ++ran;
        int before = t::failures();
        try {
            c.fn();
        } catch (const std::exception& e) {
            ++t::failures();
            std::cerr << c.name << ": unexpected exception: " << e.what() << "\n";
        }
        if (t::failures() != before) std::cerr << "FAILED " << c.name << "\n";
    }
    std::cerr << ran << " tests, " << t::failures() << " failures\n";
    return t::failures() ? 1 : 0;
}
