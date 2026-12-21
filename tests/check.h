#pragma once
// a minimal test harness: no framework, CHECK records failures and the runner counts them
#include <functional>
#include <iostream>
#include <string>
#include <vector>

namespace t {

inline int& failures() {
    static int n = 0;
    return n;
}

struct Case {
    const char* name;
    std::function<void()> fn;
};

inline std::vector<Case>& cases() {
    static std::vector<Case> v;
    return v;
}

struct Register {
    Register(const char* name, std::function<void()> fn) { cases().push_back({name, std::move(fn)}); }
};

}  // namespace t

#define T_CAT2(a, b) a##b
#define T_CAT(a, b) T_CAT2(a, b)
#define TEST(name)                                                       \
    static void name();                                                  \
    static t::Register T_CAT(reg_, name)(#name, name);                   \
    static void name()

#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            ++t::failures();                                                             \
            std::cerr << __FILE__ << ":" << __LINE__ << ": CHECK(" #cond ") failed\n";  \
        }                                                                                \
    } while (0)

#define CHECK_EQ(a, b)                                                                                          \
    do {                                                                                                        \
        const auto va_ = (a);  /* a copy: (a) may be a part of a temporary */                                                                                       \
        const auto vb_ = (b);                                                                                       \
        if (!(va_ == vb_)) {                                                                                    \
            ++t::failures();                                                                                    \
            std::cerr << __FILE__ << ":" << __LINE__ << ": CHECK_EQ(" #a ", " #b ") failed:\n  " << va_ << "\n  " \
                      << vb_ << "\n";                                                                           \
        }                                                                                                       \
    } while (0)

#define CHECK_THROWS(expr)                                                                         \
    do {                                                                                           \
        bool thrown_ = false;                                                                      \
        try {                                                                                      \
            (void)(expr);                                                                          \
        } catch (...) {                                                                            \
            thrown_ = true;                                                                        \
        }                                                                                          \
        if (!thrown_) {                                                                            \
            ++t::failures();                                                                       \
            std::cerr << __FILE__ << ":" << __LINE__ << ": CHECK_THROWS(" #expr ") did not throw\n"; \
        }                                                                                          \
    } while (0)
