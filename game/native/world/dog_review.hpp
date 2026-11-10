#pragma once
#include "dog_lead.hpp"
#include "Engine.hpp"
#include "nodes/CameraNode.hpp"
#include <filesystem>
#include <iomanip>
#include <sstream>

namespace r1::dogs {
// Developer-only recording of the actual runtime, at 60 rendered poses/s.
// Readback completion owns shared status, not a pointer to a streamed actor.
class Review final : public saida::Behaviour {
public:
    using Clearance=std::function<float(glm::vec3,glm::vec3)>;
    Review(saida::Engine& engine,saida::CameraNode& camera,std::filesystem::path folder,Clearance clearance)
        :engine_(engine),camera_(camera),folder_(std::move(folder)),clearance_(std::move(clearance)) {
        std::filesystem::create_directories(folder_/"frames");engine_.setFixedTimestep(1.f/60);
    }
    bool recording=true,sniffShown=false;
    size_t frames() const {return state_->frames;}
    const std::string& error() const {return state_->error;}
    void onUpdate(float) override {
        if(!recording)return;
        const auto matrix=currentMatrix(*node());
        const auto forward=glm::normalize(glm::vec3(matrix[2]));
        const auto side=glm::normalize(glm::cross(glm::vec3(0,1,0),forward));
        const auto target=glm::vec3(matrix[3])+glm::vec3(0,.65f,0);
        // Stay on one side of the animal, switching only if a wall closes
        // that view. A fixed offset can put a recording camera in a facade.
        const auto offset=[&](float sign){return side*(3.f*sign)+forward*2.2f+glm::vec3(0,1,0);};
        auto view=offset(side_);
        if(clearance_(target,view)<2.f&&clearance_(target,offset(-side_))>clearance_(target,view)+.5f) {
            side_=-side_;view=offset(side_);
        }
        const float distance=std::min(glm::length(view),clearance_(target,view));
        camera_.transform().position=target+glm::normalize(view)*distance;
        camera_.transform().rotation=glm::quatLookAt(glm::normalize(target-camera_.transform().position),glm::vec3(0,1,0));
        camera_.fovDegrees=48;
        if(state_->pending||!state_->error.empty())return;
        std::ostringstream name;name<<std::setfill('0')<<std::setw(5)<<state_->frames<<".png";
        state_->pending=true;const auto result=state_;
        std::string reason;
        if(!engine_.captureFramePng((folder_/"frames"/name.str()).string(),[result](bool success,const std::string& error) {
            result->pending=false;if(success)++result->frames;else result->error=error;
        },reason)) {state_->pending=false;state_->error=reason;}
    }
private:
    struct State {size_t frames=0;bool pending=false;std::string error;};
    saida::Engine& engine_;saida::CameraNode& camera_;std::filesystem::path folder_;
    Clearance clearance_;float side_=1;
    std::shared_ptr<State> state_=std::make_shared<State>();
};
} // namespace r1::dogs
