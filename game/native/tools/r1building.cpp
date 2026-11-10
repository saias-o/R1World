// Export the actual generator's three visual LODs for repeatable inspection.
#include "gen/buildings.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>

int main(int argc,char** argv) {
    std::string game=".",out="generated/building-review/models";
    for(int i=1;i<argc;++i) {
        const std::string arg=argv[i];
        if(arg=="--game"&&i+1<argc)game=argv[++i];
        else if(arg=="--out"&&i+1<argc)out=argv[++i];
        else {std::cerr<<"usage: r1building --game <game> --out <directory>\n";return 2;}
    }
    try {
        r1::loadPalette(game);
        std::filesystem::create_directories(out);
        nlohmann::json report=nlohmann::json::array();
        struct Sample {const char* name;const char* region;r1::Tags tags;double width,depth;};
        const std::vector<Sample> samples={
            {"slate","CHAMONIX",{{"building","house"},{"height","8"},{"building:levels","2"},{"roof:material","slate"},{"roof:height","3"},{"roof:shape","gabled"}},12,8},
            {"tile","CHAMONIX",{{"building","house"},{"height","7"},{"building:levels","2"},{"roof:material","roof_tiles"},{"roof:height","2.5"},{"roof:shape","gabled"}},12,8},
            {"rural","CHAMONIX",{{"building","house"},{"height","8"},{"building:levels","2"},{"building:material","stone"},{"roof:material","slate"},{"roof:height","3"},{"roof:shape","gabled"},{"r1:residential","fr.brittany.detached"}},12,8},
            {"paris","PARIS",{{"building","apartments"},{"height","18"},{"building:levels","5"},{"roof:shape","hipped"}},14,10},
            {"brick","LONDON",{{"building","house"},{"height","9"},{"building:levels","2"},{"building:material","brick"},{"roof:shape","gabled"}},10,8},
            {"timber","JP_TSUMAGO",{{"building","house"},{"height","7"},{"building:levels","2"},{"building:material","wood"},{"roof:shape","gabled"}},10,8},
            {"glass","PARIS",{{"building","office"},{"height","20"},{"building:levels","6"},{"building:material","glass"},{"roof:shape","flat"}},14,10},
            {"tall","PARIS",{{"building","apartments"},{"height","180"},{"building:levels","60"},{"roof:shape","flat"}},30,22}
        };
        const std::map<std::string,int64_t> ids={{"paris",1000},{"brick",1001},{"timber",1002},
            {"glass",1003},{"tall",1004},{"slate",1100},{"tile",1101},{"rural",1007}};
        for(const auto& sample:samples) {
            const double x=sample.width*.5,z=sample.depth*.5;
            r1::OsmWay way{ids.at(sample.name),{{-x,-z},{x,-z},{x,z},{-x,z},{-x,-z}},sample.tags};
            const r1::MaterialFor wall=[](const r1::Swatch& s,bool two){return r1::surfaceMaterial(s.name,s.color,s.roughness,r1::wallFamily(s.name),two);};
            const r1::MaterialFor roof=[](const r1::Swatch& s,bool two){return r1::surfaceMaterial(s.name,s.color,s.roughness,r1::roofFamily(s.name),two);};
            const auto building=r1::buildBuildings({&way},[](double x,double z){return r1::P3{x,0,z};},
                r1::profileByKey(sample.region),{0,0},-1,0,wall,roof,r1::BuildingLod::Full,{},r1::solidWallMaterial,r1::closeRoofMaterial);
            auto entry=nlohmann::json{{"name",sample.name},{"region",sample.region},{"appearance",building.stats.json()}};
            const char* names[]={"near","mid","far"};
            for(size_t level=0;level<3;++level) {
                const auto& parts=building.visuals.front().levels[level];
                const auto bytes=r1::writeGlb(parts);
                const auto path=std::filesystem::path(out)/(std::string(sample.name)+"-"+names[level]+".glb");
                std::ofstream file(path,std::ios::binary);file.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());
                if(!file)throw std::runtime_error("cannot write "+path.string());
                size_t vertices=0,triangles=0;
                for(const auto& part:parts){vertices+=part.mesh.vertexCount();triangles+=part.mesh.indices.size()/3;}
                entry[names[level]]={{"vertices",vertices},{"triangles",triangles}};
            }
            report.push_back(std::move(entry));
        }
        std::ofstream file(std::filesystem::path(out)/"geometry.json");file<<report.dump(2)<<'\n';
        if(!file)throw std::runtime_error("cannot write geometry report");
        std::cout<<report.dump()<<'\n';
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
