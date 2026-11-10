#include "session.hpp"
#include "dog_lead.hpp"

namespace r1::world {
void World::Impl::interactOnFoot() {
    if(petting.active)return;
    Reach carReach;BoatReach boatReach;PlaneReach planeReach;DogReach dogReach;
    double carAway=0,boatAway=0,planeAway=0,dogAway=0;
    const bool car=nearestCar(carReach,carAway),boat=nearestBoat(boatReach,boatAway),plane=nearestAircraft(planeReach,planeAway);
    if(nearestDog(dogReach,dogAway)&&(!car||dogAway<carAway)&&(!boat||dogAway<boatAway)&&(!plane||dogAway<planeAway)) {
        if(!petDog())text("stream-status","Terminez votre action avant de caresser le chien.");
        return;
    }
    if(plane&&(!car||planeAway<carAway)&&(!boat||planeAway<boatAway))enterAircraft();
    else if(boat&&(!car||boatAway<carAway))enterBoat();
    else if(!enterCar()&&(carParked||!parked.empty()||trafficLive()>0))
        text("stream-status",car?"Door blocked.":"No vehicle in reach — get closer.");
}

Beast* World::Impl::dogBeast(const DogReach& reach) {
    auto* t=tileByKey(reach.tile);if(!t)return nullptr;
    if(reach.companion) {
        if(reach.slot>=t->dogs.size()||!t->dogs[reach.slot].placed)return nullptr;
        auto& b=t->dogs[reach.slot].beast;
        return b.identity==reach.identity&&b.node&&b.node->enabled()?&b:nullptr;
    }
    if(reach.slot>=t->beasts.size()||reach.slot>=t->herds.animals().size())return nullptr;
    const auto& a=t->herds.animals()[reach.slot];auto& b=t->beasts[reach.slot];
    if(!a.alive||a.identity!=reach.identity||t->faunaKinds[a.kind].species->id!=dogs::kSpecies)return nullptr;
    return b.identity==reach.identity&&b.node&&b.node->enabled()?&b:nullptr;
}

glm::vec3 World::Impl::dogHead(const Beast& b) const {
    glm::vec3 point;
    if(b.animator&&dogs::bonePoint(*b.animator,"Head",point))return point;
    const auto& k=animalKinds.at(b.model);
    return glm::vec3(dogs::currentMatrix(*b.node)*glm::vec4(0,float(k.ground+k.height*.85),float(k.length*.25),1));
}

bool World::Impl::nearestDog(DogReach& reach,double& distance) {
    if(!playing||menu||playerMenu||photoMode||cheatOpen||vr||playerDown||drop.phase!=Drop::None||
       driving()||sailing()||piloting()||swimming()||jumpOffset>.05)return false;
    const auto me=glm::vec3(origin.local(ecef(lon,lat,alt)));
    const auto facing=glm::vec3(std::sin(yaw*rad),0,-std::cos(yaw*rad));
    auto* physics=engine.sceneTree().world().physics();if(!physics)return false;
    distance=dogs::kPetReach+.001;
    auto consider=[&](Loaded& t,size_t i,bool companion) {
        DogReach candidate{t.data.at("key").get<std::string>(),i,companion?t.dogs[i].beast.identity:t.beasts[i].identity,companion};
        auto* b=dogBeast(candidate);if(!b||!b->shown)return;
        const auto head=dogHead(*b);auto flat=head-me;flat.y=0;
        const double away=glm::length(flat),toward=away>.001?glm::dot(flat/float(away),facing):1.;
        if(away>=distance||!dogs::pettable(away,head.y-me.y-float(playerHeight*.45),toward,true))return;
        const auto from=me+glm::vec3(0,float(playerHeight*.6),0),delta=head-from;
        const float length=glm::length(delta);
        const auto hit=physics->raycast(from,delta/std::max(.001f,length),length,combatFilter());
        if(!dogs::pettable(away,head.y-me.y-float(playerHeight*.45),toward,
                          !hit.hit||(b->body&&hit.body==b->body->bodyId())||hit.distance>=length-.03f))return;
        distance=away;reach=std::move(candidate);
    };
    for(auto& [key,t]:loaded) {
        for(size_t i=0;i<t.dogs.size();++i)if(t.dogs[i].placed)consider(t,i,true);
        for(size_t i=0;i<t.herds.animals().size()&&i<t.beasts.size();++i) {
            const auto& a=t.herds.animals()[i];
            if(a.alive&&t.faunaKinds[a.kind].species->id==dogs::kSpecies)consider(t,i,false);
        }
    }
    return distance<=dogs::kPetReach;
}

bool World::Impl::petDog() {
    if(petting.active)return true;
    DogReach reach;double distance=0;
    if(!nearestDog(reach,distance))return false;
    if(punch.active()||arsenal.reloading()||aiming)return false;
    selectWeapon(r1::combat::Weapon::Fists);
    petting.dog=reach;petting.age=0;petting.active=true;
    for(int h=0;h<2;++h) {
        glm::vec3 foot;
        if(!dogs::bonePoint(*animators.front(),h?"Bip01 R Foot":"Bip01 L Foot",foot)) {
            stopPetting();return false;
        }
        foot.y=std::min(foot.y,player->transform().position.y+.09f);
        petting.plantedFeet[h]=origin.origin+origin.basis*glm::dvec3(foot);
    }
    text("stream-status","Vous caressez le chien.");
    saida::Log::info("[World dogs] pet ",reach.companion?"companion":"street dog"," ",reach.identity);
    return true;
}

void World::Impl::stopPetting() {
    if(!petting.active)return;
    petting.active=false;
    if(playerBody)playerBody->transform()=playerBodyRest;
    for(auto* arm:playerArms)if(arm){arm->release();arm->clearTipRotation();}
    for(auto* leg:playerBikeLegs)if(leg){leg->release();leg->clearTipRotation();}
}

void World::Impl::updatePetting(double dt) {
    if(!petting.active)return;
    auto* b=dogBeast(petting.dog);
    if(!b||!playing||menu||playerMenu||photoMode||cheatOpen||playerDown||drop.phase!=Drop::None||
       driving()||sailing()||piloting()||swimming()||jumpOffset>.05) {stopPetting();return;}
    const auto me=glm::vec3(origin.local(ecef(lon,lat,alt))),head=dogHead(*b);
    if(glm::distance(glm::vec2(me.x,me.z),glm::vec2(head.x,head.z))>dogs::kPetReach+.15) {stopPetting();return;}
    if(!(smoke&&captureQueued&&std::getenv("R1WORLD_DOG_SHOT")))petting.age+=dt;
    if(petting.age>=dogs::kPetSeconds){stopPetting();return;}
    if(!petting.dog.companion)if(auto* t=tileByKey(petting.dog.tile))
        t->herds.hold(petting.dog.slot,petting.dog.identity,.15f);
    posePetting();
}

bool World::Impl::posePetting() {
    if(!petting.active)return false;
    auto* b=dogBeast(petting.dog);if(!b){stopPetting();return false;}
    const auto head=dogHead(*b),me=player->transform().position;
    const double face=std::atan2(head.x-me.x,-(head.z-me.z));
    player->transform().rotation=glm::angleAxis(float(-face),glm::vec3(0,1,0));
    const float blend=float(std::clamp(std::min(petting.age,dogs::kPetSeconds-petting.age)/.3,0.,1.));
    playerBody->transform()=playerBodyRest;
    const float crouch=std::clamp(me.y+float(playerHeight*.76)-head.y-.22f,.08f,.32f);
    playerBody->transform().position.y-=crouch*blend;
    const auto target=head+glm::vec3(0,.035f,float(dogs::stroke(petting.age)));
    const auto& rig=*animators.front()->rig();
    const auto& pose=animators.front()->globalPose().globalMatrices;
    const int shoulder=rig.findBoneIndex("Bip01 R UpperArm");
    float bend=.30f;
    if(shoulder>=0&&size_t(shoulder)<pose.size()) {
        const auto parent=dogs::currentMatrix(*playerBody->parent());
        const auto shoulderAt=[&](float angle) {
            auto body=playerBody->transform();
            body.rotation=playerBodyRest.rotation*glm::angleAxis(angle*blend,glm::vec3(1,0,0));
            return glm::vec3(parent*body.matrix()*pose[size_t(shoulder)][3]);
        };
        const float reach=float(playerReach)*glm::length(glm::vec3((parent*playerBodyRest.matrix())[0]))*.96f;
        // A curb or a lowered head must not leave the hand short. Solve only
        // the required lean; leg IK keeps the original soles planted.
        if(glm::distance(shoulderAt(bend),target)>reach) {
            float low=bend,high=.65f;
            for(int i=0;i<7;++i) {
                const float mid=(low+high)*.5f;
                if(glm::distance(shoulderAt(mid),target)>reach)low=mid;else high=mid;
            }
            bend=high;
        }
    }
    playerBody->transform().rotation=playerBodyRest.rotation*glm::angleAxis(bend*blend,glm::vec3(1,0,0));
    const auto local=glm::inverse(dogs::currentMatrix(*playerBody));
    for(int h=0;h<2;++h) {
        const auto foot=glm::vec3(local*glm::vec4(glm::vec3(origin.local(petting.plantedFeet[h])),1));
        auto* leg=playerBikeLegs[h];
        leg->reach(foot,blend);leg->setWeightNow(blend);
        leg->setTipRotation(glm::angleAxis(-bend*blend,glm::vec3(1,0,0))*r1::rocketboxFootRotation(rig,h==1));
        leg->setPole({h?-.3f:.3f,.65f,.8f});
    }
    auto* arm=playerArms[1];
    arm->clearTipRotation();arm->reach(glm::vec3(local*glm::vec4(target,1)),blend);
    arm->setPole({-.65f,.7f,.1f});
    return true;
}
} // namespace r1::world
