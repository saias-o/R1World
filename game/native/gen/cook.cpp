#include "cook.hpp"

#include "airports.hpp"
#include "bridges.hpp"
#include "buildings.hpp"
#include "crowd.hpp"
#include "fauna.hpp"
#include "harbours.hpp"
#include "landmarks.hpp"
#include "peaks.hpp"
#include "predict.hpp"
#include "scatter.hpp"
#include "understory.hpp"
#include "seaice.hpp"
#include "streets.hpp"
#include "terrain.hpp"
#include "grass.hpp"
#include "waterways.hpp"
#include "retail.hpp"
#include "fuel.hpp"
#include "heritage.hpp"
#include "spatial.hpp"
#include "gardens.hpp"
#include "ground.hpp"
#include "beach.hpp"
#include "grading.hpp"

#include <chrono>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace r1 {
namespace {
// Trees a tile may carry when the canopy is measured (a periurban tile has
// about 500 tree cells, a forest tile 2 304: past this the densest keep a spread).
constexpr int kMeasuredNatureBudget = 640;
}  // namespace


namespace {
// Buildings are the full chain with its most expensive stage off: a negative
// radius means no facade is near, so walls are textured rather than opened,
// and roofs lose their fascia and soffit: a city tile with modelled openings
// exhausts the vertex arena on its own (CLAUDE.md §5), and openings are rank
// 11 of the fidelity hierarchy, the first to give way.
constexpr double kWorldDetailRadius = -1.0;
constexpr double kWorldRoofThickness = 0.0;
// One water cell per terrain quad, so the bitmap and the picture agree.
constexpr int kWaterGrid = kTerrainMeshSize - 1;

clip::Paths64 projectWater(const clip::Paths64& region, const Anchor& anchor) {
    clip::Paths64 out;
    for (const auto& path : region) {
        std::vector<P2> points;
        for (const auto& p : path) {
            const P2 geo = clip::kDegrees.back(p);
            const P3 at = anchor.toEngine(geo.x, geo.y, 0.0);
            points.push_back({at.x, at.z});
        }
        out.push_back(clip::kMetres.path(points));
    }
    return out;
}

// Complete Overpass ways cut to the tile before elevation sampling, one
// two-point way per surviving segment (Liang–Barsky).
std::vector<OsmWay> clipRoads(const std::vector<OsmWay>& roads, const Bounds& b) {
    std::vector<OsmWay> out;
    for (const OsmWay& road : roads)
        for (size_t i = 0; i + 1 < road.points.size(); ++i) {
            const P2 a = road.points[i], c = road.points[i + 1];
            const double dx = c.x - a.x, dy = c.y - a.y;
            double lo = 0, hi = 1;
            bool valid = true;
            const double pq[4][2] = {{-dx, a.x - b.west}, {dx, b.east - a.x}, {-dy, a.y - b.south}, {dy, b.north - a.y}};
            for (const auto& [p, q] : pq) {
                if (std::abs(p) < 1e-15) {
                    if (q < 0) { valid = false; break; }
                } else if (p < 0) lo = std::max(lo, q / p);
                else hi = std::min(hi, q / p);
            }
            if (valid && lo < hi)
                out.push_back({road.id, {{a.x + lo * dx, a.y + lo * dy}, {a.x + hi * dx, a.y + hi * dy}}, road.tags});
        }
    return out;
}

// Where a street crosses a water cell, the street is dry: a cell is 25 m of
// water or not, and a car on the quay must not sink with it. The pieces are
// in the tile's frame, rings in even-odd, read before the water (world.cpp).
nlohmann::json dryStreets(const clip::Paths64& streets, const Cells& cells, const Anchor& anchor) {
    const Bounds& b = cells.bounds();
    const int n = cells.size();
    clip::Paths64 wet;
    for (int row = 0; row < n; ++row)
        for (int col = 0; col < n; ++col) {
            const double lon0 = b.west + (b.east - b.west) * col / n, lon1 = b.west + (b.east - b.west) * (col + 1) / n;
            const double lat0 = b.south + (b.north - b.south) * row / n, lat1 = b.south + (b.north - b.south) * (row + 1) / n;
            if (cells.at((lon0 + lon1) / 2, (lat0 + lat1) / 2) <= 0) continue;
            std::vector<P2> square;
            for (const P2& c : {P2{lon0, lat0}, P2{lon1, lat0}, P2{lon1, lat1}, P2{lon0, lat1}}) {
                const P3 e = anchor.toEngine(c.x, c.y, 0.0);
                square.push_back({e.x, e.z});
            }
            wet.push_back(clip::kMetres.path(square));
        }
    nlohmann::json out = nlohmann::json::array();
    if (wet.empty() || streets.empty()) return out;
    for (const auto& path : clip::intersect(streets, clip::unite(wet))) {
        nlohmann::json ring = nlohmann::json::array();
        for (const auto& p : path) ring.push_back({double(p.x) / 1000.0, double(p.y) / 1000.0});
        out.push_back(std::move(ring));
    }
    return out;
}

size_t indexCount(const std::vector<MeshPart>& parts) {
    size_t n = 0;
    for (const MeshPart& p : parts) n += p.mesh.indices.size();
    return n;
}
size_t vertexCount(const std::vector<MeshPart>& parts) {
    size_t n = 0;
    for (const MeshPart& p : parts) n += p.mesh.vertexCount();
    return n;
}

nlohmann::json meshCounts(const std::vector<MeshPart>& parts) {
    const size_t indices = indexCount(parts);
    return {{"vertices", vertexCount(parts)}, {"indices", indices}, {"triangles", indices / 3}};
}
}  // namespace

CookedTile cookTile(const Observations& in) {
    const auto started = std::chrono::steady_clock::now();
    const Tile tile = in.tile;
    const Bounds bounds = tile.bounds();
    const P2 center = tile.center();
    const OsmData& osm = *in.osm;
    for (double h : in.elevations.values)
        if (!std::isfinite(h)) throw std::runtime_error("Elevation source returned non-finite data");
    // Measured summits first: every model of the relief rounds them off, and
    // everything below stands on the ground they give (gen/peaks.hpp). The
    // neighbours' relief is raised the same way, so a bridge or a summit near
    // the edge is solved on the same ground from both sides.
    std::vector<const ElevationGrid*> known{&in.elevations};
    for (const ElevationGrid& g : in.around) known.push_back(&g);
    nlohmann::json peakReport;
    ElevationGrid surveyed = raiseToPeaks(in.elevations, in.peaks, known, &peakReport);
    peakReport["source"] = in.peaksSource;
    std::vector<ElevationGrid> around;
    for (const ElevationGrid& g : in.around) around.push_back(raiseToPeaks(g, in.peaks, known));
    const Anchor anchor = Anchor::at(center.x, center.y, 0);
    HarbourStats harbour;
    auto sea = in.offline ? offlineSea(bounds) : seaGeometry(osm.coastlines,bounds,
        [&](double x,double y){return surveyed.sample(x,y);},harbour.coastline);
    if(in.offline)harbour.coastline="Natural Earth 1:110m approximation";
    const BeachPlan beach(osm,anchor,bounds,sea ? &*sea : nullptr);
    surveyed=beach.sculpt(surveyed);
    for(auto& neighbour:around)neighbour=beach.sculpt(neighbour);
    // What the maps do not say comes first: the crossings the model predicts
    // are bridges, and bridges decide where the roads leave the ground and
    // where the ground is dug under them. Everything after stands on that.
    const GroundAt surveyedGround = [&](double lon, double lat) { return groundPoint(lon, lat, surveyed, anchor); };
    PredictOutput predicted = predictDetails(osm, tile, anchor, surveyedGround, in.osmExtent);
    const GroundField field(surveyed, around);
    const GradePlan grades = planGrades(osm, predicted.structures, field, anchor, bounds);
    const ElevationGrid dug = grades.carves.empty() ? ElevationGrid{} : carvedGround(surveyed, grades);
    // The roads left on the ground are graded into it (gen/grading): level
    // across, smoothed along, banked into the survey beside them.
    nlohmann::json gradingReport;
    const ElevationGrid elevations = gradedGround(grades.carves.empty() ? surveyed : dug, osm.roads, grades, field, &gradingReport);
    const GroundAt ground = [&](double lon, double lat) { return groundPoint(lon, lat, elevations, anchor); };
    const auto elevationAt = [&](double lon, double lat) { return elevations.sample(lon, lat); };

    // Each building belongs to exactly one tile, the one its first point is in.
    std::vector<const OsmWay*> buildings;
    for (const OsmWay& w : osm.buildings) if (tileAt(w.points[0].x, w.points[0].y) == tile) buildings.push_back(&w);
    // A lighthouse is a tower on its node, so the building OSM traced around
    // it is not extruded a second time; one traced with no node becomes one.
    std::vector<OsmNode> lightFeatures = osm.features;
    for (const OsmWay* w : buildings) {
        if (!isLighthouse(w->tags)) continue;
        bool hasNode = false;
        for (const OsmNode& n : osm.features)
            hasNode |= tagOr(n.tags, "man_made") == "lighthouse" && pointInPolygon({n.lon, n.lat}, w->points);
        if (!hasNode) lightFeatures.push_back(tracedLighthouse(*w));
    }
    std::vector<P2> lights;
    for (const OsmNode& n : lightFeatures) if (tagOr(n.tags, "man_made") == "lighthouse") lights.push_back({n.lon, n.lat});
    if (!lights.empty()) {
        std::vector<const OsmWay*> kept;
        for (const OsmWay* w : buildings) {
            if (tagOr(w->tags, "building") == "lighthouse" || tagOr(w->tags, "man_made") == "lighthouse") continue;
            bool covers = false;
            for (const P2& p : lights) covers |= pointInPolygon(p, w->points);
            if (!covers) kept.push_back(w);
        }
        buildings = std::move(kept);
    }
    // The places an extrusion cannot draw: their own trace is not
    // extruded, and their model stands in its place.
    LandmarkPlacement landmarks = placeLandmarks(bounds, ground, buildings);
    buildings = landmarks.kept;
    auto retailWays=interiorBuildings(retailBuildings(buildings,osm,ground),osm,ground);
    buildings.clear();for(auto& w:retailWays)buildings.push_back(&w);
    // Fuel stations: each canopy marked, or inferred where none is mapped.
    nlohmann::json fuelManifest=nlohmann::json::array();
    // The country the answer names, else the bundled borders'.
    const std::string fuelCountry=!osm.country.empty()?osm.country:countryAt(center.x,center.y);
    auto fuelWays=fuelCanopies(buildings,osm,tile,fuelCountry,fuelManifest);
    buildings.clear();for(auto& w:fuelWays)buildings.push_back(&w);

    const RegionProfile& profile = profileFor(center.x, center.y, fuelCountry);
    const ResidentialPlan residential = planResidential(osm, anchor);
    std::map<int64_t,std::string> homeStyles;
    for(const auto& h:residential.homes)homeStyles[h.id]=h.style->key;
    auto applyHomeStyles=[&](std::vector<OsmWay>& ways) {
        for(auto& w:ways)if(auto it=homeStyles.find(w.id);it!=homeStyles.end()) {
            w.tags["r1:residential"]=it->second;
            Ring r;for(auto p:w.points){auto q=anchor.toEngine(p.x,p.y,0);r.push_back({q.x,q.z});}
            if(std::abs(polygonArea(r))<45)w.tags["r1:rural-annex"]="yes";
        }
    };
    applyHomeStyles(fuelWays);
    auto residentialWays=osm.buildings;applyHomeStyles(residentialWays);
    // Korea: the halls of temple and palace compounds (gen/heritage.cpp).
    const size_t heritageHalls=applyHeritageStyles(fuelWays,osm.landcover,fuelCountry);
    applyHeritageStyles(residentialWays,osm.landcover,fuelCountry);
    const bool denseResidentialCore=residential.homes.empty() && residential.stats.value("rejectedDense",0)>0;
    const auto busShelters=denseResidentialCore ? nlohmann::json::array() :
        classifyBusShelters(fuelWays,osm,anchor,residential.stats.value("country",std::string())=="FR");
    const std::string climate = climateAt(profile.climate, center.y);
    const MaterialFor wallMaterial = [](const Swatch& s, bool doubleSided) {
        return surfaceMaterial(s.name, s.color, s.roughness, wallFamily(s.name), doubleSided);
    };
    const MaterialFor roofMaterial = [](const Swatch& s, bool doubleSided) {
        return surfaceMaterial(s.name, s.color, s.roughness, roofFamily(s.name), doubleSided);
    };
    auto buildAtLod = [&](BuildingLod lod) {
        std::vector<const OsmWay*> surroundings;
        surroundings.reserve(residentialWays.size());
        for(const auto& w:residentialWays)surroundings.push_back(&w);
        return buildBuildings(buildings, ground, profile, {0.0, 0.0}, kWorldDetailRadius,
                              kWorldRoofThickness, wallMaterial, roofMaterial, lod,surroundings,solidWallMaterial,closeRoofMaterial);
    };
    BuildingLod buildingLod = BuildingLod::Full;
    BuildingOutput built = buildAtLod(buildingLod);
    const Landcover landcover(osm.landcover);
    // What a garage's forecourt bays stay clear of: every building and road
    // of the neighbourhood, buffered, and its water and green. A bay only
    // meets what reaches near it, so each garage unites only that; each piece
    // is buffered once, for every garage and every LOD below.
    const bool garages=std::any_of(built.interiors.begin(),built.interiors.end(),[](const auto& p){return p.recipe=="garage";});
    struct Obstacle { int kind; double buffer; Ring ring; Box box; std::optional<clip::Paths64> paths; };
    std::vector<Obstacle> obstacles;
    std::optional<BoxIndex> obstacleIndex;
    auto forecourtExclusions=[&](const Box& bays) {
        if(!garages)return clip::Paths64{};
        if(!obstacleIndex) {
            obstacleIndex.emplace(64.);
            auto add=[&](const OsmWay& w,int kind,double buffer) {
                Ring ring;for(auto q:w.points){auto x=anchor.toEngine(q.x,q.y,0);ring.push_back({x.x,x.z});}
                const Box box=boxOf(ring).grown(buffer+.01);
                obstacleIndex->add(obstacles.size(),box);obstacles.push_back({kind,buffer,std::move(ring),box,std::nullopt});
            };
            for(const auto& w:osm.buildings)add(w,0,.4);
            for(const auto& road:osm.roads)add(road,1,roadWidth(road.tags)/2+.4);
            for(const auto& w:osm.landcover)if(tagOr(w.tags,"natural")=="water"||has(w.tags,"water")||
                tagOr(w.tags,"leisure")=="park"||tagOr(w.tags,"landuse")=="forest"||tagOr(w.tags,"natural")=="wood")add(w,2,0);
        }
        // Past the bays' reach, a margin. Around the bays this union has the
        // edges a union of the whole neighbourhood has; only where a far piece
        // crosses a near one is a vertex rounded elsewhere, under a millimetre:
        // only a bay grazing an obstacle by a sliver of 0.001 m² could tell.
        const Box reach=bays.grown(5.);
        clip::Paths64 near;
        for(size_t i:obstacleIndex->near(reach)) {
            auto& o=obstacles[i];
            if(!o.box.overlaps(reach))continue;
            if(!o.paths)o.paths=o.kind==0?clip::bufferRing(o.ring,o.buffer):o.kind==1?clip::bufferLine(o.ring,o.buffer):
                clip::Paths64{clip::kMetres.path(o.ring)};
            near.insert(near.end(),o.paths->begin(),o.paths->end());
        }
        return clip::unite(near);
    };
    auto approaches=[&] {
        for(auto& p:built.interiors) {
            auto groundAt=[&](double u,double v){
                const auto a=p.point(u,v);const auto geo=anchor.toGeodetic(a.x,0,a.y);return ground(geo.x,geo.y).y;};
            p.approach=groundAt(0,-4)+.09;p.steps=0;p.stairBase=p.approach;
            // A door above the ground is reached by steps, never a long
            // slope: risers of at most kRiser down to where the flight meets
            // the ground, found again as the flight grows.
            double foot=groundAt(0,-InteriorPlan::stairRun(1))+.02;
            int steps=0;
            for(int pass=0;pass<4&&p.floor-foot>=.1;++pass) {
                steps=std::min(24,int(std::ceil((p.floor-foot)/InteriorPlan::kRiser)));
                foot=groundAt(0,-InteriorPlan::stairRun(steps))+.02;
            }
            if(steps>0&&p.floor-foot>=.1) {
                p.steps=std::max(1,std::min(24,int(std::ceil((p.floor-foot)/InteriorPlan::kRiser))));
                p.approach=foot;
                const double run=InteriorPlan::stairRun(p.steps),half=p.width/2+.4;
                double lowest=foot;
                for(double u:{-half,0.,half})for(double v:{0.,-run/2,-run})lowest=std::min(lowest,groundAt(u,v));
                p.stairBase=lowest;
            }
            p.exteriorVehicles.clear();
            if(p.recipe!="garage")continue;
            Box bays;
            for(double u:{-3.5,3.5})for(double v:{-8.,-3.})for(double side:{-1.15,1.15})bays.add(p.point(u+side,v));
            const clip::Paths64 exclusions=forecourtExclusions(bays);
            for(double u:{-3.5,3.5}) {
                Ring bay{p.point(u-1.15,-8),p.point(u+1.15,-8),p.point(u+1.15,-3),p.point(u-1.15,-3)};
                clip::Paths64 shape{clip::kMetres.path(bay)};
                bool clear=clip::area(clip::intersect(shape,exclusions))<.001;
                double lowest=1e9,highest=-1e9;
                for(auto at:bay) {
                    const auto g=anchor.toGeodetic(at.x,0,at.y);const auto cover=landcover.at(g.x,g.y);
                    if(cover&&(*cover=="water"||*cover=="forest"||*cover=="park"))clear=false;
                    auto y=ground(g.x,g.y).y;lowest=std::min(lowest,y);highest=std::max(highest,y);
                }
                if(clear&&highest-lowest<.4) {
                    const auto at=p.point(u,-5.5);const auto g=anchor.toGeodetic(at.x,0,at.y);
                    p.exteriorVehicles.push_back(ground(g.x,g.y));
                }
            }
        }
    };
    approaches();
    std::vector<Ring> footprints = built.footprints;
    footprints.insert(footprints.end(), landmarks.solids.begin(), landmarks.solids.end());
    std::vector<double> tops = built.tops;
    tops.insert(tops.end(), landmarks.solidTops.begin(), landmarks.solidTops.end());
    // A totem by the road for each station, clear of what already stands.
    CanopyBook totems;totems.stations=built.fuelStations;
    placeFuelTotems(osm.roads,anchor,ground,footprints,totems);
    footprints.insert(footprints.end(),totems.obstacles.begin(),totems.obstacles.end());
    tops.insert(tops.end(),totems.obstacleTops.begin(),totems.obstacleTops.end());
    const nlohmann::json totemLettering=totems.lettering;
    nlohmann::json fuelCanopiesJson=totems.stations;
    for(auto& c:fuelCanopiesJson){c.erase("ring");c.erase("centre");c.erase("ground");}
    std::vector<MeshPart> totemParts=totems.parts();

    // Rank 9: the terrain partitioned by what OSM says the ground is.
    const auto tidal = tidalWater(osm.landcover, osm.maritime);
    const bool aridChannels=fuelCountry=="MA" && center.y<32.;
    const clip::Paths64 inland = inlandWaterRegion(osm.waterways, anchor,aridChannels,osm.waterAreas);
    const clip::Paths64 dryChannels=aridChannels?intermittentChannelRegion(osm.waterways,anchor):clip::Paths64{};
    const auto inlandAt = [&](double lon, double lat) {
        const P3 p = anchor.toEngine(lon, lat, 0.0);
        return clip::contains(inland, P2{p.x, p.z});
    };
    const Cells cells(bounds, kWaterGrid, sea ? &*sea : nullptr, landcover, elevationAt,
                      tidal ? &*tidal : nullptr, inlandAt);
    harbour.seaCells = cells.seaCells();

    // Use the same final dimensional plan for surrounding buildings too, before
    // any render-detail degradation. Raw height/level tags are never the score.
    std::map<int64_t,const OsmWay*> contextById;
    for (const auto& w:residentialWays) contextById[w.id]=&w;
    for (const auto* w:buildings) contextById[w->id]=w;
    std::vector<const OsmWay*> surroundingBuildings,nearbyBuildings;
    const double marginLat=270./111320.,marginLon=marginLat/std::max(.05,std::cos(radians(center.y)));
    for (const auto& [id,w]:contextById) {
        surroundingBuildings.push_back(w);
        const auto box=boxOf(w->points);
        if (box.overlaps({bounds.west-marginLon,bounds.south-marginLat,bounds.east+marginLon,bounds.north+marginLat}))
            nearbyBuildings.push_back(w);
    }
    const auto finalBuildingHeights=predictBuildingHeights(nearbyBuildings,ground,profile,surroundingBuildings);
    const GroundInference groundInference(osm,bounds,profile,fuelCountry,finalBuildingHeights);
    auto classify = [&](double x, double y) -> std::string {
        if (cells.at(x, y) > 0) return "water";
        const auto coastal=anchor.toEngine(x,y,0);
        if(beach.sand({coastal.x,coastal.z}))return "sand";
        const std::string* found = landcover.at(x, y);
        if(beach.behindCoastalRoad({coastal.x,coastal.z})||
           (beach.protectedHarbour({coastal.x,coastal.z})&&found&&*found=="sand"))found=nullptr;
        const std::string name = groundInference.at(x,y,found);
        if (name == "water") return name;
        return name + coldSuffix(y, elevations.sample(x, y), climate);
    };
    auto terrainAdjust=[&](int r,int c,double h) {
        const auto p=anchor.toEngine(bounds.west+(bounds.east-bounds.west)*c/kWaterGrid,
            bounds.south+(bounds.north-bounds.south)*r/kWaterGrid,0);
        return !beach.protectedHarbour({p.x,p.z})&&std::abs(beach.sample({p.x,p.z}).inland)<100 ? h : cells.adjust(r,c,h);
    };
    TerrainGrid drawnGround;
    auto terrain = buildTerrain(bounds, elevations, anchor, classify,
                                terrainAdjust, &drawnGround);
    std::map<std::string, int> groundStats;
    for (auto& [name, mesh] : terrain) groundStats[name] = int(mesh.indices.size() / 3);
    const auto roadside = contextualRoads(grades.roads, osm.buildings, anchor);
    const std::vector<OsmWay> roads = clipRoads(roadside, bounds);
    std::map<P2, double> laneLevels = grades.levels;
    for (const OsmWay& w : roads)
        if (taggedYes(w.tags, "bridge") || has(w.tags, "r1:raised"))
            for (const P2& p : w.points)
                if (!laneLevels.count(p))
                    if (auto level = grades.levelAt(p)) laneLevels[p] = *level;
    const GroundAt roadGround = [&](double lon, double lat) {
        auto it = laneLevels.find({lon, lat});
        return it == laneLevels.end() ? ground(lon, lat) : anchor.toEngine(lon, lat, it->second);
    };
    nlohmann::json laneGraph = buildLaneGraph(roads, roadGround, int(buildings.size()), center.x, center.y,
                                           osm.features, osm.turnRestrictions);
    // The streets lie on the ground drawn, above the sea it meets.
    StreetOutput streets = buildStreets(roadside, osm.features, elevations,
                                        anchor, footprints,
                                        [&](int r, int c, double h) { return cells.roadLevel(r, c, h); },fuelCountry,
                                        sea ? clip::unite(inland,projectWater(sea->region,anchor)) : inland,&laneGraph);
    streets.stats["countrySource"]=osm.country.empty()?"bundled borders":"OSM boundary (ISO3166-1)";
    const auto markedLanes=streets.stats.at("trafficMarkedLanes").get<std::vector<size_t>>();
    for(auto& control:laneGraph["controls"])
        control["stopLineDrawn"]=std::find(markedLanes.begin(),markedLanes.end(),control["lane"].get<size_t>())!=markedLanes.end();
    std::vector<InteriorPlan> stores;
    for(const auto& p:built.interiors)if(retailInterior(p.recipe))stores.push_back(p);
    const ParkingOutput parking=buildRetailParking(osm,stores,footprints,elevations,anchor);
    const GardenOutput gardens=buildGardens(osm,residential,tile,anchor,elevations,streets.ground,
        sea ? clip::unite(inland,projectWater(sea->region,anchor)) : inland);
    Mesh inlandMesh(UvMode::Planar);
    const clip::Paths64 tileRegion=projectWater({clip::kDegrees.path({
        {bounds.west,bounds.south},{bounds.east,bounds.south},
        {bounds.east,bounds.north},{bounds.west,bounds.north}})},anchor);
    clip::Paths64 visibleInland = clip::intersect(inland,tileRegion);
    if (sea) visibleInland = clip::subtract(visibleInland, projectWater(sea->region, anchor));
    if (tidal) visibleInland = clip::subtract(visibleInland, projectWater(*tidal, anchor));
    // No water is drawn over a street: what the water region says of a road
    // (a river's assumed width, a canal's edge) is wrong where the road is.
    visibleInland = clip::subtract(visibleInland, streets.ground);
    if (!visibleInland.empty()) Drape(elevations, anchor).lay(visibleInland, 0.12, inlandMesh);
    BridgeOutput bridges = buildBridges(grades, bounds, elevations, anchor,fuelCountry);
    // A road at its own level wins where it is: the drawn ground is cut under
    // it, and a cutting joins its edge to higher ground (gen/grading).
    nlohmann::json cuttingReport;
    Mesh cuttings = cutUnderRaisedRoads(terrain, bridges.raised, &cuttingReport);
    gradingReport["cuttings"] = cuttingReport;
    std::vector<MeshPart> terrainParts;
    for (auto& [name, mesh] : terrain) {
        if (mesh.empty()) continue;
        const Swatch& swatch = groundSwatch(name, profile);
        terrainParts.push_back({"Ground \xE2\x80\x94 " + swatch.name, smoothSurface(mesh),
                                surfaceMaterial(swatch.name, swatch.color, swatch.roughness,
                                                groundFamily(name, profile.ground.name, climate))});
    }
    if (!cuttings.empty())
        terrainParts.push_back({"Road cuttings", std::move(cuttings),
                                surfaceMaterial("Road cutting", {0.19, 0.17, 0.14}, 0.95, std::string("rock"), true)});
    // Road centre lines in engine metres, so a bench faces its street.
    std::vector<Segment2> roadSegments;
    for (const OsmWay& w : roads) {
        const P3 a = ground(w.points.front().x, w.points.front().y), b = ground(w.points.back().x, w.points.back().y);
        roadSegments.push_back({{a.x, a.z}, {b.x, b.z}});
    }
    Works works = buildWorks(osm.maritime, lightFeatures, ground, anchor, cells, harbour);
    // Runways, taxiways, aprons and what is parked on them; one helicopter
    // per military base. Nothing parks in water, inside the tile or out.
    const AirportOutput airports = buildAirports(osm, tile, elevations, anchor, [&](double lon, double lat) {
        if (bounds.west <= lon && lon <= bounds.east && bounds.south <= lat && lat <= bounds.north) return cells.at(lon, lat) != 0;
        const std::string* c = landcover.at(lon, lat);
        return c && *c == "water";
    });

    const auto beachParts=beach.surfaces(elevations,streets.ground);
    auto assemble = [&](std::vector<MeshPart>& harbourParts, bool baselineBuildings = true) {
        std::vector<MeshPart> parts;
        for (auto* list : {&terrainParts, &streets.parts, &bridges.parts, &harbourParts,
                          baselineBuildings ? &built.parts : &built.staticParts})
            for (MeshPart& p : *list) parts.push_back(p);
        for (const MeshPart& p : airports.parts) parts.push_back(p);
        for (const MeshPart& p : parking.parts) parts.push_back(p);
        for (const MeshPart& p : totemParts) parts.push_back(p);
        for (const MeshPart& p : gardens.parts) parts.push_back(p);
        for (const MeshPart& p : beachParts) parts.push_back(p);
        if(!dryChannels.empty()) {
            Mesh bed(UvMode::Planar);
            Drape(elevations,anchor).lay(clip::subtract(dryChannels,streets.ground),.045,bed);
            if(!bed.empty())parts.push_back({"Intermittent dry riverbed",std::move(bed),
                surfaceMaterial("Dry wadi gravel",{.25,.205,.15},.94,"rock")});
        }
        return parts;
    };
    std::vector<MeshPart> parts = assemble(works.parts);
    const size_t target = std::min(in.profile.targetVertices, kTileVertexBudget);
    // The target is a soft share of the resident neighbourhood, capped at the
    // density trigger. Rebuild only the building meshes: their
    // footprints, street cut-outs and continuous terrain stay the same.
    for (BuildingLod lod : {BuildingLod::UnifiedBase, BuildingLod::SimpleRoofline}) {
        if (vertexCount(parts) + landmarks.vertices <= target) break;
        buildingLod = lod;
        built = buildAtLod(lod);
        approaches();
        parts = assemble(works.parts);
    }
    if (vertexCount(parts) + landmarks.vertices > kTileVertexBudget && harbour.piers) {
        // Drop pier piles to help the resident arena. An over-target tile is
        // still visitable; this reduction is recorded as `pilesDropped`.
        HarbourStats bare;
        works = buildWorks(osm.maritime, lightFeatures, ground, anchor, cells, bare, false);
        parts = assemble(works.parts);
        harbour.pilesDropped = true;
    }
    const size_t vertices = vertexCount(parts) + landmarks.vertices;
    const size_t indices = indexCount(parts);
    const bool ocean = in.offline
        ? (sea && sea->area() >= (bounds.east - bounds.west) * (bounds.north - bounds.south) * (1 - 1e-9))
        : [&] {
              if (!buildings.empty() || !osm.roads.empty()) return false;
              for (double h : elevations.values) if (std::abs(h) >= 0.01) return false;
              return true;
          }();
    // The sea frozen over: the pack replaces the open ocean, and is walked on.
    std::optional<IceTile> pack;
    if (ocean && in.seaIce && in.seaIce->any(bounds)) {
        pack = buildIceTile(tile, anchor, *in.seaIce);
    }
    int triangles = 0, inferred = 0;
    for (const auto& [name, n] : groundStats) {
        triangles += n;
        if (name.rfind(kInferred,0)==0) inferred += n;
    }
    const double measuredGround = 1.0 - double(inferred) / std::max(1, triangles);

    CookedTile out;
    out.minimap = makeMiniMapTile(osm.roads, osm, bounds);
    out.tile = tile;
    nlohmann::json boats = nlohmann::json::array();
    Scatter props, nature;
    // Nobody walks on the open sea or on the pack.
    nlohmann::json crowd = {{"revision", kCrowdRevision}, {"nodes", nlohmann::json::array()},
                            {"links", nlohmann::json::array()}, {"seats", nlohmann::json::array()}, {"people", 0}};
    out.seaIce = in.seaIce;
    if (pack) {
        out.parts = pack->parts;
        if (pack->openWater) {
            // Sheltered water: a lead does not carry the ocean's swell.
            auto leads = seaNode(bounds, anchor, "Leads");
            leads["amplitude"] = 0.03;
            leads["wavelength"] = 6.0;
            out.props.push_back(leads);
        }
        props.stats = {{"placed", 0}, {"droppedForBudget", 0}, {"byKind", nlohmann::json::object()}};
        nature.stats = {{"revision", 3}, {"placed", 0}};
    } else if (ocean) {
        out.ocean = seaNode(bounds, anchor, "Ocean");

        props.stats = {{"placed", 0}, {"droppedForBudget", 0}, {"byKind", nlohmann::json::object()}};
        nature.stats = {{"revision", 3}, {"placed", 0}};
    } else {
        // Mask grass against the same complete baseline geometry used by the
        // density policy, then retain only always-visible parts for rendering.
        // Building visuals and collision shells are independently streamable.
        // Grass where the ground is drawn grassy, under nothing laid on it.
        std::vector<const MeshPart*> laid;
        for (const MeshPart& p : parts)
            if (p.name.rfind("Ground \xE2\x80\x94 ", 0) != 0) laid.push_back(&p);
        out.grass = grassCover(
            drawnGround, [&](const std::string& cls) { return groundFamily(cls, profile.ground.name, climate); },
            [&](const std::string& cls) { return groundSwatch(cls, profile).color; }, laid, footprints);
        if (!out.grass.empty()) {
            const Material ground = surfaceMaterial(out.grass.family, {0.0, 0.0, 0.0}, 1.0, out.grass.family);
            out.grassUvScale = ground.uvScale;
            out.grassVariation = ground.variation;
        }
        out.parts = assemble(works.parts, false);
        out.buildings = std::move(built.visuals);
        for (MeshPart& p : built.parts) {
            const bool open = std::any_of(built.staticParts.begin(), built.staticParts.end(),
                [&](const MeshPart& shelter) { return p.name == shelter.name && p.material == shelter.material; });
            if (!open) out.buildingCollisions.push_back(std::move(p));
        }
        if (!inlandMesh.empty()) {
            auto water = seaNode(bounds, anchor, "Inland water");
            water["amplitude"] = 0.045;
            water["wavelength"] = 5.0;
            water["choppiness"] = 0.08;
            water["foamIntensity"] = 0.01;
            water["shoreFoam"] = 0.0;
            std::ostringstream surface;
            surface << std::fixed << std::setprecision(3);
            for (uint32_t index : inlandMesh.indices) {
                const P3 p = inlandMesh.positions[index];
                surface << p.x << ' ' << p.y << ' ' << p.z << ' ';
            }
            water["surface"] = surface.str();
            out.props.push_back(std::move(water));
        }
        std::vector<const OsmNode*> inTile;
        for (const OsmNode& f : osm.features)
            if (bounds.west <= f.lon && f.lon <= bounds.east && bounds.south <= f.lat && f.lat <= bounds.north)
                inTile.push_back(&f);
        props = planProps(inTile, ground, profile, roadSegments);
        std::vector<const OsmWay*> nearbyBuildings;
        for (const OsmWay& b : osm.buildings) nearbyBuildings.push_back(&b);
        crowd = buildWalkGraph(roads, osm.features, nearbyBuildings, footprints, elevations, anchor, props.nodes);
        // Measured canopy places real trees; the budget must hold a tile's
        // trees, not a sample of them (see kMeasuredNatureBudget).
        nature = planNature(osm, tile, anchor, ground, in.canopy ? kMeasuredNatureBudget : 320,
                            in.canopy ? &*in.canopy : nullptr, &roadside, &gardens.drives);
        const auto coastalWater = sea ? projectWater(sea->region, anchor) : clip::Paths64{};
        const auto understory = planUnderstory(osm, tile, anchor, ground, roadside, gardens.drives,512,
            [&](P2 p) {return !beach.sand(p) && !clip::contains(coastalWater,p);});
        for (const auto& node : understory.nodes) nature.nodes.push_back(node);
        nature.stats["understory"] = understory.stats;
        const auto beforeBeachNature=nature.nodes.size();
        nature.nodes.erase(std::remove_if(nature.nodes.begin(),nature.nodes.end(),[&](const nlohmann::json& n){
            const auto name=n.value("name",std::string());
            if(name.find("osm-point")!=std::string::npos||name.find("osm-row")!=std::string::npos||
               name.find("canopy-measured")!=std::string::npos)return false;
            const auto& p=n.at("transform").at("position");
            if (name.rfind("Understory ",0)==0 && clip::contains(coastalWater,P2{p[0].get<double>(),p[2].get<double>()})) return true;
            return beach.sand({p[0].get<double>(),p[2].get<double>()});
        }),nature.nodes.end());
        nature.stats["beachExcludedInferred"]=beforeBeachNature-nature.nodes.size();
        nature.stats["placed"]=nature.nodes.size();
        const size_t lowCount = std::count_if(nature.nodes.begin(), nature.nodes.end(), [](const auto& n) {
            return n.value("name",std::string()).rfind("Understory ",0)==0;
        });
        nature.stats["understory"]["placed"] = lowCount;
        nature.stats["understory"]["excludedWaterOrSand"] = understory.nodes.size() - lowCount;
        maskUnderstoryGrass(out.grass,nature.nodes);
        // The signs were placed on the surveyed ground: they stand on the dug
        // one, or on the embankment beside them.
        for (auto& n : predicted.nodes) {
            auto& position = n["transform"]["position"];
            const P3 geo = anchor.toGeodetic(position[0].get<double>(), 0.0, position[2].get<double>());
            const auto raised = grades.levelNear({geo.x, geo.y}, 5.0);
            position[1] = raised ? anchor.toEngine(geo.x, geo.y, *raised).y : ground(geo.x, geo.y).y;
        }
        // The landmark first after the ground: it is what the player came to
        // see, and the game swaps its far model out once it has streamed.
        for (auto& n : landmarks.nodes) out.props.push_back(n);
        // Road signs precede decorative props in the bounded import queue.
        for (auto& n : predicted.nodes) out.props.push_back(n);
        for (auto& n : nature.nodes) out.props.push_back(n);
        for (auto& n : props.nodes) out.props.push_back(n);
        if (cells.hasSea()) {
            auto surf=beach.water(elevations,streets.ground);
            out.props.push_back(surf.is_null()?seaNode(bounds,anchor):surf);
        }
        const auto berths = planBoats(osm, anchor, cells, profile, climate, harbour);
        auto [boatChildren, manifest] = boatNodes(berths, anchor);
        boats = manifest;
        for (auto& n : boatChildren) out.props.push_back(n);
        for (auto& n : planContainers(osm, anchor, cells, footprints, ground, harbour)) out.props.push_back(n);
    }
    nlohmann::json footprintJson = nlohmann::json::array(), topJson = nlohmann::json::array();
    for (double t : tops) topJson.push_back(pyround(t, 2));
    for (const Ring& r : footprints) {
        nlohmann::json ring = nlohmann::json::array();
        for (const P2& p : r) ring.push_back({p.x, p.y});
        footprintJson.push_back(ring);
    }
    // What the player walks on: the pack's own surface where the sea is frozen.
    const ElevationGrid& walked = pack ? pack->grid : elevations;
    nlohmann::json digJson = nlohmann::json::array();
    for (const GradePlan::Carve& c : grades.carves) digJson.push_back({c.at.x, c.at.y, c.radius});
    nlohmann::json elevationRows = nlohmann::json::array();
    for (int r = 0; r < walked.size; ++r) {
        nlohmann::json row = nlohmann::json::array();
        for (int c = 0; c < walked.size; ++c) row.push_back(pack ? pyround(walked.at(r, c), 3) : walked.at(r, c));
        elevationRows.push_back(row);
    }
    if (ocean) {
        laneGraph = {{"nodes", nlohmann::json::array()}, {"lanes", nlohmann::json::array()}, {"cars", 0},
                     {"leftHand", laneGraph["leftHand"]}};
    }
    // Variant geometry is deliberately outside the density count above: three
    // levels are prepared on the worker, but only the chosen level is resident.
    // The startup share needs just Far, so a dense tile can appear before Near.
    size_t residentVertices = vertexCount(out.parts) + (ocean || pack ? 0 : landmarks.vertices);
    size_t residentIndices = indexCount(out.parts);
    std::array<size_t, 3> levelVertices{}, levelIndices{};
    size_t reducedVertices = 0, reducedIndices = 0;
    nlohmann::json buildingLods = {{"revision", 1}, {"count", out.buildings.size()},
                                  {"buildings", nlohmann::json::array()}};
    const char* levelNames[] = {"near", "mid", "far"};
    for (const BuildingVisual& building : out.buildings) {
        nlohmann::json levels = nlohmann::json::array();
        for (size_t level = 0; level < building.levels.size(); ++level) {
            auto count = meshCounts(building.levels[level]);
            levelVertices[level] += count["vertices"].get<size_t>();
            levelIndices[level] += count["indices"].get<size_t>();
            count["name"] = levelNames[level];
            levels.push_back(std::move(count));
        }
        residentVertices += vertexCount(building.levels[2]);
        residentIndices += indexCount(building.levels[2]);
        auto reduced = meshCounts(building.reducedNear);
        reducedVertices += reduced["vertices"].get<size_t>();
        reducedIndices += reduced["indices"].get<size_t>();
        buildingLods["buildings"].push_back({{"id", building.id}, {"footprint", building.footprint},
            {"bounds", {{"low", {building.low.x, building.low.y, building.low.z}},
                        {"high", {building.high.x, building.high.y, building.high.z}}}},
            {"levels", levels}, {"reducedNear", reduced}});
    }
    buildingLods["levels"] = nlohmann::json::array();
    for (size_t level = 0; level < levelVertices.size(); ++level)
        buildingLods["levels"].push_back({{"name", levelNames[level]}, {"vertices", levelVertices[level]},
            {"indices", levelIndices[level]}, {"triangles", levelIndices[level] / 3}});
    buildingLods["reducedNear"] = {{"vertices", reducedVertices}, {"indices", reducedIndices},
                                  {"triangles", reducedIndices / 3}};
    out.manifest = {
        {"generationProfile", in.profile.identity()},
        {"key", tile.key()}, {"row", tile.row}, {"col", tile.col}, {"lon", center.x}, {"lat", center.y},
        {"bounds", {{"south", bounds.south}, {"west", bounds.west}, {"north", bounds.north}, {"east", bounds.east}}},
        {"elevations", elevationRows}, {"footprints", footprintJson}, {"footprintTops", topJson},
        // The landmark models are nodes, not tile geometry, but they share
        // the arena, so the residency count includes them.
        {"vertices", pack ? vertexCount(pack->parts) : ocean ? 0 : vertices},
        // The arena holds indices too (three for every vertex it holds): a
        // finely gridded tile reaches that limit before the vertex one.
        {"indices", pack ? indexCount(pack->parts) : ocean ? 0 : indices},
        {"residentVertices", residentVertices}, {"residentIndices", residentIndices},
        {"buildingLods", buildingLods},
        {"buildings", buildings.size()}, {"surface", pack ? "sea-ice" : ocean ? "ocean" : "land"},
        {"source", std::string(in.offline ? "Natural Earth 1:110m; " : "OpenStreetMap; ") + in.elevationSource},
        {"elevationSource", in.elevationSource}, {"offlineApproximation", in.offline || in.groundPending},
        {"groundPending", in.groundPending},
        // What joining the neighbours' ground moved: a measurement moved toward
        // a better or an equal one (gen/seams), said rather than hidden.
        {"groundSeams", {{"largestShiftM", pyround(in.seams.largestShift, 3)}, {"neighboursKnown", in.seams.neighbours}}},
        // Where the ground was dug under a bridge (lon, lat, radius m): each tile
        // solves its bridges on its own window, so two tiles may dig a seam differently.
        {"groundDigs", digJson},
        {"region", profile.name}, {"regionTier", profile.tier}, {"climate", climate},
        {"osmQueryVersion", osm.queryVersion},
        {"ground", {{"measuredFraction", pyround(measuredGround, 4)}, {"trianglesByClass", groundStats},
                    {"inference",groundInference.report()}}},
        {"grass", {{"grassy", pyround(out.grass.grassy, 4)}, {"laidOver", pyround(out.grass.laid, 4)}}},
        {"peaks", peakReport},
        {"water", pack ? pack->water : cells.rows()}, {"decks", works.decks},
        {"dryStreets", pack || ocean ? nlohmann::json::array() : dryStreets(streets.ground, cells, anchor)}, {"boats", boats}, {"harbour", harbour.json()},
        {"props", props.stats},
        {"beach",beach.report()}, {"beachSpots",ocean||pack?nlohmann::json::array():beach.population(elevations,streets.ground)},
        {"aircraft", ocean ? nlohmann::json::array() : airports.aircraft}, {"airports", airports.stats},
        {"airportsPending", in.airportsPending}, {"provisional", in.provisional}, {"landmarks", ocean ? nlohmann::json::array() : landmarks.manifest},
        {"landmarkRevision", kLandmarkRevision},
        {"landmarkReplacedWays", ocean ? nlohmann::json::array() : landmarks.replaced},
        {"nature", nature.stats}, {"streets", streets.stats},
        {"roadSurface", [&]{
            nlohmann::json contours=nlohmann::json::array();
            for(const auto& path:streets.carriageway) {
                nlohmann::json ring=nlohmann::json::array();
                for(const auto& point:path)ring.push_back({double(point.x)/1000.,double(point.y)/1000.});
                contours.push_back(std::move(ring));
            }
            return contours;
        }()},
        {"residential", gardens.stats},
        {"predicted", ocean || pack ? nlohmann::json({{"revision", kPredictRevision}, {"signs", 0}}) : predicted.stats},
        {"bridges", bridges.stats}, {"roadGrading", gradingReport}, {"raised", ocean || pack ? nlohmann::json::array() : bridges.raised}, {"traffic", laneGraph}, {"crowd", crowd},
        {"inference", built.stats.json()},
        {"buildingGeometryLod", buildingLod == BuildingLod::Full ? "full" :
                                buildingLod == BuildingLod::UnifiedBase ? "unified-base" : "simple-roofline"},
        {"seaIce", pack ? pack->stats : in.seaIce ? nlohmann::json({{"source", in.seaIce->source}, {"frozen", false}})
                                               : nlohmann::json()},
        {"generator", "C++"}};
    out.manifest["groundEdges"] = {{"south", nlohmann::json::array()}, {"north", nlohmann::json::array()}};
    for (const auto& p : walked.southEdge) out.manifest["groundEdges"]["south"].push_back({p.x, p.y});
    for (const auto& p : walked.northEdge) out.manifest["groundEdges"]["north"].push_back({p.x, p.y});
    out.manifest["interiors"]=nlohmann::json::array();
    for(const auto& p:built.interiors)out.manifest["interiors"].push_back(p.json());
    out.manifest["interiorStreaming"]={{"revision",1},{"observationsQueried",osm.interiorUsesQueried},
        {"loadRadius",65},{"releaseRadius",85},{"maxActive",2},{"maxVertices",24000},{"unavailable",built.interiorUnavailable}};
    out.manifest["retail"]={{"revision",1},{"stores",stores.size()},
        {"parking",parking.manifest},{"observationsQueried",osm.retailQueried}};
    const std::string fuelWord=fuelTitle(fuelCountry);
    out.manifest["fuel"]={{"revision",1},{"stations",fuelManifest},{"canopies",fuelCanopiesJson},
        {"country",fuelCountry},{"countrySource",osm.country.empty()?"bundled borders":"OSM boundary (ISO3166-1)"},
        {"title",fuelWord.empty()?"brand (no word listed for this country)":
            facadeLettering(fuelWord,14.0,0.4)?fuelWord:"brand (the sign font cannot spell "+fuelWord+")"},
        {"openRoofs",built.openRoofs},{"observationsQueried",osm.fuelQueried}};
    nlohmann::json lettering=built.lettering;
    for(const auto& l:totemLettering)lettering.push_back(l);
    out.manifest["lettering"]=lettering;
    out.manifest["busShelters"]=busShelters;
    out.manifest["heritageHalls"]={{"style",heritageStyleKey(fuelCountry)},{"buildings",heritageHalls},
        {"source","inferred: Korean heritage compound or dated building (gen/heritage.cpp)"}};
    // The land animals living here: drawn from the ground as it is drawn,
    // the buildings, the country and the climate (gen/fauna.hpp).
    {
        FaunaInput faunaIn;
        faunaIn.tile = tile;
        faunaIn.bounds = bounds;
        faunaIn.anchor = &anchor;
        faunaIn.classify = classify;
        faunaIn.family = [&](const std::string& cls) { return groundFamily(cls, profile.ground.name, climate); };
        faunaIn.footprints = &footprints;
        faunaIn.landcover = &osm.landcover;
        faunaIn.country = fuelCountry;
        faunaIn.climate = climate;
        faunaIn.ocean = ocean;
        faunaIn.seaIce = bool(pack);
        out.manifest["fauna"] = planFauna(faunaIn);
    }
    out.cookMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    return out;
}

}  // namespace r1
