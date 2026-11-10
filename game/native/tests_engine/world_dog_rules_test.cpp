#include "world/dog_rules.hpp"
#include "world/dog_behavior.hpp"
#include "saida/wildlife/Companion.hpp"
#include <cassert>
#include <cstdio>

using namespace saida::wildlife;
int main() {
    for(float dt:{1.f/30,1.f/60,1.f/120}) {
        Companion dog;dog.position={-.65f,0};
        Vec2 owner;
        for(int i=0;i<int(12/dt);++i) {
            // A walker rounds a right angle. The dog keeps beside the path
            // without exceeding its pace, even while its target turns.
            const float t=i*dt;
            const bool waiting=distance(owner,dog.position)>1.2f;
            const Vec2 velocity=waiting?Vec2{}:t<6?Vec2{0,1}:Vec2{1,0};
            owner=owner+velocity*dt;
            const Vec2 target=t<6?owner+Vec2{-.65f,.12f}:owner+Vec2{.12f,.65f};
            const auto before=dog.position;
            const float speed=dog.speed,heading=dog.heading;
            dog.update(dt,target,2.f,false,{},velocity);
            assert(distance(before,dog.position)<=2.f*dt+.00001f);
            assert(std::abs(dog.speed-speed)<=dog.braking*dt+.0001f);
            assert(std::abs(dog.heading-heading)<=dog.turnRate*dt+.0001f);
            assert(distance(owner,dog.position)<1.65f);
        }
        const auto at=dog.position;
        for(int i=0;i<60;++i)dog.update(dt,{99,99},2,true,{});
        assert(distance(at,dog.position)==0&&dog.speed==0);
        const Vec2 forwardTarget=dog.position+forward(dog.heading)*2.f;
        dog.update(dt,forwardTarget,2,false,[](auto,auto){return false;});
        assert(dog.blocked&&distance(at,dog.position)==0);
        dog.update(dt,{99,99},2,false,{});
        assert(!dog.blocked&&distance(at,dog.position)<.07f);
    }
    {
        Kind dog;dog.walkSpeed=1;dog.runSpeed=2;dog.flee=FleeStyle::None;dog.fleeDistance=0;
        dog.roam=5;dog.viewRange=100;dog.idleMin=dog.idleMax=.1f;
        Herds h;h.reset({dog},{Group{{0,0},{0},17}},2,81);
        Scene s;s.observer={40,0};s.facing={1,0};
        for(int i=0;i<100&&!h.live();++i)h.update(.05f,s);
        assert(h.live()==1);
        size_t slot=h.animals()[0].alive?0:1;
        const auto identity=h.animals()[slot].identity;
        assert(!h.hold(slot,identity+1,1)&&!h.hold(999,identity,1));
        const auto at=h.animals()[slot].position;
        s.observer=at;
        s.threats={Threat{at,2}};
        for(int i=0;i<80;++i) {
            assert(h.hold(slot,identity,.15f));h.update(.05f,s);
            const auto& a=h.animals()[slot];
            assert(a.alive&&a.state==State::Idle&&a.speed==0&&distance(at,a.position)==0);
        }
        bool walked=false;
        for(int i=0;i<200;++i) {
            h.update(.05f,s);const auto& a=h.animals()[slot];
            assert(a.alive&&a.state!=State::Flee&&a.state!=State::Dart);
            walked|=a.speed>0;
        }
        assert(walked);
        h.setMemberEnabled(0,0,false);assert(!h.hold(slot,identity,1));
    }
    using namespace r1::dogs;
    {
        Mind a,b;a.reset(123);b.reset(123);
        bool sniffed=false,watched=false,returned=false;
        for(int frame=0;frame<3600;++frame) {
            const float distance=frame<1500?20.f:2.f;
            a.update(1.f/60,.8f,distance,false,true,true);
            b.update(1.f/60,.8f,distance,false,true,true);
            assert(a.intent==b.intent&&a.timer==b.timer);
            sniffed|=a.intent==Intent::Sniff;watched|=a.intent==Intent::Watch;
            returned|=sniffed&&a.intent==Intent::Travel;
        }
        assert(sniffed&&watched&&returned);
        for(int i=0;i<60;++i)a.update(1.f/60,0,.6f,true,false,true);
        assert(a.intent==Intent::Pet&&a.affection>.9f);
        a.update(.1f,0,.6f,false,false,true);assert(a.intent==Intent::Watch);
    }
    assert(pettable(.75,.2,.9,true));
    assert(!pettable(1.5,0,1,true)&&!pettable(.7,2,1,true));
    assert(!pettable(.7,0,-1,true)&&!pettable(.7,0,1,false));
    int owners=0;
    for(size_t i=0;i<1000;++i)owners+=owner(123,i);
    assert(owners>120&&owners<240);
    std::puts("PASS dog following, blocked steps, hold identity/expiry, no flight response, interaction reach");
}
