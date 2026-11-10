#include "check.hpp"
#include "gen/buildings.hpp"

#include <algorithm>

using namespace r1;

namespace {
Ring rectangle(double x, double z, double width = 12, double depth = 8) {
    return {{x,z},{x+width,z},{x+width,z+depth},{x,z+depth}};
}
BuildingOutput visualBuildings(const std::vector<std::pair<Ring,Tags>>& input,
                               BuildingLod lod = BuildingLod::Full, bool textured = false) {
    std::vector<OsmWay> owned;
    int64_t id=900;
    for (const auto& [ring,tags] : input) {
        owned.push_back({id++,ring,tags});owned.back().points.push_back(ring.front());
    }
    std::vector<const OsmWay*> ways;
    for (const auto& way : owned) ways.push_back(&way);
    MaterialFor material;
    if (textured) material=[](const Swatch& s,bool doubleSided) {
        Material m;m.name=s.name;m.color={s.color[0],s.color[1],s.color[2],1};m.doubleSided=doubleSided;
        m.baseColorTexture="scan_albedo";m.normalTexture="scan_normal";m.metallicRoughnessTexture="scan_mr";
        return m;
    };
    return buildBuildings(ways,[](double x,double z){return P3{x,0,z};},profileByKey("CHAMONIX"),
                          {0,0},-1,0,material,material,lod);
}
size_t triangleCount(const std::vector<MeshPart>& parts) {
    size_t count=0;for (const auto& part:parts) count+=part.mesh.indices.size()/3;return count;
}
double top(const std::vector<MeshPart>& parts) {
    double result=-1e300;
    for (const auto& part:parts) for (const auto& p:part.mesh.positions) result=std::max(result,p.y);
    return result;
}
bool covers(const std::vector<MeshPart>& parts,P3 point) {
    auto dot=[](P3 a,P3 b){return a.x*b.x+a.y*b.y+a.z*b.z;};
    auto minus=[](P3 a,P3 b){return P3{a.x-b.x,a.y-b.y,a.z-b.z};};
    for (const auto& part:parts) for (size_t i=0;i+2<part.mesh.indices.size();i+=3) {
        const auto a=part.mesh.positions[part.mesh.indices[i]],b=part.mesh.positions[part.mesh.indices[i+1]],
                   c=part.mesh.positions[part.mesh.indices[i+2]];
        const auto n=faceNormal(a,b,c),v0=minus(b,a),v1=minus(c,a),v2=minus(point,a);
        if (std::abs(dot(n,v2))>1e-6) continue;
        const double aa=dot(v0,v0),ab=dot(v0,v1),bb=dot(v1,v1),ac=dot(v0,v2),bc=dot(v1,v2);
        const double den=aa*bb-ab*ab;if (std::abs(den)<1e-12) continue;
        const double u=(bb*ac-ab*bc)/den,v=(aa*bc-ab*ac)/den;
        if (u>=-1e-8 && v>=-1e-8 && u+v<=1+1e-8) return true;
    }
    return false;
}
}  // namespace

TEST(BuildingVisuals, capture_keeps_every_baseline_triangle_in_its_building) {
    const auto out=visualBuildings({{rectangle(0,0),{{"height","9"},{"roof:shape","gabled"}}},
                                    {rectangle(40,0),{{"height","14"},{"roof:shape","flat"}}}});
    CHECK(out.visuals.size()==2 && out.staticParts.empty());
    size_t captured=0;
    for (size_t b=0;b<out.visuals.size();++b) {
        const auto& visual=out.visuals[b];CHECK(visual.id==900+int64_t(b));CHECK(visual.footprint==b);
        captured+=triangleCount(visual.reducedNear);
        for (const auto& part:visual.reducedNear) for (const auto& p:part.mesh.positions) {
            CHECK(p.x>=double(b)*40-1 && p.x<=double(b)*40+13);
        }
    }
    CHECK(captured==triangleCount(out.parts));
}

TEST(BuildingVisuals, skyscrapers_keep_full_height_in_every_lod_and_collision_shell) {
    for(auto lod:{BuildingLod::Full,BuildingLod::UnifiedBase,BuildingLod::SimpleRoofline}) {
        const auto out=visualBuildings({{rectangle(0,0),{{"height","541.3"},{"roof:shape","flat"},
                                                       {"building:levels","104"}}}},lod);
        CHECK(out.visuals.size()==1);
        for(const auto& level:out.visuals[0].levels)NEAR(top(level),541.3,1e-9);
        NEAR(top(out.parts),541.3,1e-9);NEAR(out.tops[0],541.3,1e-9);
    }
}
TEST(BuildingVisuals, very_many_storeys_use_bounded_detail_without_shrinking_the_building) {
    const auto out=visualBuildings({{rectangle(0,0),{{"height","828"},{"roof:shape","flat"},
                                                   {"building:levels","163"}}}});
    const auto& near=out.visuals[0].levels[0];
    NEAR(top(near),828,1e-9);CHECK(triangleCount(near)<200);
}
TEST(BuildingVisuals, mapped_worship_height_is_not_multiplied_by_an_invented_steeple) {
    const auto out=visualBuildings({{rectangle(0,0),{{"height","25"},{"roof:shape","gabled"},
        {"amenity","place_of_worship"},{"religion","christian"},{"building","church"}}}});
    CHECK(out.stats.steeples==0);
    for(const auto& level:out.visuals[0].levels)NEAR(top(level),25,1e-9);
    NEAR(out.tops[0],25,1e-9);
}

TEST(BuildingVisuals, near_models_openings_and_preserves_the_same_portal_when_reduced) {
    const auto out=visualBuildings({{rectangle(0,0),{{"building","house"},{"height","12"},{"building:levels","3"},
                                                   {"roof:shape","gabled"}}}},BuildingLod::SimpleRoofline);
    CHECK(out.interiors.size()==1 && out.visuals.size()==1);
    const auto& visual=out.visuals.front();const auto& interior=out.interiors.front();
    CHECK(triangleCount(visual.levels[0])>triangleCount(visual.reducedNear));
    bool glazing=false,reveals=false;
    for (const auto& part:visual.levels[0]) {
        glazing|=part.name.find("glazing")!=std::string::npos;
        reveals|=part.name.find("reveals")!=std::string::npos;
    }
    CHECK(glazing && reveals);
    const P3 doorway{interior.door.x,interior.floor+1.0,interior.door.y};
    CHECK(!covers(visual.levels[0],doorway));CHECK(!covers(visual.reducedNear,doorway));
    CHECK(covers(visual.levels[1],doorway));  // sealed while rooms are distant
}

TEST(BuildingVisuals, mid_keeps_concave_footprints_and_roof_height_without_details) {
    const Ring concave{{0,0},{16,0},{16,5},{6,5},{6,14},{0,14}};
    const auto out=visualBuildings({{concave,{{"height","8"},{"roof:shape","flat"}}}});
    const auto& visual=out.visuals.front();
    CHECK(visual.levels[1].size()==2);
    NEAR(top(visual.levels[1]),top(visual.levels[0]),1e-9);
    CHECK(!covers(visual.levels[1],{12,4,10}));
    for (const auto& part:visual.levels[1]) {
        CHECK(part.name=="Walls" || part.name=="Roofs");
        for (const auto& p:part.mesh.positions) CHECK(p.x<=6.000001 || p.z<=5.000001);
    }
    CHECK(triangleCount(visual.levels[1])<triangleCount(visual.reducedNear));
}

TEST(BuildingVisuals, far_is_a_closed_oriented_box_of_twelve_triangles_with_exact_height) {
    Ring ring=rectangle(-6,-4);const double angle=radians(33);
    for (auto& p:ring) p={p.x*std::cos(angle)-p.y*std::sin(angle),p.x*std::sin(angle)+p.y*std::cos(angle)};
    const auto out=visualBuildings({{ring,{{"height","11"},{"roof:height","3"},{"roof:shape","hipped"}}}},
                                  BuildingLod::Full,true);
    const auto& visual=out.visuals.front();const auto box=orientedBox(out.footprints.front());
    CHECK(triangleCount(visual.levels[2])==12);NEAR(top(visual.levels[2]),visual.high.y,1e-9);
    NEAR(visual.high.y,11,1e-9);
    for (const auto& part:visual.levels[2]) {
        const auto& m=part.material;
        CHECK(m.baseColorTexture.empty() && m.normalTexture.empty() && m.metallicRoughnessTexture.empty());
        CHECK(m.heightTexture.empty() && m.parallaxDepth==0);
        for (const auto& p:part.mesh.positions) {
            NEAR(std::abs((p.x-box.cx)*box.ux+(p.z-box.cz)*box.uz),box.halfU,1e-8);
            NEAR(std::abs((p.x-box.cx)*box.vx()+(p.z-box.cz)*box.vz()),box.halfV,1e-8);
            CHECK(p.y==visual.low.y || p.y==visual.high.y);
        }
    }
}

TEST(BuildingVisuals, near_uses_the_shared_party_wall_and_entrance_plan) {
    const auto out=visualBuildings({{rectangle(0,0,10,10),{{"building:levels","2"}}},
                                    {rectangle(10,0,10,10),{{"building:levels","2"}}}});
    CHECK(out.interiors.size()==2);
    for (const auto& visual:out.visuals) for (const auto& part:visual.levels[0]) {
        if (part.name.find("glazing")==std::string::npos) continue;
        for (const auto& p:part.mesh.positions) CHECK(std::abs(p.x-10)>0.5);
    }
    for (const auto& room:out.interiors) CHECK(std::abs(room.door.x-10)>0.1);
}

TEST(BuildingVisuals, open_canopies_and_shelters_stay_out_of_closed_visual_levels) {
    const auto out=visualBuildings({{rectangle(0,0),{{"building","roof"}}},
                                    {rectangle(30,0,4,3),{{"building","yes"},{"r1:bus-shelter","rural"}}},
                                    {rectangle(50,0),{{"building","house"}}}});
    CHECK(out.openRoofs==1 && out.stats.busShelters==1);
    CHECK(out.visuals.size()==1 && out.visuals.front().id==902);
    CHECK(!out.staticParts.empty());
    CHECK(triangleCount(out.parts)==triangleCount(out.visuals.front().reducedNear)+triangleCount(out.staticParts));
    CHECK(out.visuals.front().footprint==3);  // the three narrow shelter walls
}

TEST(BuildingVisuals, all_levels_are_deterministic_and_keep_independent_indices) {
    const std::vector<std::pair<Ring,Tags>> input{{rectangle(0,0),{{"height","12"},{"roof:shape","gabled"}}}};
    const auto a=visualBuildings(input),b=visualBuildings(input);
    for (size_t level=0;level<3;++level) {
        const auto& x=a.visuals.front().levels[level];const auto& y=b.visuals.front().levels[level];
        CHECK(x.size()==y.size());
        for (size_t part=0;part<x.size();++part) {
            CHECK(x[part].mesh.positions==y[part].mesh.positions);
            CHECK(x[part].mesh.indices==y[part].mesh.indices);
            for (const auto index:x[part].mesh.indices) CHECK(index<x[part].mesh.vertexCount());
        }
    }
}

TEST(BuildingVisuals, near_details_are_bounded_and_do_not_inflate_mid_or_far) {
    const auto small=visualBuildings({{rectangle(0,0),{{"height","9"},{"building:levels","3"},{"roof:shape","flat"}}}});
    const auto& v=small.visuals.front();
    CHECK(triangleCount(v.levels[0])>triangleCount(v.reducedNear));
    CHECK(triangleCount(v.levels[0])<triangleCount(v.reducedNear)+96*18+200);
    CHECK(triangleCount(v.levels[1])==10);CHECK(triangleCount(v.levels[2])==12);
    bool masonry=false;
    for(const auto& part:v.levels[0]) {
        masonry|=part.name.find("Masonry")!=std::string::npos;
        if(part.name.find("glazing")!=std::string::npos) {
            CHECK(part.material.environmentReflection>0.);CHECK(part.material.metallic==0.);
        }
        for(size_t i=0;i<part.mesh.indices.size();i+=3) {
            const auto a=part.mesh.positions[part.mesh.indices[i]],b=part.mesh.positions[part.mesh.indices[i+1]],c=part.mesh.positions[part.mesh.indices[i+2]];
            CHECK(dist({a.x,a.z},{b.x,b.z})>1e-9||std::abs(a.y-b.y)>1e-9);
            const auto n=faceNormal(a,b,c);CHECK(std::isfinite(n.x+n.y+n.z));
        }
    }
    CHECK(masonry);
}

TEST(BuildingVisuals, surveyed_curtain_walls_do_not_receive_residential_window_openings) {
    const auto out=visualBuildings({{rectangle(0,0),{{"height","12"},{"building:material","glass"},{"roof:shape","flat"}}}});
    for(const auto& part:out.visuals.front().levels[0])CHECK(part.name.find("Openings")==std::string::npos);
    CHECK(out.stats.appearances[0]["wall"]["materialSource"]=="observed:building:material");
}

TEST(BuildingVisuals, short_observed_storeys_keep_windows_without_changing_the_height) {
    const auto out=visualBuildings({{rectangle(0,0),{{"height","12"},{"roof:height","3"},
        {"building:levels","4"},{"roof:shape","gabled"}}}});
    bool panes=false;
    for(const auto& part:out.visuals.front().levels[0])if(part.name.find("glazing")!=std::string::npos) {
        panes=true;
        CHECK(part.mesh.colors.size()==part.mesh.positions.size());
        for(const auto& color:part.mesh.colors)CHECK(color[0]>=.55&&color[0]<=1.);
    }
    CHECK(panes);
    for(const auto& level:out.visuals.front().levels)NEAR(top(level),12.,1e-9);
}

TEST(BuildingVisuals, fine_roof_assets_and_ridge_caps_are_exclusive_to_near) {
    for(const char* finish:{"slate","roof_tiles"}) {
        OsmWay house{33,{{-6,-4},{6,-4},{6,4},{-6,4},{-6,-4}},
            {{"building","house"},{"height","8"},{"roof:height","3"},{"roof:shape","gabled"},{"roof:material",finish}}};
        const MaterialFor roof=[](const Swatch& s,bool two){return surfaceMaterial(s.name,s.color,s.roughness,roofFamily(s.name),two);};
        const auto out=buildBuildings({&house},[](double x,double z){return P3{x,0,z};},profileByKey("CHAMONIX"),
            {0,0},-1,0,{},roof,BuildingLod::Full,{},solidWallMaterial,closeRoofMaterial);
        const auto& visual=out.visuals.front();
        size_t nearRoofTriangles=0;
        for(size_t level=0;level<3;++level) {
            NEAR(top(visual.levels[level]),8.,1e-9);
            for(const auto& part:visual.levels[level]) {
                const auto& m=part.material;
                if(part.name.find("Roofs")!=std::string::npos&&level==0) {
                    CHECK(m.baseColorTexture.find("_close_")!=std::string::npos);
                    CHECK(!m.heightTexture.empty()&&m.parallaxDepth>0);
                    CHECK(m.variation[0]==0); // straight courses remain straight
                    nearRoofTriangles+=part.mesh.indices.size()/3;
                } else {
                    CHECK(m.baseColorTexture.find("_close_")==std::string::npos);
                    CHECK(m.heightTexture.find("_close_")==std::string::npos);
                }
            }
        }
        CHECK(nearRoofTriangles>24&&nearRoofTriangles<=24+262);
        CHECK(triangleCount(visual.levels[1])==14);
        CHECK(triangleCount(visual.levels[2])==12);
    }
}

TEST(BuildingVisuals, roof_texture_rows_run_down_the_slope) {
    Mesh roof(UvMode::Roof);
    roof.addUpQuad({-2,0,4},{2,0,4},{2,3,0},{-2,3,0});
    for(size_t i=0;i<roof.positions.size();++i)for(size_t j=0;j<roof.positions.size();++j)
        if(roof.positions[i].y>roof.positions[j].y)CHECK(roof.texcoords[i].v<roof.texcoords[j].v);
}

TEST(BuildingVisuals, rural_enrichment_is_varied_bounded_and_near_only) {
    int chimneys=0,climbers=0;
    for(int id=1;id<=30;++id) {
        OsmWay house{id,{{-6,-4},{6,-4},{6,4},{-6,4},{-6,-4}},
            {{"building","house"},{"height","8"},{"building:levels","2"},{"roof:height","3"},
             {"roof:shape","gabled"},{"r1:residential","fr.brittany.detached"}}};
        const auto out=buildBuildings({&house},[](double x,double z){return P3{x,0,z};},profileByKey("CHAMONIX"),
            {0,0},-1,0,{}, {},BuildingLod::Full,{},solidWallMaterial);
        CHECK(out.stats.ruralDetails.size()==1);
        const auto& record=out.stats.ruralDetails[0];
        chimneys+=record["chimney"].get<bool>();climbers+=record["climbingFoliage"].get<bool>();
        CHECK(record["source"]=="inferred:regional-enrichment");
        for(size_t level=0;level<3;++level) {
            NEAR(top(out.visuals[0].levels[level]),8.,1e-9);
            for(const auto& part:out.visuals[0].levels[level])if(part.name=="Rural climbing foliage") {
                CHECK(level==0);CHECK(part.mesh.indices.size()/3<=192);
                CHECK(part.material.alphaCutoff==.5&&part.material.doubleSided);
                for(const auto& p:part.mesh.positions)CHECK(p.y>=0&&p.y<3.8);
            }
        }
        CHECK(triangleCount(out.visuals[0].levels[1])==14);
        CHECK(triangleCount(out.visuals[0].levels[2])==12);
    }
    CHECK(chimneys>0&&chimneys<30);CHECK(climbers>0&&climbers<30);
    const auto urban=visualBuildings({{rectangle(0,0),{{"building","apartments"},{"height","8"}}}});
    CHECK(urban.stats.ruralDetails.empty());
}

TEST(BuildingVisuals, weathering_is_localized_bounded_and_preserves_other_levels) {
    OsmWay house{1007,{{-6,-4},{6,-4},{6,4},{-6,4},{-6,-4}},
        {{"building","house"},{"height","8"},{"building:levels","2"},{"roof:height","3"},
         {"roof:shape","gabled"},{"r1:residential","fr.brittany.detached"}}};
    const auto build=[&] {return buildBuildings({&house},[](double x,double z){return P3{x,0,z};},
        profileByKey("CHAMONIX"),{0,0},-1,0,{}, {},BuildingLod::Full,{},solidWallMaterial);};
    const auto a=build(),b=build();const auto& near=a.visuals[0].levels[0];
    const auto& wear=a.stats.appearances[0]["weathering"];
    CHECK(wear["extraTriangles"].get<int>()>0&&wear["extraTriangles"].get<int>()<=512);
    double low=0,high=0;int lowCount=0,highCount=0;double drip=1;
    for(size_t part=0;part<near.size();++part) {
        const auto& mesh=near[part].mesh;
        CHECK(mesh.colors.empty()||mesh.colors.size()==mesh.positions.size());
        CHECK(mesh.positions==b.visuals[0].levels[0][part].mesh.positions);
        CHECK(mesh.colors==b.visuals[0].levels[0][part].mesh.colors);
        if(near[part].name.find("Masonry")==std::string::npos||mesh.colors.empty())continue;
        for(size_t i=0;i<mesh.positions.size();++i) {
            const double value=(mesh.colors[i][0]+mesh.colors[i][1]+mesh.colors[i][2])/3.,y=mesh.positions[i].y;
            CHECK(value>0&&value<=1.);
            if(y<.1) {low+=value;++lowCount;}
            if(y>1&&y<4) {high+=value;++highCount;}
            if(y>.65&&y<1.2)drip=std::min(drip,value);
        }
    }
    CHECK(lowCount>0&&highCount>0);CHECK(low/lowCount<high/highCount-.12);CHECK(drip<.85);
    for(size_t level=1;level<3;++level)for(const auto& part:a.visuals[0].levels[level])CHECK(part.mesh.colors.empty());
    for(const auto& part:a.parts)CHECK(part.mesh.colors.empty());
    CHECK(triangleCount(a.visuals[0].levels[1])==14&&triangleCount(a.visuals[0].levels[2])==12);
}
