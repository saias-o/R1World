#include "session.hpp"
#include "dog_lead.hpp"
#include "dog_animation.hpp"
#include "dog_pose.hpp"
#include "dog_review.hpp"

namespace r1::world {
void World::Impl::runDogSmoke(double dt) {
    if(!playing||drop.phase!=Drop::None)return;
    if(captureQueued&&std::getenv("R1WORLD_DOG_SHOT"))return;
    const bool street=std::string(std::getenv("R1WORLD_DOG_SMOKE"))=="stray";
    dogSmokeAge+=dt;
    auto fail=[&](const std::string& why) {
        saida::Log::error("[World dogs E2E] FAIL ",why," phase=",dogSmokePhase);
        testFailed=true;engine.sceneTree().quit();
    };
    auto next=[&]{++dogSmokePhase;dogSmokeAge=0;};
    if(dogSmokeAge>65){fail("no progress; normal urban population required");return;}
    if(dogSmokePhase==0) {
        if(dogSmokeAge<5)return;
        if(std::fmod(dogSmokeAge,5.)<dt) {
            size_t assigned=0,owners=0;
            for(const auto& [key,t]:loaded) {
                assigned+=t.dogs.size();
                for(const auto& d:t.dogs)owners+=d.owner<t.crowd.walkers().size()&&t.crowd.walkers()[d.owner].alive;
            }
            saida::Log::info("[World dogs E2E] searching: crowd=",crowdLive(),"/",crowdWanted(),
                " assigned=",assigned," owners=",owners," dogs=",walkingDogs," assets_settled=",engine.resources().assetLoadsSettled());
        }
        // Arrival may be in a square or an uninhabited civic block. Walk to
        // the most inhabited surveyed path of the mounted neighbourhood.
        if(!street&&dogSmokeStart==glm::dvec3(0)&&crowdWanted()>0)dogSmokeStart=ecef(lon,lat,alt);
        if(!street&&dogSmokeStart==glm::dvec3(0)&&loaded.size()>=9) {
            double best=0;Loaded* neighbourhood=nullptr;glm::dvec3 at(0);
            for(auto& [key,t]:loaded)if(!t.dogs.empty())for(const auto& link:t.walks.links) {
                if(link.crossing)continue;
                const auto& a=t.walks.nodes[link.a];const auto& b=t.walks.nodes[link.b];
                const double x=(a.x+b.x)*.5,z=(a.z+b.z)*.5;
                const double population=t.walks.populationNear(x,z,110.);
                if(population>best){best=population;neighbourhood=&t;at={x,a.y,z};}
            }
            if(neighbourhood) {
                const auto geo=geodeticOf(*neighbourhood,glm::vec3(at));
                lon=geo.x;lat=geo.y;alt=height(lon,lat);jumpOffset=jumpVelocity=0;
                request(lon,lat);dogSmokeStart=ecef(lon,lat,alt);
                saida::Log::info("[World dogs E2E] walked to urban path, demand=",best," at ",lon,", ",lat);
            }
        }
        if(street&&dogSmokeStart==glm::dvec3(0)&&loaded.size()>=7) {
            double best=1e9;Loaded* home=nullptr;saida::wildlife::Vec2 at;
            for(auto& [key,t]:loaded)for(size_t g=0;g<t.herds.groups().size();++g) {
                if(!t.herds.active(g)||t.groupSpecies[g]->id!=dogs::kSpecies)continue;
                auto where=t.herds.groups()[g].home;t.herds.whereabouts(g,where);
                const auto me=t.frame.local(ecef(lon,lat,alt));
                const double distance=std::hypot(where.x-me.x,where.y-me.z);
                if(distance<best){best=distance;home=&t;at=where;}
            }
            if(home) {
                const auto geo=geodeticOf(*home,{at.x+40,0,at.y});
                lon=geo.x;lat=geo.y;alt=height(lon,lat);yaw=90;request(lon,lat);
                player->transform().position=glm::vec3(origin.local(ecef(lon,lat,alt+.06)));
                feet->transform().position=player->transform().position;updateCamera(0);
                dogSmokeStart=ecef(lon,lat,alt);
                saida::Log::info("[World dogs E2E] approached a real street-dog resident at ",lon,", ",lat);
            }
        }
        // Let the normal out-of-sight population publish, without spawning a
        // fixture animal or bypassing its ecological/crowd gates.
        yaw+=dt*35.;
        if(street)for(auto& [key,t]:loaded)for(size_t i=0;i<t.herds.animals().size()&&i<t.beasts.size();++i) {
            const auto& a=t.herds.animals()[i];const auto& b=t.beasts[i];
            if(!a.alive||a.speed<.05||t.faunaKinds[a.kind].species->id!=dogs::kSpecies||!b.shown||!b.node)continue;
            dogSmokeTarget={key,i,a.identity,false};
            dogSmokeStart=t.frame.origin+t.frame.basis*glm::dvec3(b.node->transform().position);
            next();return;
        }
        if(!street)for(auto& [key,t]:loaded)for(size_t i=0;i<t.dogs.size();++i) {
            auto& d=t.dogs[i];if(!d.placed||d.released||!d.lead||!d.beast.shown||d.motion.speed<.05f)continue;
            dogSmokeTarget={key,i,d.beast.identity,true};
            dogSmokeStart=t.frame.origin+t.frame.basis*glm::dvec3(d.beast.node->transform().position);
            next();return;
        }
        return;
    }
    auto* b=dogBeast(dogSmokeTarget);auto* t=tileByKey(dogSmokeTarget.tile);
    if(!b||!t){
        std::string reason="live dog lost or slot reused: "+dogSmokeTarget.tile;
        if(t&&dogSmokeTarget.companion&&dogSmokeTarget.slot<t->dogs.size()) {
            const auto& d=t->dogs[dogSmokeTarget.slot];
            reason+=" placed="+std::to_string(d.placed)+" enabled="+std::to_string(d.beast.node&&d.beast.node->enabled())+
                " identity="+std::to_string(d.beast.identity)+" expected="+std::to_string(dogSmokeTarget.identity);
            if(d.owner<t->crowd.walkers().size())reason+=" owner_alive="+std::to_string(t->crowd.walkers()[d.owner].alive);
        }
        fail(reason);return;
    }
    auto* dog=dogSmokeTarget.companion?&t->dogs[dogSmokeTarget.slot]:nullptr;
    const float heading=dog?dog->motion.heading:t->herds.animals()[dogSmokeTarget.slot].heading;
    const auto geographic=[&]{return t->frame.origin+t->frame.basis*glm::dvec3(b->node->transform().position);};
    auto* review=b->node->getBehaviour<dogs::Review>();
    if(review&&!review->error().empty()){fail(review->error());return;}
    if(dogSmokePhase==1) {
        if(dogSmokeAge<3)return;
        if(const char* folder=std::getenv("R1WORLD_DOG_REVIEW")) {
            if(!review) {
                review=b->node->addBehaviour<dogs::Review>(engine,*camera,fs::path(folder),[this](glm::vec3 at,glm::vec3 offset) {
                    const float distance=glm::length(offset);
                    if(auto* physics=engine.sceneTree().world().physics()) {
                        const auto hit=physics->raycast(at,offset/distance,distance,obstacleFilter());
                        if(hit.hit)return std::max(.15f,hit.distance-.25f);
                    }
                    return distance;
                });
                ui->setVisible(false);minimapUi->setVisible(false);
            }
            if(review->frames()<120)return;
            if(!review->sniffShown){b->dogMind.choose(dogs::Intent::Sniff,2.8f);review->sniffShown=true;}
            if(review->frames()<195)return;
            review->recording=false;
        }
        if(glm::distance(geographic(),dogSmokeStart)<.25) {if(dogSmokeAge>30)fail("companion stopped before walking .25 m");return;}
        if(dog&&dog->motion.blocked){fail("companion blocked on its owner's path");return;}
        const auto before=geographic();const double oldLon=lon;
        lon+=.001;rebaseOrigin();lon=oldLon;
        if(glm::distance(before,geographic())>.002){fail("geographic position changed during rebase");return;}
        // Approach from the dog's free side, away from its owner.
        const auto head=dogHead(*b);
        const auto offset=glm::vec3(std::cos(heading),0,-std::sin(heading))*.62f;
        const auto geo=sceneToGeo(head+offset);
        saida::Log::info("[World dogs E2E] approach ",geo.x,", ",geo.y," target tile ",dogSmokeTarget.tile,
            " head=",head.x,",",head.y,",",head.z," origin=",lon,",",lat);
        lon=geo.x;lat=geo.y;alt=height(lon,lat,geo.z);jumpOffset=jumpVelocity=0;
        yaw=std::atan2(-offset.x,offset.z)/rad;
        // This smoke relocates after updateCamera. Publish the new observer
        // now: crowd retirement runs before next frame's camera update.
        player->transform().position=glm::vec3(origin.local(ecef(lon,lat,alt+.06)));
        feet->transform().position=player->transform().position;
        player->transform().rotation=glm::angleAxis(float(-yaw*rad),glm::vec3(0,1,0));
        updateCamera(0);
        next();return;
    }
    if(dogSmokePhase==2) {
        if(dogSmokeAge<.1)return;
        interactOnFoot();
        if(!petting.active){fail("F action did not select the nearby dog");return;}
        dogSmokeStart=geographic();next();return;
    }
    if(dogSmokePhase==3) {
        if(review) {
            review->recording=true;
            if(dogSmokeAge>2.3){next();return;}
        }
        if(dogSmokeAge<.7)return;
        if(!petting.active){fail("petting interrupted before the stroke");return;}
        if(glm::distance(geographic(),dogSmokeStart)>.08){fail("dog moved while being petted");return;}
        // The final 0.3 s deliberately releases the IK into locomotion. Only
        // the full-contact plateau promises a planted foot and head contact.
        if(review&&dogSmokeAge>dogs::kPetSeconds-.3)return;
        glm::vec3 hand;
        if(!dogs::bonePoint(*animators.front(),"Bip01 R Hand",hand)||glm::distance(hand,dogHead(*b))>.12f) {
            fail("petting hand misses the dog's head, error_m="+number(glm::distance(hand,dogHead(*b)),3));return;
        }
        for(int h=0;h<2;++h) {
            glm::vec3 foot;
            if(!dogs::bonePoint(*animators.front(),h?"Bip01 R Foot":"Bip01 L Foot",foot)||
               glm::distance(glm::dvec3(foot),origin.local(petting.plantedFeet[h]))>.02) {
                fail("petting foot left its planted position");return;
            }
        }
        const auto* lead=dog&&dog->lead?dog->lead->getBehaviour<dogs::Lead>():nullptr;
        if(dog&&(!lead||lead->span()>dogs::kLeadLength+.1)){fail("lead exceeds its length");return;}
        if(review&&dogSmokeAge>=.7+dt)return;
        saida::Log::info("[World dogs E2E] PASS ",street?"street dog":"companion",": walking, rebase, F action, stationary dog, hand_error_m=",
            glm::distance(hand,dogHead(*b))," lead_span_m=",lead?lead->span():0);
        if(const char* path=std::getenv("R1WORLD_DOG_SHOT")) {
            const auto target=(nodePosition(*player)+nodePosition(*b->node))*.5f+glm::vec3(0,.65f,0);
            const auto side=glm::vec3(std::cos(heading),0,-std::sin(heading));
            camera->transform().position=target+side*2.4f+glm::vec3(std::sin(heading),0,std::cos(heading))*1.8f+glm::vec3(0,.9f,0);
            camera->transform().rotation=glm::quatLookAt(glm::normalize(target-camera->transform().position),glm::vec3(0,1,0));
            saida::CaptureRequest shot;shot.pngPath=path;shot.frame=1;shot.fixedStep=1.f/60.f;
            captureQueued=true;engine.captureFrameThenExit(shot);return;
        }
        if(!review)next();
        return;
    }
    if(dogSmokePhase==4) {
        if(review)review->recording=dogSmokeAge<2;
        if(petting.active)return;
        if(playerBody->transform().position!=playerBodyRest.position){fail("body offset survived petting");return;}
        if(dogSmokeAge<4)return;
        saida::Log::info("[World dogs E2E] PASS completed stroke and restored player pose");
        engine.sceneTree().quit();
    }
}
} // namespace r1::world
