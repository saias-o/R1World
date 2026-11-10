#include "dog_animation.hpp"
#include "dog_pose.hpp"
#include "scene/GLTFLoader.hpp"
#include <nlohmann/json.hpp>
#include <filesystem>
#include <fstream>
#include <cstdio>
#include <cstdlib>

static void require(bool ok,const std::string& message) {
    if(!ok){std::fprintf(stderr,"FAIL dog animation: %s\n",message.c_str());std::exit(1);}
}
int main(int argc,char** argv) {
    if(argc!=2)return 2;
    const std::filesystem::path game=argv[1];
    const auto measured=nlohmann::json::parse(std::ifstream(game/"assets/animals/animals.json")).at("models");
    for(const auto model:{"wolfhound","mastiff","mastiff_coat2"})for(const auto lod:{"lod0","lod1"}) {
        const auto& info=measured.at(model);saida::GltfAnimationData data;std::string error;
        require(saida::GLTFLoader::loadAnimationData((game/info.at(lod).get<std::string>()).string(),data,&error),error);
        const auto& rig=*data.rigs.front();
        const auto find=[&](const char* name)->const saida::AnimationClip* {
            for(const auto& c:data.clips)if(c->name()==name)return c.get();return nullptr;
        };
        const bool wolf=std::string(model)=="wolfhound";
        const auto* gait=find(wolf?"wolfhound_walk":"mastiff_run");
        const auto* idle=find(wolf?"wolfhound_idle1":"mastiff_idle2");
        require(gait&&idle,"authored standing/gait clips");
        const float stride=info.at("gaits").at(wolf?"walk":"run").at("speed");
        const float ground=info.at("ground");
        r1::DogContacts contacts(rig,gait,ground);
        r1::DogAnimation graph(rig,idle,gait,find("wolfhound_idle_sit"),stride,123);
        r1::DogPose correction(rig,graph,contacts);correction.reset(123);
        require(correction.valid(),std::string(model)+": anatomical mapping");
        saida::LocalPose bind,pose;saida::GlobalPose raw,solved;
        for(const auto& b:rig.bones())bind.localTransforms.push_back(b.restLocal);
        std::array<glm::vec3,4> previousRaw{},previousSolved{};
        std::array<bool,4> lastContact{};
        double rawSlide=0,solvedSlide=0;size_t count=0;
        float z=0,maxError=0;
        for(int frame=0;frame<600;++frame) {
            constexpr float dt=1.f/60;
            const float speed=frame<180?.75f:frame<420?1.3f:0.f;
            const float before=graph.normalizedTime();
            graph.drive(speed,r1::dogs::Intent::Travel);graph.update(dt);
            const float expected=std::fmod(before+graph.speed()*dt/(stride*gait->duration()),1.f);
            require(std::abs(std::remainder(graph.normalizedTime()-expected,1.f))<1e-4f,"pace changes preserve stride phase");
            z+=speed*dt;
            glm::mat4 root(1);root[3]=glm::vec4(0,-ground,z,1);
            const auto toTile=root*rig.rootParent();
            graph.evaluate(bind,pose);raw.computeFrom(pose,rig);
            correction.drive(toTile,{0,0,0,0},{0,1.1f,z+1},speed,0,0,0,0,0,true);
            correction.update(dt);correction.apply(pose,rig);solved.computeFrom(pose,rig);
            maxError=std::max(maxError,correction.maxSlip());
            for(size_t foot=0;foot<4;++foot) {
                const auto name=std::string(foot<2?"FrontToe":"BackToe")+(foot%2?"_R":"_L");
                const int bone=rig.findBoneIndex(name);
                const auto a=glm::vec3(toTile*raw.globalMatrices[size_t(bone)][3]);
                const auto b=glm::vec3(toTile*solved.globalMatrices[size_t(bone)][3]);
                const bool planted=contacts.contact(foot,graph.normalizedTime())>.95f;
                if(frame>60&&frame<400&&planted&&lastContact[foot]) {
                    rawSlide+=glm::length(glm::vec2(a.x-previousRaw[foot].x,a.z-previousRaw[foot].z));
                    solvedSlide+=glm::length(glm::vec2(b.x-previousSolved[foot].x,b.z-previousSolved[foot].z));++count;
                }
                previousRaw[foot]=a;previousSolved[foot]=b;lastContact[foot]=planted;
            }
            for(const auto& t:pose.localTransforms)require(std::isfinite(t.position.x)&&std::isfinite(t.rotation.w),"finite pose");
        }
        std::printf("%s %s stance_samples=%zu raw_slide=%.5f solved_slide=%.5f max_contact_error=%.5f\n",model,lod,count,rawSlide,solvedSlide,maxError);
        require(count>30,"measured stance intervals");
        require(solvedSlide<rawSlide*.75,"stance correction reduces paw sliding");
        if(graph.canSit()) {
            for(int i=0;i<120;++i){graph.drive(0,r1::dogs::Intent::Rest);graph.update(1.f/60);}
            require(graph.seated()>.99f,"settles into an authored sit");
            for(int i=0;i<90;++i){graph.drive(0,r1::dogs::Intent::Pet);graph.update(1.f/60);}
            require(graph.seated()>.99f,"seated petting keeps the seated posture");
            for(int i=0;i<120;++i){graph.drive(0,r1::dogs::Intent::Travel);graph.update(1.f/60);}
            require(graph.seated()<.01f,"gets up before resuming locomotion");
        }
        correction.stop();require(!correction.active(),"ragdoll takes ownership without procedural corrections");
    }
    std::puts("PASS canine original clips, continuous stride, stance correction and both LOD rigs");
}
