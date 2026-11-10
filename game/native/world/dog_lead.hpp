#pragma once
#include "dog_rules.hpp"
#include "scene/animation/Animator.hpp"
#include "nodes/MeshNode.hpp"
#include <array>
#include <glm/gtc/quaternion.hpp>

namespace r1::dogs {
// Transforms edited this frame, including before the scene's final traversal.
inline glm::mat4 currentMatrix(const saida::Node& node) {
    return node.parent() ? currentMatrix(*node.parent()) * node.transform().matrix() : node.transform().matrix();
}
inline bool bonePoint(const saida::Animator& animator,const char* name,glm::vec3& out,glm::vec3 offset=glm::vec3(0)) {
    const auto* rig=animator.rig();
    const int index=rig?rig->findBoneIndex(name):-1;
    const auto& pose=animator.globalPose().globalMatrices;
    if(index<0||size_t(index)>=pose.size()||!animator.node())return false;
    out=glm::vec3(currentMatrix(*animator.node())*pose[size_t(index)]*glm::vec4(offset,1));return true;
}
inline void segment(saida::Node& node,glm::vec3 from,glm::vec3 to,float width) {
    const auto delta=to-from;
    const float length=glm::length(delta);
    node.transform().position=(from+to)*.5f;
    node.transform().rotation=length>.0001f?glm::quat(glm::vec3(0,1,0),delta/length):glm::quat(1,0,0,0);
    node.transform().scale={width,length,width};
}

// The rope is rigid shared geometry, posed when either skeleton changes.
// Bone positions are read after IK, so the lead ends at the actual hand.
class Lead final : public saida::Behaviour {
public:
    Lead(saida::Animator& owner,saida::Animator& dog,saida::Mesh& mesh,saida::Material& material)
        :owner_(owner),dog_(dog),mesh_(mesh),material_(material){
        const auto& rig=*owner.rig();
        const int hand=rig.findBoneIndex("Bip01 L Hand"),finger=rig.findBoneIndex("Bip01 L Finger2");
        if(hand>=0&&finger>=0)palm_=glm::vec3(rig.bones()[size_t(hand)].inverseBindMatrix*
            glm::inverse(rig.bones()[size_t(finger)].inverseBindMatrix)[3])*.65f;
    }
    void onReady() override {
        for(auto& part:parts_)part=node()->addChild(std::make_unique<saida::MeshNode>("Lead",&mesh_,&material_));
        listen(owner_.poseUpdated,[this]{place(0);});
        listen(dog_.poseUpdated,[this]{place(0);});
        place(0);
    }
    void onUpdate(float dt) override { place(std::clamp(dt,0.f,.05f)); }
    void onEnable() override {primed_=false;}
    float span() const {return span_;}
private:
    void place(float dt) {
        if(!enabled()||!node()->isActiveInHierarchy())return;
        glm::vec3 hand,neck;
        if(!bonePoint(owner_,"Bip01 L Hand",hand,palm_)||!bonePoint(dog_,"Neck3",neck))return;
        const auto inverse=glm::inverse(currentMatrix(*node()));
        hand=glm::vec3(inverse*glm::vec4(hand,1));neck=glm::vec3(inverse*glm::vec4(neck,1));
        constexpr float radius=.085f,width=.012f;
        const auto dogFrame=glm::mat3(inverse*currentMatrix(*dog_.node()->parent()));
        auto up=glm::normalize(dogFrame*glm::vec3(0,1,0));
        auto side=glm::normalize(dogFrame*glm::vec3(1,0,0));
        glm::vec3 head;
        if(bonePoint(dog_,"Head",head)) {
            head=glm::vec3(inverse*glm::vec4(head,1));
            const auto axis=glm::normalize(head-neck);const auto across=glm::cross(up,axis);
            if(glm::length(across)>.05f){side=glm::normalize(across);up=glm::normalize(glm::cross(axis,side));}
        }
        const auto anchor=neck+up*radius;
        span_=glm::distance(hand,anchor);
        const float length=std::max(1.25f,span_*1.005f),piece=length/ropeSegments;
        const auto ownerFloor=glm::vec3(inverse*currentMatrix(*owner_.node())[3]);
        const auto dogFloor=glm::vec3(inverse*currentMatrix(*dog_.node()->parent())[3]);
        const float floor=std::min(ownerFloor.y,dogFloor.y)+.035f;
        if(!primed_||glm::distance(points_[0],hand)>2.f||glm::distance(points_.back(),anchor)>2.f) {
            const float sag=.45f*std::sqrt(std::max(0.f,length*length-span_*span_));
            for(size_t i=0;i<points_.size();++i) {
                const float t=float(i)/ropeSegments;
                points_[i]=glm::mix(hand,anchor,t)-up*(4*t*(1-t)*sag);
                points_[i].y=std::max(floor,points_[i].y);previous_[i]=points_[i];
            }
            primed_=true;
        }
        const int steps=dt>0?std::max(1,int(std::ceil(dt*90))):1;
        const float step=dt/steps;
        for(int s=0;s<steps;++s) {
            if(step>0)for(size_t i=1;i<ropeSegments;++i) {
                const auto before=points_[i];
                auto velocity=(points_[i]-previous_[i])*std::min(2.f,step/std::max(.001f,lastStep_));
                const float speed=glm::length(velocity);if(speed>.03f)velocity*=.03f/speed;
                points_[i]+=velocity*std::exp(-2.8f*step)-up*(9.81f*step*step);
                previous_[i]=before;
            }
            for(int pass=0;pass<6;++pass) {
                points_[0]=hand;points_.back()=anchor;
                for(size_t i=0;i<ropeSegments;++i) {
                    const auto delta=points_[i+1]-points_[i];const float distance=glm::length(delta);
                    if(distance<1e-5f)continue;
                    const auto correction=delta*((distance-piece)/distance);
                    if(i==0)points_[i+1]-=correction;
                    else if(i+1==ropeSegments)points_[i]+=correction;
                    else {points_[i]+=correction*.5f;points_[i+1]-=correction*.5f;}
                }
                for(size_t i=1;i<ropeSegments;++i)points_[i].y=std::max(floor,points_[i].y);
            }
            if(step>0)lastStep_=step;
        }
        points_[0]=hand;points_.back()=anchor;
        for(size_t i=0;i<ropeSegments;++i)segment(*parts_[i],points_[i],points_[i+1],width);
        for(size_t i=0;i<12;++i) {
            const float a=float(i)*6.28318530718f/12,b=float(i+1)*6.28318530718f/12;
            segment(*parts_[ropeSegments+i],neck+radius*(up*std::cos(a)+side*std::sin(a)),
                    neck+radius*(up*std::cos(b)+side*std::sin(b)),.022f);
        }
    }
    saida::Animator& owner_;saida::Animator& dog_;
    saida::Mesh& mesh_;saida::Material& material_;
    static constexpr size_t ropeSegments=16;
    std::array<saida::Node*,ropeSegments+12> parts_{};
    std::array<glm::vec3,ropeSegments+1> points_{},previous_{};
    float lastStep_=1.f/90;
    bool primed_=false;
    float span_=0;
    glm::vec3 palm_{0};
};
} // namespace r1::dogs
