#pragma once
#include "dog_animation.hpp"
#include "scene/animation/PoseModifiers.hpp"
#include <array>
#include <memory>

namespace r1 {
// Anatomical mapping of the shipped canine rigs. The existing engine IK and
// gaze solvers retain bone lengths, mesh weights and authored locomotion.
class DogPose final : public saida::PoseModifier {
public:
    DogPose(const saida::Rig& rig,const DogAnimation& animation,const DogContacts& contacts)
        :rig_(rig),animation_(animation),contacts_(contacts),gaze_(rig,gazeSettings()) {
        saida::LocalPose bind;
        for(const auto& bone:rig.bones())bind.localTransforms.push_back(bone.restLocal);
        saida::GlobalPose global;global.computeFrom(bind,rig);
        for(int i=0;i<4;++i) {
            const std::string stem=i<2?"FrontLeg":"BackLeg",side=i%2?"_R":"_L";
            auto& leg=legs_[i];
            leg.toe=rig.findBoneIndex((i<2?"FrontToe":"BackToe")+side);
            leg.tip=rig.findBoneIndex(stem+"3"+side);
            leg.ik=std::make_unique<saida::TwoBoneIKModifier>(rig,saida::TwoBoneIKModifier::Settings{stem+"1"+side,stem+"2"+side,stem+"3"+side,24});
            valid_=valid_&&leg.toe>=0&&leg.tip>=0&&leg.ik->valid();
        }
        auto add=[&](const char* name,int role) {
            const int index=rig.findBoneIndex(name);if(index<0)return;
            const int parent=rig.bones()[size_t(index)].parentIndex;
            const auto frame=parent>=0?glm::mat3(global.globalMatrices[size_t(parent)]):glm::mat3(1);
            const auto axes=glm::inverse(frame)*glm::inverse(glm::mat3(rig.rootParent()));
            joints_.push_back({index,role,glm::normalize(axes*glm::vec3(0,1,0)),glm::normalize(axes*glm::vec3(1,0,0)),glm::normalize(axes*glm::vec3(0,0,1))});
        };
        add("spine1",0);add("spine2",1);
        add("Tail1",2);add("Tail2",3);add("Tail3",4);add("Tail4",5);
        add("ear1_L",6);add("ear1_R",7);add("ear_L",6);add("ear_R",7);
    }
    bool valid() const {return valid_&&gaze_.valid();}
    void reset(uint64_t identity) {
        clock_=double(identity%997)*.173;stopped_=false;
        for(auto& leg:legs_){leg.locked=false;leg.primed=false;leg.weight=0;}
        gaze_=saida::GazeModifier(rig_,gazeSettings());
    }
    void stop(){stopped_=true;}
    void drive(const glm::mat4& toTile,const std::array<float,4>& ground,glm::vec3 look,
               float speed,float turn,float sniff,float attention,float affection,float seated,bool close) {
        toTile_=toTile;ground_=ground;look_=look;speed_=speed;turn_=turn;
        sniffWanted_=sniff;attention_=attention;affection_=affection;seated_=seated;close_=close;
    }
    const std::array<glm::vec3,4>& probes() const {return probes_;}
    float maxSlip() const {return slip_;}
    void update(float dt) override {
        dt_=std::max(0.f,dt);clock_+=dt;
        const float blend=1-std::exp(-5.f*dt);
        sniff_+=(sniffWanted_-sniff_)*blend;
        wag_+=((.02f+affection_*.60f)-wag_)*blend;
        if(attention_>.01f)gaze_.lookAt(glm::vec3(glm::inverse(toTile_)*glm::vec4(look_,1)),attention_*.8f);
        else if(sniff_>.01f) {
            const auto inverse=glm::inverse(toTile_);
            const auto root=glm::vec3(toTile_[3]);
            const auto forward=glm::normalize(glm::vec3(toTile_*glm::vec4(0,0,1,0)));
            auto nose=root+forward*.65f;nose.y=ground_[0]+.04f;
            gaze_.lookAt(glm::vec3(inverse*glm::vec4(nose,1)),sniff_);
        } else gaze_.release();
        gaze_.update(dt);
    }
    bool active() const override {return valid()&&close_&&!stopped_;}
    void apply(saida::LocalPose& pose,const saida::Rig& rig) const override {
        for(const auto& joint:joints_) {
            float yaw=0,pitch=0,roll=0;
            if(joint.role<2) {
                // Thorax respiration and restrained counter-bend in a turn.
                pitch=.006f*std::sin(float(clock_)*2.8f)*(speed_<.1f?1.f:.35f)+sniff_*.08f;
                yaw=-std::clamp(turn_,-2.f,2.f)*(joint.role?.025f:.045f);
                roll=-std::clamp(turn_*speed_*.018f,-.07f,.07f);
            } else if(joint.role<6) {
                const float link=float(joint.role-2);
                yaw=wag_*.42f*std::sin(float(clock_)*(3.2f+affection_*4.f)-link*.38f)/(1+link*.4f);
                pitch=affection_*.06f;
            } else {
                pitch=attention_*.10f-affection_*.12f;
                roll=(joint.role==6?1.f:-1.f)*(.03f*std::sin(float(clock_)*1.7f)+affection_*.08f);
            }
            auto& rotation=pose.localTransforms[size_t(joint.index)].rotation;
            rotation=glm::normalize(glm::angleAxis(yaw,joint.up)*glm::angleAxis(pitch,joint.side)*glm::angleAxis(roll,joint.forward)*rotation);
        }
        gaze_.apply(pose,rig);
        if(seated_>.2f){for(auto& leg:legs_)leg.locked=false;return;}
        fk_.computeFrom(pose,rig);
        const auto inverse=glm::inverse(toTile_);
        slip_=0;
        for(size_t i=0;i<legs_.size();++i) {
            auto& leg=legs_[i];
            const auto toe=glm::vec3(toTile_*fk_.globalMatrices[size_t(leg.toe)][3]);
            const auto ankle=glm::vec3(toTile_*fk_.globalMatrices[size_t(leg.tip)][3]);
            // Contact comes from the authored foot trajectory, not a clock
            // shared by unrelated rigs/gaits. Swing feet remain authored.
            const float idleContact=toe.y-ground_[i]<contacts_.sole[i]+.025f?1.f:0.f;
            const float contactWeight=glm::mix(idleContact,contacts_.contact(i,animation_.normalizedTime()),animation_.moving());
            const bool contact=contactWeight>.4f;
            if(contact&&!leg.locked){leg.anchor=toe;leg.anchor.y=ground_[i]+contacts_.sole[i];leg.locked=true;}
            if(!contact||glm::length(glm::vec2(toe.x-leg.anchor.x,toe.z-leg.anchor.z))>.16f)leg.locked=false;
            const float wanted=leg.locked?contactWeight:0.f;
            leg.weight+=(wanted-leg.weight)*(1-std::exp(-28.f*dt_));
            probes_[i]=toe;leg.primed=true;
            if(leg.weight<.01f)continue;
            const auto target=leg.anchor+(ankle-toe);
            leg.ik->reach(glm::vec3(inverse*glm::vec4(target,1)),leg.weight);
            glm::mat3 axes(fk_.globalMatrices[size_t(leg.tip)]);
            for(int c=0;c<3;++c)axes[c]=glm::normalize(axes[c]);
            leg.ik->setTipRotation(glm::quat_cast(axes));
            leg.ik->setWeightNow(leg.weight);leg.ik->apply(pose,rig);
            if(leg.locked) {
                solved_.computeFrom(pose,rig);
                const auto actual=glm::vec3(toTile_*solved_.globalMatrices[size_t(leg.toe)][3]);
                slip_=std::max(slip_,glm::length(actual-leg.anchor));
            }
        }
    }
private:
    saida::GazeModifier::Settings gazeSettings() const {
        saida::GazeModifier::Settings s;
        s.chain={{"Neck1",.3f,.35f},{"Neck2",.4f,.35f},{"Neck3",.45f,.4f},{"Head",1.f,.6f}};
        s.forward=glm::normalize(glm::inverse(glm::mat3(rig_.rootParent()))*glm::vec3(0,0,1));
        s.up=glm::normalize(glm::inverse(glm::mat3(rig_.rootParent()))*glm::vec3(0,1,0));
        s.maxYaw=1.05f;s.maxPitchDown=.85f;s.maxPitchUp=.6f;s.response=5;return s;
    }
    struct Leg {
        int toe=-1,tip=-1;std::unique_ptr<saida::TwoBoneIKModifier> ik;
        bool primed=false,locked=false;float weight=0;
        glm::vec3 anchor{0};
    };
    struct Joint {int index,role;glm::vec3 up,side,forward;};
    const saida::Rig& rig_;const DogAnimation& animation_;const DogContacts& contacts_;saida::GazeModifier gaze_;
    mutable std::array<Leg,4> legs_;
    mutable saida::GlobalPose fk_,solved_;
    mutable std::array<glm::vec3,4> probes_{};
    std::vector<Joint> joints_;
    glm::mat4 toTile_{1};std::array<float,4> ground_{};glm::vec3 look_{0};
    double clock_=0;float dt_=0,speed_=0,turn_=0,sniffWanted_=0,sniff_=0,attention_=0,affection_=0,wag_=0,seated_=0;
    mutable float slip_=0;
    bool valid_=true,close_=false,stopped_=false;
};
} // namespace r1
