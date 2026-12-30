// x4kit-tests [part of a name] [--part K/N] [--times]
//   --part K/N   only every Nth test, from the Kth on: N of these side by side run each test once (tests/CMakeLists.txt)
//   --times      what each test took, the longest last
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <random>
#include <string_view>
#include <utility>

#include "check.h"

namespace {

// Several tests write under fixed names: each run gets a temporary folder of its own, so that runs side by side do not meet
struct OwnTemp {
    std::filesystem::path root;
    OwnTemp() {
        std::random_device random;
        root = std::filesystem::temp_directory_path() / ("x4kit-tests-" + std::to_string(random()) + "-" + std::to_string(random()));
        std::filesystem::create_directories(root);
        const auto text = root.string();
#ifdef _WIN32
        _putenv_s("TMP", text.c_str());
        _putenv_s("TEMP", text.c_str());
#else
        setenv("TMPDIR", text.c_str(), 1);
#endif
    }
    ~OwnTemp() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
};

}  // namespace

int main(int argc, char** argv) {
    std::string only;
    int part = 1, parts = 1;
    bool times = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view a = argv[i];
        if (a == "--times") times = true;
        else if (a == "--part") {
            char rest = 0;
            if (++i == argc || std::sscanf(argv[i], "%d/%d%c", &part, &parts, &rest) != 2 || part < 1 || part > parts) {
                std::cerr << "--part K/N, with K from 1 to N\n";
                return 2;
            }
        } else only = a;
    }
    const OwnTemp temp;
    std::vector<std::pair<double, const char*>> took;
    int ran = 0, met = 0;
    for (auto& c : t::cases()) {
        if (std::string_view(c.name).find(only) == std::string_view::npos) continue;  // (a name or a part of it)
        if (met++ % parts != part - 1) continue;
        ++ran;
        int before = t::failures();
        const auto start = std::chrono::steady_clock::now();
        try {
            c.fn();
        } catch (const std::exception& e) {
            ++t::failures();
            std::cerr << c.name << ": unexpected exception: " << e.what() << "\n";
        }
        took.emplace_back(std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(), c.name);
        if (t::failures() != before) std::cerr << "FAILED " << c.name << "\n";
    }
    if (times) {
        std::sort(took.begin(), took.end());
        for (auto& [seconds, name] : took) std::fprintf(stderr, "%7.2f s  %s\n", seconds, name);
    }
    std::cerr << ran << " tests, " << t::failures() << " failures\n";
    return t::failures() ? 1 : 0;
}
