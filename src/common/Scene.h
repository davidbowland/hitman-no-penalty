#pragma once

#include <string_view>

namespace np {

// A Freelancer mission: type "evergreen" and the scene resource (any case) is
// not under /snug/ (the safehouse).
bool IsFreelancerMission(std::string_view p_Type, std::string_view p_SceneResource);

// Any Freelancer scene, mission or safehouse: type "evergreen".
bool IsFreelancerScene(std::string_view p_Type);

} // namespace np
