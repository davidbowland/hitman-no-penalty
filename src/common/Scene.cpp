#include "Scene.h"

#include "Text.h"

namespace np {

bool IsFreelancerMission(std::string_view p_Type, std::string_view p_SceneResource) {
    return IsFreelancerScene(p_Type) && ToLower(p_SceneResource).find("/snug/") == std::string::npos;
}

bool IsFreelancerScene(std::string_view p_Type) {
    return p_Type == "evergreen";
}

} // namespace np
