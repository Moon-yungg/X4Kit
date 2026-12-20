#include <exception>

#include "check.h"

int main(int argc, char** argv) {
    std::string only = argc > 1 ? argv[1] : "";
    int ran = 0;
    for (auto& c : t::cases()) {
        if (!only.empty() && only != c.name) continue;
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
