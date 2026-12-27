#pragma once
// Own landing pads for ships (x4/ship.h, OwnKind::Pad; docs/MODELS.md, "Landing pads"): a dock area with the bays of a
// template in it, or with one bay of its own that draws nothing (ShipImportOptions::bare)
#include <array>
#include <optional>
#include <string>
#include <vector>

#include <pugixml.hpp>

#include "x4/ship.h"

namespace x4 {

class GameFs;
class AssetIndex;

bool bare_pad(const ShipTemplate& like, const ShipImportOptions& options);
// the bays a dock area's macro hangs in its component, and of a single one its points: where ships stand, come from and leave to
void read_pad_bays(const GameFs& fs, const AssetIndex& index, const pugi::xml_node& component, ShipTemplate& like);
// where the ground of a model lies at the landing place, the model scaled and moved: the lowest level a ship has room above
std::optional<float> pad_ground(const Mesh& model, const ShipTemplate& like, float scale = 1, const std::array<float, 3>& move = {});
// a bare pad's points for the fitted model: the options' own, else the template's, moved up or down onto the model's ground
void settle_pad(ShipFit& fit, const ShipTemplate& like, const ShipImportOptions& options);
std::vector<Message> pad_checks(const ShipFit& fit, const ShipTemplate& like);

// a bare pad: its component without the template's parts; the hull `hull` ("": none) as another component's part
void build_bare_pad(pugi::xml_node component, const ShipTemplate& like, const std::string& name, const std::string& hull);
// its bay: only the points, and one part nobody sees; returns that part to be filled
pugi::xml_node build_bare_bay(pugi::xml_node component, const ShipTemplate& like, const ShipFit& fit, const std::string& name, const std::string& geometry);
void build_bare_bay_macro(pugi::xml_node macro, const std::string& name, const std::string& component, bool hovering);

}  // namespace x4
