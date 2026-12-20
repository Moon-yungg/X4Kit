#pragma once
#include <stdexcept>
#include <string>

namespace x4 {

// every parser and loader reports bad input with this; never crash or over-allocate on hostile data
struct Error : std::runtime_error {
    using std::runtime_error::runtime_error;
};

}  // namespace x4
