#pragma once
#include "world/dog_behavior.hpp"
#include "scene/animation/BlendNode.hpp"
#include "scene/animation/ClipNode.hpp"
#include <array>
#include <stdexcept>

namespace r1 {
struct DogContacts {
    static constexpr size_t samples=64;
    std::array<std::array<float,samples>,4> stance{};
    std::array<float,4> sole{};
    DogContacts(const saida::Rig& rig,const saida::AnimationClip* gait,float modelGround) {
        saida::ClipNode clip(gait,rig);saida::LocalPose bind,pose;saida::GlobalPose global;
        for(const auto& bone:rig.bones())bind.localTransforms.push_back(bone.restLocal);
        std::array<std::array<glm::vec3,samples>,4> paths;
        for(size_t s=0;s<samples;++s) {
            clip.seekNormalized(float(s)/samples);clip.evaluate(bind,pose);global.computeFrom(pose,rig);
            for(int f=0;f<4;++f) {
                const auto name=std::string(f<2?"FrontToe":"BackToe")+(f%2?"_R":"_L");
                const int bone=rig.findBoneIndex(name);
                if(bone<0)throw std::runtime_error("canine gait lacks "+name);
                paths[f][s]=glm::vec3(rig.rootParent()*global.globalMatrices[size_t(bone)][3]);
            }
        }
        for(int f=0;f<4;++f) {
            float low=1e9f;for(auto p:paths[f])low=std::min(low,p.y);
            sole[f]=low-modelGround;
            for(size_t s=0;s<samples;++s) {
                const float velocity=(paths[f][(s+1)%samples].z-paths[f][(s+samples-1)%samples].z)/(2*gait->duration()/samples);
                stance[f][s]=paths[f][s].y<low+.025f&&velocity<.05f?1.f:0.f;
            }
        }
    }
    float contact(size_t foot,float phase) const {
        const float p=(phase-std::floor(phase))*samples;const size_t i=size_t(p)%samples;
        return stance[foot][i]+(stance[foot][(i+1)%samples]-stance[foot][i])*(p-std::floor(p));
    }
};
// Persistent playheads over the original, shared clips. Changing pace never
// creates a new FSM state or restarts a stride.
class DogAnimation final : public saida::AnimNode {
public:
    DogAnimation(const saida::Rig& rig,const saida::AnimationClip* idle,const saida::AnimationClip* gait,
                 const saida::AnimationClip* sit,float stride,uint64_t identity):stride_(std::max(.1f,stride)) {
        auto a=std::make_unique<saida::ClipNode>(idle,rig);idle_=a.get();
        auto b=std::make_unique<saida::ClipNode>(gait,rig);gait_=b.get();
        blend_.setInputA(std::move(a));blend_.setInputB(std::move(b));
        if(sit)sit_=std::make_unique<saida::ClipNode>(sit,rig);
        reset(identity);
    }
    void reset(uint64_t identity) {
        gait_->seekNormalized(float(identity%997)/997.f);
        idle_->seekNormalized(float(dogs::mix(identity)%991)/991.f);
        speed_=wanted_=weight_=seated_=0;rest_=false;
    }
    void drive(float speed,dogs::Intent intent) {
        wanted_=std::max(0.f,speed);
        rest_=(intent==dogs::Intent::Rest||(intent==dogs::Intent::Pet&&seated_>.4f))&&sit_;
    }
    bool canSit() const {return bool(sit_);}
    float speed() const {return speed_;}
    float seated() const {return seated_;}
    float moving() const {return weight_;}
    float normalizedTime() const override {return gait_->normalizedTime();}
    void update(float dt) override {
        speed_+=(wanted_-speed_)*(1-std::exp(-14.f*dt));
        const float w=std::clamp(speed_/.35f,0.f,1.f);
        weight_+=(w-weight_)*(1-std::exp(-12.f*dt));
        const float previous=seated_;
        seated_+=((rest_?1.f:0.f)-seated_)*(1-std::exp(-3.5f*dt));
        if(sit_&&rest_&&previous<.001f)sit_->seekNormalized(0);
        // The authored ground speed determines stride phase, continuously.
        gait_->setPlaybackSpeed(speed_/stride_);
        blend_.setWeight(weight_);blend_.update(dt);
        if(sit_)sit_->update(dt);
    }
    void evaluate(const saida::LocalPose& bind,saida::LocalPose& out) const override {
        blend_.evaluate(bind,out);
        if(!sit_||seated_<.001f)return;
        sit_->evaluate(bind,seatedPose_);
        for(size_t i=0;i<out.localTransforms.size();++i) {
            auto& a=out.localTransforms[i];const auto& b=seatedPose_.localTransforms[i];
            a.position=glm::mix(a.position,b.position,seated_);
            a.rotation=glm::slerp(a.rotation,b.rotation,seated_);
            a.scale=glm::mix(a.scale,b.scale,seated_);
        }
    }
private:
    saida::BlendNode blend_;
    saida::ClipNode* idle_=nullptr;saida::ClipNode* gait_=nullptr;
    std::unique_ptr<saida::ClipNode> sit_;
    mutable saida::LocalPose seatedPose_;
    float stride_,speed_=0,wanted_=0,weight_=0,seated_=0;
    bool rest_=false;
};
} // namespace r1
