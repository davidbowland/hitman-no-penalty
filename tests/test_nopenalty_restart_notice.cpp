#include "doctest.h"

#include "RestartNotice.h"

#include <string>

TEST_CASE("restart notice: each cause is named in its own words") {
    const std::string s_Death(np::RestartNoticeTitle(np::RestartCause::Death));
    const std::string s_Prestige(np::RestartNoticeTitle(np::RestartCause::Prestige));
    CHECK(s_Death.find("died") != std::string::npos);
    CHECK(s_Death.find("restige") == std::string::npos);
    CHECK(s_Prestige.find("restige objective") != std::string::npos);
    CHECK(s_Prestige.find("died") == std::string::npos);
}
