#include "doctest.h"

#include "NpLogTopics.h"
#include "NpRetiredSettings.h"

#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <string_view>

namespace {

std::string ReadRepoFile(const char* p_Path) {
    std::ifstream in(std::filesystem::path(NP_REPO_ROOT) / p_Path, std::ios::binary);
    REQUIRE(in.good());
    std::stringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

} // namespace

TEST_CASE("nopenalty retired settings: the old ini keys are retired, each once, with a reason") {
    CHECK(np::IsRetiredSetting("keep_exited_mission_playable"));
    CHECK(np::IsRetiredSetting("probe_perfect_run"));
    CHECK(np::IsRetiredSetting("keep_rank_on_abort_campaign"));
    CHECK(np::IsRetiredSetting("dump_graphs"));
    CHECK(np::IsRetiredSetting("probe_hardcore_prestige"));

    std::set<std::string_view> keys;

    for (const np::RetiredSetting& retired : np::kRetiredSettings) {
        CAPTURE(retired.key);
        CHECK(keys.insert(retired.key).second);
        CHECK_FALSE(retired.why.empty());
    }
}

TEST_CASE("nopenalty retired settings: live keys are not retired") {
    for (const std::string_view key :
         {"pause_restart", "freelancer_straight_to_safehouse", "auto_arm_exit", "keep_tools_on_hardcore_toggle",
          "keep_on_abort_campaign", "auto_restart_on_hardcore_prestige_fail", "auto_restart_on_death",
          "showdown_reminder", "check_for_updates", "update_channel", "auto_update"}) {
        CAPTURE(key);
        CHECK_FALSE(np::IsRetiredSetting(key));
    }

    for (const np::LogTopic topic : np::kLogTopics)
        CHECK_FALSE(np::IsRetiredSetting(np::LogTopicKey(topic)));

    CHECK_FALSE(np::IsRetiredSetting(""));
    CHECK_FALSE(np::IsRetiredSetting("keep_exited_mission_playable_")); // whole keys only
}

// A retired key is never read, written or shown: no source file names one
// (the load loop takes them from kRetiredSettings).
TEST_CASE("nopenalty retired settings: no src/nopenalty .cpp file uses a retired key") {
    size_t scanned = 0;

    for (const auto& entry :
         std::filesystem::directory_iterator(std::filesystem::path(NP_REPO_ROOT) / "src/nopenalty")) {
        if (entry.path().extension() != ".cpp")
            continue;

        const std::string path = "src/nopenalty/" + entry.path().filename().string();
        const std::string source = ReadRepoFile(path.c_str());
        CAPTURE(path);
        ++scanned;

        for (const np::RetiredSetting& retired : np::kRetiredSettings) {
            const std::string quoted = "\"" + std::string(retired.key) + "\"";
            CAPTURE(quoted);
            CHECK(source.find(quoted) == std::string::npos);
        }
    }

    CHECK(scanned > 0);
}
