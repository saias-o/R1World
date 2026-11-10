#pragma once
#include "dog_rules.hpp"

namespace r1::dogs {
enum class Intent { Travel, Sniff, Watch, Rest, Pet };

// Per-resident temperament and attention, independent of nodes and animation.
// Durations are inferred gameplay tuning; they are not population observations.
struct Mind {
    Intent intent=Intent::Travel;
    uint64_t identity=0,randomState=1;
    float age=0,timer=0,cooldown=0,still=0,affection=0;
    float curiosity=.5f,sociability=.5f,pace=1,side=0,ahead=0;
    bool greeted=false;
    unsigned changes=0;

    float draw(float lo,float hi) {
        randomState=mix(randomState);return lo+(hi-lo)*float((randomState>>40)*(1./16777216.));
    }
    void reset(uint64_t id) {
        *this=Mind{};identity=id;randomState=mix(id);
        curiosity=draw(.25f,.9f);sociability=draw(.3f,.95f);pace=draw(.9f,1.1f);
        cooldown=draw(7,18);side=draw(-.10f,.12f);ahead=draw(-.12f,.24f);
    }
    void choose(Intent next,float duration) {
        if(intent!=next){intent=next;age=0;++changes;}
        timer=duration;
    }
    void update(float dt,float speed,float playerDistance,bool touched,bool ownerMoving,bool canSit) {
        age+=dt;cooldown=std::max(0.f,cooldown-dt);
        still=speed<.08f?still+dt:0;
        affection+=((touched?1.f:playerDistance<2.5f?sociability*.35f:0.f)-affection)*(1-std::exp(-3.f*dt));
        if(playerDistance>5.f)greeted=false;
        if(touched){choose(Intent::Pet,0);return;}
        if(intent==Intent::Pet){choose(Intent::Watch,draw(1.2f,2.5f));cooldown=draw(7,14);}
        if(intent!=Intent::Travel) {
            timer-=dt;
            if(intent==Intent::Rest&&ownerMoving)timer=0;
            if(timer>0)return;
            choose(Intent::Travel,0);cooldown=draw(10,24)*(1.25f-curiosity*.5f);
        }
        // A greeting is an event, not a distance condition retriggered every
        // frame. The dog notices a passer-by, then goes back to its walk.
        if(!greeted&&playerDistance<2.8f&&cooldown<5) {
            greeted=true;choose(Intent::Watch,draw(1.f,2.8f));return;
        }
        if(canSit&&!ownerMoving&&still>9.f&&cooldown<=0) {
            choose(Intent::Rest,draw(5,11));return;
        }
        if(cooldown<=0) {
            choose(Intent::Sniff,draw(1.5f,3.8f));
            side=draw(-.06f,.20f);ahead=draw(.05f,.35f);
        }
    }
    bool pauses() const {return intent==Intent::Sniff||intent==Intent::Watch||intent==Intent::Rest||intent==Intent::Pet;}
    float sniff() const {return intent==Intent::Sniff?1.f:0.f;}
    float attention() const {return intent==Intent::Watch||intent==Intent::Pet?1.f:0.f;}
};
} // namespace r1::dogs
