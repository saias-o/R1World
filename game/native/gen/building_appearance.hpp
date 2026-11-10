#pragma once

#include "palette.hpp"

namespace r1 {

// Observations override regional priors. Colour tags describe an appearance,
// not a radiometric measurement; the conversion is recorded as an estimate.
struct BuildingAppearance {
    Swatch wall, roof;
    std::string wallMaterialSource, wallColourSource, roofMaterialSource, roofColourSource;
    bool curtainWall = false;
    nlohmann::json json(int64_t id) const;
};

BuildingAppearance buildingAppearance(const Tags& tags, int64_t id,
                                     const Swatch& wall, const Swatch& roof);

} // namespace r1
