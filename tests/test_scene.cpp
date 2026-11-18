#include "doctest.h"

#include "Scene.h"

TEST_CASE("scene: an evergreen mission is a Freelancer mission") {
    constexpr const char* mission = "assembly:/_PRO/Scenes/Missions/Ancestral/scene_ancestral_mild_bridge.entity";
    CHECK(np::IsFreelancerMission("evergreen", mission));
    CHECK_FALSE(np::IsFreelancerMission("mission", mission));
}

TEST_CASE("scene: the safehouse is not a Freelancer mission, in any case") {
    CHECK_FALSE(np::IsFreelancerMission("evergreen", "assembly:/_pro/scenes/missions/snug/scene_vanilla.entity"));
    CHECK_FALSE(np::IsFreelancerMission("evergreen", "assembly:/_PRO/Scenes/Missions/SNUG/scene_vanilla.entity"));
}

TEST_CASE("scene: any evergreen scene is a Freelancer scene") {
    CHECK(np::IsFreelancerScene("evergreen"));
    CHECK_FALSE(np::IsFreelancerScene(""));
    CHECK_FALSE(np::IsFreelancerScene("mission"));
}
