#include "session.hpp"
#include "dog_lead.hpp"
#include "dog_animation.hpp"
#include "dog_pose.hpp"

namespace r1::world {
void World::Impl::readDogs(Loaded& tile) {
    tile.dogSeed=14695981039346656037ull;
    const auto identity=tileAt(tile.data.at("lon").get<double>(),tile.data.at("lat").get<double>()).gen().key(r1::kFaunaIdentityVersion);
    for(unsigned char c:identity)tile.dogSeed=(tile.dogSeed^c)*1099511628211ull;
    // Assign before anyone appears: a dog never materializes beside a walker
    // already on screen. The appearance gate belongs to their crowd slot.
    if(tile.walks.people<6)return;
    for(size_t i=0;i<tile.humanKinds.size()&&tile.dogs.size()<dogs::kPerTile;++i)
        if(dogs::owner(tile.dogSeed,i)) {
            WalkingDog dog;dog.owner=i;dog.resident=dogs::mix(tile.dogSeed^dogs::mix(i));
            tile.dogs.push_back(std::move(dog));
        }
}

bool World::Impl::pettingDog(const Loaded& tile,size_t slot,bool companion) const {
    return petting.active&&petting.dog.tile==tile.data.at("key").get_ref<const std::string&>()&&
           petting.dog.slot==slot&&petting.dog.companion==companion;
}

bool World::Impl::dogOwnerWaiting(const Loaded& tile,size_t slot) const {
    for(size_t i=0;i<tile.dogs.size();++i) {
        const auto& dog=tile.dogs[i];
        if(dog.owner!=slot||!dog.placed||dog.released)continue;
        if(pettingDog(tile,i,true))return true;
        if(slot>=tile.crowd.walkers().size())return false;
        return dog.waiting;
    }
    return false;
}

bool World::Impl::dogStepClear(const Loaded& tile,glm::vec3 from,glm::vec3 to,const WalkingDog& dog) const {
    const int cell=tile.faunaGrid.index(to.x,to.z);
    if(cell<0)return false;
    const auto habitat=r1::Habitat(tile.faunaGrid.cells[size_t(cell)]);
    // The surveyed pedestrian route may cross water on a bridge; its physics
    // is authoritative here, unlike the ecological habitat mask for strays.
    if(habitat==r1::Habitat::None)return false;
    const auto matrix=dogs::currentMatrix(*tile.node);
    from=glm::vec3(matrix*glm::vec4(from,1));to=glm::vec3(matrix*glm::vec4(to,1));
    const auto delta=to-from;const float distance=glm::length(delta);
    if(distance<1e-4f)return true;
    auto* physics=engine.sceneTree().world().physics();if(!physics)return false;
    auto filter=obstacleFilter();
    if(dog.beast.body)filter.ignore=dog.beast.body->bodyId();
    const auto hit=physics->raycast(from,delta/distance,distance+.16f,filter);
    return !hit.hit||hit.body==tile.people[dog.owner].body->bodyId();
}

bool World::Impl::prepareDogAnimation(Beast& beast) {
    auto& kind=animalKinds.at(beast.model);
    auto find=[&](const std::string& name)->const saida::AnimationClip* {
        for(const auto& [n,clip]:kind.clips)if(n==name)return clip;
        return nullptr;
    };
    const auto* idle=find(beast.model=="wolfhound"?"wolfhound_idle1":"mastiff_idle2");
    const auto* gait=find(beast.model=="wolfhound"?"wolfhound_walk":"mastiff_run");
    if(!idle||!gait){refuseAnimal(kind,"canine idle/gait clip missing");return false;}
    if(!kind.dogContacts)kind.dogContacts=std::make_shared<r1::DogContacts>(*kind.rig,gait,float(kind.ground));
    auto graph=std::make_unique<r1::DogAnimation>(*kind.rig,idle,gait,find("wolfhound_idle_sit"),
        float(beast.model=="wolfhound"?kind.walkSpeed:kind.runSpeed),beast.identity);
    beast.dogAnimation=graph.get();beast.animator->setRootNode(std::move(graph));
    beast.dogPose=beast.animator->addModifier<r1::DogPose>(*kind.rig,*beast.dogAnimation,*kind.dogContacts);
    if(!beast.dogPose->valid()){refuseAnimal(kind,"canine leg/neck chains missing");return false;}
    return true;
}

void World::Impl::animateDog(Loaded& tile,Beast& b,float speed,float turn,const glm::dvec3& eye,float dt) {
    (void)dt;
    b.dogAnimation->drive(speed,b.dogMind.intent);
    const auto at=b.node->transform().position;
    const double distance=std::hypot(at.x-eye.x,at.z-eye.z);
    const bool close=distance<18;
    std::array<float,4> ground;ground.fill(float(b.y));
    if(close)for(size_t f=0;f<4;++f) {
        const auto probe=b.dogPose->probes()[f];
        if(glm::distance(glm::vec2(probe.x,probe.z),glm::vec2(at.x,at.z))<2.f)
            ground[f]=float(groundUnder(tile,probe.x,probe.z,b.y));
    }
    const auto look=tile.frame.local(ecef(lon,lat,alt+playerHeight*.85));
    b.dogPose->drive(b.node->transform().matrix()*b.visual->transform().matrix(),ground,glm::vec3(look),
        speed,turn,b.dogMind.sniff(),b.dogMind.attention(),b.dogMind.affection,b.dogAnimation->seated(),close);
    const float hz=distance<25?0:distance<60?30:distance<100?15:8;
    if(hz!=b.poseRate){b.animator->setPoseRate(hz,saida::Animator::PoseRateMode::Interpolate);b.poseRate=hz;}
}

void World::Impl::showWalkingDog(Loaded& tile,WalkingDog& dog,const glm::dvec3& eye,double dt) {
    auto& b=dog.beast;
    const auto& kind=animalKinds.at(b.model);
    b.y=groundUnder(tile,dog.motion.position.x,dog.motion.position.y,b.shown?b.y:eye.y);
    b.node->transform().position={dog.motion.position.x,float(b.y-kind.ground),dog.motion.position.y};
    b.yaw=dog.motion.heading-kind.forward;
    b.node->transform().rotation=glm::angleAxis(float(b.yaw),glm::vec3(0,1,0));
    b.shown=true;
    const double distance=std::hypot(dog.motion.position.x-eye.x,dog.motion.position.y-eye.z);
    (void)distance;
    animateDog(tile,b,dog.motion.speed,dog.motion.angularSpeed,eye,float(dt));
    auto& person=tile.people[dog.owner];
    if(dog.released){if(dog.lead)dog.lead->setEnabled(false);if(dog.grip)dog.grip->hold(false);return;}
    if(!dog.grip)dog.grip=person.animator->addModifier<r1::RocketboxGrip>(*person.animator->rig(),1);
    dog.grip->hold(true);
    // A relaxed left forearm, with the hand on the dog's side. The untouched
    // walking clip continues to swing the other arm and both legs.
    auto* arm=person.arms[0];
    if(!arm||!arm->valid()||b.animator->rig()->findBoneIndex("Neck3")<0) {
        refuseAnimal(animalKinds.at(b.model),"missing owner arm chain or dog neck attachment");
        b.node->setEnabled(false);return;
    }
    const auto collar=b.node->transform().position+glm::vec3(0,.6f,0);
    const auto local=glm::vec3(glm::inverse(person.node->transform().matrix())*glm::vec4(collar,1));
    const float pull=std::clamp(float(std::hypot(collar.x-person.node->transform().position.x,collar.z-person.node->transform().position.z))-.85f,0.f,.6f);
    arm->clearTipRotation();arm->reach(glm::mix(glm::vec3(.35f,.90f,.18f),local,pull*.3f));arm->setPole({.65f,.75f,-.25f});
    if(!dog.lead) {
        r1::MeshPart part;part.mesh.addBox({0,0,0},{1,1,1});const auto up=uploadOf(part,0);
        auto* mesh=engine.resources().getMesh(engine.resources().registerMemoryMesh("dogs/lead-segment",up.vertices,up.indices));
        saida::MaterialDesc desc;desc.baseColor={.09f,.045f,.022f,1};desc.roughness=.9f;
        auto* material=engine.resources().getMaterial(desc);
        auto lead=std::make_unique<saida::Node>("Dog lead and collar");
        lead->addBehaviour<dogs::Lead>(*person.animator,*b.animator,*mesh,*material);
        dog.lead=tile.node->addChild(std::move(lead));
    }
    dog.lead->setEnabled(true);
}

void World::Impl::updateDogs(float delta) {
    SAIDA_PROFILE_SCOPE("World/Dogs");
    walkingDogs=0;
    size_t allocated=0;
    for(const auto& [key,tile]:loaded)for(const auto& dog:tile.dogs)allocated+=dog.placed;
    for(auto tile:ring) {
        auto* t=tileByKey(tile.key());if(!t)continue;
        for(size_t i=0;i<t->dogs.size();++i) {
            auto& d=t->dogs[i];
            const auto& walkers=t->crowd.walkers();
            if(d.placed&&d.beast.node) {
                const auto me=t->frame.local(ecef(lon,lat,alt));
                const bool ownerMoving=d.owner<walkers.size()&&walkers[d.owner].alive&&walkers[d.owner].activity==r1::Activity::Walk;
                d.beast.dogMind.update(delta,d.motion.speed,float(std::hypot(me.x-d.motion.position.x,me.z-d.motion.position.y)),
                    pettingDog(*t,i,true),ownerMoving,d.beast.dogAnimation->canSit());
            }
            const bool ownerLive=!sharedWorld()&&d.owner<walkers.size()&&walkers[d.owner].alive&&
                d.owner<t->people.size()&&t->people[d.owner].node&&t->people[d.owner].node->enabled();
            const bool eligible=ownerLive&&(d.placed||walkers[d.owner].activity!=r1::Activity::Sit)&&
                !walkers[d.owner].escapedVehicle;
            auto retire=[&] {
                if(d.beast.node)d.beast.node->setEnabled(false);
                if(d.lead)d.lead->setEnabled(false);
                if(d.grip)d.grip->hold(false);
                if(d.placed&&d.owner<t->people.size()&&t->people[d.owner].arms[0])t->people[d.owner].arms[0]->release();
                if(d.placed&&allocated)--allocated;
                d.placed=false;d.released=false;d.waiting=false;d.ownerPrimed=false;
            };
            if(d.placed&&d.beast.node&&!ownerLive&&!sharedWorld()) {
                const auto eye=cameraTileLocal(*t);
                if(std::hypot(d.motion.position.x-eye.x,d.motion.position.y-eye.z)<r1::Crowd::kDespawn) {
                    d.released=true;d.motion.speed=0;
                    showWalkingDog(*t,d,eye,delta);++walkingDogs;continue;
                }
            }
            if(!eligible||(d.placed&&!d.beast.node)){retire();continue;}
            const auto& w=walkers[d.owner];
            const bool down=w.activity==r1::Activity::Down||w.activity==r1::Activity::Fight||
                w.activity==r1::Activity::Panic||w.activity==r1::Activity::Flee;
            if(down) {
                // Do not make a friendly dog flee with a frightened owner.
                if(d.lead)d.lead->setEnabled(false);
                if(t->people[d.owner].arms[0])t->people[d.owner].arms[0]->release();
                d.released=true;
                if(d.placed){d.motion.speed=0;showWalkingDog(*t,d,cameraTileLocal(*t),delta);}
                if(d.placed)++walkingDogs;
                continue;
            }
            const saida::wildlife::Vec2 target{float(w.x-std::cos(w.heading)*dogs::kSide+std::sin(w.heading)*dogs::kAhead),
                                               float(w.z-std::sin(w.heading)*dogs::kSide-std::cos(w.heading)*dogs::kAhead)};
            if(!d.placed) {
                const auto eye=cameraTileLocal(*t);
                const double distance=std::hypot(w.x-eye.x,w.z-eye.z);
                // Streaming the model may lag behind its owner. Wait until
                // out of view to publish the pair, never pop in at their feet.
                const auto ahead=camera->transform().rotation*glm::vec3(0,0,-1);
                const auto look=glm::transpose(t->frame.basis)*origin.basis*glm::dvec3(ahead);
                if(distance<r1::Crowd::kSpawnNear||(distance<70&&(w.x-eye.x)*look.x+(w.z-eye.z)*look.z>0))continue;
                if(allocated>=dogs::kCompanions||animalDeaths.count("dog/"+std::to_string(d.resident)))continue;
                const float y=float(t->people[d.owner].node->transform().position.y+.35);
                if(!dogStepClear(*t,{float(w.x),y,float(w.z)},{target.x,y,target.y},d))continue;
                if(!d.beast.node&&!makeBeast(*t->node,dogs::kCompanionModel,1.,d.beast))continue;
                d.motion.position=target;d.motion.heading=float(3.141592653589793-w.heading);
                d.beast.identity=d.resident;d.beast.dogMind.reset(d.resident);
                d.beast.dogAnimation->reset(d.resident);d.beast.dogPose->reset(d.resident);
                d.placed=true;++allocated;
            }
            d.beast.node->setEnabled(true);
            const saida::wildlife::Vec2 owner{float(w.x),float(w.z)};
            const auto velocity=d.ownerPrimed?(owner-d.previousOwner)*(1.f/std::max(.001f,delta)):saida::wildlife::Vec2{};
            d.previousOwner=owner;d.ownerPrimed=true;
            const auto forward=saida::wildlife::forward(float(3.141592653589793-w.heading));
            const saida::wildlife::Vec2 offset{float(-std::cos(w.heading)*d.beast.dogMind.side),float(-std::sin(w.heading)*d.beast.dogMind.side)};
            const auto interest=target+offset+forward*d.beast.dogMind.ahead;
            const float y=float(t->people[d.owner].node->transform().position.y+.35);
            const bool waitingPose=d.beast.dogMind.pauses()||d.beast.dogAnimation->seated()>.15f;
            d.motion.update(delta,interest,2.25f*d.beast.dogMind.pace,d.released||w.activity==r1::Activity::Sit||waitingPose,[&](auto a,auto b) {
                return dogStepClear(*t,{a.x,y,a.y},{b.x,y,b.y},d);
            },velocity);
            const float gap=saida::wildlife::distance(owner,d.motion.position);
            if(gap>1.22f)d.waiting=true;else if(gap<.88f)d.waiting=false;
            ++walkingDogs;showWalkingDog(*t,d,cameraTileLocal(*t),delta);
        }
    }
}
} // namespace r1::world
