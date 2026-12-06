#include "heritage.hpp"

#include "buildings.hpp"
#include "palette.hpp"
#include "polygons.hpp"

#include <algorithm>
#include <cctype>

namespace r1 {

namespace {

std::string lowered(std::string s) {
    for (char& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}

bool oneOf(const std::string& value, std::initializer_list<const char*> values) {
    const std::string v = lowered(value);
    return std::any_of(values.begin(), values.end(), [&](const char* x) { return v == x; });
}

}  // namespace

std::string heritageStyleKey(const std::string& country) {
    if (country == "KR") return "kr.heritage";
    if (country == "KP") return "kp.heritage";
    return {};
}

bool heritageCompound(const Tags& tags) {
    if (tagOr(tags, "amenity") == "place_of_worship" && oneOf(tagOr(tags, "religion"), {"buddhist", "confucian"}))
        return true;
    if (!has(tags, "historic")) return false;
    return oneOf(tagOr(tags, "historic:civilization"), {"korean", "joseon", "goryeo", "silla", "baekje"}) ||
           has(tags, "historic:period") ||
           oneOf(tagOr(tags, "historic"), {"palace", "castle", "temple", "monastery", "manor"});
}

bool datedKoreanBuilding(const Tags& tags) {
    return oneOf(tagOr(tags, "building:architecture"),
                 {"joseon", "goryeo", "silla", "baekje", "hanok", "korean", "korean_traditional"}) ||
           oneOf(tagOr(tags, "historic:period"),
                 {"joseon", "goryeo", "silla", "unified_silla", "baekje", "goguryeo", "three_kingdoms",
                  "korean_empire"}) ||
           oneOf(tagOr(tags, "historic:civilization"), {"korean", "joseon", "goryeo", "silla", "baekje"}) ||
           oneOf(tagOr(tags, "building"), {"hanok", "temple", "shrine", "pagoda"}) ||
           (tagOr(tags, "amenity") == "place_of_worship" && oneOf(tagOr(tags, "religion"), {"buddhist", "confucian"}));
}

size_t applyHeritageStyles(std::vector<OsmWay>& buildings, const std::vector<OsmWay>& areas,
                           const std::string& country) {
    const std::string style = heritageStyleKey(country);
    if (style.empty() || !residentialStyle(style)) return 0;
    std::vector<const OsmWay*> compounds;
    for (const auto& a : areas)
        if (a.closed() && heritageCompound(a.tags)) compounds.push_back(&a);
    size_t styled = 0;
    for (auto& w : buildings) {
        if (has(w.tags, "r1:residential")) continue;
        if (oneOf(tagOr(w.tags, "building"), {"apartments", "commercial", "retail", "office", "industrial",
                                              "warehouse", "hotel", "hospital", "garage", "garages", "parking",
                                              "service", "train_station", "transportation", "roof"}))
            continue;
        const auto levels = taggedLength(tagOr(w.tags, "building:levels"));
        if (levels && *levels > 3.0) continue;
        bool heritage = datedKoreanBuilding(w.tags);
        if (!heritage && !compounds.empty() && !w.points.empty()) {
            P2 c{0.0, 0.0};
            const size_t n = w.closed() ? w.points.size() - 1 : w.points.size();
            for (size_t i = 0; i < n; ++i) { c.x += w.points[i].x; c.y += w.points[i].y; }
            c.x /= double(n); c.y /= double(n);
            for (const auto* k : compounds)
                if (pointInPolygon(c, k->points)) { heritage = true; break; }
        }
        if (!heritage) continue;
        w.tags["r1:residential"] = style;
        ++styled;
    }
    return styled;
}

}  // namespace r1
