// The people on the pavement: where they may walk and how many of them
// there are, cooked with each tile, and the small simulation that walks them.
//
// Where they walk is surveyed: the sidewalks the streets are drawn with
// (tagged or inferred exactly as `streets.cpp` infers them), OSM's footways,
// pedestrian streets and paths, and the benches the props put down. How many
// is inferred and says so (PLAN §3 I5): it follows the homes and active
// buildings near each path, the number of floors and how closely homes stand
// together. At run time, the local hour and rain scale that population.
//
// The simulation needs no engine: the game draws what it decides, and the
// tests run it headless. Among what it decides is how people meet the player:
// a stagger and a reaction when he walks into someone, a step aside when he
// stands in the way, and a look that follows him when he passes in front.
// Whether he walked into someone is not decided here: people are bodies in the
// engine's physics, and the game reports each contact the engine finds
// (Crowd::bump).
#pragma once

#include "osm.hpp"
#include "polygons.hpp"

#include <cstdint>

namespace r1 {

constexpr int kCrowdRevision = 3;
// Most people a tile's content can ask for, before the hour is applied.
constexpr int kCrowdTileCeiling = 40;
// bench.glb's seat top, in the model's metres (measured on the model): a
// sitter's pelvis goes on it, scaled with the bench.
constexpr double kBenchSeatHeight = 0.237;

// Cook side: the tile's walkable network and its people, as the manifest's
// "crowd" entry. `props` are the tile's placed props, for the benches.
nlohmann::json buildWalkGraph(const std::vector<OsmWay>& roads, const std::vector<OsmNode>& features,
                              const std::vector<const OsmWay*>& buildings, const std::vector<Ring>& footprints,
                              const ElevationGrid& elevations, const Anchor& anchor,
                              const nlohmann::json& props);

// How busy a street is at a local solar hour (0..24), 0..1.
double crowdHourFactor(double hour);

// ── run time ────────────────────────────────────────────────────────────────

struct WalkGraph {
    struct Node { double x = 0, y = 0, z = 0; std::vector<int> links; };
    struct Link { int a = 0, b = 0; bool crossing = false; double length = 0, demand = 1; };
    struct Seat { double x = 0, y = 0, z = 0, yaw = 0; };  // y: the seat's top
    std::vector<Node> nodes;
    std::vector<Link> links;
    std::vector<Seat> seats;
    int people = 0;
    // Share of the tile's demand inside the simulation radius. A whole
    // village's walkers must not all gather within 110 m of the player.
    double populationNear(double x, double z, double radius) const;
    static WalkGraph from(const nlohmann::json& crowd);
};

// Stagger is the moment a bump carries someone off their feet's line; the
// three after it are what they do about it. Down is a body the game's physics
// holds (knocked down, run over, shot); Panic is running from a gunshot or a
// fight; Fight is going for the player, off the paths, fists up.
enum class Activity : uint8_t { Walk, Idle, Wait, Phone, Talk, Sit, Flee, Stagger, Shrug, Angry, Dust,
                                Down, Panic, Fight };
const char* clipOf(Activity a);

struct Walker {
    bool alive = false;
    Activity activity = Activity::Walk;
    int link = -1;            // the link walked or stood on; -1 while going to `target`
    bool forward = true;      // a -> b
    double along = 0;         // metres from the link's start in the walking direction
    int target = -1;          // a node walked to off the graph (leaving a bench)
    double timer = 0;         // seconds left of a standing activity
    int seat = -1, partner = -1;
    double side = 0.5;        // keeps right of the path by this much
    double x = 0, y = 0, z = 0, heading = 0;  // heading: radians, atan2(east, north)
    // Meeting the player.
    double dodge = 0, dodgeWanted = 0;  // metres stepped right of `side` to pass him
    double offX = 0, offZ = 0;          // pushed off the path by a bump, walked back
    double pushX = 0, pushZ = 0;        // m/s of that push, dying away
    Activity resume = Activity::Walk;   // what a reaction goes back to, and for how long
    double resumeTimer = 0;
    double bumpCool = 0;                // a shove is one bump, not one a frame
    double grudge = 0;                  // bumps lately, fading; past one nothing is shrugged off
    uint32_t bumps = 0;                 // grows with each bump: the game staggers the body
    double bumpX = 0, bumpZ = 0, bumpSpeed = 0;  // the last one: away from the player, m/s
    // Looking at the player: `look` is 0 or 1 and the game eases the head.
    double look = 0, lookTimer = 0, lookCool = 0;
    // Fighting. `brave` people answer a blow with their fists, the others
    // run; `attacks` grows with each punch thrown at the player (the game
    // lands it); a body Down `dead` stays down.
    double health = 100;
    bool dead = false, brave = false, closing = false;
    uint32_t attacks = 0;
    double attackTimer = 0, fightTimer = 0, downTimer = 0;
    double fearX = 0, fearZ = 0;  // what Panic runs from
    bool escapedVehicle = false; // reserved slot: runs off-road from the live player
};

struct CrowdPace { double walk = 1.0, run = 2.4; };  // m/s, as drawn

class Crowd {
public:
    // `pace` is one entry per slot's avatar: slot i always draws avatar
    // i % pace.size(), so a node never changes clothes in view.
    void reset(const WalkGraph* graph, uint32_t seed, std::vector<CrowdPace> pace);
    void setPopulation(int n) { wanted_ = n; }
    int wanted() const { return wanted_; }
    // `eye` and `facing` in the tile's frame (x east, z south); the player on
    // foot, moving at `playerV` -- the speed he means, which someone in his
    // way stops; `car` at `carSpeed` scatters people.
    struct Scene {
        double eyeX = 0, eyeZ = 0, faceX = 0, faceZ = -1;
        double playerX = 1e9, playerZ = 1e9, playerVX = 0, playerVZ = 0;
        double carX = 1e9, carZ = 1e9, carSpeed = 0;
        std::function<bool(size_t)> crossingAllowed;
        // Optional engine character movement, in the tile frame. Headless
        // simulation integrates the same velocity directly.
        std::function<P3(size_t, P3, double)> moveEscape;
        // A host interaction or a blocked companion may hold a normal walker
        // on their current route. Danger and combat retain priority.
        std::function<bool(size_t)> waiting;
    };
    void update(double dt, const Scene& scene);
    const std::vector<Walker>& walkers() const { return walkers_; }
    int live() const;
    static constexpr size_t kVehicleEscapeSlots = 8;
    // Explicit, visible spawn beside a door, independent of ambient density
    // and walk graphs. Returns the reserved slot, or -1 when all are occupied.
    int escapeVehicle(P3 position, P2 threat);

    // The player ran into walker `slot` -- a contact the engine's physics
    // found -- along (dirX, dirZ), from him toward them, closing at `speed`
    // m/s. Slower than kBumpSpeed is leaning, not bumping, and one bump
    // lasts a moment: the contacts of the frames after it are the same one.
    // Returns whether it counted.
    bool bump(size_t slot, double dirX, double dirZ, double speed);
    // How fast walker `slot` moves along (dirX, dirZ), m/s.
    double speedAlong(size_t slot, double dirX, double dirZ) const;

    // ── a fight ──
    // Everyone within `radius` of (x, z) runs from it for about `seconds`:
    // off the bench, away along their path. Bodies down and fighters stay.
    void scare(double x, double z, double radius, double seconds);
    // Walker `slot` loses `amount` health; true if this blow killed them.
    bool damage(size_t slot, double amount);
    // Off their feet: the game's ragdoll holds the body until getUp().
    bool knockDown(size_t slot);
    // Back on their feet where the game stood them, (x, y, z) facing
    // `heading`, then back to the paths -- fists up if brave and the player
    // is near, running from him otherwise. False for the dead.
    bool getUp(size_t slot, double x, double y, double z, double heading);
    // Hit by the player: the brave fight back, the rest run from him.
    void provoke(size_t slot);
    // Walking off the paths (going for the player, back to a path after a
    // fall): the game sets their height on the ground.
    static bool offGraph(const Walker& w) { return w.link < 0 && w.seat < 0 && w.activity != Activity::Down; }

    static constexpr double kSpawnNear = 28.0, kSpawnFar = 110.0, kDespawn = 150.0;
    // A person drawn at 0.68 is about 0.31 m across the shoulders; with the
    // arms swinging, this is the radius of the capsule each is in the
    // engine's physics, the player included.
    static constexpr double kBodyRadius = 0.22 * 0.85;
    // Slower than this into someone is leaning on them, not bumping them;
    // faster than kShove is a sprint, and nobody shrugs that off.
    static constexpr double kBumpSpeed = 0.6, kShove = 4.5;
    // How close the player passes in front of someone to be looked at.
    static constexpr double kLookRange = 7.0;
    // A fighter throws a punch from this close, and gives up past kFightLeash
    // or after kFightSeconds. About one passer-by in five fights back.
    static constexpr double kFightReach = 0.95, kFightLeash = 30.0, kFightSeconds = 25.0;
    static constexpr uint32_t kBravePercent = 22;
    // A body lying dead is cleared this long after it fell, once out of view.
    static constexpr double kCorpseSeconds = 45.0;

private:
    double random();
    bool spawn(size_t slot, const Scene& scene);
    void place(Walker& w) const;
    void arrive(size_t slot, int node);
    void stand(Walker& w, double lo, double hi);
    void react(Walker& w);
    void lookAtPlayer(Walker& w, double dt, const Scene& scene);
    void runFrom(Walker& w, double x, double z, double seconds);
    bool brave(size_t slot) const;
    int nearestNode(double x, double z, double within) const;
    void fight(Walker& w, double dt, const CrowdPace& pace);
    const WalkGraph* graph_ = nullptr;
    uint32_t seed_ = 1;
    double playerX_ = 1e9, playerZ_ = 1e9;
    std::vector<CrowdPace> pace_;
    std::vector<Walker> walkers_;
    std::vector<int> seatTaken_;
    std::vector<std::pair<double, int>> spawnChoices_;
    double spawnDemand_ = 0;
    uint64_t state_ = 1;
    int wanted_ = 0;
};

}  // namespace r1
