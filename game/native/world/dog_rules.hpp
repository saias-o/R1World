#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstddef>

namespace r1::dogs {
inline constexpr size_t kCompanions = 6, kPerTile = 3;
inline constexpr double kSide = .65, kAhead = .12, kWaitGap = 1.05;
inline constexpr double kPetReach = .75, kPetSeconds = 2.4;
inline constexpr double kLeadLength = 1.65;
inline constexpr const char* kSpecies = "domestic_dog";
inline constexpr const char* kCompanionModel = "wolfhound";

inline uint64_t mix(uint64_t n) {
    n += 0x9E3779B97F4A7C15ull;
    n = (n ^ (n >> 30)) * 0xBF58476D1CE4E5B9ull;
    n = (n ^ (n >> 27)) * 0x94D049BB133111EBull;
    return n ^ (n >> 31);
}
// Stable ownership per urban crowd slot, including after a tile is reloaded.
inline bool owner(uint64_t tile, size_t slot) { return mix(tile ^ mix(slot)) % 100 < 18; }
inline bool pettable(double horizontal, double vertical, double facing, bool clear) {
    return horizontal <= kPetReach && std::abs(vertical) < .85 && facing > .15 && clear;
}
inline double stroke(double seconds) { return .045 * std::sin(seconds * 10.); }
} // namespace r1::dogs
