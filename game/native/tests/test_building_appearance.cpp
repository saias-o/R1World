#include "check.hpp"
#include "gen/building_appearance.hpp"
#include "gen/buildings.hpp"
#include <set>

using namespace r1;

TEST(BuildingAppearance, observations_override_the_region_and_keep_their_provenance) {
    const auto& profile=profileByKey("CHAMONIX");
    const auto a=buildingAppearance({{"building:material","brick"},{"building:colour","#804020"},
        {"roof:material","slate"},{"roof:colour","#808080"}},1,profile.walls.front(),profile.roofs.front());
    CHECK(wallFamily(a.wall.name)=="brick_red");CHECK(roofFamily(a.roof.name)=="slate");
    NEAR(a.wall.color[0],.2158605001,1e-9);NEAR(a.wall.color[1],.0512694584,1e-9);
    NEAR(a.roof.color[0],.2158605001,1e-9);
    CHECK(a.wallMaterialSource=="observed:building:material");
    CHECK(a.wallColourSource.find("albedo-estimated")!=std::string::npos);
    CHECK(a.json(1)["wall"]["materialSource"]==a.wallMaterialSource);
    const auto b=buildingAppearance({{"building:material","brick"},{"building:colour","#804020"}},987,
                                    profile.walls.front(),profile.roofs.front());
    CHECK(a.wall.color==b.wall.color); // measured appearance is not randomized
}

TEST(BuildingAppearance, unknown_observations_are_explicit_and_never_turn_black) {
    const auto& p=profileByKey("PARIS");
    const auto a=buildingAppearance({{"building:material","unobtainium"},{"building:colour","red;white"}},
                                    42,p.walls.front(),p.roofs.front());
    CHECK(a.wallMaterialSource=="unsupported:building:material=unobtainium");
    CHECK(a.wallColourSource=="unsupported:building:colour=red;white");
    CHECK(a.wall.color==p.walls.front().color);
}

TEST(BuildingAppearance, inferred_variation_is_small_stable_and_uses_the_same_surface) {
    const auto& p=profileByKey("PARIS");
    std::set<std::array<double,3>> colours;
    for(int64_t id=1;id<=40;++id) {
        const auto a=buildingAppearance({},id,p.walls.front(),p.roofs.front());
        CHECK(a.wall.color==buildingAppearance({},id,p.walls.front(),p.roofs.front()).wall.color);
        CHECK(wallFamily(a.wall.name)==wallFamily(p.walls.front().name));
        for(int i=0;i<3;++i)CHECK(std::abs(a.wall.color[i]-p.walls.front().color[i])<=p.walls.front().color[i]*.050001);
        colours.insert(a.wall.color);
    }
    CHECK(colours.size()==5);
}

TEST(BuildingAppearance, glass_is_a_smooth_dielectric_and_not_a_concrete_window_sheet) {
    const auto& p=profileByKey("PARIS");
    const auto a=buildingAppearance({{"building:material","glass"}},4,p.walls.front(),p.roofs.front());
    CHECK(a.curtainWall);CHECK(wallFamily(a.wall.name)=="glazing");
    const auto material=solidWallMaterial(a.wall,true);
    CHECK(material.baseColorTexture.empty());CHECK(material.metallic==0.);
    CHECK(material.roughness<=.12&&material.environmentReflection>0.);
}

TEST(BuildingAppearance, modelled_masonry_never_samples_a_window_sheet) {
    const auto& p=profileByKey("PARIS");
    for(const auto& s:p.walls) {
        const auto solid=solidWallMaterial(s,true);
        CHECK(!solid.baseColorTexture.empty());
        CHECK(solid.baseColorTexture.find("and_window")==std::string::npos);
        CHECK(solid.parallaxDepth==0.);CHECK(solid.environmentReflection==0.);
        CHECK(solid.variation[0]==0.); // straight masonry joints stay straight
    }
}
