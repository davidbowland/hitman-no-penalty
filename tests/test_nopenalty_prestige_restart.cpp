#include "doctest.h"

#include "PrestigeRestart.h"

#include <Glacier/Hash.h>

#include <cstdint>
#include <optional>
#include <string_view>

namespace {

constexpr uint32_t Crc(std::string_view p_Name) {
    return Hash::Crc32(p_Name.data(), p_Name.size());
}

const uint32_t kOnTrue = Crc("OnTrue");
const uint32_t kOnFalse = Crc("OnFalse");
const uint32_t kEventReceived = Crc("EventReceived");

// Setting on, loaded mission, hardcore on, first signal of the scene, no exit chosen, mission not ended.
np::PrestigeRestartDecision Decide(uint32_t p_Pin, std::optional<bool> p_Bool, bool p_Enabled = true,
                                   bool p_Loaded = true, std::optional<bool> p_Hardcore = true, bool p_Already = false,
                                   uint64_t p_Id = np::kPrestigeObjFailed, bool p_Exit = false, bool p_Ended = false) {
    return np::DecidePrestigeRestart(p_Enabled, p_Loaded, p_Hardcore, p_Already, p_Exit, p_Ended, p_Id, p_Pin, p_Bool);
}

} // namespace

TEST_CASE("prestige restart: the failure signal is the objective's true signal") {
    CHECK(np::IsPrestigeFailSignal(np::kPrestigeObjFailed, kOnTrue, std::nullopt));
    CHECK(np::IsPrestigeFailSignal(np::kPrestigeObjFailed, kEventReceived, true));

    // Its later false signals, a missing payload, and other entities.
    CHECK_FALSE(np::IsPrestigeFailSignal(np::kPrestigeObjFailed, kEventReceived, false));
    CHECK_FALSE(np::IsPrestigeFailSignal(np::kPrestigeObjFailed, kEventReceived, std::nullopt));
    CHECK_FALSE(np::IsPrestigeFailSignal(np::kPrestigeObjFailed, kOnFalse, std::nullopt));
    CHECK_FALSE(np::IsPrestigeFailSignal(0x7ac9b50e78c072ee, kOnTrue, std::nullopt));
    CHECK_FALSE(np::IsPrestigeFailSignal(0x7ac9b50e78c072ee, kEventReceived, true));
}

TEST_CASE("prestige restart: restarts only a loaded hardcore mission's first failure") {
    SUBCASE("hardcore, loaded, first failure: restart") {
        CHECK(Decide(kOnTrue, std::nullopt) == np::PrestigeRestartDecision::Restart);
        CHECK(Decide(kEventReceived, true) == np::PrestigeRestartDecision::Restart);
    }

    SUBCASE("hardcore off: nothing (normal mode is not affected)") {
        CHECK(Decide(kOnTrue, std::nullopt, true, true, false) == np::PrestigeRestartDecision::NotHardcore);
        CHECK(Decide(kOnTrue, std::nullopt, true, true, std::nullopt) == np::PrestigeRestartDecision::UnknownMode);
    }

    SUBCASE("mission not loaded: nothing") {
        CHECK(Decide(kOnTrue, std::nullopt, true, false) == np::PrestigeRestartDecision::NotLoaded);
    }

    SUBCASE("bool false: nothing") {
        CHECK(Decide(kEventReceived, false) == np::PrestigeRestartDecision::Ignore);
        CHECK(Decide(kOnFalse, std::nullopt) == np::PrestigeRestartDecision::Ignore);
    }

    SUBCASE("second signal in the same scene: nothing") {
        CHECK(Decide(kOnTrue, std::nullopt, true, true, true, true) == np::PrestigeRestartDecision::AlreadyDone);
        CHECK(Decide(kEventReceived, true, true, true, true, true) == np::PrestigeRestartDecision::AlreadyDone);
    }

    SUBCASE("the player is exiting, or the mission is over: nothing") {
        CHECK(Decide(kOnTrue, std::nullopt, true, true, true, false, np::kPrestigeObjFailed, true) ==
              np::PrestigeRestartDecision::ExitChosen);
        CHECK(Decide(kEventReceived, true, true, true, true, false, np::kPrestigeObjFailed, false, true) ==
              np::PrestigeRestartDecision::MissionOver);
    }

    SUBCASE("setting off: nothing") {
        CHECK(Decide(kOnTrue, std::nullopt, false) == np::PrestigeRestartDecision::Ignore);
        CHECK(Decide(kEventReceived, true, false) == np::PrestigeRestartDecision::Ignore);
    }

    SUBCASE("another entity: nothing") {
        CHECK(Decide(kOnTrue, std::nullopt, true, true, true, false, 0x7ac9b50e78c072ee) ==
              np::PrestigeRestartDecision::Ignore);
    }

    SUBCASE("why-not texts") {
        CHECK(np::PrestigeRestartWhyNot(np::PrestigeRestartDecision::Restart).empty());
        CHECK(np::PrestigeRestartWhyNot(np::PrestigeRestartDecision::Ignore).empty());
        CHECK_FALSE(np::PrestigeRestartWhyNot(np::PrestigeRestartDecision::NotHardcore).empty());
        CHECK_FALSE(np::PrestigeRestartWhyNot(np::PrestigeRestartDecision::AlreadyDone).empty());
        CHECK_FALSE(np::PrestigeRestartWhyNot(np::PrestigeRestartDecision::ExitChosen).empty());
        CHECK_FALSE(np::PrestigeRestartWhyNot(np::PrestigeRestartDecision::MissionOver).empty());
    }
}
