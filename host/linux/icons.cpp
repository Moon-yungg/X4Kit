// files.icon on Linux: the window's side answers it from the desktop's icon theme (linux/main.cjs); without a window there is none
#include "backend.h"

namespace x4host {

nlohmann::json file_icon(const std::string&, bool) { return nullptr; }

}  // namespace x4host
