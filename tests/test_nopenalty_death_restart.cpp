#include "doctest.h"

#include "DeathRestart.h"
#include "Territory.h"

#include <Glacier/Hash.h>

#include <clocale>
#include <optional>
#include <string>
#include <string_view>

namespace {

constexpr uint32_t Crc(std::string_view p_Name) {
    return Hash::Crc32(p_Name.data(), p_Name.size());
}

// Setting on, loaded mission, no exit under way, mission not ended, first
// death of the scene, protected by a death pin.
np::DeathRestartDecision Decide(std::string_view p_Event = np::kDeathEvent, bool p_Enabled = true, bool p_Loaded = true,
                                bool p_Exit = false, bool p_Ended = false, bool p_Already = false,
                                bool p_Protected = true) {
    return np::DecideDeathRestart(p_Enabled, p_Loaded, p_Exit, p_Ended, p_Already, p_Protected, p_Event);
}

// Setting on, loaded regular mission of a known location, no exit, not ended, first pin.
np::DeathProtect Protect(np::DeathPin p_Pin = np::DeathPin::Outcome, bool p_Enabled = true, bool p_Loaded = true,
                         bool p_Mild = true, bool p_Exit = false, bool p_Ended = false, bool p_Already = false) {
    return np::DecideDeathProtect(p_Enabled, p_Loaded, p_Mild, p_Exit, p_Ended, p_Already, p_Pin);
}

} // namespace

TEST_CASE("death restart: only MissionWounded_Event is a death") {
    CHECK(np::IsDeathEvent("MissionWounded_Event"));

    // A death's other events, and look-alikes.
    CHECK_FALSE(np::IsDeathEvent("MissionFailed_Event"));
    CHECK_FALSE(np::IsDeathEvent("ScoringScreenEndState_CampaignFailed"));
    CHECK_FALSE(np::IsDeathEvent("Hero_Health"));
    CHECK_FALSE(np::IsDeathEvent("EvergreenExitTriggeredOrWounded"));
    CHECK_FALSE(np::IsDeathEvent("CrowdNPC_Died"));
    CHECK_FALSE(np::IsDeathEvent("PrestigeObjFailedHC_Event"));
    CHECK_FALSE(np::IsDeathEvent("CpdSet"));
    CHECK_FALSE(np::IsDeathEvent("missionwounded_event"));
    CHECK_FALSE(np::IsDeathEvent(""));
}

// A Mancala death's pins.
TEST_CASE("death restart: the outcome and failure-sender pins are death pins") {
    using np::DeathPin;

    // The first pin in the death's frame, never seen elsewhere.
    CHECK(np::DeathPinOf(0x331c6014ebd763a0, 0xB8D3BA27, std::nullopt) == DeathPin::Outcome);
    CHECK(np::DeathPinOf(0x331c6014ebd763a0, 0xB8D3BA27, true) == DeathPin::Outcome);

    // The same entity's other pins: the pause exit and a mission's win.
    CHECK(np::DeathPinOf(0x331c6014ebd763a0, Crc("ExitToMenu"), std::nullopt) == DeathPin::None);
    CHECK(np::DeathPinOf(0x331c6014ebd763a0, Crc("ObjectiveCompleted"), std::nullopt) == DeathPin::None);
    CHECK(np::DeathPinOf(0x331c6014ebd763a0, 0xA3F1B0E7, std::nullopt) == DeathPin::None);
    CHECK(np::DeathPinOf(0x331c6014ebd763a0, 0xD275C7A9, std::nullopt) == DeathPin::None);

    // The failure sender's EventReceived is true at a death and false at every safehouse start.
    CHECK(np::IsDeathFailureSenderPin(0xa4329fd0d3fbe604, Crc("EventReceived")));
    CHECK_FALSE(np::IsDeathFailureSenderPin(0xa4329fd0d3fbe604, Crc("OnTrue")));
    CHECK_FALSE(np::IsDeathFailureSenderPin(0x331c6014ebd763a0, Crc("EventReceived")));
    CHECK(np::DeathPinOf(0xa4329fd0d3fbe604, Crc("EventReceived"), true) == DeathPin::FailureSender);
    CHECK(np::DeathPinOf(0xa4329fd0d3fbe604, Crc("EventReceived"), false) == DeathPin::None);
    CHECK(np::DeathPinOf(0xa4329fd0d3fbe604, Crc("EventReceived"), std::nullopt) == DeathPin::None);
    CHECK(np::DeathPinOf(0xa4329fd0d3fbe604, Crc("OnTrue"), true) == DeathPin::None);

    // The chain after them is the exit guard's to block, not a trigger.
    CHECK(np::DeathPinOf(0xb25367ef93c13baa, Crc("EventReceived"), false) == DeathPin::None);
    CHECK(np::DeathPinOf(0xf0ce376ff54b97a4, Crc("Out"), std::nullopt) == DeathPin::None);
    CHECK(np::DeathPinOf(0x992b01037eac0d76, Crc("EventReceived"), std::nullopt) == DeathPin::None);
    // The pause exit's own sender.
    CHECK(np::DeathPinOf(0x5323aa41cec3326c, Crc("EventReceived"), std::nullopt) == DeathPin::None);
}

TEST_CASE("death restart: a death pin protects only a loaded regular mission") {
    using np::DeathPin;
    using np::DeathProtect;

    SUBCASE("death pin in a loaded regular mission: protect") {
        CHECK(Protect() == DeathProtect::Protect);
        CHECK(Protect(DeathPin::FailureSender) == DeathProtect::Protect);
    }

    SUBCASE("not a death pin: nothing, whatever the state") {
        CHECK(Protect(DeathPin::None) == DeathProtect::Ignore);
        CHECK(Protect(DeathPin::None, false, false, false, true, true, true) == DeathProtect::Ignore);
    }

    SUBCASE("setting off") {
        CHECK(Protect(DeathPin::Outcome, false) == DeathProtect::Off);
    }

    SUBCASE("safehouse, menus or a mission still loading") {
        CHECK(Protect(DeathPin::Outcome, true, false) == DeathProtect::NotLoaded);
    }

    SUBCASE("the second death pin of the same death") {
        CHECK(Protect(DeathPin::FailureSender, true, true, true, false, false, true) == DeathProtect::AlreadyDone);
        // The guard is then Blocking (the death's own): still AlreadyDone, not ExitUsed.
        CHECK(Protect(DeathPin::FailureSender, true, true, true, true, false, true) == DeathProtect::AlreadyDone);
    }

    SUBCASE("the player's exit armed or under way: it protects the death") {
        CHECK(Protect(DeathPin::Outcome, true, true, true, true) == DeathProtect::ExitUsed);
    }

    SUBCASE("mission already ended") {
        CHECK(Protect(DeathPin::Outcome, true, true, true, false, true) == DeathProtect::MissionOver);
    }

    SUBCASE("showdown or unknown location: its failure mark cannot be cleared") {
        CHECK(Protect(DeathPin::Outcome, true, true, false) == DeathProtect::NotMild);
    }

    SUBCASE("why-not texts") {
        CHECK(np::DeathProtectWhyNot(DeathProtect::Protect).empty());
        CHECK(np::DeathProtectWhyNot(DeathProtect::Ignore).empty());

        for (const DeathProtect s_Decision :
             {DeathProtect::Off, DeathProtect::NotLoaded, DeathProtect::NotMild, DeathProtect::ExitUsed,
              DeathProtect::MissionOver, DeathProtect::AlreadyDone})
            CHECK_FALSE(np::DeathProtectWhyNot(s_Decision).empty());
    }
}

TEST_CASE("death restart: a protected death in a loaded mission restarts it") {
    SUBCASE("protected death in a loaded mission: restart") {
        CHECK(Decide() == np::DeathRestartDecision::Restart);
        // The guard the death pin armed is Blocking: not the player's exit.
        CHECK(Decide(np::kDeathEvent, true, true, true) == np::DeathRestartDecision::Restart);
    }

    SUBCASE("unprotected death: no restart (it would count the mission twice)") {
        CHECK(Decide(np::kDeathEvent, true, true, false, false, false, false) == np::DeathRestartDecision::Unprotected);
    }

    SUBCASE("another event: nothing, whatever the state") {
        CHECK(Decide("MissionFailed_Event") == np::DeathRestartDecision::Ignore);
        CHECK(Decide("ContractEnd") == np::DeathRestartDecision::Ignore);
        CHECK(Decide("CpdSet", false, false, true, true, true, false) == np::DeathRestartDecision::Ignore);
    }

    SUBCASE("setting off: not restarted") {
        CHECK(Decide(np::kDeathEvent, false) == np::DeathRestartDecision::Off);
        CHECK(Decide(np::kDeathEvent, false, false) == np::DeathRestartDecision::Off);
    }

    SUBCASE("safehouse, menus or a mission still loading: not restarted") {
        CHECK(Decide(np::kDeathEvent, true, false) == np::DeathRestartDecision::NotLoaded);
        CHECK(Decide(np::kDeathEvent, true, false, true, true, true) == np::DeathRestartDecision::NotLoaded);
    }

    SUBCASE("the player's penalty-free exit armed or under way: left to the exit") {
        CHECK(Decide(np::kDeathEvent, true, true, true, false, false, false) == np::DeathRestartDecision::ExitUsed);
        CHECK(Decide(np::kDeathEvent, true, true, true, true, false, false) == np::DeathRestartDecision::ExitUsed);
    }

    SUBCASE("mission already ended: not restarted") {
        CHECK(Decide(np::kDeathEvent, true, true, false, true) == np::DeathRestartDecision::MissionOver);
    }

    SUBCASE("second death event in the same scene: one restart") {
        CHECK(Decide(np::kDeathEvent, true, true, false, false, true) == np::DeathRestartDecision::AlreadyDone);
        CHECK(Decide(np::kDeathEvent, true, true, true, true, true) == np::DeathRestartDecision::AlreadyDone);
    }

    SUBCASE("why-not texts") {
        CHECK(np::DeathRestartWhyNot(np::DeathRestartDecision::Restart).empty());
        CHECK(np::DeathRestartWhyNot(np::DeathRestartDecision::Ignore).empty());

        for (const np::DeathRestartDecision s_Decision :
             {np::DeathRestartDecision::Off, np::DeathRestartDecision::NotLoaded, np::DeathRestartDecision::ExitUsed,
              np::DeathRestartDecision::MissionOver, np::DeathRestartDecision::AlreadyDone,
              np::DeathRestartDecision::Unprotected})
            CHECK_FALSE(np::DeathRestartWhyNot(s_Decision).empty());
    }
}

// A death's CpdSet, sent between the restart request and the restarted
// mission's load, saves "OptinPayoutObjective":0, "HeroWounded":true and
// "CPDGameflowIndex":12 (Lost Mild). Unrestored, the restarted mission loses
// its prestige objective, starts failed and pays nothing.
TEST_CASE("death restart: the kept CPD values are HeroWounded, OptinPayoutObjective and CPDGameflowIndex") {
    const auto s_Values = np::DeathCpdValues();
    REQUIRE(s_Values.size() == np::kDeathCpdCount);

    bool s_Wounded = false;
    bool s_Optin = false;
    bool s_Gameflow = false;

    for (const np::DeathCpdValue& s_Value : s_Values) {
        CHECK_FALSE(s_Value.name.empty());
        CHECK_FALSE(s_Value.cpdKey.empty());

        // evergreen_setup.brick's CPD entities.
        if (s_Value.entity == 0x43a0a6a33e628193) {
            s_Wounded = true;
            CHECK(s_Value.kind == np::CpdKind::Bool);
            CHECK(s_Value.cpdKey == "HeroWounded");
        }
        else if (s_Value.entity == 0xee187bfc15d7d342) {
            s_Optin = true;
            CHECK(s_Value.kind == np::CpdKind::Int);
            CHECK(s_Value.cpdKey == "OptinPayoutObjective");
        }
        else if (s_Value.entity == 0x8b7ec53cdb27b412) {
            s_Gameflow = true;
            CHECK(s_Value.kind == np::CpdKind::Int);
            CHECK(s_Value.cpdKey == "CPDGameflowIndex");
        }
    }

    CHECK(s_Wounded);
    CHECK(s_Optin);
    CHECK(s_Gameflow);
}

TEST_CASE("death restart: a CPD value is restored only when both reads differ") {
    // The prestige objective: 104 kept, 0 after the death.
    CHECK(np::DeathCpdNeedsRestore(104, 0));
    // HeroWounded: false (0) kept, true (1) after the death.
    CHECK(np::DeathCpdNeedsRestore(0, 1));
    CHECK(np::DeathCpdNeedsRestore(2, 12));

    // Already as kept: nothing to write.
    CHECK_FALSE(np::DeathCpdNeedsRestore(104, 104));
    CHECK_FALSE(np::DeathCpdNeedsRestore(0, 0));

    // Not read at the attempt's start, or not readable now: never written.
    CHECK_FALSE(np::DeathCpdNeedsRestore(std::nullopt, 0));
    CHECK_FALSE(np::DeathCpdNeedsRestore(104, std::nullopt));
    CHECK_FALSE(np::DeathCpdNeedsRestore(std::nullopt, std::nullopt));
}

TEST_CASE("death restart: playing keeps, restores or drops the CPD values") {
    using np::DeathCpdStep;

    // A mission's first attempt reaching playing: its values are kept.
    CHECK(np::DeathCpdAtPlaying(true, true, false) == DeathCpdStep::Keep);
    // The setting off, or not a mission: nothing.
    CHECK(np::DeathCpdAtPlaying(false, true, false) == DeathCpdStep::None);
    CHECK(np::DeathCpdAtPlaying(true, false, false) == DeathCpdStep::None);

    // The restarted mission after a death: restored (the kept values are not replaced).
    CHECK(np::DeathCpdAtPlaying(true, true, true) == DeathCpdStep::Restore);
    // The setting turned off since the death: the restore it started still runs.
    CHECK(np::DeathCpdAtPlaying(false, true, true) == DeathCpdStep::Restore);
    // Another scene (the restart did not happen): dropped.
    CHECK(np::DeathCpdAtPlaying(true, false, true) == DeathCpdStep::Drop);
}

TEST_CASE("death restart: the scene clear writes the kept values back") {
    // The death's restart clears the scene: the kept values are written back
    // while the dying mission's bricks are still loaded.
    const np::DeathClearInputs clear {
        .enabled = true,
        .deathRestartRequested = true,
        .restartSent = true,
        .haveKept = true,
    };
    CHECK(np::DeathCpdAtClear(clear));

    // clear with one field changed.
    const auto with = [&](auto p_Change) {
        np::DeathClearInputs inputs = clear;
        p_Change(inputs);
        return np::DeathCpdAtClear(inputs);
    };

    // No death restart, not sent, nothing kept, or the setting off: nothing.
    CHECK_FALSE(with([](auto& i) { i.deathRestartRequested = false; })); // the mod's own restart (death or prestige)
    CHECK_FALSE(with([](auto& i) { i.restartSent = false; }));           // decided, but RestartLevel was not sent
    CHECK_FALSE(with([](auto& i) { i.haveKept = false; }));
    CHECK_FALSE(with([](auto& i) { i.enabled = false; }));
}

// A scene load between a death restart's scene clear and the restarted
// mission's playing. The same mission's load is the restart's own; any other
// means the mission was left.
TEST_CASE("death restart: a load of the same mission continues the restart, any other leaves it") {
    using np::DeathRestartLoad;
    constexpr std::string_view kAuthor = "assembly:/_pro/scenes/missions/coastaltown/scene_ebola.entity";
    constexpr std::string_view kBingo = "assembly:/_pro/scenes/missions/coastaltown/scene_costaltown_mild_bingo.entity";
    constexpr std::string_view kLandslide = "assembly:/_pro/scenes/missions/coastaltown/_scene_mamba.entity";
    constexpr std::string_view kPoker = "assembly:/_pro/scenes/missions/rocky/scene_rocky_mild_poker.entity";
    constexpr std::string_view kSicbo = "assembly:/_pro/scenes/missions/bangkok/scene_tiger_mild_sicbo.entity";
    constexpr std::string_view kSicboHot = "assembly:/_pro/scenes/missions/bangkok/scene_tiger_hot_sicbo.entity";
    constexpr std::string_view kSafehouse = "assembly:/_pro/scenes/missions/snug/scene_vanilla.entity";
    constexpr std::string_view kMenu = "assembly:/_pro/scenes/frontend/mainmenu.entity";
    constexpr std::string_view kUnknown = "assembly:/_pro/scenes/missions/nowhere/scene_nowhere.entity";

    // The same scene reloaded: still the restart.
    CHECK(np::DecideDeathRestartLoad(true, kAuthor, kAuthor, true) == DeathRestartLoad::SameMission);
    CHECK(np::DecideDeathRestartLoad(true, kPoker, kPoker, true) == DeathRestartLoad::SameMission);
    // Any case.
    CHECK(np::DecideDeathRestartLoad(true, kPoker, "assembly:/_PRO/Scenes/Missions/Rocky/scene_rocky_mild_poker.entity",
                                     true) == DeathRestartLoad::SameMission);
    // A stand-in scene of the same mild location (a FreelancerRandomizer full
    // map variant, or the mission's own scene).
    CHECK(np::DecideDeathRestartLoad(true, kAuthor, kBingo, true) == DeathRestartLoad::SameMission);
    CHECK(np::DecideDeathRestartLoad(true, kAuthor, kLandslide, true) == DeathRestartLoad::SameMission);
    CHECK(np::DecideDeathRestartLoad(true, kBingo, kAuthor, true) == DeathRestartLoad::SameMission);

    // The mission was left: the safehouse, a menu, another location, the same
    // location's showdown, an unknown scene, or a load that is not a
    // Freelancer mission.
    CHECK(np::DecideDeathRestartLoad(true, kAuthor, kSafehouse, false) == DeathRestartLoad::Left);
    CHECK(np::DecideDeathRestartLoad(true, kAuthor, kMenu, false) == DeathRestartLoad::Left);
    CHECK(np::DecideDeathRestartLoad(true, kAuthor, kPoker, true) == DeathRestartLoad::Left);
    CHECK(np::DecideDeathRestartLoad(true, kSicbo, kSicboHot, true) == DeathRestartLoad::Left);
    CHECK(np::DecideDeathRestartLoad(true, kUnknown, "assembly:/_pro/scenes/missions/nowhere/other.entity", true) ==
          DeathRestartLoad::Left);
    CHECK(np::DecideDeathRestartLoad(true, kAuthor, kAuthor, false) == DeathRestartLoad::Left);
    // The dying mission's scene was not recorded: never matched.
    CHECK(np::DecideDeathRestartLoad(true, "", kAuthor, true) == DeathRestartLoad::Left);

    // No death restart under way (none, or the restarted mission already
    // played): any load is just a load.
    CHECK(np::DecideDeathRestartLoad(false, kAuthor, kAuthor, true) == DeathRestartLoad::None);
    CHECK(np::DecideDeathRestartLoad(false, kAuthor, kSafehouse, false) == DeathRestartLoad::None);

    CHECK(np::DeathRestartLoadText(DeathRestartLoad::None).empty());
    CHECK_FALSE(np::DeathRestartLoadText(DeathRestartLoad::SameMission).empty());
    CHECK_FALSE(np::DeathRestartLoadText(DeathRestartLoad::Left).empty());
}

// A death's CpdSet saves "MildPoker_MissionFailed":true and
// "MildPoker_ClientReqsFailed":2. Unrestored, the restarted attempt's payout
// HUD reads the mark and pays nothing.
TEST_CASE("death restart: the kept mission CPD values are Failed and ClientReqsFailed") {
    const auto s_Values = np::MissionCpdValues();
    REQUIRE(s_Values.size() == np::kMissionCpdCount);

    // helper_evergreen_cpd_mildmission's "Failed" (sub 69) and "ClientReqsFailed" (sub 3).
    CHECK(s_Values[0].entity == 0x13f8d75d550a146d);
    CHECK(s_Values[0].name == "Failed");
    CHECK(s_Values[0].kind == np::CpdKind::Bool);
    CHECK(np::MissionCpdKey("Poker", s_Values[0].keySuffix) == "MildPoker_MissionFailed");
    // The same key the keep-playable clear writes in the safehouse.
    CHECK(np::MissionCpdKey("Sicbo", s_Values[0].keySuffix) == np::MissionFailedCpdKey("Sicbo"));

    CHECK(s_Values[1].entity == 0x737f09eb0f286b14);
    CHECK(s_Values[1].name == "ClientReqsFailed");
    CHECK(s_Values[1].kind == np::CpdKind::Int);
    CHECK(np::MissionCpdKey("Poker", s_Values[1].keySuffix) == "MildPoker_ClientReqsFailed");

    // Not the evergreen_setup.brick values.
    for (const np::MissionCpdValue& s_Mission : s_Values) {
        for (const np::DeathCpdValue& s_Setup : np::DeathCpdValues())
            CHECK(s_Mission.entity != s_Setup.entity);
    }

    // A Poker death: false and 0 at the attempt's start, true and 2 after it.
    CHECK(np::DeathCpdNeedsRestore(0, 1));
    CHECK(np::DeathCpdNeedsRestore(0, 2));
}

TEST_CASE("death restart: only the payout HUD's MissionFailed OnTrue is the payout failure pin") {
    // The payout HUD's "MissionFailed" (a ValueBool_Changed): OnTrue forks
    // into the payout gate's Disable and MyPayout := 0.
    CHECK(np::IsPayoutFailedOnTrue(0x3e417e1b2655d482, Crc("OnTrue")));
    CHECK_FALSE(np::IsPayoutFailedOnTrue(0x3e417e1b2655d482, Crc("OnFalse")));
    CHECK_FALSE(np::IsPayoutFailedOnTrue(0x3e417e1b2655d482, Crc("OnValue")));
    // Other "MissionFailed"-like entities: evergreen_setup's Mission_Failed and
    // "Mission_Failed_or_Wounded".
    CHECK_FALSE(np::IsPayoutFailedOnTrue(0xf0dc12e2b7e6f933, Crc("OnTrue")));
    CHECK_FALSE(np::IsPayoutFailedOnTrue(0xff76c59a1c5777f2, Crc("OnTrue")));
}

// Events as the game sends them.
TEST_CASE("death restart: an event's Timestamp tells whether its clock started") {
    // The restarted mission still loading, then its clock running.
    constexpr std::string_view kSetPayout =
        R"({"Timestamp":0.000000,"Name":"SetPayout","Value":{"Payout":"0"},"Origin":"gameclient"})";
    constexpr std::string_view kAmbient =
        R"({"Timestamp":0.099999,"Name":"AmbientChanged","Value":{"PreviousAmbientValue":0,"AmbientValue":1}})";
    // The Timestamp after the value.
    constexpr std::string_view kContractStart =
        R"({"Name":"ContractStart","Value":{"Loadout":[]},"XboxGameMode":2.000000,"Timestamp":0.000000})";
    // The dying mission's restart.
    constexpr std::string_view kFailed =
        R"({"Name":"ContractFailed","Value":"Contract ended manually: OnRestartLevel","Timestamp":109.390007})";

    CHECK(np::EventTimestamp(kSetPayout) == 0.0);
    CHECK_FALSE(np::EventClockStarted(kSetPayout));
    REQUIRE(np::EventTimestamp(kAmbient).has_value());
    CHECK(*np::EventTimestamp(kAmbient) == doctest::Approx(0.099999));
    CHECK(np::EventClockStarted(kAmbient));
    CHECK(np::EventTimestamp(kContractStart) == 0.0);
    CHECK_FALSE(np::EventClockStarted(kContractStart));
    CHECK(np::EventClockStarted(kFailed));

    // No Timestamp (a CpdSet's parts are read whole), or not a number.
    CHECK_FALSE(np::EventTimestamp(R"({"Name":"CpdSet","Value":{"MyMoney":1.0}})").has_value());
    CHECK_FALSE(np::EventClockStarted(R"({"Name":"CpdSet"})"));
    CHECK_FALSE(np::EventTimestamp(R"({"Timestamp":"x","Name":"A"})").has_value());
    CHECK_FALSE(np::EventTimestamp(R"({"Timestamp":,"Name":"A"})").has_value());
    CHECK_FALSE(np::EventTimestamp("").has_value());

    // Number forms: exponent, sign, and text that is not one number.
    CHECK(np::EventTimestamp(R"({"Timestamp":1.5e2,"Name":"A"})") == 150.0);
    CHECK(np::EventTimestamp(R"({"Timestamp":+2.5,"Name":"A"})") == 2.5);
    CHECK(np::EventTimestamp(R"({"Timestamp":-3,"Name":"A"})") == -3.0);
    CHECK_FALSE(np::EventTimestamp(R"({"Timestamp":1e,"Name":"A"})").has_value());
    CHECK_FALSE(np::EventTimestamp(R"({"Timestamp":1.5.2,"Name":"A"})").has_value());
    CHECK_FALSE(np::EventTimestamp(R"({"Timestamp":+-1,"Name":"A"})").has_value());
    CHECK_FALSE(np::EventTimestamp(R"({"Timestamp":1e999,"Name":"A"})").has_value());
}

TEST_CASE("death restart: the event Timestamp parse ignores the C locale") {
    // A locale with a decimal comma must not change how "0.5" parses. Only
    // runs where such a locale is installed (the test image has none).
    const char* s_Old = std::setlocale(LC_NUMERIC, nullptr);
    const std::string s_Saved = s_Old ? s_Old : "C";
    bool s_Ran = false;

    for (const char* s_Name : {"de_DE.UTF-8", "de_DE.utf8", "fr_FR.UTF-8", "fr_FR.utf8", "German_Germany.1252"}) {
        if (!std::setlocale(LC_NUMERIC, s_Name))
            continue;

        s_Ran = true;
        CHECK(np::EventTimestamp(R"({"Timestamp":0.5,"Name":"A"})") == 0.5);
        break;
    }

    std::setlocale(LC_NUMERIC, s_Saved.c_str());

    if (!s_Ran)
        MESSAGE("skipped: no decimal-comma locale installed");
}

TEST_CASE("death restart: the stale failure watch blocks the old mark until the clock runs") {
    using np::StaleFailPin;
    using State = np::StaleFailWatch::State;
    const uint32_t s_OnTrue = Crc("OnTrue");
    constexpr uint64_t kHud = 0x3e417e1b2655d482;

    np::StaleFailWatch s_Watch;

    SUBCASE("off: every mission's failure runs as in the game") {
        CHECK(s_Watch.GetState() == State::Off);
        CHECK(s_Watch.OnPin(kHud, s_OnTrue) == StaleFailPin::Ignore);
        CHECK_FALSE(s_Watch.OnEvent(true));
        s_Watch.OnSceneStarted();
        CHECK(s_Watch.GetState() == State::Off);
    }

    SUBCASE("the Poker restart: blocked while it loads, the clock ends it") {
        // The death restart's scene clear.
        s_Watch.Arm();
        CHECK(s_Watch.GetState() == State::Armed);
        // The dying mission's events (its clock ran) do not end it.
        CHECK_FALSE(s_Watch.OnEvent(true));
        CHECK(s_Watch.GetState() == State::Armed);
        // A teardown OnTrue is blocked too (harmless).
        CHECK(s_Watch.OnPin(kHud, s_OnTrue) == StaleFailPin::Block);

        s_Watch.OnSceneStarted();
        CHECK(s_Watch.GetState() == State::Live);
        // Loading: Timestamp 0 events, and the stale mark's OnTrue.
        CHECK_FALSE(s_Watch.OnEvent(false));
        CHECK(s_Watch.OnPin(kHud, s_OnTrue) == StaleFailPin::Block);
        CHECK(s_Watch.OnPin(kHud, s_OnTrue) == StaleFailPin::Block);
        // Other pins, and the HUD's other pins, are not its business.
        CHECK(s_Watch.OnPin(kHud, Crc("OnFalse")) == StaleFailPin::Ignore);
        CHECK(s_Watch.OnPin(0x331c6014ebd763a0, 0xB8D3BA27) == StaleFailPin::Ignore);

        // A nonzero Timestamp: the clock runs.
        CHECK(s_Watch.OnEvent(true));
        CHECK(s_Watch.GetState() == State::Ended);
        CHECK_FALSE(s_Watch.OnEvent(true));

        // A failure of the attempt's own: passed, reported once.
        CHECK(s_Watch.OnPin(kHud, s_OnTrue) == StaleFailPin::Pass);
        CHECK(s_Watch.GetState() == State::Off);
        CHECK(s_Watch.OnPin(kHud, s_OnTrue) == StaleFailPin::Ignore);
    }

    SUBCASE("no stale mark: the clock ends it without a block") {
        s_Watch.Arm();
        s_Watch.OnSceneStarted();
        CHECK(s_Watch.OnEvent(true));
        CHECK(s_Watch.GetState() == State::Ended);
    }

    SUBCASE("another scene clear or load: off") {
        s_Watch.Arm();
        s_Watch.Off();
        CHECK(s_Watch.OnPin(kHud, s_OnTrue) == StaleFailPin::Ignore);

        s_Watch.Arm();
        s_Watch.OnSceneStarted();
        s_Watch.Off();
        CHECK(s_Watch.OnPin(kHud, s_OnTrue) == StaleFailPin::Ignore);
    }

    SUBCASE("a second death restart re-arms it") {
        s_Watch.Arm();
        s_Watch.OnSceneStarted();
        CHECK(s_Watch.OnEvent(true));
        s_Watch.Arm();
        CHECK(s_Watch.OnPin(kHud, s_OnTrue) == StaleFailPin::Block);
        s_Watch.OnSceneStarted();
        CHECK(s_Watch.GetState() == State::Live);
    }
}

TEST_CASE("death restart: a CpdSet that saves the failure mark false drops the protection") {
    // The restarted mission's CpdSet saves MildPoker_MissionFailed false: the
    // death's protection goes.
    CHECK(np::RestartMarkSavedCleared(true, true, false, false));

    // The death's own CpdSet (true), or a CpdSet without the key: kept.
    CHECK_FALSE(np::RestartMarkSavedCleared(true, true, false, true));
    CHECK_FALSE(np::RestartMarkSavedCleared(true, true, false, std::nullopt));

    // A player's exit, no bits, or the safehouse's own CpdSet: kept.
    CHECK_FALSE(np::RestartMarkSavedCleared(false, true, false, false));
    CHECK_FALSE(np::RestartMarkSavedCleared(true, false, false, false));
    CHECK_FALSE(np::RestartMarkSavedCleared(true, true, true, false));
}

TEST_CASE("death restart: CpdSetBool reads one exact bool key") {
    // A death's CpdSet and a completion's.
    constexpr std::string_view kDeath =
        R"({"Name":"CpdSet","Value":{"OptinPayoutObjective":0.000000,"HeroWounded":true,"MyMoney":270395.000000,)"
        R"("MildPoker_ClientReqsFailed":2.000000,"MildPoker_MissionFailed":true},"Timestamp":109.028755})";
    constexpr std::string_view kWin =
        R"({"Name":"CpdSet","Value":{"HeroWounded":false,"MildPoker_MissionCompleted":true,)"
        R"("MildPoker_MissionFailed":false}})";

    CHECK(np::CpdSetBool(kDeath, "MildPoker_MissionFailed") == true);
    CHECK(np::CpdSetBool(kDeath, "HeroWounded") == true);
    CHECK(np::CpdSetBool(kWin, "MildPoker_MissionFailed") == false);
    CHECK(np::CpdSetBool(kWin, "HeroWounded") == false);

    // Missing, another location's, a key that only contains it, or not a bool.
    CHECK_FALSE(np::CpdSetBool(kWin, "MildSicbo_MissionFailed").has_value());
    CHECK_FALSE(np::CpdSetBool(kWin, "MissionFailed").has_value());
    CHECK_FALSE(np::CpdSetBool(kDeath, "MildPoker_ClientReqsFailed").has_value());
    CHECK_FALSE(np::CpdSetBool(kDeath, "MildPoker_Alerted").has_value());
}
