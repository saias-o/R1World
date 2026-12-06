// Korean heritage compounds (gen/heritage.cpp): the buildings of a temple or
// palace compound, or dated to a Korean dynasty, take the country's heritage
// style; nothing else does, and nothing outside Korea.
#include "check.hpp"

#include "gen/heritage.hpp"

using namespace r1;

namespace {
OsmWay area(int64_t id, double x0, double y0, double x1, double y1, Tags tags) {
    OsmWay w;
    w.id = id;
    w.points = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}, {x0, y0}};
    w.tags = std::move(tags);
    return w;
}
}  // namespace

TEST(Heritage, a_compound_or_a_date_makes_a_hall) {
    CHECK(heritageCompound({{"amenity", "place_of_worship"}, {"religion", "buddhist"}}));
    CHECK(heritageCompound({{"historic", "yes"}, {"historic:period", "silla"}}));
    CHECK(!heritageCompound({{"amenity", "place_of_worship"}, {"religion", "christian"}}));
    CHECK(!heritageCompound({{"landuse", "residential"}}));
    CHECK(datedKoreanBuilding({{"building", "yes"}, {"building:architecture", "joseon"}}));
    CHECK(datedKoreanBuilding({{"building", "gatehouse"}, {"historic:civilization", "korean"}}));
    CHECK(!datedKoreanBuilding({{"building", "yes"}}));
    CHECK(heritageStyleKey("KR") == "kr.heritage" && heritageStyleKey("KP") == "kp.heritage");
    CHECK(heritageStyleKey("JP").empty());
}

TEST(Heritage, only_the_compounds_halls_take_the_style) {
    const std::vector<OsmWay> areas = {area(1, 0.0, 0.0, 0.01, 0.01, {{"amenity", "place_of_worship"},
                                                                     {"religion", "buddhist"}})};
    std::vector<OsmWay> buildings = {
        area(10, 0.004, 0.004, 0.005, 0.005, {{"building", "yes"}}),          // a corridor in the temple
        area(11, 0.02, 0.02, 0.021, 0.021, {{"building", "yes"}}),            // a house outside
        area(12, 0.006, 0.006, 0.007, 0.007, {{"building", "apartments"}}),   // modern, inside
        area(13, 0.002, 0.007, 0.003, 0.008, {{"building", "yes"}, {"building:levels", "6"}}),
        area(14, 0.03, 0.03, 0.031, 0.031, {{"building", "yes"}, {"historic:period", "joseon"}}),
        area(15, 0.008, 0.002, 0.009, 0.003, {{"building", "yes"}, {"r1:residential", "kr.village"}}),
    };
    CHECK(applyHeritageStyles(buildings, areas, "KR") == 2);
    CHECK(tagOr(buildings[0].tags, "r1:residential") == "kr.heritage");
    CHECK(!has(buildings[1].tags, "r1:residential"));
    CHECK(!has(buildings[2].tags, "r1:residential"));
    CHECK(!has(buildings[3].tags, "r1:residential"));
    CHECK(tagOr(buildings[4].tags, "r1:residential") == "kr.heritage");
    CHECK(tagOr(buildings[5].tags, "r1:residential") == "kr.village");
    std::vector<OsmWay> elsewhere = {area(20, 0.004, 0.004, 0.005, 0.005, {{"building", "yes"}})};
    CHECK(applyHeritageStyles(elsewhere, areas, "JP") == 0);
    CHECK(!has(elsewhere[0].tags, "r1:residential"));
}
