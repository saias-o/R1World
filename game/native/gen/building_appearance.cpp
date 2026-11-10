#include "building_appearance.hpp"

#include <algorithm>
#include <cctype>

namespace r1 {
namespace {
std::string normalized(std::string value) {
    const auto first=value.find_first_not_of(" \t\r\n"),last=value.find_last_not_of(" \t\r\n");
    if(first==std::string::npos)return {};
    value=value.substr(first,last-first+1);
    for(auto& c:value)c=char(std::tolower(static_cast<unsigned char>(c)));
    return value;
}

struct Finish { const char* name; std::array<double,3> albedo; double roughness; };
const std::map<std::string,Finish> kWalls={
    {"brick",{"Brick, observed material",{.23,.105,.065},.88}},
    {"stone",{"Stone, observed material",{.32,.29,.235},.86}},
    {"sandstone",{"Stone, sandstone observed material",{.35,.29,.20},.86}},
    {"limestone",{"Limestone, observed material",{.43,.405,.35},.85}},
    {"concrete",{"Concrete, observed material",{.24,.245,.24},.88}},
    {"plaster",{"Render, observed plaster",{.42,.405,.37},.9}},
    {"stucco",{"Render, observed stucco",{.42,.405,.37},.9}},
    {"wood",{"Timber, observed material",{.19,.125,.075},.88}},
    {"timber",{"Timber, observed material",{.19,.125,.075},.88}},
    {"metal",{"Corrugated metal, observed material",{.24,.255,.26},.5}},
    {"steel",{"Corrugated steel, observed material",{.24,.255,.26},.5}},
    {"glass",{"Glass curtain wall, observed material",{.025,.035,.042},.12}},
    {"adobe",{"Earth, observed adobe",{.30,.21,.14},.94}},
    {"mud",{"Earth, observed material",{.27,.18,.115},.94}}
};
const std::map<std::string,Finish> kRoofs={
    {"roof_tiles",{"Tile, observed roof tiles",{.24,.115,.065},.86}},
    {"tile",{"Tile, observed roof tiles",{.24,.115,.065},.86}},
    {"slate",{"Slate, observed roof",{.10,.115,.13},.78}},
    {"metal",{"Metal seam, observed roof",{.20,.215,.22},.5}},
    {"zinc",{"Zinc, observed roof",{.22,.235,.245},.55}},
    {"copper",{"Metal seam, weathered copper roof",{.12,.20,.16},.65}},
    {"tin",{"Metal seam, observed tin roof",{.24,.25,.255},.55}},
    {"steel",{"Metal seam, observed steel roof",{.20,.215,.22},.5}},
    {"concrete",{"Concrete terrace, observed roof",{.23,.235,.23},.9}},
    {"tar_paper",{"Membrane, observed roof",{.065,.07,.075},.94}},
    {"bitumen",{"Bitumen, observed roof",{.065,.07,.075},.94}},
    {"wood",{"Shingle, observed timber roof",{.17,.13,.095},.9}},
    {"gravel",{"Gravel terrace, observed roof",{.23,.22,.20},.95}}
};

std::optional<std::array<double,3>> colour(std::string value) {
    value=normalized(value);
    // Deliberately bounded common OSM colours. Unknown/multi-colour values
    // retain their raw observation in the manifest, never become black.
    static const std::map<std::string,std::string> names={
        {"white","#d8d5cc"},{"black","#343638"},{"grey","#888b89"},{"gray","#888b89"},
        {"lightgrey","#bdbeba"},{"lightgray","#bdbeba"},{"darkgrey","#565b5d"},{"darkgray","#565b5d"},
        {"red","#ad6250"},{"brown","#82634c"},{"beige","#bdb092"},{"yellow","#c6b36d"},
        {"orange","#bb8051"},{"green","#6b8569"},{"blue","#688595"},{"pink","#c2988d"},
        {"cream","#d0c5a3"},{"ivory","#d2cdb7"},{"silver","#a6abad"},{"maroon","#76483e"}};
    if(const auto it=names.find(value);it!=names.end())value=it->second;
    if(value.size()!=7||value[0]!='#')return std::nullopt;
    if(!std::all_of(value.begin()+1,value.end(),[](unsigned char c){return std::isxdigit(c)!=0;}))return std::nullopt;
    std::array<double,3> out;
    for(int i=0;i<3;++i) {
        const double srgb=std::stoi(value.substr(1+2*i,2),nullptr,16)/255.;
        out[i]=srgb<=.04045?srgb/12.92:std::pow((srgb+.055)/1.055,2.4);
    }
    return out;
}

void finish(Swatch& swatch,std::string& materialSource,std::string& colourSource,
            const Tags& tags,const char* materialKey,const char* colourKey,const char* colorKey,
            const std::map<std::string,Finish>& choices,int64_t id,int64_t salt) {
    materialSource="inferred:regional";colourSource="inferred:regional";
    const std::string raw=tagOr(tags,materialKey),key=normalized(raw);
    if(!raw.empty()) {
        if(const auto it=choices.find(key);it!=choices.end()) {
            swatch={it->second.name,it->second.albedo,it->second.roughness,1.};
            materialSource=std::string("observed:")+materialKey;
            colourSource="inferred:material-reference";
        } else materialSource=std::string("unsupported:")+materialKey+"="+raw;
    }
    const char* selected=has(tags,colourKey)?colourKey:colorKey;
    if(const auto value=tag(tags,selected)) {
        if(const auto parsed=colour(*value)) {
            swatch.color=*parsed;
            colourSource=std::string("observed:")+selected+";albedo-estimated";
            // A fixed identifier prevents the baseline material buckets from
            // letting the first mapped colour repaint every matching facade.
            swatch.name+=" [colour "+normalized(*value)+"]";
        } else colourSource=std::string("unsupported:")+selected+"="+*value;
    } else {
        // A small finite palette, independent of height/roof/other buildings.
        // Observed colours are never randomized. Textures remain shared.
        auto rng=seeded(id,salt);
        const int variant=int(rng.randrange(5))-2;
        const double multiplier=1.+variant*.025;
        for(auto& c:swatch.color)c=std::clamp(c*multiplier,0.,1.);
        swatch.name+=" [tone "+std::to_string(variant)+"]";
    }
}
} // namespace

BuildingAppearance buildingAppearance(const Tags& tags,int64_t id,const Swatch& wall,const Swatch& roof) {
    BuildingAppearance out;out.wall=wall;out.roof=roof;
    finish(out.wall,out.wallMaterialSource,out.wallColourSource,tags,"building:material","building:colour","building:color",kWalls,id,0x57414c56);
    finish(out.roof,out.roofMaterialSource,out.roofColourSource,tags,"roof:material","roof:colour","roof:color",kRoofs,id,0x524f4656);
    out.curtainWall=normalized(tagOr(tags,"building:material"))=="glass";
    return out;
}

nlohmann::json BuildingAppearance::json(int64_t id) const {
    return {{"building",id},{"wall",{{"name",wall.name},{"materialSource",wallMaterialSource},
        {"colourSource",wallColourSource},{"albedo",wall.color}}},
        {"roof",{{"name",roof.name},{"materialSource",roofMaterialSource},
        {"colourSource",roofColourSource},{"albedo",roof.color}}}};
}
} // namespace r1
