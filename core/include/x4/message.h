#pragma once
// A sentence for the user that the page shows in their language: an English text with %1, %2 (the key of the
// translation catalogs, marked L("...") where it is written) and what goes into it. The CLI prints it in English.
#include <string>
#include <vector>

#include "x4/error.h"

namespace x4 {

struct Message {
    std::string text;
    std::vector<std::string> args;
    std::string str() const {
        std::string out;
        for (std::size_t i = 0; i < text.size(); ++i) {
            const std::size_t n = text[i] == '%' && i + 1 < text.size() ? static_cast<std::size_t>(text[i + 1] - '1') : args.size();
            if (n < args.size()) out += args[n], ++i;
            else out += text[i];
        }
        return out;
    }
};

// an error the user can do something about
struct MessageError : Error {
    explicit MessageError(Message m) : Error(m.str()), message(std::move(m)) {}
    Message message;
};

}  // namespace x4
