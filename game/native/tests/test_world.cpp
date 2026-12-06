// The ground, the streets, the sea and what stands on them, then a whole tile.
#include "check.hpp"
#include "atomic_file.hpp"

#include "gen/buildings.hpp"
#include "gen/clip.hpp"
#include "gen/cook.hpp"
#include "gen/harbours.hpp"
#include "gen/landmarks.hpp"
#include "gen/relief.hpp"
#include "gen/scatter.hpp"
#include "gen/sea.hpp"
#include "gen/service.hpp"
#include "gen/sources.hpp"
#include "gen/streets.hpp"
#include "gen/roadside.hpp"
#include "gen/terrain.hpp"
#include "gen/waterways.hpp"

#include <filesystem>
#include <fstream>
#include <future>
#include <mutex>
#include <set>
#include <thread>

using namespace r1;
namespace fs = std::filesystem;

namespace {
OsmWay way(int64_t id, std::vector<P2> points, Tags tags) { return OsmWay{id, std::move(points), std::move(tags)}; }
bool exists(const std::string& projectPath) { return fs::exists(r1test::gameRoot() + "/" + projectPath); }

// A flat 220 m box on the equator whose north edge is 20 m higher.
struct Slope {
    Anchor anchor = Anchor::at(0, 0);
    ElevationGrid grid{{-0.001, -0.001, 0.001, 0.001}, 2, {0.0, 0.0, 20.0, 20.0}};
    OsmWay road = way(1, {{-0.0005, 0.0}, {0.0005, 0.0}}, {{"highway", "residential"}, {"width", "6"}, {"sidewalk", "both"}});
    StreetOutput streets(const std::vector<OsmWay>& roads, const std::vector<OsmNode>& features = {}) {
        return buildStreets(roads, features, grid, anchor, {});
    }
};
const MeshPart* part(const std::vector<MeshPart>& parts, const std::string& name) {
    for (const auto& p : parts) if (p.name == name) return &p;
    return nullptr;
}
double area(const Mesh& m) {
    double total = 0;
    for (size_t i = 0; i + 2 < m.indices.size(); i += 3) {
        const P3 a = m.positions[m.indices[i]], b = m.positions[m.indices[i + 1]], c = m.positions[m.indices[i + 2]];
        total += std::abs((b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x)) / 2;
    }
    return total;
}
bool covers(const Mesh& mesh, P2 p) {
    auto cross = [](P2 a, P2 b, P2 q) { return (b.x - a.x) * (q.y - a.y) - (b.y - a.y) * (q.x - a.x); };
    for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const P3 a = mesh.positions[mesh.indices[i]], b = mesh.positions[mesh.indices[i + 1]], c = mesh.positions[mesh.indices[i + 2]];
        const P2 aa{a.x, a.z}, bb{b.x, b.z}, cc{c.x, c.z};
        const double ab = cross(aa, bb, p), bc = cross(bb, cc, p), ca = cross(cc, aa, p);
        if ((ab >= -1e-7 && bc >= -1e-7 && ca >= -1e-7) || (ab <= 1e-7 && bc <= 1e-7 && ca <= 1e-7)) return true;
    }
    return false;
}
}  // namespace

// ── the ground ──────────────────────────────────────────────────────────────

TEST(Ground, water_beats_everything_it_sits_inside) {
    const Landcover cover({way(1, {{0, 0}, {1, 0}, {1, 1}, {0, 1}, {0, 0}}, {{"landuse", "forest"}}),
                           way(2, {{0.4, 0.4}, {0.6, 0.4}, {0.6, 0.6}, {0.4, 0.6}, {0.4, 0.4}}, {{"natural", "water"}})});
    CHECK(*cover.at(0.5, 0.5) == "water");
    CHECK(*cover.at(0.1, 0.1) == "forest");
    CHECK(cover.at(2, 2) == nullptr);
}
TEST(Ground, a_way_that_says_nothing_about_the_ground_is_not_ground) {
    CHECK(classifyWay({{"building", "yes"}}).empty());
    CHECK(classifyWay({{"leisure", "park"}}) == "grass");
}
TEST(Ground, every_class_is_a_plausible_albedo) {
    // CLAUDE.md rule 2: above ~0.35 a sunlit ground saturates. Only ice and snow may.
    for (const auto& c : palette().groundClasses)
        for (double v : c.swatch.color)
            CHECK_MSG(v <= (c.name == "glacier" ? 0.9 : 0.45), c.name << " " << v);
    for (const auto& p : palette().profiles)
        for (double v : p.ground.color) CHECK_MSG(v <= 0.45, p.key << " ground " << v);
}
TEST(Ground, partitioning_the_terrain_creates_no_vertices) {
    const ElevationGrid grid{{0, 0, 0.005, 0.0076}, 2, {10, 12, 30, 25}};
    const Anchor anchor = Anchor::at(0.0038, 0.0025);
    const auto one = buildTerrain(grid.bounds, grid, anchor, nullptr, nullptr);
    const auto split = buildTerrain(grid.bounds, grid, anchor, [](double x, double) { return x < 0.003 ? "a" : "b"; }, nullptr);
    size_t whole = 0, parts = 0;
    for (const auto& [n, m] : one) whole += m.vertexCount();
    for (const auto& [n, m] : split) parts += m.vertexCount();
    CHECK(split.size() == 2);
    CHECK_MSG(parts <= whole + 2 * kTerrainMeshSize * 2, parts << " vs " << whole);
}

// ── surfaces ────────────────────────────────────────────────────────────────

TEST(Surfaces, every_family_is_on_disk) {
    for (auto it = palette().surfaces["families"].begin(); it != palette().surfaces["families"].end(); ++it)
        for (const char* k : {"albedo", "normal", "mr"}) CHECK_MSG(exists(it.value()[k].get<std::string>()), it.key());
}
TEST(Surfaces, every_ground_class_in_every_climate_has_a_material) {
    for (const auto& c : palette().groundClasses)
        for (const char* climate : {"tropical", "arid", "mediterranean", "temperate", "boreal", "polar"})
            if (c.name != "water") CHECK_MSG(groundFamily(c.name, "Ground, temperate", climate).has_value(), c.name << " " << climate);
}
TEST(Surfaces, the_snowline_falls_with_latitude) {
    CHECK(snowline(10) == 5500 && snowline(46) > 2500 && snowline(46) < 3000 && snowline(75) == 0);
    CHECK(coldSuffix(46, 3200, "temperate") == "@snow" && coldSuffix(46, 2600, "temperate") == "@frost");
    CHECK(climateAt("temperate", 60) == "boreal" && climateAt("arid", 70) == "polar");
}
TEST(Surfaces, the_rendered_mean_is_the_palette_albedo) {
    const Material m = surfaceMaterial("Asphalt", {0.10, 0.11, 0.12}, 0.9, std::string("asphalt"));
    const double level = palette().surfaces["families"]["asphalt"]["level"];
    NEAR(m.color[0] * level, 0.10, 1e-12);
    CHECK(!m.baseColorTexture.empty() && !m.normalTexture.empty());
}
TEST(Surfaces, materials_are_what_their_names_say) {
    CHECK(wallFamily("Red brick") == "brick_red" && wallFamily("Pierre de taille, cream") == "stone");
    CHECK(roofFamily("Ardoise, blue-black") == "slate" && roofFamily("Zinc, grey") == "metal_seam");
}

// ── streets ─────────────────────────────────────────────────────────────────

TEST(Streets, explicit_absence_prevents_a_sidewalk) {
    Slope s;
    for (const char* v : {"no", "none", "separate"}) {
        const auto out = s.streets({way(2, s.road.points, {{"highway", "residential"}, {"sidewalk", v}})});
        CHECK(!part(out.parts, "Sidewalks"));
    }
    CHECK(roadWidth({{"highway", "primary"}, {"width", "4.2"}}) == 4.2);
}
TEST(Streets, countryside_has_soft_edges_and_surveyed_sidewalks_still_win) {
    Slope s;
    const Tags rural{{"highway","tertiary"},{"r1:roadside","rural"},{"width","6"}};
    auto out = s.streets({way(3,s.road.points,rural)});
    CHECK(!part(out.parts,"Sidewalks") && !part(out.parts,"Kerbs"));
    const auto* gravel = part(out.parts,"Rural gravel shoulders");
    const auto* grass = part(out.parts,"Rural grass verges");
    CHECK(gravel && grass);
    for (const auto* p : {gravel,grass}) {
        CHECK(!p->material.baseColorTexture.empty());
        for (const auto& v : p->mesh.positions) CHECK(std::abs(v.z) >= 2.99);
    }
    NEAR(out.stats["sidewalkAreaM2"].get<double>(),0,1e-9);
    auto tagged = rural; tagged["sidewalk:right"] = "yes";
    out = s.streets({way(3,s.road.points,tagged)});
    CHECK(part(out.parts,"Sidewalks") && part(out.parts,"Kerbs"));
    CHECK(out.stats["softRoadSidesInferred"] == 1);
    CHECK(sidewalkSides({{"highway","tertiary"},{"sidewalk:both","separate"}}).empty());
}
TEST(Streets, frontage_inference_distinguishes_villages_from_open_country) {
    Slope s;
    s.road.tags = {{"highway","tertiary"}};
    auto roads = contextualRoads({s.road},{},s.anchor);
    for (const auto& r : roads) CHECK(sidewalkSides(r.tags).empty());
    std::vector<OsmWay> houses;
    for (int i = 0; i < 12; ++i) {
        const double x = -.0004 + i*.00007;
        houses.push_back(way(100+i,{{x,.0001},{x+.00005,.0001},{x+.00005,.0002},{x,.0002},{x,.0001}},
                             {{"building","house"}}));
    }
    roads = contextualRoads({s.road},houses,s.anchor);
    bool village = false;
    for (const auto& r : roads) village |= !sidewalkSides(r.tags).empty();
    CHECK(village);
    s.road.tags["sidewalk"] = "no";
    for (const auto& r : contextualRoads({s.road},houses,s.anchor)) CHECK(sidewalkSides(r.tags).empty());
}
TEST(Streets, arid_roads_do_not_gain_green_lawns) {
    Slope s;
    s.anchor=Anchor::at(20,25);
    s.grid.bounds={24.999,19.999,25.001,20.001};
    s.road.points={{19.9995,25},{20.0005,25}};
    s.road.tags={{"highway","tertiary"},{"r1:roadside","rural"}};
    const auto out=s.streets({s.road});
    CHECK(!part(out.parts,"Rural grass verges"));
    CHECK(part(out.parts,"Rural gravel shoulders"));
}
TEST(Streets, no_roads_is_valid_empty_street_geometry) {
    Slope s;
    const auto out = s.streets({});
    CHECK(out.parts.empty() && out.stats["carriagewayAreaM2"] == 0);
}
TEST(Streets, one_surface_alone_has_no_kerbs) {
    Slope s;
    CHECK(s.streets({way(2, s.road.points, {{"highway", "footway"}})}).parts.size() == 1);
    CHECK(s.streets({way(2, s.road.points, {{"highway", "residential"}, {"sidewalk", "no"}})}).parts.size() == 1);
}
TEST(Streets, grade_separated_roads_are_counted_not_drawn) {
    Slope s;
    const auto out = s.streets({way(2, s.road.points, {{"highway", "primary"}, {"bridge", "yes"}})});
    CHECK(out.parts.empty() && out.stats["unsupportedGradeSeparatedWays"] == 1);
}
TEST(Streets, the_road_and_its_kerbs_follow_the_terrain_it_crosses) {
    Slope s;
    const auto out = s.streets({s.road});
    const MeshPart* road = part(out.parts, "Carriageway");
    const MeshPart* kerb = part(out.parts, "Kerbs");
    CHECK(road && kerb && !kerb->mesh.empty());
    double low = 1e300, high = -1e300;
    for (const P3& p : road->mesh.positions) {
        low = std::min(low, p.y); high = std::max(high, p.y);
        const P3 g = s.anchor.toGeodetic(p.x, 0, p.z);
        NEAR(p.y, groundPoint(g.x, g.y, s.grid, s.anchor).y + 0.06, 1e-4);
    }
    CHECK(high - low > 0.4);
}
TEST(Streets, the_carriageway_covers_its_width_and_nothing_more) {
    Slope s;
    const auto out = s.streets({s.road});
    // 111 m long, 6 m wide: the drawn surface is what the strip is.
    NEAR(area(part(out.parts, "Carriageway")->mesh), out.stats["carriagewayAreaM2"].get<double>(), 1.0);
    NEAR(out.stats["carriagewayAreaM2"].get<double>(), 111.3 * 6, 5.0);
}
TEST(Streets, sharp_bend_has_continuous_carriageway_and_sidewalk_edges) {
    Slope s;
    for (const auto& axis : {std::vector<P2>{{-25, 0}, {0, 0}, {0, 25}},
                             std::vector<P2>{{-25, 0}, {0, 0}, {-18, 12}}}) {
        std::vector<P2> geographic;
        for (P2 p : axis) {
            const P3 g = s.anchor.toGeodetic(p.x, 0, p.y);
            geographic.push_back({g.x, g.y});
        }
        const auto out = s.streets({way(2, geographic, {{"highway", "residential"}, {"width", "6"},
                                                           {"sidewalk", "both"}, {"sidewalk:width", "2"}})});
        const MeshPart* road = part(out.parts, "Carriageway");
        const MeshPart* walk = part(out.parts, "Sidewalks");
        CHECK(road && walk);
        // Sample the outside arc of both a right-angle bend and a near hairpin.
        for (double angle : {-1.3, -0.9, -0.45, 0.0, 0.4}) {
            const P2 onRoad{2.5 * std::cos(angle), 2.5 * std::sin(angle)};
            const P2 onWalk{4.0 * std::cos(angle), 4.0 * std::sin(angle)};
            CHECK_MSG(covers(road->mesh, onRoad), "road at " << angle);
            CHECK_MSG(covers(walk->mesh, onWalk), "walk at " << angle);
        }
        NEAR(area(road->mesh), out.stats["carriagewayAreaM2"].get<double>(), 0.15);
        NEAR(area(walk->mesh), out.stats["sidewalkAreaM2"].get<double>(), 0.15);
    }
}
TEST(Streets, a_bend_cut_into_segments_or_ways_has_no_notch) {
    // The cook hands the streets one two-point way per segment: the bend of
    // the test above must stay whole, and so must one split between two ways.
    Slope s;
    auto geo = [&](P2 p) { const P3 g = s.anchor.toGeodetic(p.x, 0, p.y); return P2{g.x, g.y}; };
    const Tags tags{{"highway", "residential"}, {"width", "6"}, {"sidewalk", "both"}, {"sidewalk:width", "2"}};
    for (int64_t second : {2, 3}) {
        const auto out = s.streets({way(2, {geo({-25, 0}), geo({0, 0})}, tags), way(second, {geo({0, 0}), geo({0, 25})}, tags)});
        const MeshPart* road = part(out.parts, "Carriageway");
        const MeshPart* walk = part(out.parts, "Sidewalks");
        CHECK(road && walk);
        for (double angle : {-1.3, -0.9, -0.45, -0.1}) {
            CHECK_MSG(covers(road->mesh, {2.5 * std::cos(angle), 2.5 * std::sin(angle)}), "road at " << angle << ", way " << second);
            // A bend inside one way keeps its pavement round the outside too.
            if (second == 2) CHECK_MSG(covers(walk->mesh, {4.0 * std::cos(angle), 4.0 * std::sin(angle)}), "walk at " << angle);
        }
        // A free end stays square: nothing is laid past it.
        CHECK(!covers(road->mesh, {-26.0, 0.0}) && !covers(road->mesh, {0.0, 26.0}));
    }
}
TEST(Streets, a_street_crossing_the_tile_edge_is_laid_up_to_it) {
    // A diagonal street cut at the edge: its square end leaves a corner of
    // the tile to the neighbour, which does not lay outside itself.
    Slope s;
    const P3 corner = s.anchor.toEngine(s.grid.bounds.east, 0, 0);
    auto geo = [&](P2 p) { const P3 g = s.anchor.toGeodetic(p.x, 0, p.y); return P2{g.x, g.y}; };
    const Tags tags{{"highway", "primary"}, {"width", "10"}, {"sidewalk", "no"}};
    const auto out = s.streets({way(2, {geo({corner.x - 40, -40}), geo({corner.x + 40, 40})}, tags)});
    const MeshPart* road = part(out.parts, "Carriageway");
    CHECK(road);
    // Just inside the edge, on the far side of the axis from where it was cut.
    CHECK(covers(road->mesh, {corner.x - 0.3, 3.0}));
    CHECK(covers(road->mesh, {corner.x - 0.3, -3.0}));
    double east = -1e300;
    for (const P3& p : road->mesh.positions) east = std::max(east, p.x);
    CHECK(east < corner.x + 0.01);
}
TEST(Streets, the_ground_they_cover_is_said) {
    Slope s;
    const auto out = s.streets({s.road});
    CHECK(clip::contains(out.ground, P2{0, 0}) && clip::contains(out.ground, P2{0, 4.5}));
    CHECK(!clip::contains(out.ground, P2{0, 10}));
}
TEST(Streets,signal_stop_lines_use_the_same_positions_as_the_lane_controls) {
    Slope s;
    const GroundAt ground=[&](double lon,double lat){return s.anchor.toEngine(lon,lat,s.grid.sample(lon,lat));};
    const std::vector<OsmNode> signals{{42,0.0005,0,{{"highway","traffic_signals"}}}};
    const auto graph=buildLaneGraph({s.road},ground,0,0,0,signals);
    const auto out=buildStreets({s.road},signals,s.grid,s.anchor,{}, {},"FR",{},&graph);
    CHECK(out.stats["trafficStopLines"]==1);
    CHECK(out.stats["trafficMarkedLanes"].size()==1);
    const auto* markings=part(out.parts,"Traffic stop-line markings");
    CHECK(markings&&!markings->mesh.empty());
    const auto& centre=graph["controls"][0]["stopPosition"];
    const double x=centre[0],z=centre[2];
    for(const auto& v:markings->mesh.positions) {
        CHECK(std::abs(v.x-x)<.201);
        CHECK(std::abs(v.z-z)<1.501);
    }
}
TEST(Streets, a_zebra_needs_a_surveyed_marking) {
    Slope s;
    for (const auto& [marking, expected] : std::vector<std::pair<std::string, int>>{{"zebra", 1}, {"no", 0}, {"yes", 0}}) {
        const auto out = s.streets({s.road}, {OsmNode{2, 0, 0, {{"highway", "crossing"}, {"crossing:markings", marking}}}});
        CHECK(out.stats["zebraCrossingsTagged"] == expected);
        CHECK(bool(part(out.parts, "Surveyed zebra crossings")) == bool(expected));
    }
}
TEST(Streets,an_off_carriageway_stop_line_is_not_advertised_as_drawn) {
    Slope s;
    const GroundAt ground=[&](double lon,double lat){return s.anchor.toEngine(lon,lat,s.grid.sample(lon,lat));};
    const std::vector<OsmNode> signals{{42,0.0005,0,{{"highway","traffic_signals"}}}};
    auto graph=buildLaneGraph({s.road},ground,0,0,0,signals);
    graph["controls"][0]["stopPosition"]={80,10,40};
    const auto out=buildStreets({s.road},signals,s.grid,s.anchor,{}, {},"FR",{},&graph);
    CHECK(out.stats["trafficStopLines"]==0);
    CHECK(out.stats["trafficMarkedLanes"].empty());
    CHECK(!part(out.parts,"Traffic stop-line markings"));
}
TEST(Streets, pavement_is_cut_out_of_building_footprints) {
    Slope s;
    const P3 a = s.anchor.toEngine(-0.0001, -0.00003), b = s.anchor.toEngine(0.0001, 0.00008);
    const Ring footprint{{a.x, a.z}, {b.x, a.z}, {b.x, b.z}, {a.x, b.z}};
    const auto with = buildStreets({s.road}, {}, s.grid, s.anchor, {footprint});
    const auto without = s.streets({s.road});
    CHECK(with.stats["sidewalkAreaM2"].get<double>() < without.stats["sidewalkAreaM2"].get<double>() - 10);
}
TEST(Streets, roadside_contours_match_the_rendered_carriageway) {
    Slope s;
    const auto out=s.streets({s.road});
    const auto* road=part(out.parts,"Carriageway");
    CHECK(road);
    NEAR(clip::area(out.carriageway),area(road->mesh),.02);
    CHECK(clip::contains(out.carriageway,P2{0,0}));
    CHECK(!clip::contains(out.carriageway,P2{0,4}));
    RoadSurface surface;
    for(const auto& path:out.carriageway)surface.contours.push_back(clip::kMetres.ring(path));
    const auto post=surface.roadside({0,1.5},{0,1},.45,40);
    CHECK(post);NEAR(post->y,3.45,.002);
    CHECK(!clip::contains(out.carriageway,*post));
    const auto* pavement=part(out.parts,"Sidewalks");
    CHECK(pavement&&covers(pavement->mesh,*post));
}
TEST(Streets, tile_clipping_does_not_create_a_roadside_edge) {
    Slope s;
    s.road.points={{-.002,0},{.002,0}};
    const auto out=s.streets({s.road});
    RoadSurface surface;
    for(const auto& path:out.carriageway)surface.contours.push_back(clip::kMetres.ring(path));
    CHECK(surface.contains({140,0}));
    CHECK(!surface.roadside({100,0},{1,0},.45,40));
}

TEST(Water, a_mapped_river_line_has_a_visible_width_without_mapped_banks) {
    const Anchor anchor = Anchor::at(2.35, 48.85);
    const P3 a = anchor.toGeodetic(-60, 0, 0), b = anchor.toGeodetic(60, 0, 0);
    const auto region = inlandWaterRegion({way(1, {{a.x, a.y}, {b.x, b.y}}, {{"waterway", "river"}})}, anchor);
    const auto intermittent=way(3,{{a.x,a.y},{b.x,b.y}},{{"waterway","river"},{"intermittent","yes"}});
    CHECK(inlandWaterRegion({intermittent},anchor,true).empty());
    CHECK(!intermittentChannelRegion({intermittent},anchor).empty());
    CHECK(!inlandWaterRegion({intermittent},anchor).empty());
    CHECK(!inlandWaterRegion({way(1, {{a.x,a.y},{b.x,b.y}},{{"waterway","river"}})},anchor,true).empty());
    CHECK(clip::contains(region, P2{0, 10}));
    CHECK(!clip::contains(region, P2{0, 19}));
    const auto measured = inlandWaterRegion({way(2, {{a.x, a.y}, {b.x, b.y}},
                                                 {{"waterway", "river"}, {"width", "80 m"}})}, anchor);
    CHECK(clip::contains(measured, P2{0, 35}));
    CHECK(!clip::contains(measured, P2{0, 45}));
}

TEST(Water, water_under_the_street_is_not_drawn) {
    // The canal under a boulevard, a culverted stream, a covered reservoir.
    const Anchor anchor = Anchor::at(2.35, 48.85);
    const P3 a = anchor.toGeodetic(-60, 0, 0), b = anchor.toGeodetic(60, 0, 0);
    for (const Tags& tags : {Tags{{"waterway", "canal"}, {"tunnel", "yes"}}, Tags{{"waterway", "stream"}, {"tunnel", "culvert"}},
                             Tags{{"waterway", "river"}, {"location", "underground"}}})
        CHECK(inlandWaterRegion({way(1, {{a.x, a.y}, {b.x, b.y}}, tags)}, anchor).empty());
    const P3 c = anchor.toGeodetic(-60, 0, -60), d = anchor.toGeodetic(60, 0, 60);
    const std::vector<P2> square{{c.x, c.y}, {d.x, c.y}, {d.x, d.y}, {c.x, d.y}, {c.x, c.y}};
    CHECK(!Landcover({way(3, square, {{"natural", "water"}, {"covered", "yes"}})}).at(2.35, 48.85));
    CHECK(Landcover({way(3, square, {{"natural", "water"}})}).at(2.35, 48.85));
}

// ── the sea ─────────────────────────────────────────────────────────────────

namespace {
const Bounds kBay{43.270, 6.630, 43.275, 6.640};
const double kMid = (kBay.south + kBay.north) / 2;
const OsmWay kCoast = way(1, {{6.620, kMid}, {6.650, kMid}}, {{"natural", "coastline"}});
}  // namespace

TEST(Sea, the_sea_is_right_of_the_coastline) {
    std::string how;
    const auto sea = seaGeometry({kCoast}, kBay, [](double, double) { return 5.0; }, how);
    CHECK(sea && how == "coastline");
    CHECK(sea->contains(6.635, kBay.south + 0.0005) && !sea->contains(6.635, kBay.north - 0.0005));
    OsmWay reversed = kCoast;
    std::reverse(reversed.points.begin(), reversed.points.end());
    CHECK(seaGeometry({reversed}, kBay, [](double, double) { return 5.0; }, how)->contains(6.635, kBay.north - 0.0005));
}
TEST(Sea, an_island_keeps_its_land) {
    std::string how;
    const auto sea = seaGeometry({way(3, {{6.633, 43.2715}, {6.637, 43.2715}, {6.637, 43.2735}, {6.633, 43.2735}, {6.633, 43.2715}},
                                      {{"natural", "coastline"}})},
                                 kBay, [](double, double) { return 0.0; }, how);
    CHECK(sea && !sea->contains(6.635, 43.2725) && sea->contains(6.631, 43.2705));
}
TEST(Sea, no_coastline_no_sea) {
    std::string how;
    CHECK(!seaGeometry({}, kBay, [](double, double) { return 0.0; }, how) && how == "no coastline");
}
TEST(Sea, cells_mark_the_sea_and_sink_its_floor) {
    std::string how;
    const auto sea = seaGeometry({kCoast}, kBay, [](double, double) { return 5.0; }, how);
    const Landcover none({});
    const Cells cells(kBay, 40, &*sea, none, [](double, double) { return -0.2; }, nullptr);
    CHECK(cells.hasSea() && cells.rows()[2][20] == '2' && cells.rows()[37][20] == '0');
    CHECK(cells.adjust(2, 20, 0.0) == -4.0 && cells.adjust(37, 20, -0.6) == 0.25);
}
TEST(Sea, mapped_water_at_sea_level_joins_the_sea) {
    std::string how;
    const auto sea = seaGeometry({kCoast}, kBay, [](double, double) { return 5.0; }, how);
    const Landcover dock({way(4, {{6.634, 43.2735}, {6.636, 43.2735}, {6.636, 43.2745}, {6.634, 43.2745}, {6.634, 43.2735}},
                              {{"natural", "water"}})});
    CHECK(Cells(kBay, 40, &*sea, dock, [](double, double) { return 1.0; }, nullptr).at(6.635, 43.274) == 2);
    CHECK(Cells(kBay, 40, &*sea, dock, [](double, double) { return 40.0; }, nullptr).at(6.635, 43.274) == 1);
}
TEST(Sea, every_hull_is_on_disk) {
    for (const BoatKind& b : palette().boats) CHECK_MSG(exists("assets/models/external/kenney_boats/" + b.model + ".glb"), b.model);
}
TEST(Sea, a_boat_node_faces_its_heading) {
    const BoatKind* speed = nullptr;
    for (const BoatKind& b : palette().boats) if (b.name == "speed_a") speed = &b;
    auto [nodes, manifest] = boatNodes({Berth{speed, 10.0, -5.0, {1.0, 0.0}, 3.0}}, Anchor::at(6.635, kMid));
    NEAR(manifest[0]["heading"].get<double>(), 90.0, 1e-6);
    const double angle = 2.0 * std::atan2(nodes[0]["transform"]["rotation"][1].get<double>(), nodes[0]["transform"]["rotation"][3].get<double>());
    NEAR(-std::sin(angle), 1.0, 1e-6);
    CHECK(nodes[0]["children"].size() == 2);  // hull and helm: never flattened
}
TEST(Sea, a_traced_lighthouse_stands_on_its_footprint) {
    const double d = 0.00008;
    const OsmNode n = tracedLighthouse(way(715849418, {{6.635 - d, kMid - d}, {6.635 + d, kMid - d}, {6.635 + d, kMid + d},
                                                       {6.635 - d, kMid + d}, {6.635 - d, kMid - d}},
                                           {{"building", "yes"}, {"man_made", "lighthouse"}, {"height", "52"}}));
    NEAR(n.lon, 6.635, 1e-9);
    CHECK(n.tags.at("man_made") == "lighthouse" && std::stod(n.tags.at("r1:radius")) > 8);
}

// ── props, plants, traffic ──────────────────────────────────────────────────

TEST(Props, no_region_plants_a_kit_tree) {
    // CLAUDE.md rule 1: the trees are the photoscanned ones, never a kit's.
    for (const auto& p : palette().profiles) for (const auto& stem : p.treeModels) CHECK(stem.find("kenney") == std::string::npos);
    for (const auto& k : palette().props)
        for (const auto& m : k.models) {
            CHECK_MSG(exists(m), m);
            if (k.name == "tree") CHECK(m.find("kenney") == std::string::npos);
        }
}
TEST(Props, a_share_of_zero_places_nothing_at_all) {
    std::vector<OsmNode> trees;
    for (int i = 0; i < 50; ++i) trees.push_back({i + 1, 0.0001 * i, 0, {{"natural", "tree"}}});
    std::vector<const OsmNode*> in;
    for (const auto& t : trees) in.push_back(&t);
    const auto out = planProps(in, [](double lon, double lat) { return P3{lon * 1e5, 0, lat * 1e5}; }, profileByKey("PARIS"), {});
    CHECK(out.nodes.empty());
}
TEST(Props, a_thousand_lamps_do_not_squeeze_out_five_benches) {
    std::vector<OsmNode> nodes;
    for (int i = 0; i < 1000; ++i) nodes.push_back({i + 1, 0.00001 * i, 0, {{"highway", "street_lamp"}}});
    for (int i = 0; i < 5; ++i) nodes.push_back({5000 + i, 0.00001 * i, 0.0001, {{"amenity", "bench"}}});
    std::vector<const OsmNode*> in;
    for (const auto& n : nodes) in.push_back(&n);
    const auto out = planProps(in, [](double lon, double lat) { return P3{lon * 1e5, 0, lat * 1e5}; }, profileByKey("PARIS"), {});
    CHECK(out.stats["byKind"]["bench"] == 5 && out.stats["placed"] == 260);
    CHECK(out.stats["droppedForBudget"] == 1005 - 260);
}
TEST(Props, a_bench_runs_parallel_to_the_street_and_faces_it) {
    const OsmNode bench{1, 0, 0, {{"amenity", "bench"}}};
    const auto bounds = modelBounds("assets/models/external/kenney_props/bench.glb");
    CHECK(bounds.high.x - bounds.low.x > bounds.high.z - bounds.low.z);
    for (P2 direction : {P2{1, 0}, P2{0, 1}, P2{.6, .8}, P2{-.8, .6}})
        for (double side : {-1., 1.})
            for (double order : {-1., 1.}) {
                const P3 position{-direction.y * side * 2., 0., direction.x * side * 2.};
                const Segment2 road{{-direction.x * order * 10., -direction.y * order * 10.},
                                    {direction.x * order * 10., direction.y * order * 10.}};
                const auto out = planProps({&bench}, [&](double, double) { return position; }, profileByKey("PARIS"), {road});
                CHECK(out.nodes.size() == 1);
                const auto& rotation = out.nodes[0]["transform"]["rotation"];
                const double yaw = 2 * std::atan2(rotation[1].get<double>(), rotation[3].get<double>());
                // Rotated local X (the bench's long edge) follows the road.
                NEAR(direction.x * -std::sin(yaw) - direction.y * std::cos(yaw), 0., 1e-9);
                // Local +Z faces the nearest point on the road, on either side
                // and regardless of the road's mapped direction.
                CHECK(-position.x * std::sin(yaw) - position.z * std::cos(yaw) > 0.);
            }
}
TEST(Nature, rural_roads_gain_trees_beyond_the_shoulder) {
    const Tile tile = tileAt(2.3522, 48.8566);
    const P2 centre = tile.center();
    const Anchor anchor = Anchor::at(centre.x, centre.y);
    OsmData osm;
    osm.country = "FR";
    osm.roads.push_back(way(99, {{centre.x - 0.001, centre.y}, {centre.x + 0.001, centre.y}},
                            {{"highway", "tertiary"}, {"width", "6"}}));
    const auto ground = [&](double lon, double lat) { return anchor.toEngine(lon, lat, 0); };
    const auto open = planNature(osm, tile, anchor, ground);
    CHECK(open.stats["bySource"]["inferred-rural-roadside"].get<int>() > 4);
    for (const auto& tree : open.nodes) {
        const auto& p = tree["transform"]["position"];
        CHECK(std::abs(p[2].get<double>()) > 3.7);  // beyond the 3 m half carriageway
    }
    osm.buildings.push_back(way(100, {{centre.x - 0.001, centre.y + 0.00017},
                                        {centre.x + 0.001, centre.y + 0.00017},
                                        {centre.x + 0.001, centre.y + 0.00022},
                                        {centre.x - 0.001, centre.y + 0.00022}}, {{"building", "yes"}}));
    const auto settled = planNature(osm, tile, anchor, ground);
    CHECK(settled.stats["trees"].get<int>() < open.stats["trees"].get<int>());
}
TEST(Nature, urban_trees_keep_near_mid_and_use_normalized_mid_impostor) {
    const auto tile=tileAt(2.3522,48.8566);const auto centre=tile.center();
    const auto anchor=Anchor::at(centre.x,centre.y);
    OsmData osm;osm.country="FR";
    osm.features.push_back({99,centre.x,centre.y,{{"natural","tree"},{"height","9"}}});
    const auto ground=[&](double lo,double la){return anchor.toEngine(lo,la,0);};
    const auto plants=planNature(osm,tile,anchor,ground);
    CHECK(plants.nodes.size()==1);
    const auto& tree=plants.nodes.front();const auto& levels=tree["children"];
    CHECK(levels.size()==3);
    for(const auto& level:levels) {
        const auto name=level["name"].get<std::string>();
        if(name=="Far") {
            CHECK(level["importedFrom"]=="assets/models/external/nature_selected/urban_tree_far.glb");
            CHECK(!level.contains("transform")); // Mid and Far share normalized metres.
        } else if(name=="Mid")CHECK(level["importedFrom"]=="assets/models/external/nature_selected/urban_tree_mid.glb");
        else CHECK(level["importedFrom"]=="assets/models/external/nature_selected/urban_tree.glb");
    }
    CHECK(tree["transform"]["scale"][1]==9.);
    CHECK(plants.nodes==planNature(osm,tile,anchor,ground).nodes);
}
TEST(Nature, observed_cherries_win_worldwide_and_keep_measured_height) {
    for (const auto location : {P2{135.78,35.0}, P2{2.35,48.85}, P2{151.2,-33.85}}) {
    const auto tile=tileAt(location.x,location.y);const auto centre=tile.center();
    const auto anchor=Anchor::at(centre.x,centre.y);
    const auto ground=[&](double lo,double la){return anchor.toEngine(lo,la,0);};
    for(const auto& botanical:std::vector<std::pair<std::string,bool>>{
            {"Prunus serrulata",true},{"Prunus x yedoensis",true},
            {"Prunus subhirtella",true},{"Cerasus × yedoensis",true},{"Cerasus",true},
            {"Cerasus avium",true},{"PRUNUS SERRULATA",true},{"Prunus",false},{"Prunus domestica",false},
            {"Prunus persica",false},{"Prunus pseudocerasus",false},{"Acer palmatum",false},{"",false}}) {
        OsmData osm;osm.country=location.x>150?"AU":location.x>100?"JP":"FR";
        osm.features.push_back({99,centre.x,centre.y,{{"natural","tree"},{"species",botanical.first},{"height","4.5"}}});
        const auto plants=planNature(osm,tile,anchor,ground);
        CHECK(plants.nodes.size()==1);
        const auto& tree=plants.nodes.front();
        CHECK(tree["transform"]["scale"][1]==4.5);
        CHECK(tree["children"].size()==3);
        for(const auto& level:tree["children"]) {
            const auto path=level["importedFrom"].get<std::string>();
            CHECK((path.find("/sakura")!=std::string::npos)==botanical.second);
            CHECK(exists(path));CHECK(!level.contains("transform"));
        }
        CHECK(plants.nodes==planNature(osm,tile,anchor,ground).nodes);
    }
    OsmData osm;
    osm.features.push_back({99,centre.x,centre.y,{{"natural","tree"},{"genus","Cerasus"}}});
    CHECK(planNature(osm,tile,anchor,ground).stats["byModel"]["sakura"]==1);
    }
}

namespace {
struct CherryPlantingFixture {
    Tile tile;
    Anchor anchor;
    OsmData osm;
    explicit CherryPlantingFixture(double lon, double lat, const std::string& country)
        : tile(tileAt(lon,lat)), anchor(Anchor::at(tile.center().x,tile.center().y)) {
        osm.country=country;
        const auto b=tile.bounds();
        for(int row=0;row<25;++row)for(int col=0;col<40;++col)
            osm.features.push_back({1+row*40+col,
                b.west+(col+.5)*(b.east-b.west)/40,
                b.south+(row+.5)*(b.north-b.south)/25,{{"natural","tree"}}});
        const auto centre=tile.center();
        osm.features.push_back({5001,centre.x,centre.y,{{"place","city"}}});
    }
    OsmWay area(Tags tags, double fraction=1) const {
        const auto b=tile.bounds();const double east=b.west+(b.east-b.west)*fraction;
        return way(5000,{{b.west,b.south},{east,b.south},{east,b.north},{b.west,b.north},{b.west,b.south}},std::move(tags));
    }
    Scatter run() const {
        return planNature(osm,tile,anchor,[&](double lo,double la){return anchor.toEngine(lo,la,0);},2000);
    }
};
int cherries(const Scatter& out) { return out.stats["byModel"].value("sakura",0); }
}
TEST(Nature, urban_cherries_use_japan_15_percent_or_north_5_percent_without_stacking) {
    for (const auto location : {P2{135.78,35.0},P2{2.35,48.85},P2{-74,40.7},P2{100.5,13.75},P2{151.2,-33.85}}) {
        const bool japan=location.x==135.78;
        CherryPlantingFixture f(location.x,location.y,japan?"JP":location.y<0?"AU":"FR");
        f.osm.landcover.push_back(f.area({{"landuse","residential"}}));
        const auto out=f.run();
        CHECK(out.nodes.size()==1000);
        const double rate=japan?.15:location.y>0?.05:0;
        NEAR(double(cherries(out))/out.nodes.size(),rate,.02);
        if(rate==0)CHECK(cherries(out)==0);
        CHECK(out.nodes==f.run().nodes);
        std::reverse(f.osm.features.begin(),f.osm.features.end());
        CHECK(out.nodes==f.run().nodes);
    }
}
TEST(Nature, cherry_percentages_stay_inside_urban_areas_and_out_of_rural_parks_and_forests) {
    CherryPlantingFixture f(135.78,35,"JP");
    CHECK(cherries(f.run())==0);
    f.osm.landcover.push_back(f.area({{"leisure","park"}}));
    CHECK(cherries(f.run())==0); // a park alone does not prove a city
    f.osm.landcover.push_back(f.area({{"landuse","residential"}},.5));
    CHECK(cherries(f.run())>0);
    for(const auto& node:f.run().nodes)if(node["children"][0]["importedFrom"].get<std::string>().find("/sakura")!=std::string::npos)
        CHECK(node["transform"]["position"][0].get<double>()<0);
    for(const auto& excluded:std::vector<Tags>{{{"natural","wood"}},{{"landuse","forest"}},
            {{"landuse","orchard"}},{{"landuse","farmland"}},{{"landuse","meadow"}}}) {
        f.osm.landcover.push_back(f.area(excluded));
        CHECK(cherries(f.run())==0);
        // A surveyed cherry still wins, even in a rural/woodland exclusion.
        f.osm.features.front().tags["species"]="Prunus serrulata";
        CHECK(cherries(f.run())==1);
        f.osm.features.front().tags.erase("species");
        f.osm.landcover.pop_back();
    }
}
TEST(Nature, urban_cherry_inference_preserves_other_botanical_species_and_needleleaves) {
    CherryPlantingFixture f(135.78,35,"JP");
    f.osm.landcover.push_back(f.area({{"landuse","commercial"}}));
    for(const auto& tags:std::vector<Tags>{{{"species","Acer palmatum"}},{{"genus","Pinus"}},
            {{"species","Prunus domestica"}},{{"species","Prunus persica"}},{{"leaf_type","needleleaved"}}}) {
        for(auto& tree:f.osm.features) {
            tree.tags={{"natural","tree"}};
            tree.tags.insert(tags.begin(),tags.end());
        }
        CHECK(cherries(f.run())==0);
    }
}
TEST(Nature, urban_cherries_can_use_local_buildings_without_urban_landuse) {
    CherryPlantingFixture f(135.78,35,"JP");
    const auto centre=f.tile.center();
    for(int row=0;row<5;++row)for(int col=0;col<5;++col) {
        const double lo=centre.x+(col-2)*.0002,la=centre.y+(row-2)*.0002;
        f.osm.buildings.push_back(way(6000+row*5+col,
            {{lo,la},{lo+.00005,la},{lo+.00005,la+.00005},{lo,la+.00005},{lo,la}},{{"building","house"}}));
    }
    CHECK(cherries(f.run())>0);
    for(auto& b:f.osm.buildings)b.tags["building"]="barn";
    CHECK(cherries(f.run())==0); // a farm's outbuildings cannot create a city
}
TEST(Nature, cherry_percentages_reject_residential_villages_hamlets_and_unknown_places) {
    // Theix is mapped as a village despite its residential blocks and density.
    // Exercise the same failure in Japan and elsewhere in the northern world.
    for(const auto location:{P2{-2.6492621,47.6287792},P2{135.78,35}}) {
        CherryPlantingFixture f(location.x,location.y,location.x>0?"JP":"FR");
        f.osm.landcover.push_back(f.area({{"landuse","residential"}}));
        const auto centre=f.tile.center();
        for(int row=0;row<8;++row)for(int col=0;col<8;++col) {
            const double lo=centre.x+(col-4)*.0001,la=centre.y+(row-4)*.0001;
            f.osm.buildings.push_back(way(6000+row*8+col,
                {{lo,la},{lo+.00003,la},{lo+.00003,la+.00003},{lo,la+.00003},{lo,la}},
                {{"building","house"},{"addr:city","Theix-Noyalo"}}));
        }
        for(const auto kind:{"village","hamlet","suburb","neighbourhood",""}) {
            f.osm.features.back().tags={{"place",kind},{"name","Theix"},{"population","8403"}};
            const auto out=f.run();
            CHECK(cherries(out)==0);
            CHECK(out.stats["urbanCherryPlanting"]["eligible"]==0);
        }
        // An observed city/town can enable the rate; residential tags alone cannot.
        for(const auto kind:{"city","town"}) {
            f.osm.features.back().tags={{"place",kind}};
            CHECK(cherries(f.run())>0);
        }
        f.osm.features.back().tags={{"place","village"}};
        f.osm.features.front().tags["species"]="Prunus serrulata";
        CHECK(cherries(f.run())==1); // explicit botanical observations remain worldwide
    }
}
TEST(Nature, nearby_city_does_not_turn_a_closer_village_into_a_city) {
    CherryPlantingFixture f(-2.6492621,47.6287792,"FR");
    f.osm.landcover.push_back(f.area({{"landuse","residential"}}));
    const auto centre=f.tile.center();
    f.osm.features.back().tags={{"place","village"}};
    f.osm.features.push_back({5002,centre.x+.014,centre.y,{{"place","city"}}});
    CHECK(cherries(f.run())==0);
    std::reverse(f.osm.features.begin(),f.osm.features.end());
    CHECK(cherries(f.run())==0);
}
TEST(Nature, city_cherry_rates_cannot_escape_the_northern_hemisphere_or_local_city_evidence) {
    CherryPlantingFixture f(151.2,-33.85,"JP");
    f.osm.landcover.push_back(f.area({{"landuse","residential"}}));
    CHECK(f.run().nodes.size()==1000);
    CHECK(cherries(f.run())==0);
    CherryPlantingFixture equator(135.78,0,"JP");
    equator.osm.landcover.push_back(equator.area({{"landuse","residential"}}));
    for(auto& n:equator.osm.features)if(tagOr(n.tags,"natural")=="tree")n.lat=0;
    CHECK(!equator.run().nodes.empty());
    CHECK(cherries(equator.run())==0);
    CherryPlantingFixture distant(135.78,35,"JP");
    distant.osm.landcover.push_back(distant.area({{"landuse","residential"}}));
    distant.osm.features.back().lat+=.03;
    CHECK(cherries(distant.run())==0);
}
TEST(Nature, observed_conifers_worldwide_use_the_adult_pine_with_three_lods) {
    for(const auto location:{P2{135.78,35},P2{2.35,48.85},P2{151.2,-33.85}}) {
        const auto tile=tileAt(location.x,location.y);const auto centre=tile.center();
        const auto anchor=Anchor::at(centre.x,centre.y);
        for(const auto& tags:std::vector<Tags>{{{"species","Pinus sylvestris"}},{{"genus","Abies"}},
                {{"species","Picea abies"}},{{"genus","Cedrus"}},{{"genus","Larix"}},
                {{"genus","Pseudotsuga"}},{{"species","Cryptomeria japonica"}},{{"genus","Juniperus"}},
                {{"leaf_type","needleleaved"}},{{"wood","coniferous"}},{{"species","PINUS NIGRA"}},
                {{"taxon","Pinus nigra"}}}) {
            OsmData osm;auto t=tags;t["natural"]="tree";t["height"]="31.5";
            osm.features.push_back({99,centre.x,centre.y,t});
            const auto out=planNature(osm,tile,anchor,[&](double lo,double la){return anchor.toEngine(lo,la,0);});
            CHECK(out.stats["byModel"]["pine_tall"]==1);
            CHECK(out.nodes[0]["children"].size()==3);
            CHECK(out.nodes[0]["transform"]["scale"][1]==31.5);
            for(const auto& child:out.nodes[0]["children"]) {
                const auto path=child["importedFrom"].get<std::string>();
                CHECK(path.find("/pine_tall")!=std::string::npos);CHECK(exists(path));
            }
        }
    }
}
TEST(Nature, evergreen_or_mixed_leaves_alone_do_not_imply_a_conifer) {
    CherryPlantingFixture f(2.35,48.85,"FR");
    for(auto& tree:f.osm.features)tree.tags["leaf_cycle"]="evergreen";
    CHECK(f.run().stats["byModel"].value("pine_tall",0)==0);
    for(auto& tree:f.osm.features)tree.tags["leaf_type"]="mixed";
    CHECK(f.run().stats["byModel"].value("pine_tall",0)==0);
    for(auto& tree:f.osm.features)tree.tags["species"]="Schinus molle";
    CHECK(f.run().stats["byModel"].value("pine_tall",0)==0);
}
TEST(Nature, mapped_conifer_forest_forces_pine_for_points_and_canopy_but_only_inside_its_boundary) {
    CherryPlantingFixture f(135.78,35,"JP");
    f.osm.landcover.push_back(f.area({{"landuse","residential"}}));
    auto forest=f.area({{"landuse","forest"},{"leaf_type","needleleaved"}},.5);
    forest.id=5001;f.osm.vegetation.push_back(forest);f.osm.landcover.push_back(forest);
    // The requested homogeneous forest also overrides contradictory tree tags
    // inside its bounds, including the earlier observed-cherry rule.
    for(auto& tree:f.osm.features)tree.tags["species"]="Prunus serrulata";
    auto check=[&](const Scatter& out) {
        int inside=0,outside=0;
        for(const auto& node:out.nodes) {
            const bool left=node["transform"]["position"][0].get<double>()<0;
            const auto model=node["children"][0]["importedFrom"].get<std::string>();
            if(left) {CHECK(model.find("/pine_tall")!=std::string::npos);++inside;}
            else {CHECK(model.find("/pine_tall")==std::string::npos);++outside;}
        }
        CHECK(inside>100);CHECK(outside>100);
    };
    check(f.run());
    Canopy canopy;canopy.bounds=f.tile.bounds();canopy.cells.fill(Canopy::Tree);canopy.heights.fill(24);
    f.osm.features.clear(); // measured cells must inherit the forest identity too
    const auto ground=[&](double lo,double la){return f.anchor.toEngine(lo,la,0);};
    const auto measured=planNature(f.osm,f.tile,f.anchor,ground,2000,&canopy);
    check(measured);
    CHECK(measured.stats["bySource"]["canopy-measured"].get<int>()>100);
    CHECK(measured.nodes==planNature(f.osm,f.tile,f.anchor,ground,2000,&canopy).nodes);
}
TEST(Nature, conifer_forest_wood_and_botanical_tags_make_homogeneous_forests) {
    for(const auto& tags:std::vector<Tags>{{{"landuse","forest"},{"wood","coniferous"}},
            {{"natural","wood"},{"genus","Pinus"}},{{"landuse","forest"},{"species","Picea abies"}}}) {
        CherryPlantingFixture f(2.35,48.85,"FR");
        f.osm.vegetation.push_back(f.area(tags));
        const auto out=f.run();
        CHECK(out.stats["trees"].get<int>()>=1000);
        CHECK(out.stats["byModel"].size()==1);
        CHECK(out.stats["byModel"]["pine_tall"]==out.stats["trees"]);
    }
}
TEST(Nature, brural_observation_fills_missing_identity_without_extending_the_woodland) {
    for(int64_t id:{1085310430LL,1085310431LL}) {
        CHECK(palette().treeAreaObservations.count(id));
        CHECK(!palette().treeAreaObservations.at(id).source.empty());
        CherryPlantingFixture f(-2.659,47.623,"FR");
        auto forest=f.area({{"natural","wood"}},.5);forest.id=id;
        f.osm.landcover.push_back(forest);
        const auto out=f.run();
        CHECK(out.stats["modelSelection"]["atlas-conifer-observation"].get<int>()>100);
        for(const auto& tree:out.nodes) {
            const bool left=tree["transform"]["position"][0].get<double>()<0;
            const auto path=tree["children"][0]["importedFrom"].get<std::string>();
            CHECK((path.find("/pine_tall")!=std::string::npos)==left);
        }
        f.osm.landcover.front().tags["leaf_type"]="broadleaved";
        CHECK(f.run().stats["byModel"].value("pine_tall",0)==0);
        f.osm.landcover.front().tags.erase("leaf_type");
        f.osm.landcover.front().id=123;
        CHECK(f.run().stats["byModel"].value("pine_tall",0)==0);
    }
}
TEST(Traffic, a_street_is_two_lanes_and_a_one_way_is_one) {
    auto ground = [](double lon, double lat) { return P3{lon * 111320, 0, -lat * 111320}; };
    const auto two = buildLaneGraph({way(1, {{0, 0}, {0.001, 0}}, {{"highway", "residential"}})}, ground, 0, 2, 48);
    const auto one = buildLaneGraph({way(1, {{0, 0}, {0.001, 0}}, {{"highway", "residential"}, {"oneway", "yes"}})}, ground, 0, 2, 48);
    const auto round = buildLaneGraph({way(1, {{0, 0}, {0.001, 0}}, {{"highway", "residential"}, {"junction", "roundabout"}})}, ground, 0, 2, 48);
    CHECK(two["lanes"].size() == 2 && one["lanes"].size() == 1 && round["lanes"].size() == 1);
}
TEST(Traffic, a_tagged_limit_is_used_and_counted_as_measured) {
    auto ground = [](double lon, double lat) { return P3{lon * 111320, 0, -lat * 111320}; };
    const auto g = buildLaneGraph({way(1, {{0, 0}, {0.001, 0}}, {{"highway", "primary"}, {"maxspeed", "30 mph"}})}, ground, 0, 2, 48);
    NEAR(g["lanes"][0][2].get<double>(), 13.4, 0.05);
    CHECK(g["speedsTagged"] == 1);
}
TEST(Traffic, the_left_hand_world_drives_on_the_left) {
    auto ground = [](double lon, double lat) { return P3{lon * 111320, 0, -lat * 111320}; };
    CHECK(buildLaneGraph({}, ground, 0, -0.12, 51.5)["leftHand"] == true);
    CHECK(buildLaneGraph({}, ground, 0, 2.35, 48.85)["leftHand"] == false);
    CHECK(buildLaneGraph({}, ground, 0, 139.7, 35.7)["leftHand"] == true);
}
TEST(Traffic, no_car_is_bright_enough_to_saturate_and_the_fleet_is_not_one_colour) {
    CHECK(palette().carPaints.size() >= 5);
    for (const auto& c : palette().carPaints) for (double v : c) CHECK(v <= 0.35);
}
TEST(Traffic, the_cap_holds_against_any_density) {
    auto ground = [](double lon, double lat) { return P3{lon * 111320, 0, -lat * 111320}; };
    CHECK(buildLaneGraph({way(1, {{0, 0}, {0.01, 0}}, {{"highway", "primary"}})}, ground, 100000, 2, 48)["cars"] == 22);
    CHECK(buildLaneGraph({}, ground, 1000, 2, 48)["cars"] == 0);
}

// ── landmarks ───────────────────────────────────────────────────────────────

TEST(Landmarks, every_place_under_its_budgets) {
    CHECK(landmarks().size() == 38);  // Giza is three pyramids; Korea adds sixteen
    const size_t budget[] = {32768, 12288, 4096};
    for (const Landmark& l : landmarks()) {
        CHECK(l.levels.size() == 3);
        for (size_t i = 0; i < 3; ++i) {
            CHECK_MSG(l.levels[i].vertices <= budget[i], l.slug << " level " << i);
            CHECK_MSG(exists(l.levels[i].path), l.levels[i].path);
        }
        CHECK(l.levels[0].vertices > l.levels[1].vertices && l.levels[1].vertices >= l.levels[2].vertices);
    }
}
TEST(Landmarks, the_trace_of_a_landmark_is_replaced_by_its_model) {
    const Landmark* eiffel = nullptr;
    for (const Landmark& l : landmarks()) if (l.slug == "eiffel_tower") eiffel = &l;
    const Tile t = tileAt(eiffel->lon, eiffel->lat);
    const OsmWay trace = way(5013364, {{2.2940, 48.8578}, {2.2950, 48.8578}, {2.2950, 48.8587}, {2.2940, 48.8587}, {2.2940, 48.8578}},
                             {{"building", "tower"}, {"wikidata", eiffel->wikidata}});
    const OsmWay neighbour = way(7, {{2.2990, 48.8555}, {2.2992, 48.8555}, {2.2992, 48.8557}, {2.2990, 48.8557}, {2.2990, 48.8555}},
                                 {{"building", "yes"}});
    const Anchor anchor = Anchor::at(t.center().x, t.center().y);
    const auto placed = placeLandmarks(t.bounds(), [&](double lon, double lat) { return anchor.toEngine(lon, lat, 0); }, {&trace, &neighbour});
    CHECK(placed.kept.size() == 1 && placed.kept[0] == &neighbour);
    CHECK(placed.replaced.size() == 1 && placed.nodes.size() == 1);
    CHECK(placed.solids.size() == 4);  // the pillars
}

// ── a whole tile ────────────────────────────────────────────────────────────

namespace {
Observations paris(Tile tile) {
    ObservationStore store(r1test::gameRoot());
    auto doc = store.osm(tile, std::nullopt);
    auto ground = store.ground(tile);
    CHECK_MSG(doc && ground, "needs the cached observations of " << tile.key() << " (play Paris once)");
    Observations in;
    in.tile = tile;
    in.osm = std::make_shared<const OsmData>(normalizeOsm(*doc));
    in.elevations = ground->first;
    in.elevationSource = ground->second;
    return in;
}
}  // namespace

TEST(Cook, a_dense_paris_tile_fits_its_budget_and_says_what_it_inferred) {
    const CookedTile t = cookTile(paris(tileAt(2.3522, 48.8566)));
    CHECK(t.manifest["vertices"].get<size_t>() <= kTileVertexBudget);
    CHECK(t.manifest["buildings"].get<int>() > 100);
    CHECK(t.manifest["water"].size() == 40 && t.manifest["water"][0].get<std::string>().size() == 40);
    CHECK(t.manifest["inference"]["heightMeasured"].get<int>() + t.manifest["inference"]["heightInferred"].get<int>() ==
          t.manifest["inference"]["count"].get<int>());
    CHECK(t.manifest["region"] == "Paris intra-muros");
}
TEST(Cook, grenoble_over_120k_keeps_its_surveyed_geometry_and_reports_indices) {
    const auto tile=cookTile(paris(Tile{27038,26176}));
    CHECK(tile.manifest.at("vertices").get<size_t>()>kTileVertexBudget);
    CHECK(tile.manifest.at("footprints").size()>300);
    CHECK(!tile.parts.empty());
    size_t indices=0;for(const auto& part:tile.parts)indices+=part.mesh.indices.size();
    // The baseline shell is retained on the CPU while independent building
    // visual levels stream. The density contract still counts that shell.
    for(const auto& part:tile.buildingCollisions)indices+=part.mesh.indices.size();
    CHECK(tile.manifest.at("indices").get<size_t>()==indices);
    CHECK(tile.manifest.at("indices").get<size_t>()>0);
}
TEST(Cook, the_seine_has_visible_inland_water_and_swimmable_cells) {
    const CookedTile t = cookTile(paris(Tile{27770, 23997}));
    CHECK(!part(t.parts, "Inland water"));
    bool waterNode = false;
    for (const auto& p : t.props)
        if (p.value("type", std::string()) == "Water" && p.value("name", std::string()) == "Inland water") {
            CHECK(p.at("surface").is_string() && !p.at("surface").get<std::string>().empty());
            waterNode = true;
        }
    CHECK(waterNode);
    bool riverCell = false;
    for (const auto& row : t.manifest["water"])
        riverCell |= row.get<std::string>().find('1') != std::string::npos;
    CHECK(riverCell);
}
TEST(Cook, the_heart_of_paris_is_busy_and_its_people_have_somewhere_to_walk) {
    const CookedTile t = cookTile(paris(tileAt(2.3522, 48.8566)));
    const auto& crowd = t.manifest["crowd"];
    CHECK(crowd["nodes"].size() > 200 && crowd["links"].size() > 200);
    CHECK(crowd["inputs"]["crossingsJoined"].get<int>() > 10);
    CHECK_MSG(crowd["people"].get<int>() >= 30, crowd["inputs"]);
}
TEST(Cook, a_resident_target_uses_building_lod_without_losing_the_ground) {
    Observations in;
    in.tile = tileAt(2.3522, 48.8566);
    in.elevations = {in.tile.bounds(), 2, {35., 35., 35., 35.}};
    auto osm = std::make_shared<OsmData>();
    osm->country = "FR";
    const P2 center = in.tile.center();
    const double perLon = 111320. * std::cos(center.y * kPi / 180.);
    auto at = [&](double east, double north) { return P2{center.x + east / perLon, center.y + north / 111320.}; };
    for (int row = 0; row < 11; ++row)
        for (int col = 0; col < 11; ++col) {
            const double x = (col - 5) * 25., y = (row - 5) * 25.;
            osm->buildings.push_back(way(1 + row * 11 + col,
                {at(x, y), at(x + 12, y), at(x + 12, y + 14), at(x, y + 14), at(x, y)},
                {{"building", "house"}, {"building:levels", "2"}, {"roof:shape", "gabled"}}));
        }
    in.osm = osm;
    const CookedTile baseline = cookTile(in);
    CHECK(baseline.manifest["buildingGeometryLod"] == "full");
    in.profile.targetVertices = baseline.manifest["vertices"].get<size_t>() * 9 / 10;
    const CookedTile t = cookTile(in);
    CHECK_MSG(t.manifest["vertices"].get<size_t>() <= in.profile.targetVertices,
              t.manifest["vertices"] << " > " << in.profile.targetVertices);
    CHECK(t.manifest["buildingGeometryLod"] != "full");
    CHECK(t.manifest["generationProfile"] == in.profile.identity());
    CHECK(t.manifest["generationProfile"] != baseline.manifest["generationProfile"]);
    CHECK(t.manifest["footprints"].size() == 121);
    CHECK(t.manifest["footprints"] == baseline.manifest["footprints"]);
    bool ground = false, roof = false;
    for (const auto& part : t.parts) {
        ground |= part.name.find("Ground") == 0;
    }
    for (const auto& part : t.buildingCollisions) roof |= part.name.find("Roofs") == 0;
    CHECK(ground && roof);
}
TEST(Cook, every_footprint_says_how_high_it_stands) {
    // What an aircraft clears or stops against (gen/airports, world.cpp).
    const CookedTile t = cookTile(paris(tileAt(2.3522, 48.8566)));
    const auto& tops = t.manifest["footprintTops"];
    CHECK(tops.size() == t.manifest["footprints"].size());
    for (const auto& top : tops) CHECK(top.get<double>() > 25.0 && top.get<double>() < 400.0);
    CHECK(t.manifest.contains("aircraft") && t.manifest.contains("airports"));
}
TEST(Cook, the_same_observations_give_the_same_tile) {
    const Observations in = paris(tileAt(2.2945, 48.8584));
    const CookedTile a = cookTile(in), b = cookTile(in);
    CHECK(a.parts.size() == b.parts.size() && a.props == b.props);
    for (size_t i = 0; i < a.parts.size(); ++i) CHECK(a.parts[i].mesh.positions == b.parts[i].mesh.positions);
    CHECK(a.manifest["landmarks"].size() == 1 && a.manifest["landmarks"][0]["slug"] == "eiffel_tower");
}
TEST(Cook, a_cooked_tile_uploads_nothing_outside_its_own_parts) {
    const CookedTile t = cookTile(paris(tileAt(2.3522, 48.8566)));
    for (const auto& p : t.parts) {
        CHECK(!p.mesh.empty());
        for (uint32_t i : p.mesh.indices) CHECK(i < p.mesh.vertexCount());
    }
}

// ── the service ─────────────────────────────────────────────────────────────

namespace {
// A game root holding one tile's observations, answered to query `version`.
std::string placeVisitedAt(int version, const Tile& t, const std::string& suffix = {}) {
    const std::string root = (fs::temp_directory_path() / ("r1-visited-v" + std::to_string(version) + suffix)).string();
    fs::remove_all(root);
    const std::string folder = root + "/cache/world/" + t.key();
    fs::create_directories(folder);
    const Bounds b = t.bounds();
    const double lon = (b.west + b.east) / 2, lat = (b.south + b.north) / 2, d = 0.0001;
    nlohmann::json osm = {{"r1QueryVersion", version}, {"elements", nlohmann::json::array()}};
    int id = 1;
    for (auto [x, y] : {std::pair{lon - d, lat - d}, {lon + d, lat - d}, {lon + d, lat + d}, {lon - d, lat + d}})
        osm["elements"].push_back({{"type", "node"}, {"id", id++}, {"lon", x}, {"lat", y}});
    osm["elements"].push_back({{"type", "way"}, {"id", 10}, {"nodes", {1, 2, 3, 4, 1}}, {"tags", {{"building", "yes"}}}});
    osm["elements"].push_back({{"type", "node"}, {"id", 5}, {"lon", lon - d}, {"lat", lat + 3 * d}});
    osm["elements"].push_back({{"type", "node"}, {"id", 6}, {"lon", lon + d}, {"lat", lat + 3 * d}});
    osm["elements"].push_back({{"type", "way"}, {"id", 11}, {"nodes", {5, 6}},
                                {"tags", {{"highway", "residential"}, {"name", "Allée de Noyalo"}}}});
    std::ofstream(folder + "/osm.json") << osm.dump();
    nlohmann::json ground = {{"bounds", {{"south", b.south}, {"west", b.west}, {"north", b.north}, {"east", b.east}}},
                             {"size", 2}, {"values", {{50.0, 50.0}, {50.0, 50.0}}}, {"source", "test"}};
    std::ofstream(folder + "/ground-elevation.json") << ground.dump();
    return root;
}

std::shared_ptr<const ServedTile> waitForTile(WorldService& service, const Tile& tile, uint64_t after = 0) {
    std::shared_ptr<const ServedTile> served;
    for (int i = 0; i < 200; ++i) {
        served = service.find(tile);
        if (served && served->serial > after) return served;
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    return nullptr;
}
}  // namespace

TEST(Sources, an_answer_before_the_aero_layer_is_cooked_without_asking_again) {
    const Tile t = tileAt(5.0, 45.0);
    const ObservationStore store(placeVisitedAt(kOsmBaseVersion, t));
    bool stale = true, needed = false;
    const auto path = store.osmPath(t, std::nullopt, &stale);
    CHECK(path && !stale);
    CHECK(!store.aeroPath(t, std::nullopt, *path, needed) && needed);
    CHECK(store.aeroTarget(t, std::nullopt).path == store.tileFolder(t) + "/osm.aero.json");
    CHECK(ObservationStore::aeroSibling("a/sources/x.json") == "a/sources/x.aero.json");
    const ObservationStore current(placeVisitedAt(kOsmQueryVersion, t));
    const auto full = current.osmPath(t, std::nullopt);
    CHECK(full && !current.aeroPath(t, std::nullopt, *full, needed) && !needed);
}
TEST(Sources, a_layer_read_with_its_answer_adds_what_it_has_and_nothing_twice) {
    const nlohmann::json main = {{"elements", {{{"type", "node"}, {"id", 1}, {"lon", 0.0}, {"lat", 0.0}},
                                               {{"type", "node"}, {"id", 2}, {"lon", 0.001}, {"lat", 0.0}},
                                               {{"type", "way"}, {"id", 5}, {"nodes", {1, 2}}, {"tags", {{"highway", "service"}}}}}}};
    nlohmann::json layer = main;
    layer["elements"].push_back({{"type", "node"}, {"id", 3}, {"lon", 0.0005}, {"lat", 0.0}, {"tags", {{"aeroway", "parking_position"}}}});
    layer["elements"].push_back({{"type", "way"}, {"id", 6}, {"nodes", {1, 2}}, {"tags", {{"aeroway", "runway"}}}});
    const OsmData data = normalizeOsm(main, &layer);
    CHECK(data.roads.size() == 1 && data.aeroways.size() == 1 && data.features.size() == 1);
}
TEST(Service, a_place_visited_before_the_aero_layer_does_not_wait_for_it) {
    // What made every Go wait on Overpass after the question widened: now
    // the older answer is cooked at once and says its airports are to come.
#ifdef _WIN32
    _putenv_s("HTTPS_PROXY", "http://127.0.0.1:9");
    _putenv_s("HTTP_PROXY", "http://127.0.0.1:9");
#endif
    const Tile t = tileAt(5.0, 45.0);
    WorldService::Options options;
    options.gameRoot = placeVisitedAt(kOsmBaseVersion, t);
    options.threads = 1;
    WorldService service(std::move(options));
    service.want({t}, {});
    std::shared_ptr<const ServedTile> served;
    for (int i = 0; i < 200 && !(served = service.find(t)); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(25));
    CHECK(served);
    CHECK(!served->cooked.manifest["offlineApproximation"].get<bool>());
    CHECK(served->cooked.manifest["airportsPending"].get<bool>());
    CHECK(served->cooked.manifest["buildings"].get<int>() == 1);
}
TEST(Service, a_visited_place_never_touches_the_network) {
    // CLAUDE.md §7: every source pointed at a closed port. A tile that
    // needed one would come back as the offline approximation.
#ifdef _WIN32
    _putenv_s("HTTPS_PROXY", "http://127.0.0.1:9");
    _putenv_s("HTTP_PROXY", "http://127.0.0.1:9");
#endif
    // The cooking threads outlive the service: a tile still cooking when this
    // test gives up writes its log lines here, so they own what they write to.
    struct Said { std::mutex lock; std::vector<std::string> lines; };
    const auto said = std::make_shared<Said>();
    WorldService::Options options;
    options.gameRoot = r1test::gameRoot();
    options.threads = 2;
    options.log = [said](const std::string& s) { std::lock_guard<std::mutex> g(said->lock); said->lines.push_back(s); };
    WorldService service(std::move(options));
    const Tile t = tileAt(2.3522, 48.8566);
    service.want({t}, {});
    std::shared_ptr<const ServedTile> served;
    for (int i = 0; i < 300 && !(served = service.find(t)); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK_MSG(served, t.key() << " was not served within 15 s");
    CHECK(!served->cooked.manifest["offlineApproximation"].get<bool>());
    std::lock_guard<std::mutex> g(said->lock);
    for (const auto& s : said->lines) CHECK_MSG(s.find("OFFLINE") == std::string::npos && s.find("FALLBACK") == std::string::npos, s);
}

TEST(Service, an_unchanged_stale_answer_is_not_published_as_an_upgrade) {
    const Tile t = tileAt(5.0, 45.0);
    WorldService::Options options;
    options.gameRoot = placeVisitedAt(kOsmBaseVersion - 1, t, "-stale-refresh");
    options.threads = 1;
    auto attempted = std::make_shared<std::promise<void>>();
    auto refreshed = attempted->get_future();
    options.fetchOsm = [attempted](const Bounds&, const std::string&) { attempted->set_value(); };
    options.fetchAero = [](const Bounds&, const std::string&) { throw SourceUnavailable("offline test"); };
    WorldService service(std::move(options));
    service.want({t}, {});
    const auto first = waitForTile(service, t);
    CHECK(first);
    CHECK(refreshed.wait_for(std::chrono::seconds(2)) == std::future_status::ready);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    const auto retained = service.find(t);
    CHECK(retained && retained->serial == first->serial);
    CHECK(retained->cooked.manifest["buildings"].get<int>() == 1);
}

TEST(Service, cached_streets_appear_before_relief_and_remain_after_it_arrives) {
    const Tile t = tileAt(5.0, 45.0);
    const std::string root = placeVisitedAt(kOsmQueryVersion, t, "-relief-pending");
    fs::remove(root + "/cache/world/" + t.key() + "/ground-elevation.json");
    std::promise<void> release;
    const auto ready = release.get_future().share();
    WorldService::Options options;
    options.gameRoot = root;
    options.threads = 1;
    options.quickGround = [](const Tile&) -> std::pair<ElevationGrid, std::string> {
        throw SourceUnavailable("quick relief unavailable in this test");
    };
    options.fetchGround = [ready, root](const Tile& tile) {
        ready.wait();
        const Bounds b = tile.bounds();
        nlohmann::json doc = {{"bounds", {{"south", b.south}, {"west", b.west}, {"north", b.north}, {"east", b.east}}},
                              {"size", 2}, {"values", {{50.0, 50.0}, {50.0, 50.0}}}, {"source", "test"}};
        std::ofstream(root + "/cache/world/" + tile.key() + "/ground-elevation.json") << doc.dump();
        return std::pair{ElevationGrid{b, 2, {50.0, 50.0, 50.0, 50.0}}, std::string("test")};
    };
    WorldService service(std::move(options));
    service.want({t}, {});
    const auto first = waitForTile(service, t);
    CHECK(first);
    CHECK(first->cooked.manifest["groundPending"].get<bool>());
    CHECK(first->cooked.manifest["buildings"].get<int>() == 1);
    CHECK(!first->cooked.minimap.roads.empty());
    release.set_value();
    const auto upgraded = waitForTile(service, t, first->serial);
    CHECK(upgraded);
    CHECK(!upgraded->cooked.manifest["groundPending"].get<bool>());
    CHECK(upgraded->cooked.manifest["buildings"].get<int>() == 1);
    CHECK(!upgraded->cooked.minimap.roads.empty());
}

TEST(Service, pending_airports_never_suppress_the_spawn_ground_upgrade) {
    const Tile t = tileAt(5.0, 45.0);
    const std::string root = placeVisitedAt(kOsmBaseVersion, t, "-aero-ground-upgrade");
    const std::string groundPath = root + "/cache/world/" + t.key() + "/ground-elevation.json";
    fs::remove(groundPath);
    std::promise<void> releaseGround, releaseAero;
    const auto groundReady = releaseGround.get_future().share();
    const auto aeroReady = releaseAero.get_future().share();
    WorldService::Options options;
    options.gameRoot = root;
    options.threads = 1;
    options.quickGround = [](const Tile&) -> std::pair<ElevationGrid, std::string> {
        throw SourceUnavailable("no quick relief in this test");
    };
    options.fetchAero = [aeroReady](const Bounds&, const std::string& path) {
        aeroReady.wait();
        fs::create_directories(fs::path(path).parent_path());
        std::ofstream(path) << R"({"elements":[]})";
    };
    options.fetchGround = [groundReady, groundPath](const Tile& tile) {
        groundReady.wait();
        const Bounds b = tile.bounds();
        nlohmann::json doc = {{"bounds", {{"south", b.south}, {"west", b.west}, {"north", b.north}, {"east", b.east}}},
                              {"size", 2}, {"values", {{75.0, 75.0}, {75.0, 75.0}}}, {"source", "spawn survey"}};
        std::ofstream(groundPath) << doc.dump();
        return std::pair{ElevationGrid{b, 2, {75.0, 75.0, 75.0, 75.0}}, std::string("spawn survey")};
    };
    WorldService service(std::move(options));
    service.want({t}, {});
    const auto first = waitForTile(service, t);
    releaseGround.set_value();
    const auto ground = first ? waitForTile(service, t, first->serial) : nullptr;
    releaseAero.set_value();
    CHECK(first && ground);
    CHECK(first->cooked.manifest["airportsPending"].get<bool>());
    CHECK(first->cooked.manifest["groundPending"].get<bool>());
    CHECK(ground->cooked.manifest["airportsPending"].get<bool>());
    CHECK(!ground->cooked.manifest["groundPending"].get<bool>());
    CHECK(ground->cooked.manifest["elevationSource"] == "spawn survey");
    CHECK(!ground->cooked.minimap.roads.empty());
    // Seam notifications may publish another ground-only cook before the
    // aero download lands. Wait for that observation, not merely any serial.
    std::shared_ptr<const ServedTile> complete;
    for (int i = 0; i < 200; ++i) {
        complete = service.find(t);
        if (complete && !complete->cooked.manifest["airportsPending"].get<bool>()) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    CHECK(complete);
    CHECK(!complete->cooked.manifest["airportsPending"].get<bool>());
    CHECK(complete->cooked.manifest["elevationSource"] == "spawn survey");
}

TEST(Service, installed_ground_is_not_cached_and_yields_to_the_fine_survey) {
    const Tile t = tileAt(5.5, 45.5);
    const std::string root = placeVisitedAt(kOsmQueryVersion, t, "-installed-relief");
    const auto groundPath = root + "/cache/world/" + t.key() + "/ground-elevation.json";
    fs::remove(groundPath);
    const auto reliefDir = root + "/" + kReliefDirectory;
    fs::create_directories(reliefDir);
    ReliefCell cell{45, 5, {}};
    cell.heights.assign(size_t(cell.rows()) * cell.columns(), 600);
    std::vector<std::optional<std::string>> cells(size_t(kPackDegrees * kPackDegrees));
    cells[size_t(5 * kPackDegrees + 5)] = encodeReliefCell(cell);
    std::ofstream(reliefDir + "/" + packFileName(40, 0), std::ios::binary) << encodeReliefPack(cells);
    std::promise<void> release;
    const auto ready = release.get_future().share();
    WorldService::Options options;
    options.gameRoot = root;
    options.threads = 1;
    options.quickGround = [](const Tile&) -> std::pair<ElevationGrid, std::string> {
        throw SourceUnavailable("offline in this test");
    };
    options.fetchGround = [ready, groundPath](const Tile& tile) {
        ready.wait();
        const Bounds b = tile.bounds();
        nlohmann::json doc = {{"bounds", {{"south", b.south}, {"west", b.west}, {"north", b.north}, {"east", b.east}}},
                              {"size", 2}, {"values", {{50.0, 50.0}, {50.0, 50.0}}}, {"source", "fine survey"}};
        std::ofstream(groundPath) << doc.dump();
        return std::pair{ElevationGrid{b, 2, {50.0, 50.0, 50.0, 50.0}}, std::string("fine survey")};
    };
    WorldService service(std::move(options));
    service.want({t}, {});
    const auto first = waitForTile(service, t);
    const bool cached = fs::exists(groundPath);
    release.set_value();
    CHECK(first);
    CHECK(first->cooked.manifest["groundPending"].get<bool>());
    CHECK(first->cooked.manifest["elevationSource"] == kInstalledReliefSource);
    CHECK(!cached);
    const auto upgraded = waitForTile(service, t, first->serial);
    CHECK(upgraded);
    CHECK(!upgraded->cooked.manifest["groundPending"].get<bool>());
    CHECK(upgraded->cooked.manifest["elevationSource"] == "fine survey");
    CHECK(ObservationStore(root).ground(t)->second == "fine survey");
}

TEST(Service, arriving_osm_replaces_only_the_missing_map_data) {
    const Tile t = tileAt(5.0, 45.0);
    const std::string root = placeVisitedAt(kOsmQueryVersion, t, "-osm-pending");
    const std::string original = root + "/cache/world/" + t.key() + "/osm.json";
    std::ifstream input(original);
    const std::string answer((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    input.close();
    fs::remove(original);
    std::promise<void> release;
    const auto ready = release.get_future().share();
    WorldService::Options options;
    options.gameRoot = root;
    options.threads = 1;
    options.fetchOsm = [ready, answer](const Bounds&, const std::string& path) {
        ready.wait();
        fs::create_directories(fs::path(path).parent_path());
        std::ofstream(path) << answer;
    };
    WorldService service(std::move(options));
    service.want({t}, {});
    const auto first = waitForTile(service, t);
    CHECK(first);
    CHECK(first->cooked.manifest["provisional"].get<bool>());
    CHECK(!first->cooked.manifest["groundPending"].get<bool>());
    CHECK(first->cooked.minimap.roads.empty());
    release.set_value();
    const auto upgraded = waitForTile(service, t, first->serial);
    CHECK(upgraded);
    CHECK(!upgraded->cooked.manifest["provisional"].get<bool>());
    CHECK(!upgraded->cooked.minimap.roads.empty());
    CHECK(upgraded->cooked.manifest["elevationSource"] == "test");
}

TEST(Service, failed_relief_does_not_hold_back_arriving_streets) {
    const Tile t = tileAt(5.0, 45.0);
    const std::string root = placeVisitedAt(kOsmQueryVersion, t, "-independent-failure");
    const std::string folder = root + "/cache/world/" + t.key();
    std::ifstream input(folder + "/osm.json");
    const std::string answer((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    input.close();
    fs::remove(folder + "/osm.json");
    fs::remove(folder + "/ground-elevation.json");
    std::promise<void> release;
    const auto ready = release.get_future().share();
    WorldService::Options options;
    options.gameRoot = root;
    options.threads = 1;
    options.fetchOsm = [ready, answer](const Bounds&, const std::string& path) {
        ready.wait();
        fs::create_directories(fs::path(path).parent_path());
        std::ofstream(path) << answer;
    };
    options.quickGround = [](const Tile&) -> std::pair<ElevationGrid, std::string> {
        throw SourceUnavailable("quick relief failed");
    };
    options.fetchGround = [](const Tile&) -> std::pair<ElevationGrid, std::string> {
        throw SourceUnavailable("surveyed relief failed");
    };
    WorldService service(std::move(options));
    service.want({t}, {});
    const auto first = waitForTile(service, t);
    CHECK(first);
    CHECK(first->cooked.minimap.roads.empty());
    release.set_value();
    const auto upgraded = waitForTile(service, t, first->serial);
    CHECK(upgraded);
    CHECK(!upgraded->cooked.minimap.roads.empty());
    CHECK(upgraded->cooked.manifest["groundPending"].get<bool>());
    CHECK(!upgraded->cooked.manifest["provisional"].get<bool>());
}

// ── ships ───────────────────────────────────────────────────────────────────

TEST(Ships, the_channel_has_ships_and_the_desert_has_none) {
    SeaService sea(r1test::gameRoot(), nullptr);
    const double noon = 1790000000;  // a Saturday in September 2026
    sea.ask(1.5, 50.9, noon);        // the Strait of Dover
    std::shared_ptr<const nlohmann::json> doc;
    for (int i = 0; i < 200 && !(doc = sea.latest()); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(doc && !(*doc)["ships"].empty());
    for (const auto& s : (*doc)["ships"]) {
        CHECK(s["distance"].get<double>() <= 6000);
        CHECK((*doc)["hulls"].contains(s["model"].get<std::string>()));
    }
}

TEST(Sources, the_overpass_question_is_well_formed) {
    // A malformed question is an HTTP 400 on every endpoint: no new place
    // could ever load. Version 7 shipped one (`is_in((lat,lon))`).
    const std::string q = ObservationStore::osmQuery({48.85, 2.29, 48.86, 2.30});
    CHECK(q.find("((") == std::string::npos && q.find("))") == std::string::npos);
    CHECK(q.find("{B}") == std::string::npos && q.find("{W}") == std::string::npos && q.find("{C}") == std::string::npos);
    CHECK(q.find("is_in(48.85500000,2.29500000)->.here;") != std::string::npos);
    // The summits are asked in the same answer, by exact tags (an index read).
    CHECK(q.find("node[natural=peak][ele](") != std::string::npos);
    CHECK(q.find("node[natural=volcano][ele](") != std::string::npos);
    int depth = 0;
    for (char c : q) {
        depth += c == '(' ? 1 : c == ')' ? -1 : 0;
        CHECK(depth >= 0 && depth <= 2);
    }
    CHECK(depth == 0);
}

TEST(Sources, corrupt_relief_falls_back_to_an_older_valid_observation) {
    const Tile tile = tileAt(5., 45.);
    const auto root = placeVisitedAt(kOsmQueryVersion, tile, "-corrupt-relief");
    const auto current = fs::path(root) / "cache/world" / tile.key() / "ground-elevation.json";
    const auto older = fs::path(root) / "cache/world" / tile.key(kVersion - 1) / "ground-elevation.json";
    fs::create_directories(older.parent_path());
    fs::copy_file(current, older);
    for (const auto& invalid : {std::string("{truncated"),
            std::string(R"({"bounds":{"south":0,"west":0,"north":1,"east":1}})")}) {
        atomicWrite(current, invalid);
        std::vector<std::string> logs;
        ObservationStore store(root, [&](const std::string& line) { logs.push_back(line); });
        const auto ground = store.ground(tile);
        CHECK(ground && ground->first.values.front() == 50.);
        CHECK(!fs::exists(current) && fs::exists(older));
        CHECK(logs.size() == 1 && logs[0].find("GROUND-CACHE-CORRUPT") == 0);
        CHECK(ObservationStore(root).ground(tile).has_value());
    }
    fs::remove(older);
    atomicWrite(current, "{}");
    CHECK(!ObservationStore(root).ground(tile));
}

TEST(Sources, atomic_replacement_preserves_the_last_good_file_on_refusal) {
    const auto root = fs::temp_directory_path() / "r1-atomic-audit";
    fs::create_directories(root);
    const auto path = root / "observation.json";
    atomicWrite(path, "old");
#ifdef _WIN32
    auto handle = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(handle != INVALID_HANDLE_VALUE);
    bool refused = false;
    try { atomicWrite(path, "new"); } catch (const std::exception&) { refused = true; }
    CloseHandle(handle);
    CHECK(refused);
    std::ifstream in(path); std::string bytes; in >> bytes;
    CHECK(bytes == "old"); in.close();
#endif
    atomicWrite(path, "new");
    std::ifstream finalFile(path); std::string updated; finalFile >> updated;
    CHECK(updated == "new");
}

TEST(Service, first_cook_is_invalidated_when_a_read_neighbour_lands) {
    // Also run across +180/-180. Gate the first prepared tile, then allow
    // the neighbour's survey to land before that first version is published.
    for (const double longitude : {5., 179.9999}) {
        const Tile a = tileAt(longitude, 0.001);
        const Tile b{a.row, (a.col + 1) % columns(a.row)};
        const auto root = placeVisitedAt(kOsmQueryVersion, a, "-inflight-" + std::to_string(a.col));
        const auto bfolder = fs::path(root) / "cache/world" / b.key();
        fs::create_directories(bfolder);
        fs::copy_file(fs::path(root) / "cache/world" / a.key() / "osm.json", bfolder / "osm.json");
        struct Gates {
            std::promise<void> prepared, release, landed;
            std::shared_future<void> resume = release.get_future().share();
            std::shared_future<void> snapshot = prepared.get_future().share();
            std::atomic<bool> first{true};
        };
        auto gates = std::make_shared<Gates>();
        auto landed = gates->landed.get_future();
        WorldService::Options options;
        options.gameRoot = root; options.threads = 2;
        options.prepare = [gates, a](ServedTile& tile) {
            if (tile.cooked.tile == a && gates->first.exchange(false)) {
                gates->prepared.set_value();
                gates->resume.wait_for(std::chrono::seconds(10));
            }
        };
        options.quickGround = [](const Tile&) -> std::pair<ElevationGrid,std::string> { throw SourceUnavailable("test"); };
        options.fetchGround = [gates, bfolder](const Tile& t) {
            if (gates->snapshot.wait_for(std::chrono::seconds(10)) != std::future_status::ready)
                throw SourceUnavailable("snapshot gate timed out");
            const auto b = t.bounds();
            atomicWrite(bfolder / "ground-elevation.json", nlohmann::json{
                {"bounds", {{"south",b.south},{"west",b.west},{"north",b.north},{"east",b.east}}},
                {"size",2},{"values",{{100.,100.},{100.,100.}}},{"source","test"}}.dump());
            return std::pair{ElevationGrid{b,2,{100.,100.,100.,100.}},std::string("test")};
        };
        options.log = [gates, b](const std::string& line) {
            if (line == "GROUND " + b.key() + " ready") gates->landed.set_value();
        };
        WorldService service(std::move(options));
        service.want({a,b}, {});
        const bool ready = landed.wait_for(std::chrono::seconds(10)) == std::future_status::ready;
        gates->release.set_value();
        CHECK(ready);
        auto first = waitForTile(service, a);
        CHECK(first);
        auto upgraded = first->cooked.manifest.at("groundSeams").at("largestShiftM").get<double>() > 0.
            ? first : waitForTile(service, a, first->serial);
        CHECK(upgraded);
        CHECK(upgraded->cooked.manifest.at("groundSeams").at("largestShiftM").get<double>() > 0.);

    }
}

TEST(Service, current_runtime_observations_make_zero_source_requests) {
    const Tile t=tileAt(5.,45.);
    const auto root=placeVisitedAt(kOsmQueryVersion,t,"-zero-network");
    Canopy canopy;canopy.bounds=t.bounds();canopy.noSource=true;storeCanopy(root,t,canopy);
    auto calls=std::make_shared<std::atomic<int>>(0);
    WorldService::Options options;options.gameRoot=root;options.threads=1;
    options.enrichRetail=true;options.fetchCanopy=true;
    auto reject=[calls](const Bounds&,const std::string&) {++*calls;throw SourceUnavailable("unexpected request");};
    options.fetchOsm=reject;options.fetchAero=reject;options.fetchRetail=reject;
    options.quickGround=options.fetchGround=[calls](const Tile&) -> std::pair<ElevationGrid,std::string> {
        ++*calls;throw SourceUnavailable("unexpected ground request");
    };
    options.fetchCanopyBand=[calls](const Tile&) -> std::vector<std::pair<Tile,Canopy>> {
        ++*calls;throw SourceUnavailable("unexpected canopy request");
    };
    WorldService service(std::move(options));service.want({t},{});
    CHECK(waitForTile(service,t));
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    CHECK(*calls==0);
}
