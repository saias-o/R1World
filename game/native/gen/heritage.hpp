// Korean heritage compounds: the halls of a temple or a palace drawn as
// traditional buildings when OSM measures nothing about them.
//
// A Joseon palace hall or a Silla temple's corridor is usually mapped as a
// bare `building=yes`: the generic prior would draw it as a three-storey
// block of brick and render with a church's inferred steeple. Inside a
// compound that OSM marks as Korean heritage, or when the building itself is
// dated to a Korean dynasty, it takes the Atlas style `kr.heritage` (South)
// or `kp.heritage` (North) instead: one storey of posts and lattice under a
// tiled hip-gable roof, no steeple. Every tag still wins over the style, as
// over every prior (PLAN §3 I5); docs/KOREA_UPDATE.md.
#pragma once

#include "osm.hpp"

#include <string>
#include <vector>

namespace r1 {

// The Atlas style for a country's heritage halls, or empty outside Korea.
std::string heritageStyleKey(const std::string& country);

// A closed area that makes its buildings heritage halls: a Buddhist or
// Confucian place of worship, or a historic site dated to Korea.
bool heritageCompound(const Tags& tags);

// A building OSM itself dates to a Korean dynasty or architecture.
bool datedKoreanBuilding(const Tags& tags);

// Tags `r1:residential` with the country's heritage style on every building
// of `buildings` that is dated, or stands inside one of `areas` that is a
// compound, unless it already has a style or is plainly modern (apartments,
// offices, more than three mapped storeys). Returns how many were styled.
size_t applyHeritageStyles(std::vector<OsmWay>& buildings, const std::vector<OsmWay>& areas,
                           const std::string& country);

}  // namespace r1
