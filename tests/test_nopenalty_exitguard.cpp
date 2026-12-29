#include "doctest.h"

#include "ExitGuard.h"
#include "Scene.h"
#include "PendingExit.h"
#include "SafehouseArrival.h"
#include "Territory.h"
#include "Watch.h"

#include <Glacier/Hash.h>

#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace {

constexpr uint32_t Crc(std::string_view p_Name) {
    return Hash::Crc32(p_Name.data(), p_Name.size());
}

constexpr uint64_t kGate = 0xf0ce376ff54b97a4;
constexpr uint64_t kPipe = 0x6e5496464a2f1395;
constexpr uint64_t kClearInventory = 0x992b01037eac0d76;
constexpr uint64_t kFailureReceiver = 0x92e43c6ca63a4627;
constexpr uint64_t kClearTransient = 0x0da5e5ea6fe98f94; // "Clear transient items" (the Freelancer tools)
constexpr uint64_t kPickOnce = 0x1d2c6b9eed75a007;
constexpr uint64_t kPickTwice = 0xc7f8c5a4958d0d2f;
constexpr uint64_t kAlertSwitch = 0x7c6f54a0ce484273; // "ProbabilitySwitch 4"
constexpr uint64_t kCheckCampaignFail = 0xb99a6126caf18f41;
// The two "IfCurrentFailedIsHigher", watched but not blocked.
constexpr uint64_t kFailedIsHigher = 0xd3bf57d338b1ad82;
constexpr uint64_t kNewAlertCheck = 0xe2c458cafa1264e9;

using np::BlockPair;
using np::DisarmReason;
using np::ExitGuard;
using np::ExitState;
using np::PlayingScene;

// A mission-side signal in a mission scene or its teardown (at time 0 unless
// given, within any arm window started at 0).
ExitGuard::Decision MissionSignal(ExitGuard& p_Guard, BlockPair p_Pair = BlockPair::GateOut, int64_t p_NowMs = 0) {
    return p_Guard.OnSignal(p_Pair, true, false, p_NowMs);
}

// A safehouse pair's signal in the safehouse (the pick unless given; a pick pin
// that counts the failure, "Pick Once" Out or "Pick Twice" Out01, unless
// p_CountsFailure is false, "Pick Twice" Out02).
ExitGuard::Decision SafehouseSignal(ExitGuard& p_Guard, BlockPair p_Pair = BlockPair::SafehousePick,
                                    bool p_CountsFailure = true) {
    return p_Guard.OnSignal(p_Pair, false, true, 0, p_CountsFailure);
}

// "Pick Twice": Out01 (counts the failure), then Out02 (does not).
constexpr bool kOut01 = true;
constexpr bool kOut02 = false;

// All three safehouse pairs are pending.
bool AllPending(const ExitGuard& p_Guard) {
    return p_Guard.SafehousePending(BlockPair::SafehousePick) &&
           p_Guard.SafehousePending(BlockPair::SafehouseAlertSwitch) &&
           p_Guard.SafehousePending(BlockPair::SafehouseCampaign);
}

// An armed exit: armed at 0, one mission-side block, the mission scene
// cleared (teardown), then the next scene loaded.
void ExitAfterBlock(ExitGuard& p_Guard) {
    p_Guard.Arm(0);
    MissionSignal(p_Guard);
    p_Guard.OnSceneCleared();
    p_Guard.OnSceneLoad();
}

} // namespace

TEST_CASE("block table: each blocked entity and pin maps to its pair") {
    CHECK(np::BlockedPair(kGate, Crc("Out")) == BlockPair::GateOut);
    CHECK(np::BlockedPair(kPipe, Crc("Out")) == BlockPair::PipeOut);
    CHECK(np::BlockedPair(kClearInventory, Crc("EventReceived")) == BlockPair::ClearInventory);
    CHECK(np::BlockedPair(kFailureReceiver, Crc("EventReceived")) == BlockPair::FailureReceiver);
    CHECK(np::BlockedPair(kClearTransient, Crc("EventReceived")) == BlockPair::TransientClear);
    CHECK(np::BlockedPair(kPickOnce, Crc("Out")) == BlockPair::SafehousePick);
    CHECK(np::BlockedPair(kPickTwice, Crc("Out01")) == BlockPair::SafehousePick);
    CHECK(np::BlockedPair(kPickTwice, Crc("Out02")) == BlockPair::SafehousePick);
    CHECK(np::BlockedPair(kAlertSwitch, Crc("Output1")) == BlockPair::SafehouseAlertSwitch);
    CHECK(np::BlockedPair(kAlertSwitch, Crc("Output2")) == BlockPair::SafehouseAlertSwitch);
    CHECK(np::BlockedPair(kCheckCampaignFail, Crc("OnTrue")) == BlockPair::SafehouseCampaign);
}

// The pin ids the hooks receive for the alert switch's outputs (CRC32 of the names).
TEST_CASE("block table: the alert switch's output pin ids") {
    CHECK(Crc("Output1") == 0x5B1AB67Cu);
    CHECK(Crc("Output2") == 0xC213E7C6u);
    CHECK(np::BlockedPair(kAlertSwitch, 0x5B1AB67Cu) == BlockPair::SafehouseAlertSwitch);
    CHECK(np::BlockedPair(kAlertSwitch, 0xC213E7C6u) == BlockPair::SafehouseAlertSwitch);
}

// The pin ids the hooks receive for the picks' outputs (CRC32 of the names, as zlib computes it).
TEST_CASE("block table: the picks' output pin ids") {
    CHECK(Crc("Out") == 0x81A72B79u);
    CHECK(Crc("Out01") == 0x9D009E6Eu);
    CHECK(Crc("Out02") == 0x0409CFD4u);
    CHECK(np::BlockedPair(kPickOnce, 0x81A72B79u) == BlockPair::SafehousePick);
    CHECK(np::BlockedPair(kPickTwice, 0x9D009E6Eu) == BlockPair::SafehousePick);
    CHECK(np::BlockedPair(kPickTwice, 0x0409CFD4u) == BlockPair::SafehousePick);
    CHECK(np::PinName(0x9D009E6Eu) == "Out01");
    CHECK(np::PinName(0x0409CFD4u) == "Out02");
}

// One increment per pick event, as vanilla counts it. "Pick Once" Out and
// "Pick Twice" Out01 count; "Pick Twice" Out02 and every other pin do not.
TEST_CASE("block table: a pick counts the failure once per pick event") {
    CHECK(np::PickCountsFailure(kPickOnce, 0x81A72B79u));
    CHECK(np::PickCountsFailure(kPickTwice, 0x9D009E6Eu));
    CHECK_FALSE(np::PickCountsFailure(kPickTwice, 0x0409CFD4u));
    CHECK_FALSE(np::PickCountsFailure(kPickOnce, Crc("Out01")));
    CHECK_FALSE(np::PickCountsFailure(kPickTwice, Crc("Out")));
    CHECK_FALSE(np::PickCountsFailure(kPickTwice, Crc("Out03")));
    CHECK_FALSE(np::PickCountsFailure(kAlertSwitch, Crc("Output1")));
    CHECK_FALSE(np::PickCountsFailure(kCheckCampaignFail, Crc("OnTrue")));
    CHECK_FALSE(np::PickCountsFailure(kGate, Crc("Out")));
    CHECK_FALSE(np::PickCountsFailure(0xf90d74abccb790e7, Crc("OnPickDone")));
}

// The increment sent in a blocked pick's place, and the counter's output that
// follows it.
TEST_CASE("block table: the increment pin and its swapped output id") {
    CHECK(np::WatchedIndex(np::kIncCampaignTotalFailed).has_value());
    CHECK(np::kIncrementPin == Crc("Increment"));
    CHECK(np::PinName(np::kIncrementPin) == "Increment");
    CHECK(np::SwapPinHalves(np::kIncrementPin) == 0xC4EDD779u);
    CHECK(np::SwapPinHalves(0xC4EDD779u) == np::kIncrementPin);
    // "NumberOfMissionsLeft"'s unnamed output 0x557B248E is its input Poll swapped.
    CHECK(np::SwapPinHalves(Crc("Poll")) == 0x557B248Eu);
    // The swapped id is no pin-name candidate.
    CHECK(np::PinName(0xC4EDD779u).empty());
}

TEST_CASE("block table: each pair is mission-side or safehouse-side") {
    for (const BlockPair pair : {BlockPair::GateOut, BlockPair::PipeOut, BlockPair::ClearInventory,
                                 BlockPair::FailureReceiver, BlockPair::TransientClear}) {
        CAPTURE(static_cast<int>(pair));
        CHECK(np::IsMissionPair(pair));
        CHECK_FALSE(np::IsSafehousePair(pair));
    }

    for (const BlockPair pair :
         {BlockPair::SafehousePick, BlockPair::SafehouseAlertSwitch, BlockPair::SafehouseCampaign}) {
        CAPTURE(static_cast<int>(pair));
        CHECK_FALSE(np::IsMissionPair(pair));
        CHECK(np::IsSafehousePair(pair));
    }

    CHECK_FALSE(np::IsMissionPair(BlockPair::None));
    CHECK_FALSE(np::IsSafehousePair(BlockPair::None));
}

TEST_CASE("block table: other pins and entities are not blocked") {
    CHECK(np::BlockedPair(kGate, Crc("In")) == BlockPair::None);
    CHECK(np::BlockedPair(kGate, Crc("Disable")) == BlockPair::None);
    CHECK(np::BlockedPair(kPipe, Crc("In")) == BlockPair::None);
    CHECK(np::BlockedPair(kClearInventory, Crc("Out")) == BlockPair::None);
    CHECK(np::BlockedPair(kFailureReceiver, Crc("Enable")) == BlockPair::None);
    CHECK(np::BlockedPair(kFailureReceiver, Crc("Disable")) == BlockPair::None);
    CHECK(np::BlockedPair(kFailureReceiver, Crc("Out")) == BlockPair::None);
    CHECK(np::BlockedPair(kClearTransient, Crc("Out")) == BlockPair::None);
    CHECK(np::BlockedPair(kClearTransient, Crc("Clear")) == BlockPair::None);
    CHECK(np::BlockedPair(kCheckCampaignFail, Crc("OnFalse")) == BlockPair::None);
    CHECK(np::BlockedPair(kCheckCampaignFail, Crc("OnValue")) == BlockPair::None);
    CHECK(np::BlockedPair(kCheckCampaignFail, Crc("GetTrue")) == BlockPair::None);
    // The picks' inputs and each other's outputs.
    CHECK(np::BlockedPair(kPickOnce, Crc("In")) == BlockPair::None);
    CHECK(np::BlockedPair(kPickOnce, Crc("Out01")) == BlockPair::None);
    CHECK(np::BlockedPair(kPickOnce, Crc("Out02")) == BlockPair::None);
    CHECK(np::BlockedPair(kPickTwice, Crc("In")) == BlockPair::None);
    CHECK(np::BlockedPair(kPickTwice, Crc("Out")) == BlockPair::None);
    CHECK(np::BlockedPair(kPickTwice, Crc("Out03")) == BlockPair::None);
    CHECK(np::BlockedPair(kPickOnce + 1, Crc("Out")) == BlockPair::None);
    // The alert switch's input and other outputs, and the switches after it.
    CHECK(np::BlockedPair(kAlertSwitch, Crc("Input")) == BlockPair::None);
    CHECK(np::BlockedPair(kAlertSwitch, Crc("Output3")) == BlockPair::None);
    CHECK(np::BlockedPair(kAlertSwitch + 1, Crc("Output1")) == BlockPair::None);
    CHECK(np::BlockedPair(0x5f5987a79c55b173, Crc("Output1")) == BlockPair::None);
    CHECK(np::BlockedPair(0x1ac644cf66cd5122, Crc("Output2")) == BlockPair::None);
    // The selector itself, its counter and the SetAlerted helpers are watched, not blocked.
    CHECK(np::BlockedPair(0xf90d74abccb790e7, Crc("Pick")) == BlockPair::None);
    CHECK(np::BlockedPair(np::kIncCampaignTotalFailed, Crc("Increment")) == BlockPair::None);
    CHECK(np::BlockedPair(np::kIncCampaignTotalFailed, 0xC4EDD779u) == BlockPair::None);
    CHECK(np::BlockedPair(0xba3d52df6d5f0481, Crc("SetAlerted")) == BlockPair::None);
    CHECK(np::BlockedPair(0xba3d52df6d5f0481, Crc("Poll")) == BlockPair::None);
    // The failure count runs, so neither "IfCurrentFailedIsHigher" is blocked.
    for (const uint64_t id : {kFailedIsHigher, kNewAlertCheck}) {
        CAPTURE(id);
        CHECK(np::BlockedPair(id, Crc("GetTrue")) == BlockPair::None);
        CHECK(np::BlockedPair(id, Crc("GetFalse")) == BlockPair::None);
        CHECK(np::BlockedPair(id, Crc("GetValue")) == BlockPair::None);
        CHECK(np::BlockedPair(id, Crc("Get")) == BlockPair::None);
    }
    // The counter path and the new-alert entities are watched, not blocked.
    CHECK(np::BlockedPair(0xf90d74abccb790e7, Crc("OnPickDone")) == BlockPair::None);
    CHECK(np::BlockedPair(0x72d85a96b026a94e, Crc("OnValue")) == BlockPair::None);
    CHECK(np::BlockedPair(0x482270737ab4f7ca, Crc("Out")) == BlockPair::None);
    CHECK(np::BlockedPair(0x8b148d5431f447fb, Crc("Out")) == BlockPair::None);
    CHECK(np::BlockedPair(0xec6621ea7fbec5cb, Crc("OnValue")) == BlockPair::None);
    CHECK(np::BlockedPair(kGate + 1, Crc("Out")) == BlockPair::None);
    CHECK(np::BlockedPair(0x0ad3ee89729ff6a8, Crc("Out")) == BlockPair::None);
    // The success twin of the failure receiver.
    CHECK(np::BlockedPair(0xc8743eefaa75c8bc, Crc("EventReceived")) == BlockPair::None);
    CHECK(np::BlockedPair(0, 0) == BlockPair::None);
}

TEST_CASE("block table: every blocked entity is watched") {
    for (const uint64_t id : {kGate, kPipe, kClearInventory, kFailureReceiver, kClearTransient, kPickOnce, kPickTwice,
                              kAlertSwitch, kCheckCampaignFail})
        CHECK(np::WatchedIndex(id).has_value());
}

// The protected safehouse arrival: Diana's failure lines and the infirmary.
constexpr uint64_t kLostMildCheck = 0x4733b3cd119105dc;    // "12 Check if Lost Mild"
constexpr uint64_t kHotLostCheck = 0x837e5a649bc5a234;     // "15 Check if Hot Lost"
constexpr uint64_t kAlertedLostCheck = 0xe1f3c8d1147dfcaf; // "17 Check if Alerted Lost"
constexpr uint64_t kPollWounded = 0xa3a682f65dcd16e9;      // "Poll Wounded"
constexpr uint64_t kSnugWounded = 0xf2039c9adc783ab1;      // "Wounded" (snug, the spawn choice)
constexpr uint64_t kSnugLostHot = 0x05e2e1aabd22f9a5;      // "15 Check if lost hot" (snug)

TEST_CASE("arrival: each blocked check and pin maps to its arrival block") {
    using np::ArrivalBlock;

    CHECK(np::ArrivalBlockOf(kLostMildCheck, Crc("PollTrue")) == ArrivalBlock::LostMildLine);
    CHECK(np::ArrivalBlockOf(kHotLostCheck, Crc("PollTrue")) == ArrivalBlock::HotLostLine);
    CHECK(np::ArrivalBlockOf(kAlertedLostCheck, Crc("PollTrue")) == ArrivalBlock::AlertedLostLine);
    CHECK(np::ArrivalBlockOf(kPollWounded, Crc("PollTrue")) == ArrivalBlock::WoundedLine);
    CHECK(np::ArrivalBlockOf(kSnugWounded, Crc("PollTrue")) == ArrivalBlock::Infirmary);

    // Their PollFalse and Poll go on (the chain continues), and nothing else is an arrival pin.
    for (const uint64_t id : {kLostMildCheck, kHotLostCheck, kAlertedLostCheck, kPollWounded, kSnugWounded}) {
        CAPTURE(id);
        CHECK(np::ArrivalBlockOf(id, Crc("PollFalse")) == ArrivalBlock::None);
        CHECK(np::ArrivalBlockOf(id, Crc("Poll")) == ArrivalBlock::None);
        // Kept apart from the safehouse bits' pairs.
        CHECK(np::BlockedPair(id, Crc("PollTrue")) == BlockPair::None);
        CHECK(np::WatchedIndex(id).has_value());
    }

    CHECK(np::ArrivalBlockOf(kSnugLostHot, Crc("PollTrue")) == ArrivalBlock::None);
    CHECK(np::ArrivalBlockOf(kCheckCampaignFail, Crc("OnTrue")) == ArrivalBlock::None);
    CHECK(np::ArrivalBlockOf(0, 0) == ArrivalBlock::None);
    CHECK(np::WatchedIndex(kSnugLostHot).has_value());
}

TEST_CASE("arrival: blocks only in the protected safehouse") {
    using np::ArrivalBlock;

    for (const ArrivalBlock block :
         {ArrivalBlock::LostMildLine, ArrivalBlock::HotLostLine, ArrivalBlock::AlertedLostLine,
          ArrivalBlock::WoundedLine, ArrivalBlock::Infirmary}) {
        CAPTURE(static_cast<int>(block));
        CHECK(np::ShouldBlockArrival(true, true, block));
        CHECK_FALSE(np::ShouldBlockArrival(true, false, block));
        CHECK_FALSE(np::ShouldBlockArrival(false, true, block));
        CHECK_FALSE(np::ShouldBlockArrival(false, false, block));
        CHECK_FALSE(np::ArrivalBlockText(block).empty());
    }

    CHECK_FALSE(np::ShouldBlockArrival(true, true, ArrivalBlock::None));
}

TEST_CASE("arrival: blocks follow the safehouse bits") {
    // After an armed exit, a death restart and a restored pending exit, the
    // bits are set until the safehouse scene is cleared.
    ExitGuard exit;
    ExitAfterBlock(exit);
    CHECK(np::ShouldBlockArrival(true, exit.AnySafehousePending(), np::ArrivalBlock::LostMildLine));
    exit.OnScenePlaying(PlayingScene::Safehouse, 0);
    CHECK(np::ShouldBlockArrival(true, exit.AnySafehousePending(), np::ArrivalBlock::Infirmary));
    exit.OnSafehouseCleared();
    CHECK_FALSE(np::ShouldBlockArrival(true, exit.AnySafehousePending(), np::ArrivalBlock::LostMildLine));

    ExitGuard death;
    death.Arm(0, true);
    MissionSignal(death);
    death.OnMissionPlaying();
    CHECK(death.OnScenePlaying(PlayingScene::FreelancerMission, 0) == ExitGuard::PlayingEffect::KeptForRestart);
    CHECK(np::ShouldBlockArrival(true, death.AnySafehousePending(), np::ArrivalBlock::Infirmary));

    ExitGuard restored;
    restored.RestoreSafehouse(np::kNoUnalert);
    CHECK(np::ShouldBlockArrival(true, restored.AnySafehousePending(), np::ArrivalBlock::WoundedLine));

    ExitGuard none;
    CHECK_FALSE(np::ShouldBlockArrival(true, none.AnySafehousePending(), np::ArrivalBlock::LostMildLine));
}

TEST_CASE("arrival: the infirmary block sends its PollFalse replacement") {
    using np::ArrivalBlock;

    // "Wounded" PollFalse -> "15 Check if lost hot" Poll.
    const auto replacement = np::ArrivalReplacementOf(ArrivalBlock::Infirmary);
    REQUIRE(replacement.has_value());
    CHECK(replacement->entity == kSnugLostHot);
    CHECK(replacement->pinId == Crc("Poll"));
    CHECK(replacement->name.find("15 Check if lost hot") != std::string_view::npos);

    for (const ArrivalBlock block : {ArrivalBlock::None, ArrivalBlock::LostMildLine, ArrivalBlock::HotLostLine,
                                     ArrivalBlock::AlertedLostLine, ArrivalBlock::WoundedLine}) {
        CAPTURE(static_cast<int>(block));
        CHECK_FALSE(np::ArrivalReplacementOf(block).has_value());
    }

    CHECK(np::ArrivalClearsWounded(ArrivalBlock::Infirmary));
    CHECK(np::ArrivalClearsWounded(ArrivalBlock::WoundedLine));
    CHECK_FALSE(np::ArrivalClearsWounded(ArrivalBlock::LostMildLine));
    CHECK_FALSE(np::ArrivalClearsWounded(ArrivalBlock::HotLostLine));
    CHECK_FALSE(np::ArrivalClearsWounded(ArrivalBlock::AlertedLostLine));
    CHECK_FALSE(np::ArrivalClearsWounded(ArrivalBlock::None));
}

TEST_CASE("scene: safehouse and frontend scenes are recognized") {
    CHECK(np::IsSafehouseScene("assembly:/_pro/scenes/missions/snug/scene_vanilla.entity"));
    CHECK(np::IsSafehouseScene("assembly:/_PRO/Scenes/Missions/Snug/scene_vanilla.entity"));
    CHECK_FALSE(np::IsSafehouseScene("assembly:/_pro/scenes/missions/elegant/scene_elegant_mild_sapo.entity"));
    CHECK_FALSE(np::IsSafehouseScene("assembly:/_PRO/Scenes/Frontend/MainMenu.entity"));

    CHECK(np::IsFrontendScene("assembly:/_PRO/Scenes/Frontend/MainMenu.entity"));
    CHECK_FALSE(np::IsFrontendScene("assembly:/_pro/scenes/missions/snug/scene_vanilla.entity"));
    CHECK_FALSE(np::IsFrontendScene(""));
}

TEST_CASE("exit guard: starts idle and blocks nothing") {
    ExitGuard guard;

    CHECK(guard.GetStatus().state == ExitState::Idle);
    CHECK(guard.GetStatus().reason == DisarmReason::None);
    CHECK(guard.BlockCount() == 0);
    CHECK_FALSE(guard.AnySafehousePending());
    CHECK_FALSE(MissionSignal(guard).block);
    CHECK_FALSE(SafehouseSignal(guard, BlockPair::SafehousePick).block);
    CHECK_FALSE(SafehouseSignal(guard, BlockPair::SafehouseCampaign).block);
}

TEST_CASE("exit guard: an arm times out after its window") {
    ExitGuard guard;
    guard.Arm(1'000);

    CHECK(guard.GetStatus().state == ExitState::Armed);
    CHECK(guard.RemainingMs(1'000) == ExitGuard::kArmWindowMs);
    CHECK(guard.RemainingMs(31'000) == 30'000);
    CHECK_FALSE(guard.ExpireArm(60'999));
    CHECK(guard.GetStatus().state == ExitState::Armed);

    CHECK(guard.ExpireArm(61'000));
    CHECK(guard.GetStatus().state == ExitState::Idle);
    CHECK(guard.GetStatus().reason == DisarmReason::TimedOut);
    CHECK_FALSE(guard.ExpireArm(70'000)); // once
    CHECK_FALSE(MissionSignal(guard).block);
    CHECK_FALSE(guard.AnySafehousePending());
}

TEST_CASE("exit guard: a scene clear without a block disarms") {
    ExitGuard guard;
    guard.Arm(0);

    CHECK(guard.OnSceneCleared() == DisarmReason::SceneChanged);
    CHECK(guard.GetStatus().state == ExitState::Idle);
    CHECK(guard.GetStatus().reason == DisarmReason::SceneChanged);
    CHECK(guard.OnSceneCleared() == DisarmReason::None); // already idle
    CHECK(guard.OnSceneLoad() == DisarmReason::None);
    CHECK(guard.GetStatus().reason == DisarmReason::SceneChanged);
    CHECK_FALSE(guard.AnySafehousePending());
}

TEST_CASE("exit guard: a scene load without a block disarms") {
    ExitGuard guard;
    guard.Arm(0);

    CHECK(guard.OnSceneLoad() == DisarmReason::SceneChanged);
    CHECK(guard.GetStatus().state == ExitState::Idle);
    CHECK(guard.GetStatus().reason == DisarmReason::SceneChanged);
    CHECK_FALSE(guard.AnySafehousePending());
}

TEST_CASE("exit guard: a block moves the guard to blocking") {
    ExitGuard guard;
    guard.Arm(0);

    const auto first = MissionSignal(guard, BlockPair::GateOut);
    CHECK(first.block);
    CHECK(first.firstBlock);
    CHECK(first.firstOfPair);
    CHECK(first.count == 1);
    CHECK(guard.GetStatus().state == ExitState::Blocking);
    CHECK(AllPending(guard));

    const auto again = MissionSignal(guard, BlockPair::GateOut);
    CHECK(again.block);
    CHECK_FALSE(again.firstBlock);
    CHECK_FALSE(again.firstOfPair); // each pair logged once per arm
    CHECK(again.count == 2);

    const auto other = MissionSignal(guard, BlockPair::ClearInventory);
    CHECK(other.block);
    CHECK_FALSE(other.firstBlock);
    CHECK(other.firstOfPair);
    CHECK(other.count == 3);
    CHECK(guard.BlockCount() == 3);

    // Blocking does not time out.
    CHECK_FALSE(guard.ExpireArm(1'000'000));
    CHECK(guard.GetStatus().state == ExitState::Blocking);
}

// The failure receiver also fires on genuine failures: it never moves the
// guard to Blocking, and is blocked only once another penalty signal did.
TEST_CASE("exit guard: the failure receiver is blocked only while blocking") {
    ExitGuard guard;
    guard.Arm(0);

    const auto armed = MissionSignal(guard, BlockPair::FailureReceiver);
    CHECK_FALSE(armed.block);
    CHECK_FALSE(armed.firstBlock);
    CHECK_FALSE(armed.firstOfPair);
    CHECK(armed.count == 0);
    CHECK(guard.GetStatus().state == ExitState::Armed);
    CHECK_FALSE(guard.AnySafehousePending());
    CHECK(guard.BlockCount() == 0);

    // Another penalty signal moves it to Blocking; then the receiver is blocked.
    CHECK(MissionSignal(guard, BlockPair::GateOut).firstBlock);
    const auto first = MissionSignal(guard, BlockPair::FailureReceiver);
    CHECK(first.block);
    CHECK_FALSE(first.firstBlock);
    CHECK(first.firstOfPair);
    CHECK(first.count == 2);

    const auto again = MissionSignal(guard, BlockPair::FailureReceiver);
    CHECK(again.block);
    CHECK_FALSE(again.firstOfPair);

    // Its logged mark is its own.
    CHECK(MissionSignal(guard, BlockPair::PipeOut).firstOfPair);
    CHECK(MissionSignal(guard, BlockPair::ClearInventory).firstOfPair);
    CHECK(guard.BlockCount() == 5);

    // Not when idle.
    ExitGuard idle;
    CHECK_FALSE(MissionSignal(idle, BlockPair::FailureReceiver).block);
    CHECK(idle.GetStatus().state == ExitState::Idle);

    // Not in a safehouse or another non-mission scene, even while Blocking.
    ExitGuard elsewhere;
    elsewhere.Arm(0);
    MissionSignal(elsewhere);
    CHECK_FALSE(elsewhere.OnSignal(BlockPair::FailureReceiver, false, true, 0).block);
    CHECK_FALSE(elsewhere.OnSignal(BlockPair::FailureReceiver, false, false, 0).block);
    CHECK(elsewhere.GetStatus().state == ExitState::Blocking);
}

// "Clear transient items" empties the Freelancer tools at an exit from an
// alerted mission. Like the failure receiver it also fires on a genuine
// failure, so it never moves the guard to Blocking and is blocked only once
// Blocking, through the teardown.
TEST_CASE("exit guard: the transient clear is blocked only while blocking") {
    ExitGuard guard;
    guard.Arm(0);

    const auto armed = MissionSignal(guard, BlockPair::TransientClear);
    CHECK_FALSE(armed.block);
    CHECK(guard.GetStatus().state == ExitState::Armed);
    CHECK_FALSE(guard.AnySafehousePending());

    CHECK(MissionSignal(guard, BlockPair::GateOut).firstBlock);
    const auto first = MissionSignal(guard, BlockPair::TransientClear);
    CHECK(first.block);
    CHECK_FALSE(first.firstBlock);
    CHECK(first.firstOfPair);
    CHECK(MissionSignal(guard, BlockPair::TransientClear).block);
    CHECK_FALSE(MissionSignal(guard, BlockPair::TransientClear).firstOfPair);
    CHECK(MissionSignal(guard, BlockPair::FailureReceiver).firstOfPair); // its own mark

    // Through the teardown, long after the arm window; not after the next load.
    guard.OnSceneCleared();
    CHECK(MissionSignal(guard, BlockPair::TransientClear, 10 * ExitGuard::kArmWindowMs).block);
    guard.OnSceneLoad();
    CHECK_FALSE(MissionSignal(guard, BlockPair::TransientClear).block);

    // Not when idle, nor outside a mission (the safehouse's own clears).
    ExitGuard idle;
    CHECK_FALSE(MissionSignal(idle, BlockPair::TransientClear).block);
    ExitGuard elsewhere;
    elsewhere.Arm(0);
    MissionSignal(elsewhere);
    CHECK_FALSE(elsewhere.OnSignal(BlockPair::TransientClear, false, true, 0).block);
}

TEST_CASE("exit guard: mission pairs are blocked only in a mission") {
    ExitGuard guard;
    guard.Arm(0);

    CHECK_FALSE(guard.OnSignal(BlockPair::ClearInventory, false, true, 0).block); // safehouse loadout rebuild
    CHECK_FALSE(guard.OnSignal(BlockPair::GateOut, false, false, 0).block);
    CHECK(guard.GetStatus().state == ExitState::Armed);
    CHECK_FALSE(guard.AnySafehousePending());
    CHECK(guard.BlockCount() == 0);
}

// Mission-side writes can come after the mission's ClearScene (up to
// eLoading_SceneDeleted and the exit CpdSet): Blocking lasts until the next
// LoadScene.
TEST_CASE("exit guard: blocks through the teardown until the next load") {
    ExitGuard guard;
    guard.Arm(0);
    MissionSignal(guard, BlockPair::GateOut, 1'000);

    CHECK(guard.OnSceneCleared() == DisarmReason::None);
    CHECK(guard.GetStatus().state == ExitState::Blocking);
    CHECK(guard.GetStatus().reason == DisarmReason::None);

    // During the teardown (the caller still reports mission or teardown), long
    // after the arm window.
    const auto teardown = MissionSignal(guard, BlockPair::FailureReceiver, 10 * ExitGuard::kArmWindowMs);
    CHECK(teardown.block);
    CHECK_FALSE(teardown.firstBlock);
    CHECK(teardown.firstOfPair);
    CHECK(teardown.count == 2);
    CHECK(guard.OnSceneCleared() == DisarmReason::None); // a second clear changes nothing
    CHECK(guard.GetStatus().state == ExitState::Blocking);

    CHECK(guard.OnSceneLoad() == DisarmReason::MissionLeft);
    CHECK(guard.GetStatus().state == ExitState::Idle);
    CHECK(guard.GetStatus().reason == DisarmReason::MissionLeft);
    CHECK(guard.BlockCount() == 2);                                      // kept for the disarm log line
    CHECK(AllPending(guard));                                            // survive scene changes
    CHECK_FALSE(MissionSignal(guard, BlockPair::FailureReceiver).block); // after the next load
    CHECK(guard.OnSceneLoad() == DisarmReason::None);
}

TEST_CASE("exit guard: unload disarms and clears the safehouse bits") {
    ExitGuard armed;
    armed.Arm(0);
    const auto armedResult = armed.Unload();
    CHECK(armedResult.disarmed);
    CHECK_FALSE(armedResult.safehouseCleared);
    CHECK(armed.GetStatus().state == ExitState::Idle);
    CHECK(armed.GetStatus().reason == DisarmReason::ModUnload);

    ExitGuard blocking;
    blocking.Arm(0);
    MissionSignal(blocking);
    const auto blockingResult = blocking.Unload();
    CHECK(blockingResult.disarmed);
    CHECK(blockingResult.safehouseCleared);
    CHECK_FALSE(blocking.AnySafehousePending());

    // During the safehouse visit, after the campaign check blocked.
    ExitGuard visiting;
    ExitAfterBlock(visiting);
    SafehouseSignal(visiting, BlockPair::SafehouseCampaign);
    const auto visitingResult = visiting.Unload();
    CHECK_FALSE(visitingResult.disarmed);
    CHECK(visitingResult.safehouseCleared);
    CHECK_FALSE(visiting.AnySafehousePending());

    ExitGuard idle;
    const auto idleResult = idle.Unload();
    CHECK_FALSE(idleResult.disarmed);
    CHECK_FALSE(idleResult.safehouseCleared);
    CHECK(idle.GetStatus().reason == DisarmReason::None);
}

TEST_CASE("exit guard: re-arming resets the block count") {
    ExitGuard guard;
    guard.Arm(0);
    MissionSignal(guard, BlockPair::GateOut);
    MissionSignal(guard, BlockPair::PipeOut);
    CHECK(guard.BlockCount() == 2);
    guard.OnSceneCleared();
    guard.OnSceneLoad();

    guard.Arm(100'000);
    CHECK(guard.GetStatus().state == ExitState::Armed);
    CHECK(guard.GetStatus().reason == DisarmReason::None);
    CHECK(guard.BlockCount() == 0);
    CHECK(guard.RemainingMs(100'000) == ExitGuard::kArmWindowMs);

    const auto first = MissionSignal(guard, BlockPair::GateOut, 100'000);
    CHECK(first.firstBlock);
    CHECK(first.firstOfPair); // logged again after re-arming
    CHECK(first.count == 1);
}

TEST_CASE("exit guard: re-arming extends the deadline") {
    ExitGuard guard;
    guard.Arm(0);
    guard.Arm(50'000);

    CHECK_FALSE(guard.ExpireArm(60'000));
    CHECK(guard.ExpireArm(110'000));
}

TEST_CASE("exit guard: Arm reports whether it armed") {
    ExitGuard guard;
    CHECK(guard.Arm(0));      // from Idle
    CHECK(guard.Arm(10'000)); // re-arm while Armed
    CHECK(guard.GetStatus().state == ExitState::Armed);
}

TEST_CASE("exit guard: an arm is ignored while blocking") {
    ExitGuard guard;
    guard.Arm(0);
    MissionSignal(guard, BlockPair::GateOut);
    REQUIRE(guard.GetStatus().state == ExitState::Blocking);

    CHECK_FALSE(guard.Arm(10'000));
    CHECK(guard.GetStatus().state == ExitState::Blocking);
    CHECK(guard.BlockCount() == 1);        // not reset
    CHECK(AllPending(guard));              // still set
    CHECK(guard.RemainingMs(10'000) == 0); // not Armed

    const auto again = MissionSignal(guard, BlockPair::GateOut, 10'000);
    CHECK(again.block);
    CHECK_FALSE(again.firstBlock);
    CHECK_FALSE(again.firstOfPair); // the pairs' logged marks were not reset
    CHECK(again.count == 2);

    // Still ignored during the teardown; armable again after the next load.
    guard.OnSceneCleared();
    CHECK_FALSE(guard.Arm(20'000));
    CHECK(guard.GetStatus().state == ExitState::Blocking);
    guard.OnSceneLoad();
    CHECK(guard.Arm(30'000));
    CHECK(guard.GetStatus().state == ExitState::Armed);
}

TEST_CASE("exit guard: a signal past the arm deadline is not blocked") {
    ExitGuard guard;
    guard.Arm(0);

    const auto late = MissionSignal(guard, BlockPair::GateOut, ExitGuard::kArmWindowMs);
    CHECK_FALSE(late.block);
    CHECK_FALSE(late.firstBlock);
    CHECK_FALSE(late.firstOfPair);
    CHECK(late.count == 0);
    CHECK(guard.BlockCount() == 0);
    CHECK_FALSE(guard.AnySafehousePending());
    CHECK(guard.GetStatus().state == ExitState::Armed); // the timers disarm it
    CHECK(guard.ExpireArm(ExitGuard::kArmWindowMs));

    // Just before the deadline it blocks.
    ExitGuard inTime;
    inTime.Arm(0);
    const auto first = MissionSignal(inTime, BlockPair::GateOut, ExitGuard::kArmWindowMs - 1);
    CHECK(first.block);
    CHECK(first.firstBlock);
    CHECK(first.firstOfPair);
}

TEST_CASE("exit guard: blocking ignores the arm deadline") {
    ExitGuard guard;
    guard.Arm(0);
    MissionSignal(guard, BlockPair::GateOut, 1'000);

    const auto later = MissionSignal(guard, BlockPair::PipeOut, 10 * ExitGuard::kArmWindowMs);
    CHECK(later.block);
    CHECK(later.firstOfPair);
    CHECK(later.count == 2);
}

// A signal racing a scene load: the signal reports a block exactly when it
// moved the guard to Blocking first, so the disarm reason and the safehouse
// bits agree with it.
TEST_CASE("exit guard: a signal racing a scene load agrees with the disarm reason") {
    for (int i = 0; i < 2'000; ++i) {
        ExitGuard guard;
        guard.Arm(0);
        std::atomic<bool> go = false;
        ExitGuard::Decision decision;
        DisarmReason reason = DisarmReason::None;

        std::thread signaler([&] {
            while (!go.load()) {}
            decision = MissionSignal(guard);
        });
        std::thread loader([&] {
            while (!go.load()) {}
            reason = guard.OnSceneLoad();
        });
        go.store(true);
        signaler.join();
        loader.join();

        REQUIRE(decision.block == (reason == DisarmReason::MissionLeft));
        REQUIRE(decision.block == (reason != DisarmReason::SceneChanged));
        REQUIRE(decision.firstBlock == decision.block);
        REQUIRE(AllPending(guard) == decision.block);
        REQUIRE(guard.BlockCount() == (decision.block ? 1u : 0u));
        REQUIRE(guard.GetStatus().state == ExitState::Idle);
    }
}

// Racing the mission's scene clear: a signal that wins keeps the guard
// Blocking (the clear does not disarm it); one that loses does not block.
TEST_CASE("exit guard: a signal racing a scene clear agrees with the state") {
    for (int i = 0; i < 2'000; ++i) {
        ExitGuard guard;
        guard.Arm(0);
        std::atomic<bool> go = false;
        ExitGuard::Decision decision;
        DisarmReason reason = DisarmReason::None;

        std::thread signaler([&] {
            while (!go.load()) {}
            decision = MissionSignal(guard);
        });
        std::thread clearer([&] {
            while (!go.load()) {}
            reason = guard.OnSceneCleared();
        });
        go.store(true);
        signaler.join();
        clearer.join();

        REQUIRE(decision.block == (reason == DisarmReason::None));
        REQUIRE(decision.firstBlock == decision.block);
        REQUIRE(AllPending(guard) == decision.block);
        REQUIRE(guard.GetStatus().state == (decision.block ? ExitState::Blocking : ExitState::Idle));
    }
}

TEST_CASE("exit guard: a signal racing the timeout either blocks or expires") {
    for (int i = 0; i < 2'000; ++i) {
        ExitGuard guard;
        guard.Arm(0);
        std::atomic<bool> go = false;
        ExitGuard::Decision decision;
        bool expired = false;

        // The signal is in time by its own clock; the timer's clock is past.
        std::thread signaler([&] {
            while (!go.load()) {}
            decision = MissionSignal(guard, BlockPair::GateOut, ExitGuard::kArmWindowMs - 1);
        });
        std::thread timer([&] {
            while (!go.load()) {}
            expired = guard.ExpireArm(ExitGuard::kArmWindowMs);
        });
        go.store(true);
        signaler.join();
        timer.join();

        REQUIRE(decision.block != expired);
        REQUIRE(AllPending(guard) == decision.block);
        REQUIRE(guard.GetStatus().state == (decision.block ? ExitState::Blocking : ExitState::Idle));
    }
}

// The pick ("Pick Once" Out, "Pick Twice" Out01/Out02) is blocked every time
// for the whole safehouse scene, independently of the campaign check. "Pick
// Twice" signals twice.
TEST_CASE("safehouse: the pick is blocked for the whole scene") {
    ExitGuard guard;

    // Not before an armed exit's block.
    CHECK_FALSE(SafehouseSignal(guard, BlockPair::SafehousePick).block);
    ExitAfterBlock(guard);
    CHECK(guard.SafehousePending(BlockPair::SafehousePick));
    CHECK_FALSE(guard.SafehouseBlocked(BlockPair::SafehousePick));

    // Not outside the safehouse; the bits stay.
    CHECK_FALSE(guard.OnSignal(BlockPair::SafehousePick, false, false, 0).block);
    CHECK_FALSE(guard.OnSignal(BlockPair::SafehousePick, true, false, 0).block);
    CHECK_FALSE(guard.OnSignal(BlockPair::SafehouseCampaign, true, false, 0).block);
    CHECK(AllPending(guard));

    // "Pick Twice": its two signals.
    const auto first = SafehouseSignal(guard, BlockPair::SafehousePick, kOut01);
    CHECK(first.block);
    CHECK(first.firstOfPair);
    CHECK_FALSE(first.firstBlock);
    CHECK(first.count == 0);
    CHECK(AllPending(guard)); // its bit is kept; the campaign bit is untouched
    CHECK(guard.SafehouseBlocked(BlockPair::SafehousePick));
    CHECK_FALSE(guard.SafehouseBlocked(BlockPair::SafehouseCampaign));

    CHECK(first.queuedIncrement);

    // Out02 is blocked too (no mission picked) but counts no failure.
    const auto second = SafehouseSignal(guard, BlockPair::SafehousePick, kOut02);
    CHECK(second.block);
    CHECK_FALSE(second.firstOfPair);
    CHECK_FALSE(second.queuedIncrement);
    CHECK(guard.QueuedIncrements() == 1);

    CHECK(guard.OnScenePlaying(PlayingScene::Safehouse, 0) == ExitGuard::PlayingEffect::SafehousePlaying);
    CHECK(guard.OnScenePlaying(PlayingScene::Safehouse, 0) == ExitGuard::PlayingEffect::None); // once per visit

    // Any time later in the same safehouse scene (a repick, a later pick).
    CHECK(SafehouseSignal(guard, BlockPair::SafehousePick).block);
    CHECK(guard.BlockCount() == 1); // safehouse blocks are not mission-side blocks

    // That safehouse's scene clear ends it.
    CHECK(guard.OnSafehouseCleared());
    CHECK_FALSE(guard.AnySafehousePending());
    CHECK_FALSE(SafehouseSignal(guard, BlockPair::SafehousePick).block);
    CHECK(guard.SafehouseBlocked(BlockPair::SafehousePick)); // shown until the next arm
    CHECK_FALSE(guard.OnSafehouseCleared());                 // once

    guard.Arm(100'000);
    CHECK_FALSE(guard.SafehouseBlocked(BlockPair::SafehousePick));
}

// The alert switch, a backup to the pick block, has the same lifecycle as the
// other safehouse pairs, independently of them, and queues no increment.
TEST_CASE("safehouse: the alert switch is blocked like the other pairs") {
    ExitGuard guard;

    CHECK_FALSE(SafehouseSignal(guard, BlockPair::SafehouseAlertSwitch).block);
    ExitAfterBlock(guard);
    CHECK(guard.SafehousePending(BlockPair::SafehouseAlertSwitch));
    CHECK_FALSE(guard.OnSignal(BlockPair::SafehouseAlertSwitch, false, false, 0).block); // not outside

    const auto first = SafehouseSignal(guard, BlockPair::SafehouseAlertSwitch);
    CHECK(first.block);
    CHECK(first.firstOfPair);
    CHECK(first.count == 0);
    CHECK(guard.SafehouseBlocked(BlockPair::SafehouseAlertSwitch));
    CHECK_FALSE(guard.SafehouseBlocked(BlockPair::SafehousePick));
    CHECK_FALSE(guard.SafehouseBlocked(BlockPair::SafehouseCampaign));
    CHECK(AllPending(guard));

    const auto again = SafehouseSignal(guard, BlockPair::SafehouseAlertSwitch);
    CHECK(again.block);
    CHECK_FALSE(again.firstOfPair);
    CHECK(guard.TakeIncrements() == 0);

    // Cleared with the others: safehouse clear, a Freelancer mission playing, unload.
    CHECK(guard.OnSafehouseCleared());
    CHECK_FALSE(SafehouseSignal(guard, BlockPair::SafehouseAlertSwitch).block);

    ExitGuard elsewhere;
    ExitAfterBlock(elsewhere);
    CHECK(elsewhere.OnScenePlaying(PlayingScene::FreelancerMission, 0) == ExitGuard::PlayingEffect::FlagsCleared);
    CHECK_FALSE(SafehouseSignal(elsewhere, BlockPair::SafehouseAlertSwitch).block);

    ExitGuard unloaded;
    ExitAfterBlock(unloaded);
    CHECK(unloaded.Unload().safehouseCleared);
    CHECK_FALSE(SafehouseSignal(unloaded, BlockPair::SafehouseAlertSwitch).block);
}

// The exit's CpdSet decides the logged "saved the exited mission's failure
// mark" line, from the exited territory's _MissionFailed key (any such key
// when the territory is unknown).
TEST_CASE("safehouse: the exit CpdSet decides the failed record") {
    using np::FailedRecord;
    using np::JsonKeyValue;

    CHECK(np::MissionFailedCpdKey("Trompo") == "MildTrompo_MissionFailed");

    // An exit's CpdSet.
    const std::string_view cpd = R"({"Name":"CpdSet","Value":{"MildTrompo_MissionFailed":true,"MyMoney":5300}})";
    const auto entries = np::ScalarKeysWithSuffix(cpd, "_MissionFailed");
    CHECK(np::NextFailedRecord(FailedRecord::NotYetSaved, entries, "MildTrompo_MissionFailed") ==
          FailedRecord::Recorded);
    CHECK(np::NextFailedRecord(FailedRecord::NotYetSaved, entries, "") == FailedRecord::Recorded);

    // Another location's key, or none: still not saved.
    CHECK(np::NextFailedRecord(FailedRecord::NotYetSaved, entries, "MildSicbo_MissionFailed") ==
          FailedRecord::NotYetSaved);
    CHECK(np::NextFailedRecord(FailedRecord::NotYetSaved, {}, "") == FailedRecord::NotYetSaved);

    // The exited territory's key decides, whatever the others say.
    const JsonKeyValue mixed[] = {{"MildSicbo_MissionFailed", "true"}, {"MildTrompo_MissionFailed", "false"}};
    CHECK(np::NextFailedRecord(FailedRecord::NotYetSaved, mixed, "MildTrompo_MissionFailed") ==
          FailedRecord::NotRecorded);
    CHECK(np::NextFailedRecord(FailedRecord::NotYetSaved, mixed, "") == FailedRecord::Recorded);
    const JsonKeyValue allFalse[] = {{"MildSicbo_MissionFailed", "false"}};
    CHECK(np::NextFailedRecord(FailedRecord::NotYetSaved, allFalse, "") == FailedRecord::NotRecorded);

    // Set once: only from NotYetSaved.
    CHECK(np::NextFailedRecord(FailedRecord::None, entries, "") == FailedRecord::None);
    CHECK(np::NextFailedRecord(FailedRecord::Recorded, allFalse, "") == FailedRecord::Recorded);
    CHECK(np::NextFailedRecord(FailedRecord::NotRecorded, entries, "") == FailedRecord::NotRecorded);
}

// Each blocked pick event queues one failed-count increment, as vanilla counts
// it: "Pick Once" one, "Pick Twice" one (Out01; Out02 none). Nothing else
// queues one, and they are taken once.
TEST_CASE("safehouse: each blocked pick event queues one increment") {
    ExitGuard guard;
    CHECK(guard.TakeIncrements() == 0);

    // Not blocked (no armed exit, outside the safehouse): nothing queued.
    SafehouseSignal(guard, BlockPair::SafehousePick);
    CHECK(guard.TakeIncrements() == 0);
    ExitAfterBlock(guard);
    guard.OnSignal(BlockPair::SafehousePick, false, false, 0);
    guard.OnSignal(BlockPair::SafehousePick, true, false, 0);
    CHECK(guard.TakeIncrements() == 0);

    // The campaign check and the alert switch queue none.
    CHECK(SafehouseSignal(guard, BlockPair::SafehouseCampaign).block);
    CHECK(SafehouseSignal(guard, BlockPair::SafehouseAlertSwitch).block);
    CHECK(guard.TakeIncrements() == 0);

    // "Pick Once".
    CHECK(SafehouseSignal(guard).block);
    CHECK(guard.TakeIncrements() == 1);
    CHECK(guard.TakeIncrements() == 0); // taken once

    // "Pick Twice": Out01 and Out02 are both blocked, one increment.
    CHECK(SafehouseSignal(guard, BlockPair::SafehousePick, kOut01).block);
    CHECK(SafehouseSignal(guard, BlockPair::SafehousePick, kOut02).block);
    CHECK(guard.TakeIncrements() == 1);

    // Out02 alone queues none; a later pick event (a repick) one more.
    SafehouseSignal(guard, BlockPair::SafehousePick, kOut02);
    CHECK(guard.TakeIncrements() == 0);
    SafehouseSignal(guard, BlockPair::SafehousePick, kOut01);
    SafehouseSignal(guard, BlockPair::SafehousePick, kOut02);
    SafehouseSignal(guard);
    CHECK(guard.TakeIncrements() == 2);

    // The flag is ignored for the other pairs.
    CHECK(guard.OnSignal(BlockPair::SafehouseCampaign, false, true, 0, true).block);
    CHECK(guard.OnSignal(BlockPair::SafehouseAlertSwitch, false, true, 0, true).block);
    CHECK(guard.TakeIncrements() == 0);

    // Kept until taken, also after the safehouse's clear (the caller drops them).
    SafehouseSignal(guard);
    CHECK(guard.OnSafehouseCleared());
    CHECK(guard.TakeIncrements() == 1);

    // None once the bits are cleared.
    SafehouseSignal(guard);
    CHECK(guard.TakeIncrements() == 0);

    // A mission-side block queues none.
    ExitGuard mission;
    mission.Arm(0);
    MissionSignal(mission);
    CHECK(mission.TakeIncrements() == 0);

    // Unload leaves them for the caller to drop.
    ExitGuard unloading;
    ExitAfterBlock(unloading);
    SafehouseSignal(unloading);
    unloading.Unload();
    CHECK(unloading.TakeIncrements() == 1);
}

// CheckCampaignFail signals before the alert, and before the safehouse
// reaches playing. Each pair is blocked every time, on its own.
TEST_CASE("safehouse: the campaign check and the pick are blocked on their own") {
    ExitGuard guard;
    ExitAfterBlock(guard);

    const auto campaign = SafehouseSignal(guard, BlockPair::SafehouseCampaign);
    CHECK(campaign.block);
    CHECK(campaign.firstOfPair);
    CHECK_FALSE(campaign.firstBlock);
    CHECK(campaign.count == 0);
    CHECK(AllPending(guard)); // kept for the whole scene
    CHECK(guard.SafehouseBlocked(BlockPair::SafehouseCampaign));
    CHECK_FALSE(guard.SafehouseBlocked(BlockPair::SafehousePick));

    const auto campaignAgain = SafehouseSignal(guard, BlockPair::SafehouseCampaign);
    CHECK(campaignAgain.block); // every OnTrue in this safehouse scene
    CHECK_FALSE(campaignAgain.firstOfPair);

    CHECK(guard.OnScenePlaying(PlayingScene::Safehouse, 0) == ExitGuard::PlayingEffect::SafehousePlaying);

    const auto pick = SafehouseSignal(guard, BlockPair::SafehousePick);
    CHECK(pick.block);
    CHECK(pick.firstOfPair);
    CHECK(SafehouseSignal(guard, BlockPair::SafehouseCampaign).block);
    CHECK(SafehouseSignal(guard, BlockPair::SafehousePick).block);
    CHECK(AllPending(guard));

    CHECK(guard.OnSafehouseCleared());
    CHECK_FALSE(SafehouseSignal(guard, BlockPair::SafehouseCampaign).block);
    CHECK_FALSE(SafehouseSignal(guard, BlockPair::SafehousePick).block);
    CHECK(guard.SafehouseBlocked(BlockPair::SafehouseCampaign)); // shown until the next arm
}

TEST_CASE("safehouse: the bits wait for the safehouse") {
    ExitGuard guard;
    ExitAfterBlock(guard);

    // The main menu reaching playing does not clear them.
    CHECK(guard.OnScenePlaying(PlayingScene::Other, 0) == ExitGuard::PlayingEffect::None);
    CHECK(AllPending(guard));
    CHECK(guard.OnScenePlaying(PlayingScene::Safehouse, 0) == ExitGuard::PlayingEffect::SafehousePlaying);
    CHECK(AllPending(guard));
}

TEST_CASE("safehouse: the bits are cleared when a Freelancer mission plays") {
    ExitGuard guard;
    ExitAfterBlock(guard);

    CHECK(guard.OnScenePlaying(PlayingScene::FreelancerMission, 0) == ExitGuard::PlayingEffect::FlagsCleared);
    CHECK_FALSE(guard.AnySafehousePending());
    CHECK(guard.OnScenePlaying(PlayingScene::Safehouse, 0) == ExitGuard::PlayingEffect::None);
    CHECK_FALSE(SafehouseSignal(guard, BlockPair::SafehousePick).block);
    CHECK_FALSE(SafehouseSignal(guard, BlockPair::SafehouseCampaign).block);

    // Also after both were blocked in the safehouse (its clear was missed).
    ExitGuard visited;
    ExitAfterBlock(visited);
    SafehouseSignal(visited, BlockPair::SafehousePick);
    SafehouseSignal(visited, BlockPair::SafehouseCampaign);
    CHECK(visited.OnScenePlaying(PlayingScene::FreelancerMission, 0) == ExitGuard::PlayingEffect::FlagsCleared);
    CHECK_FALSE(visited.AnySafehousePending());
    CHECK_FALSE(SafehouseSignal(visited, BlockPair::SafehousePick).block);
}

// A safehouse scene clear ends the safehouse visit: all bits go.
TEST_CASE("safehouse: its scene clear clears the bits") {
    ExitGuard guard;
    ExitAfterBlock(guard);
    guard.OnScenePlaying(PlayingScene::Safehouse, 0);

    CHECK(guard.OnSafehouseCleared());
    CHECK_FALSE(guard.AnySafehousePending());
    CHECK_FALSE(SafehouseSignal(guard, BlockPair::SafehousePick).block);
    CHECK_FALSE(SafehouseSignal(guard, BlockPair::SafehouseCampaign).block);

    // The next safehouse visit is unprotected.
    CHECK(guard.OnScenePlaying(PlayingScene::Safehouse, 0) == ExitGuard::PlayingEffect::None);
    CHECK_FALSE(SafehouseSignal(guard, BlockPair::SafehousePick).block);

    // Nothing to clear.
    ExitGuard idle;
    CHECK_FALSE(idle.OnSafehouseCleared());
}

TEST_CASE("safehouse: unload clears the bits") {
    ExitGuard guard;
    ExitAfterBlock(guard);
    SafehouseSignal(guard, BlockPair::SafehousePick);

    const auto result = guard.Unload();
    CHECK_FALSE(result.disarmed);
    CHECK(result.safehouseCleared);
    CHECK_FALSE(guard.AnySafehousePending());
    CHECK_FALSE(SafehouseSignal(guard, BlockPair::SafehousePick).block);
    CHECK_FALSE(SafehouseSignal(guard, BlockPair::SafehouseCampaign).block);
}

TEST_CASE("safehouse: the bits are not set without a block") {
    ExitGuard guard;
    guard.Arm(0);
    guard.OnSceneCleared();
    guard.OnSceneLoad();

    CHECK_FALSE(guard.AnySafehousePending());
    CHECK(guard.OnScenePlaying(PlayingScene::Safehouse, 0) == ExitGuard::PlayingEffect::None);
    CHECK_FALSE(SafehouseSignal(guard, BlockPair::SafehousePick).block);
    CHECK_FALSE(SafehouseSignal(guard, BlockPair::SafehouseCampaign).block);
}

// A new exit's first block sets all bits again and starts a new visit.
TEST_CASE("safehouse: the next exit sets the bits again") {
    ExitGuard guard;
    ExitAfterBlock(guard);
    CHECK(guard.OnScenePlaying(PlayingScene::Safehouse, 0) == ExitGuard::PlayingEffect::SafehousePlaying);
    SafehouseSignal(guard, BlockPair::SafehouseCampaign);
    guard.OnSafehouseCleared();

    guard.Arm(20'000);
    CHECK_FALSE(guard.SafehouseBlocked(BlockPair::SafehouseCampaign));
    MissionSignal(guard, BlockPair::GateOut, 20'000);
    CHECK(AllPending(guard));
    guard.OnSceneCleared();
    guard.OnSceneLoad();
    CHECK(guard.OnScenePlaying(PlayingScene::Safehouse, 0) == ExitGuard::PlayingEffect::SafehousePlaying);
    CHECK(SafehouseSignal(guard, BlockPair::SafehousePick).block);
}

TEST_CASE("exit guard: disarm reason texts") {
    CHECK(np::DisarmReasonText(DisarmReason::TimedOut) == "timed out");
    CHECK(np::DisarmReasonText(DisarmReason::SceneChanged) == "scene changed");
    CHECK(np::DisarmReasonText(DisarmReason::ModUnload) == "mod unload");
    CHECK_FALSE(np::DisarmReasonText(DisarmReason::MissionLeft).empty());
}

TEST_CASE("auto arm: the pause menu's exit arms the guard") {
    constexpr uint64_t kPauseExit = 0x5323aa41cec3326c; // "EventChannelReceiver_void_02"
    constexpr uint64_t kAlertedFailed = 0xab0f73f4aa191569;
    constexpr uint64_t kFailureChain = 0x8c5afcdfa92c8e0f; // "VoidSignalOnce_Simple"
    const uint32_t s_EventReceived = Crc("EventReceived");

    CHECK(np::IsPauseExitSignal(kPauseExit, s_EventReceived));

    // Enabled, in a loaded Freelancer mission, Idle or Armed (re-arms).
    CHECK(np::ShouldAutoArm(true, true, ExitState::Idle, kPauseExit, s_EventReceived));
    CHECK(np::ShouldAutoArm(true, true, ExitState::Armed, kPauseExit, s_EventReceived));

    // Setting off.
    CHECK_FALSE(np::ShouldAutoArm(false, true, ExitState::Idle, kPauseExit, s_EventReceived));
    // Not in a Freelancer mission that has finished loading.
    CHECK_FALSE(np::ShouldAutoArm(true, false, ExitState::Idle, kPauseExit, s_EventReceived));
    // Already blocking the penalty.
    CHECK_FALSE(np::ShouldAutoArm(true, true, ExitState::Blocking, kPauseExit, s_EventReceived));

    // The failure chain's other senders and the chain itself.
    CHECK_FALSE(np::ShouldAutoArm(true, true, ExitState::Idle, kAlertedFailed, Crc("OnTrue")));
    CHECK_FALSE(np::ShouldAutoArm(true, true, ExitState::Idle, kAlertedFailed, s_EventReceived));
    CHECK_FALSE(np::ShouldAutoArm(true, true, ExitState::Idle, kFailureChain, Crc("Out")));
    CHECK_FALSE(np::ShouldAutoArm(true, true, ExitState::Idle, kGate, Crc("Out")));
    CHECK_FALSE(np::ShouldAutoArm(true, true, ExitState::Idle, kClearInventory, s_EventReceived));
    // Another pin of the exit sender.
    CHECK_FALSE(np::ShouldAutoArm(true, true, ExitState::Idle, kPauseExit, Crc("Out")));
    CHECK_FALSE(np::IsPauseExitSignal(kPauseExit, Crc("Out")));
}

TEST_CASE("auto arm: the failure chain blocks after the auto arm") {
    // The pause menu's exit arms from the pin hook, then the gate signal of
    // the same chain (same ms) starts blocking.
    ExitGuard guard;
    REQUIRE(np::ShouldAutoArm(true, true, guard.GetStatus().state, np::kPauseExitSender, Crc("EventReceived")));
    CHECK(guard.Arm(1'000));
    const ExitGuard::Decision s_Gate = MissionSignal(guard, BlockPair::GateOut, 1'000);
    CHECK(s_Gate.block);
    CHECK(s_Gate.firstBlock);
    CHECK(guard.GetStatus().state == ExitState::Blocking);

    // A second exit signal while blocking does not arm again.
    CHECK_FALSE(np::ShouldAutoArm(true, true, guard.GetStatus().state, np::kPauseExitSender, Crc("EventReceived")));
    CHECK_FALSE(guard.Arm(1'001));
    CHECK(guard.BlockCount() == 1);
}

namespace {

// Sicbo's index in np::Territories().
int SicboIndex() {
    const auto s_Territory = np::TerritoryFromScene("scene_tiger_mild_sicbo.entity");
    REQUIRE(s_Territory.has_value());
    return static_cast<int>(s_Territory->index);
}

} // namespace

TEST_CASE("pending exit: the file round-trips") {
    np::PendingExit s_Exit;
    s_Exit.writtenUnix = 1'793'000'000;
    s_Exit.scene = "assembly:/_pro/scenes/missions/colombia/scene_hippo_mild_trompo.entity";
    s_Exit.unalert = SicboIndex();

    const std::string s_Text = np::FormatPendingExit(s_Exit);
    CHECK(s_Text.find("version=1\n") != std::string::npos);
    CHECK(s_Text.find("written=1793000000\n") != std::string::npos);
    CHECK(s_Text.find("unalert=Sicbo\n") != std::string::npos);

    const auto s_Back = np::ParsePendingExit(s_Text);
    REQUIRE(s_Back.has_value());
    CHECK(s_Back->writtenUnix == s_Exit.writtenUnix);
    CHECK(s_Back->scene == s_Exit.scene);
    CHECK(s_Back->unalert == s_Exit.unalert);

    // A showdown (no un-alert) and an unknown territory.
    s_Exit.unalert = np::kNoUnalert;
    CHECK(np::FormatPendingExit(s_Exit).find("unalert=none\n") != std::string::npos);
    CHECK(np::ParsePendingExit(np::FormatPendingExit(s_Exit))->unalert == np::kNoUnalert);
    s_Exit.unalert = np::kUnknownTerritory;
    CHECK(np::FormatPendingExit(s_Exit).find("unalert=unknown\n") != std::string::npos);
    CHECK(np::ParsePendingExit(np::FormatPendingExit(s_Exit))->unalert == np::kUnknownTerritory);
}

// Whether the location was alerted when the mission began survives a game
// restart; an older file without it reads unknown.
TEST_CASE("pending exit: alerted_at_start round-trips") {
    np::PendingExit s_Exit;
    s_Exit.writtenUnix = 7;
    s_Exit.scene = "s";
    s_Exit.unalert = SicboIndex();
    CHECK(s_Exit.alertedAtStart == np::AlertedAtStart::Unknown);

    for (const auto& [value, text] : {std::pair {np::AlertedAtStart::Yes, "alerted_at_start=yes\n"},
                                      std::pair {np::AlertedAtStart::No, "alerted_at_start=no\n"},
                                      std::pair {np::AlertedAtStart::Unknown, "alerted_at_start=unknown\n"}}) {
        s_Exit.alertedAtStart = value;
        CAPTURE(text);
        CHECK(np::FormatPendingExit(s_Exit).find(text) != std::string::npos);
        const auto s_Back = np::ParsePendingExit(np::FormatPendingExit(s_Exit));
        REQUIRE(s_Back.has_value());
        CHECK(s_Back->alertedAtStart == value);
        CHECK(s_Back->unalert == SicboIndex());
    }

    CHECK(np::ParsePendingExit("version=1\nwritten=1\nscene=s\nunalert=Sicbo\n")->alertedAtStart ==
          np::AlertedAtStart::Unknown);
    CHECK(np::ParsePendingExit("version=1\nwritten=1\nscene=s\nalerted_at_start=maybe\n")->alertedAtStart ==
          np::AlertedAtStart::Unknown);
    CHECK(np::ParsePendingExit("version=1\nwritten=1\nscene=s\n alerted_at_start = no \r\n")->alertedAtStart ==
          np::AlertedAtStart::No);
}

TEST_CASE("pending exit: the format drops line breaks in the scene") {
    np::PendingExit s_Exit;
    s_Exit.writtenUnix = 5;
    s_Exit.scene = "a\r\nversion=2";
    const auto s_Back = np::ParsePendingExit(np::FormatPendingExit(s_Exit));
    REQUIRE(s_Back.has_value());
    CHECK(s_Back->scene == "aversion=2");
}

TEST_CASE("pending exit: parsing tolerates spacing, comments and order") {
    // CRLF, spaces, comments, blank lines, any order.
    const auto s_Exit =
        np::ParsePendingExit("# comment\r\n\r\n unalert = Sicbo \r\nscene=s\r\nwritten=42\r\nversion=1");
    REQUIRE(s_Exit.has_value());
    CHECK(s_Exit->writtenUnix == 42);
    CHECK(s_Exit->scene == "s");
    CHECK(s_Exit->unalert == SicboIndex());

    // A missing or unknown un-alert is an unknown territory (still protected).
    CHECK(np::ParsePendingExit("version=1\nwritten=1\nscene=s\n")->unalert == np::kUnknownTerritory);
    CHECK(np::ParsePendingExit("version=1\nwritten=1\nscene=s\nunalert=Nowhere\n")->unalert == np::kUnknownTerritory);
    // An empty scene is still a scene.
    CHECK(np::ParsePendingExit("version=1\nwritten=1\nscene=\n").has_value());
}

TEST_CASE("pending exit: parsing rejects bad files") {
    CHECK_FALSE(np::ParsePendingExit("").has_value());
    CHECK_FALSE(np::ParsePendingExit("garbage").has_value());
    CHECK_FALSE(np::ParsePendingExit("written=1\nscene=s\n").has_value());            // no version
    CHECK_FALSE(np::ParsePendingExit("version=2\nwritten=1\nscene=s\n").has_value()); // unknown version
    CHECK_FALSE(np::ParsePendingExit("version=1\nscene=s\n").has_value());            // no time
    CHECK_FALSE(np::ParsePendingExit("version=1\nwritten=12x\nscene=s\n").has_value());
    CHECK_FALSE(np::ParsePendingExit("version=1\nwritten=\nscene=s\n").has_value());
    CHECK_FALSE(np::ParsePendingExit("version=1\nwritten=1\n").has_value()); // no scene
}

TEST_CASE("pending exit: a CpdSet saves it only when everything is done") {
    // File pending, CampaignTotalFailed, in (or leaving) the visit, nothing
    // queued, un-alert done or none.
    const np::CpdSetSaveInputs saves {
        .filePending = true,
        .hasCampaignTotalFailed = true,
        .inOrLeavingProtectedVisit = true,
        .queuedIncrements = 0,
        .unalertPending = false,
    };
    CHECK(np::CpdSetSavesPendingExit(saves));

    // saves with one field changed.
    const auto with = [&](auto p_Change) {
        np::CpdSetSaveInputs inputs = saves;
        p_Change(inputs);
        return np::CpdSetSavesPendingExit(inputs);
    };
    CHECK_FALSE(with([](auto& i) { i.filePending = false; }));               // no file
    CHECK_FALSE(with([](auto& i) { i.hasCampaignTotalFailed = false; }));    // a gear-wall save
    CHECK_FALSE(with([](auto& i) { i.inOrLeavingProtectedVisit = false; })); // the mission's own save
    CHECK_FALSE(with([](auto& i) { i.queuedIncrements = 1; }));              // an increment not sent yet
    CHECK_FALSE(with([](auto& i) { i.unalertPending = true; }));             // the un-alert not run yet
}

// A protection restored at mod load behaves as after an exit in this run: the
// main menu keeps it, the safehouse blocks every pick (queuing increments)
// and the campaign check until its scene clear, and the un-alert is taken once.
TEST_CASE("restored protection: behaves as after an exit in this run") {
    ExitGuard guard;
    const int s_Sicbo = SicboIndex();
    guard.RestoreSafehouse(s_Sicbo);

    CHECK(guard.GetStatus().state == ExitState::Idle);
    CHECK(AllPending(guard));
    CHECK(guard.PendingUnalert() == s_Sicbo);
    CHECK_FALSE(guard.InSafehouseVisit());

    // The main menu first.
    CHECK(guard.OnScenePlaying(PlayingScene::Other, 0) == ExitGuard::PlayingEffect::None);
    CHECK(AllPending(guard));

    CHECK(guard.OnScenePlaying(PlayingScene::Safehouse, 10'000) == ExitGuard::PlayingEffect::SafehousePlaying);
    CHECK(guard.InSafehouseVisit());

    // "Pick Twice": one increment for the pick event.
    const ExitGuard::Decision s_First = SafehouseSignal(guard, BlockPair::SafehousePick, kOut01);
    CHECK(s_First.block);
    CHECK(s_First.firstOfPair);
    const ExitGuard::Decision s_Second = SafehouseSignal(guard, BlockPair::SafehousePick, kOut02);
    CHECK(s_Second.block);
    CHECK_FALSE(s_Second.firstOfPair);
    CHECK(guard.QueuedIncrements() == 1);
    CHECK(guard.TakeIncrements() == 1);
    CHECK(guard.QueuedIncrements() == 0);
    CHECK(SafehouseSignal(guard, BlockPair::SafehouseAlertSwitch).block);
    CHECK(SafehouseSignal(guard, BlockPair::SafehouseCampaign).block);
    CHECK(SafehouseSignal(guard, BlockPair::SafehouseCampaign).block);

    CHECK(guard.TakeUnalert(10'000 + np::kUnalertDelayMs - 1) == np::kNoUnalert);
    CHECK(guard.TakeUnalert(10'000 + np::kUnalertDelayMs) == s_Sicbo);
    CHECK(guard.TakeUnalert(20'000) == np::kNoUnalert);

    CHECK(guard.OnSafehouseCleared());
    CHECK_FALSE(guard.InSafehouseVisit());
    CHECK_FALSE(guard.AnySafehousePending());
    CHECK_FALSE(SafehouseSignal(guard, BlockPair::SafehousePick).block);
}

TEST_CASE("restored protection: normalizes the un-alert") {
    ExitGuard guard;
    guard.RestoreSafehouse(-7);
    CHECK(guard.PendingUnalert() == np::kUnknownTerritory);
    guard.RestoreSafehouse(np::kNoUnalert);
    CHECK(guard.PendingUnalert() == np::kNoUnalert);
    CHECK(AllPending(guard));
}

TEST_CASE("exit guard: the first block record reads the recorded fields") {
    using np::AlertedAtStart;
    ExitGuard guard;
    const auto empty = guard.GetFirstBlockRecord();
    CHECK(empty.unalert == np::kNoUnalert);
    CHECK(empty.alertedAtStart == AlertedAtStart::Unknown);
    CHECK_FALSE(empty.keepPlayable);
    CHECK_FALSE(empty.forRestart);

    guard.RestoreSafehouse(SicboIndex(), AlertedAtStart::Yes, true, true);
    const auto restored = guard.GetFirstBlockRecord();
    CHECK(restored.unalert == SicboIndex());
    CHECK(restored.alertedAtStart == AlertedAtStart::Yes);
    CHECK(restored.keepPlayable);
    CHECK(restored.forRestart);

    // A death's first block records its own.
    ExitGuard death;
    death.SetMissionTerritory(SicboIndex());
    death.SetMissionAlertedAtStart(AlertedAtStart::No);
    CHECK(death.Arm(0, true));
    CHECK(MissionSignal(death).firstBlock);
    const auto blocked = death.GetFirstBlockRecord();
    CHECK(blocked.unalert == death.PendingUnalert());
    CHECK(blocked.unalert == SicboIndex());
    CHECK(blocked.alertedAtStart == AlertedAtStart::No);
    CHECK(blocked.keepPlayable == death.KeepPlayable());
    CHECK(blocked.keepPlayable);
    CHECK(blocked.forRestart);
}

TEST_CASE("restored protection: arming keeps it until a new first block") {
    // Arming does not touch the restored bits.
    ExitGuard guard;
    guard.RestoreSafehouse(SicboIndex());
    CHECK(guard.Arm(0));
    CHECK(AllPending(guard));
    CHECK(guard.PendingUnalert() == SicboIndex());

    // A new exit's first block replaces the restored un-alert with its own.
    guard.SetMissionTerritory(np::kUnknownTerritory);
    CHECK(MissionSignal(guard).firstBlock);
    CHECK(AllPending(guard));
    CHECK(guard.PendingUnalert() == np::kUnknownTerritory);
}

// Exit a mission, quit before the safehouse saves, start the game again, play a
// campaign mission from the main menu, then go to the safehouse.
TEST_CASE("restored protection: kept through a campaign mission until the safehouse") {
    ExitGuard guard;
    guard.RestoreSafehouse(SicboIndex(), np::AlertedAtStart::No, true);

    // Loads and plays a scene, classified by its type and resource as the mod does.
    const auto play = [&](std::string_view p_Type, std::string_view p_Scene, int64_t p_NowMs) {
        guard.OnSceneCleared();
        guard.OnSceneLoad();
        return guard.OnScenePlaying(
            np::PlayingSceneOf(np::IsSafehouseScene(p_Scene), np::IsFreelancerMission(p_Type, p_Scene)), p_NowMs);
    };
    constexpr std::string_view kMainMenu = "assembly:/_PRO/Scenes/Frontend/MainMenu.entity";

    CHECK(play("", kMainMenu, 0) == ExitGuard::PlayingEffect::None);
    CHECK(play("mission", "assembly:/_PRO/Scenes/Missions/Paris/_Scene_FashionShowHit_01.entity", 1'000) ==
          ExitGuard::PlayingEffect::None);
    CHECK(play("", kMainMenu, 2'000) == ExitGuard::PlayingEffect::None);
    CHECK(play("evergreen", "assembly:/_pro/scenes/missions/snug/scene_vanilla.entity", 3'000) ==
          ExitGuard::PlayingEffect::SafehousePlaying);

    CHECK(SafehouseSignal(guard, BlockPair::SafehousePick).block);
    CHECK(SafehouseSignal(guard, BlockPair::SafehouseAlertSwitch).block);
    CHECK(SafehouseSignal(guard, BlockPair::SafehouseCampaign).block);
    CHECK(guard.KeepPlayable());
    CHECK(guard.TakeUnalert(3'000 + np::kUnalertDelayMs) == SicboIndex());

    // A Freelancer mission still ends it.
    guard.RestoreSafehouse(SicboIndex(), np::AlertedAtStart::No, true);
    CHECK(play("evergreen", "assembly:/_pro/scenes/missions/paris/scene_peacock_mild_craps.entity", 4'000) ==
          ExitGuard::PlayingEffect::FlagsCleared);
}

// The same with no game restart in between.
TEST_CASE("safehouse: an exit's protection is kept through a campaign mission") {
    ExitGuard guard;
    ExitAfterBlock(guard);

    CHECK(guard.OnScenePlaying(PlayingScene::Other, 0) == ExitGuard::PlayingEffect::None);
    CHECK(AllPending(guard));
    CHECK(guard.OnScenePlaying(PlayingScene::Safehouse, 0) == ExitGuard::PlayingEffect::SafehousePlaying);
    CHECK(SafehouseSignal(guard, BlockPair::SafehousePick).block);

    // It still lasts one visit.
    CHECK(guard.OnSafehouseCleared());
    CHECK(guard.OnScenePlaying(PlayingScene::Safehouse, 0) == ExitGuard::PlayingEffect::None);
    CHECK_FALSE(SafehouseSignal(guard, BlockPair::SafehousePick).block);
}

TEST_CASE("restored protection: cleared when a Freelancer mission plays") {
    ExitGuard guard;
    guard.RestoreSafehouse(SicboIndex());
    CHECK(guard.OnScenePlaying(PlayingScene::FreelancerMission, 0) == ExitGuard::PlayingEffect::FlagsCleared);
    CHECK_FALSE(guard.AnySafehousePending());
    CHECK(guard.PendingUnalert() == np::kNoUnalert);
}

// After a showdown's exit the protected visit's "IfCurrentFailedIsHigher" says
// GetFalse, no pick runs and no CpdSet with CampaignTotalFailed comes, so
// without this the file would protect the first visit of every game start.
// "Not higher" ends it.
TEST_CASE("pending exit: ended by the failed check saying not higher") {
    CHECK(np::IsFailedCheckNotHigher(kFailedIsHigher, Crc("GetFalse")));
    CHECK_FALSE(np::IsFailedCheckNotHigher(kFailedIsHigher, Crc("GetTrue")));
    CHECK_FALSE(np::IsFailedCheckNotHigher(kFailedIsHigher, Crc("GetValue")));
    CHECK_FALSE(np::IsFailedCheckNotHigher(kNewAlertCheck, Crc("GetFalse")));

    // File pending, in the protected visit, no pick blocked, nothing queued,
    // no campaign-failed check blocked, no un-alert to run (a showdown).
    const np::FailedCheckInputs ends {
        .filePending = true,
        .inProtectedVisit = true,
        .pickBlocked = false,
        .queuedIncrements = 0,
        .campaignCheckBlocked = false,
        .unalertPending = false,
    };
    CHECK(np::FailedCheckEndsPendingExit(ends));

    // ends with one field changed.
    const auto with = [&](auto p_Change) {
        np::FailedCheckInputs inputs = ends;
        p_Change(inputs);
        return np::FailedCheckEndsPendingExit(inputs);
    };
    CHECK_FALSE(with([](auto& i) { i.filePending = false; }));         // no file
    CHECK_FALSE(with([](auto& i) { i.inProtectedVisit = false; }));    // not the protected visit
    CHECK_FALSE(with([](auto& i) { i.pickBlocked = true; }));          // a pick was blocked
    CHECK_FALSE(with([](auto& i) { i.queuedIncrements = 1; }));        // an increment to save
    CHECK_FALSE(with([](auto& i) { i.campaignCheckBlocked = true; })); // campaign check blocked
    CHECK_FALSE(with([](auto& i) { i.unalertPending = true; }));       // un-alert still to run
}

// The showdown visit as the guard sees it: restored from the file (no
// un-alert), the safehouse plays, nothing blocked, then GetFalse.
TEST_CASE("pending exit: a showdown visit ends at the failed check") {
    ExitGuard guard;
    guard.RestoreSafehouse(np::kNoUnalert);
    CHECK(guard.OnScenePlaying(PlayingScene::Safehouse, 1'000) == ExitGuard::PlayingEffect::SafehousePlaying);

    CHECK(np::FailedCheckEndsPendingExit({
        .filePending = true,
        .inProtectedVisit = guard.InSafehouseVisit(),
        .pickBlocked = guard.SafehouseBlocked(BlockPair::SafehousePick),
        .queuedIncrements = guard.QueuedIncrements(),
        .campaignCheckBlocked = guard.SafehouseBlocked(BlockPair::SafehouseCampaign),
        .unalertPending = guard.PendingUnalert() != np::kNoUnalert,
    }));

    // A mild exit's visit: the pick and the campaign check were blocked and
    // the un-alert is pending; a CpdSet must save it instead.
    ExitGuard mild;
    mild.RestoreSafehouse(SicboIndex());
    mild.OnScenePlaying(PlayingScene::Safehouse, 1'000);
    SafehouseSignal(mild, BlockPair::SafehouseCampaign);
    SafehouseSignal(mild, BlockPair::SafehousePick);
    CHECK_FALSE(np::FailedCheckEndsPendingExit({
        .filePending = true,
        .inProtectedVisit = mild.InSafehouseVisit(),
        .pickBlocked = mild.SafehouseBlocked(BlockPair::SafehousePick),
        .queuedIncrements = mild.QueuedIncrements(),
        .campaignCheckBlocked = mild.SafehouseBlocked(BlockPair::SafehouseCampaign),
        .unalertPending = mild.PendingUnalert() != np::kNoUnalert,
    }));
}

// The progress helper's MissionEnded is blocked only while the exit is armed
// (in time) or blocking, in a regular mission of a known territory.
TEST_CASE("keep playable: MissionEnded is blocked while the exit runs") {
    constexpr uint64_t kSender = 0xb25367ef93c13baa;
    const uint32_t kReceived = Crc("EventReceived");
    const int sicbo = SicboIndex();

    CHECK(np::IsMissionEndedSignal(kSender, kReceived));
    CHECK_FALSE(np::IsMissionEndedSignal(kSender, Crc("Out")));
    CHECK_FALSE(np::IsMissionEndedSignal(0x7ac9b50e78c072ee, kReceived)); // the failure chain's own receiver

    CHECK(np::ShouldBlockMissionEnded(true, sicbo, ExitState::Blocking, false, kSender, kReceived));
    CHECK(np::ShouldBlockMissionEnded(true, sicbo, ExitState::Armed, true, kSender, kReceived));

    CHECK_FALSE(np::ShouldBlockMissionEnded(false, sicbo, ExitState::Blocking, false, kSender, kReceived));
    CHECK_FALSE(np::ShouldBlockMissionEnded(true, sicbo, ExitState::Armed, false, kSender, kReceived));
    CHECK_FALSE(np::ShouldBlockMissionEnded(true, sicbo, ExitState::Idle, true, kSender, kReceived));
    // A showdown and an unknown territory are left alone.
    CHECK_FALSE(np::ShouldBlockMissionEnded(true, np::kNoUnalert, ExitState::Blocking, false, kSender, kReceived));
    CHECK_FALSE(
        np::ShouldBlockMissionEnded(true, np::kUnknownTerritory, ExitState::Blocking, false, kSender, kReceived));
    CHECK_FALSE(np::ShouldBlockMissionEnded(true, sicbo, ExitState::Blocking, false, kSender, Crc("Out")));
}

// The first block keeps a regular mission of a known territory playable
// (always on); the pick still queues its increment (the caller holds it).
TEST_CASE("keep playable: decided at the first block") {
    ExitGuard guard;
    CHECK_FALSE(guard.KeepPlayable());

    // Mild Sicbo, a player's exit: kept.
    guard.SetMissionTerritory(SicboIndex());
    CHECK(guard.MissionTerritory() == SicboIndex());
    guard.Arm(0);
    CHECK_FALSE(guard.KeepPlayable()); // decided at the first block, not at arming
    CHECK(MissionSignal(guard).firstBlock);
    CHECK(guard.KeepPlayable());
    guard.OnSceneCleared();
    guard.OnSceneLoad();

    guard.OnScenePlaying(PlayingScene::Safehouse, 0);
    CHECK(SafehouseSignal(guard).queuedIncrement);
    CHECK(guard.QueuedIncrements() == 1);
    guard.OnSafehouseCleared();
    guard.TakeIncrements();

    // A showdown or an unknown territory: not kept.
    for (const int territory : {np::kNoUnalert, np::kUnknownTerritory}) {
        CAPTURE(territory);
        guard.SetMissionTerritory(territory);
        guard.Arm(0);
        CHECK(MissionSignal(guard).firstBlock);
        CHECK_FALSE(guard.KeepPlayable());
        guard.OnSceneCleared();
        guard.OnSceneLoad();
    }

    // Restored from the pending-exit file.
    guard.RestoreSafehouse(SicboIndex(), np::AlertedAtStart::No, true);
    CHECK(guard.KeepPlayable());
    guard.RestoreSafehouse(SicboIndex());
    CHECK_FALSE(guard.KeepPlayable());
}

TEST_CASE("keep playable: increments are held until the clear") {
    using np::KeepPlayableOutcome;
    CHECK(np::HoldIncrements(true, KeepPlayableOutcome::Pending));

    for (const auto outcome :
         {KeepPlayableOutcome::None, KeepPlayableOutcome::SetInMemory, KeepPlayableOutcome::Confirmed,
          KeepPlayableOutcome::NotFailed, KeepPlayableOutcome::UnknownTerritory, KeepPlayableOutcome::Showdown,
          KeepPlayableOutcome::NotFound, KeepPlayableOutcome::NoEffect, KeepPlayableOutcome::Dropped}) {
        CAPTURE(static_cast<int>(outcome));
        CHECK_FALSE(np::HoldIncrements(true, outcome));
        CHECK_FALSE(np::HoldIncrements(false, outcome));
    }

    CHECK_FALSE(np::HoldIncrements(false, KeepPlayableOutcome::Pending));
}

TEST_CASE("pending exit: keep_playable round-trips") {
    np::PendingExit s_Exit;
    s_Exit.writtenUnix = 7;
    s_Exit.scene = "s";
    s_Exit.unalert = SicboIndex();
    CHECK_FALSE(s_Exit.keepPlayable);
    CHECK(np::FormatPendingExit(s_Exit).find("keep_playable=no\n") != std::string::npos);
    CHECK_FALSE(np::ParsePendingExit(np::FormatPendingExit(s_Exit))->keepPlayable);

    s_Exit.keepPlayable = true;
    CHECK(np::FormatPendingExit(s_Exit).find("keep_playable=yes\n") != std::string::npos);
    const auto s_Back = np::ParsePendingExit(np::FormatPendingExit(s_Exit));
    REQUIRE(s_Back.has_value());
    CHECK(s_Back->keepPlayable);
    CHECK(s_Back->unalert == SicboIndex());

    // An older file (without it), or any other value: not kept.
    CHECK_FALSE(np::ParsePendingExit("version=1\nwritten=1\nscene=s\nunalert=Sicbo\n")->keepPlayable);
    CHECK_FALSE(np::ParsePendingExit("version=1\nwritten=1\nscene=s\nkeep_playable=maybe\n")->keepPlayable);
    CHECK(np::ParsePendingExit("version=1\nwritten=1\nscene=s\n keep_playable = yes \r\n")->keepPlayable);
}

// 47's death armed the guard for a restart (auto_restart_on_death). The
// mission is kept playable as after any exit, and the safehouse bits survive
// the restarted mission reaching playing, so the visit after it is protected.
TEST_CASE("death restart: keeps the protection through the restarted mission") {
    ExitGuard guard;
    guard.SetMissionTerritory(SicboIndex());

    CHECK(guard.Arm(0, true));
    CHECK_FALSE(guard.ForRestart()); // set at the first block
    CHECK(MissionSignal(guard).firstBlock);
    CHECK(guard.ForRestart());
    CHECK(guard.KeepPlayable());
    CHECK(guard.PendingUnalert() == SicboIndex());
    CHECK(AllPending(guard));

    // The campaign step's signal is blocked while blocking.
    constexpr uint64_t kSender = 0xb25367ef93c13baa;
    CHECK(np::ShouldBlockMissionEnded(true, guard.MissionTerritory(), guard.GetStatus().state, false, kSender,
                                      Crc("EventReceived")));

    // The restart clears the scene and plays it again with no scene load in
    // between. The guard blocks through the teardown and only until the
    // restarted mission plays; the bits are kept.
    CHECK(guard.OnSceneCleared() == DisarmReason::None);
    CHECK(guard.GetStatus().state == ExitState::Blocking);
    CHECK(guard.OnMissionPlaying() == DisarmReason::Restarted);
    CHECK(guard.GetStatus().state == ExitState::Idle);
    CHECK(guard.OnScenePlaying(PlayingScene::FreelancerMission, 0) == ExitGuard::PlayingEffect::KeptForRestart);
    CHECK(AllPending(guard));
    CHECK(guard.PendingUnalert() == SicboIndex());
    // A second mission scene (a second restart) keeps them too.
    CHECK(guard.OnMissionPlaying() == DisarmReason::None);
    CHECK(guard.OnScenePlaying(PlayingScene::FreelancerMission, 0) == ExitGuard::PlayingEffect::KeptForRestart);

    // The replay's win is not blocked: its campaign step and the end's
    // inventory signal run.
    CHECK_FALSE(np::ShouldBlockMissionEnded(true, guard.MissionTerritory(), guard.GetStatus().state, false, kSender,
                                            Crc("EventReceived")));
    CHECK_FALSE(MissionSignal(guard, BlockPair::ClearInventory).block);
    CHECK(AllPending(guard));

    // The replay is won; the next safehouse visit is protected as after an exit.
    CHECK(guard.OnScenePlaying(PlayingScene::Safehouse, 0) == ExitGuard::PlayingEffect::SafehousePlaying);
    CHECK(SafehouseSignal(guard).block);
    CHECK(guard.QueuedIncrements() == 1); // held by the caller (keep playable), dropped once the mark is cleared
    CHECK(guard.TakeUnalert(np::kUnalertDelayMs) == SicboIndex());

    // The safehouse clear ends it, and the restart mark with it.
    CHECK(guard.OnSafehouseCleared());
    CHECK_FALSE(guard.ForRestart());
    CHECK_FALSE(guard.AnySafehousePending());
    guard.TakeIncrements();
}

// The restarted attempt is a normal attempt: only the death's own failure is
// protected. If the replay fails on its own (the failure gate runs with the
// guard idle), that failure counts as in vanilla: the restart's safehouse
// protection is dropped, so the next visit's pick and the failure mark run.
TEST_CASE("death restart: the protection is dropped when the replay fails") {
    ExitGuard guard;
    guard.SetMissionTerritory(SicboIndex());
    guard.Arm(0, true);
    CHECK(MissionSignal(guard).firstBlock);
    guard.OnSceneCleared();
    CHECK(guard.OnMissionPlaying() == DisarmReason::Restarted);
    guard.OnScenePlaying(PlayingScene::FreelancerMission, 0);

    // Signals that also run at a win (or alongside the gate) drop nothing.
    for (const BlockPair s_Pair :
         {BlockPair::PipeOut, BlockPair::ClearInventory, BlockPair::FailureReceiver, BlockPair::TransientClear}) {
        const ExitGuard::Decision s_Decision = MissionSignal(guard, s_Pair, 1'000);
        CHECK_FALSE(s_Decision.block);
        CHECK_FALSE(s_Decision.restartProtectionDropped);
        CHECK(AllPending(guard));
    }

    // Outside a mission the gate drops nothing either.
    CHECK_FALSE(guard.OnSignal(BlockPair::GateOut, false, false, 1'000).restartProtectionDropped);
    CHECK(AllPending(guard));

    // The replay's own failure: not blocked, and the protection is dropped once.
    const ExitGuard::Decision s_Failure = MissionSignal(guard, BlockPair::GateOut, 1'000);
    CHECK_FALSE(s_Failure.block);
    CHECK(s_Failure.restartProtectionDropped);
    CHECK_FALSE(guard.AnySafehousePending());
    CHECK_FALSE(guard.ForRestart());
    CHECK(guard.PendingUnalert() == np::kNoUnalert);
    CHECK_FALSE(MissionSignal(guard, BlockPair::GateOut, 1'000).restartProtectionDropped);

    // The next safehouse runs as in vanilla.
    CHECK(guard.OnScenePlaying(PlayingScene::Safehouse, 0) == ExitGuard::PlayingEffect::None);
    CHECK_FALSE(SafehouseSignal(guard).block);
    CHECK(guard.QueuedIncrements() == 0);
}

// A second death in the replay is protected again (the guard is armed for it
// before its gate runs); the protection is not dropped.
TEST_CASE("death restart: a second death is protected again") {
    ExitGuard guard;
    guard.SetMissionTerritory(SicboIndex());
    guard.Arm(0, true);
    MissionSignal(guard);
    guard.OnSceneCleared();
    guard.OnMissionPlaying();
    guard.OnScenePlaying(PlayingScene::FreelancerMission, 0);

    CHECK(guard.Arm(5'000, true));
    const ExitGuard::Decision s_Second = MissionSignal(guard, BlockPair::GateOut, 5'000);
    CHECK(s_Second.block);
    CHECK(s_Second.firstBlock);
    CHECK_FALSE(s_Second.restartProtectionDropped);
    CHECK(guard.ForRestart());
    CHECK(AllPending(guard));
}

// The gate past an expired arm window is not blocked: unprotected, so a
// death-restart protection is dropped too.
TEST_CASE("death restart: an unblocked gate past the window drops the protection") {
    ExitGuard guard;
    guard.SetMissionTerritory(SicboIndex());
    guard.Arm(0, true);
    MissionSignal(guard);
    guard.OnSceneCleared();
    guard.OnMissionPlaying();

    guard.Arm(0); // the player's arm, whose window runs out
    const ExitGuard::Decision s_Late = MissionSignal(guard, BlockPair::GateOut, ExitGuard::kArmWindowMs + 1);
    CHECK_FALSE(s_Late.block);
    CHECK(s_Late.restartProtectionDropped);
    CHECK_FALSE(guard.AnySafehousePending());
}

// A player's exit's bits are never dropped by a gate (they end when a
// Freelancer mission plays): only a death restart's.
TEST_CASE("exit guard: an unblocked gate leaves an exit's safehouse bits") {
    ExitGuard guard;
    guard.SetMissionTerritory(SicboIndex());
    ExitAfterBlock(guard);
    CHECK_FALSE(guard.ForRestart());
    const ExitGuard::Decision s_Gate = MissionSignal(guard, BlockPair::GateOut, 0);
    CHECK_FALSE(s_Gate.block);
    CHECK_FALSE(s_Gate.restartProtectionDropped);
    CHECK(AllPending(guard));
}

// A Freelancer mission reaching playing ends Blocking only (a restart's
// teardown is over); Armed and Idle are left alone, and a normal exit is long
// Idle by then.
TEST_CASE("exit guard: a mission reaching playing ends blocking only") {
    ExitGuard guard;
    CHECK(guard.OnMissionPlaying() == DisarmReason::None);

    guard.Arm(0);
    CHECK(guard.OnMissionPlaying() == DisarmReason::None);
    CHECK(guard.GetStatus().state == ExitState::Armed);

    MissionSignal(guard);
    CHECK(guard.OnMissionPlaying() == DisarmReason::Restarted);
    CHECK(guard.GetStatus().reason == DisarmReason::Restarted);
    CHECK_FALSE(np::DisarmReasonText(DisarmReason::Restarted).empty());

    // An exit: the next scene load disarms it first.
    ExitGuard exit;
    ExitAfterBlock(exit);
    CHECK(exit.GetStatus().reason == DisarmReason::MissionLeft);
    CHECK(exit.OnMissionPlaying() == DisarmReason::None);
}

// A death restart whose RestartLevel reloads the same mission's scene behaves
// as a restart with no load. The guard blocks through the load and ends as
// Restarted (not MissionLeft) when the restarted mission plays, keeping the
// safehouse bits.
TEST_CASE("death restart: a reload keeps blocking until playing") {
    ExitGuard guard;
    guard.SetMissionTerritory(SicboIndex());
    guard.Arm(0, true);
    CHECK(MissionSignal(guard).firstBlock);
    CHECK(guard.OnSceneCleared() == DisarmReason::None);

    CHECK(guard.OnRestartSceneLoad() == DisarmReason::None);
    CHECK(guard.GetStatus().state == ExitState::Blocking);
    guard.SetMissionTerritory(SicboIndex()); // the caller does this at every mission load
    // Still blocking the penalty pins while the restarted mission loads, as
    // through a restart with no load.
    CHECK(MissionSignal(guard, BlockPair::ClearInventory, 10 * ExitGuard::kArmWindowMs).block);

    CHECK(guard.OnMissionPlaying() == DisarmReason::Restarted);
    CHECK(guard.GetStatus().reason == DisarmReason::Restarted);
    CHECK(guard.OnScenePlaying(PlayingScene::FreelancerMission, 0) == ExitGuard::PlayingEffect::KeptForRestart);
    CHECK(guard.ForRestart());
    CHECK(AllPending(guard));
    CHECK(guard.PendingUnalert() == SicboIndex());

    // Armed (nothing blocked yet): the reload disarms it as a scene change.
    ExitGuard armed;
    armed.Arm(0, true);
    CHECK(armed.OnRestartSceneLoad() == DisarmReason::SceneChanged);
    CHECK(armed.GetStatus().state == ExitState::Idle);

    // Idle: nothing.
    ExitGuard idle;
    CHECK(idle.OnRestartSceneLoad() == DisarmReason::None);

    // Any other load still means the mission was left.
    ExitGuard left;
    left.SetMissionTerritory(SicboIndex());
    left.Arm(0, true);
    MissionSignal(left);
    left.OnSceneCleared();
    CHECK(left.OnSceneLoad() == DisarmReason::MissionLeft);
    CHECK(left.OnMissionPlaying() == DisarmReason::None);
    left.OnSafehouseCleared();
}

TEST_CASE("death restart: the mark does not leak into a player's exit") {
    ExitGuard guard;
    guard.SetMissionTerritory(SicboIndex());
    guard.Arm(0, true);
    MissionSignal(guard);
    guard.OnSceneCleared();
    guard.OnSceneLoad();

    // In the restarted mission the player arms the exit: a normal exit again.
    guard.SetMissionTerritory(SicboIndex());
    CHECK(guard.Arm(0));
    CHECK(MissionSignal(guard).firstBlock);
    CHECK_FALSE(guard.ForRestart());
    CHECK(guard.KeepPlayable()); // a player's exit from a regular mission is kept playable too
    guard.OnSceneCleared();
    guard.OnSceneLoad();
    CHECK(guard.OnScenePlaying(PlayingScene::FreelancerMission, 0) == ExitGuard::PlayingEffect::FlagsCleared);
}

TEST_CASE("death restart: a showdown is not kept playable") {
    ExitGuard guard;
    guard.SetMissionTerritory(np::kNoUnalert);
    guard.Arm(0, true);
    CHECK(MissionSignal(guard).firstBlock);
    CHECK_FALSE(guard.KeepPlayable());
    CHECK(guard.ForRestart());
}

TEST_CASE("pending exit: death_restart round-trips and restores") {
    np::PendingExit s_Exit;
    s_Exit.writtenUnix = 7;
    s_Exit.scene = "s";
    s_Exit.unalert = SicboIndex();
    CHECK_FALSE(s_Exit.deathRestart);
    CHECK(np::FormatPendingExit(s_Exit).find("death_restart=no\n") != std::string::npos);
    CHECK_FALSE(np::ParsePendingExit(np::FormatPendingExit(s_Exit))->deathRestart);

    s_Exit.deathRestart = true;
    s_Exit.keepPlayable = true;
    CHECK(np::FormatPendingExit(s_Exit).find("death_restart=yes\n") != std::string::npos);
    const auto s_Back = np::ParsePendingExit(np::FormatPendingExit(s_Exit));
    REQUIRE(s_Back.has_value());
    CHECK(s_Back->deathRestart);
    CHECK(s_Back->keepPlayable);

    // An older file (without it): an exit's.
    CHECK_FALSE(np::ParsePendingExit("version=1\nwritten=1\nscene=s\nunalert=Sicbo\n")->deathRestart);

    // Restored: the restarted mission keeps the bits.
    ExitGuard guard;
    guard.RestoreSafehouse(SicboIndex(), np::AlertedAtStart::No, true, true);
    CHECK(guard.ForRestart());
    CHECK(guard.OnScenePlaying(PlayingScene::FreelancerMission, 0) == ExitGuard::PlayingEffect::KeptForRestart);
    guard.RestoreSafehouse(SicboIndex(), np::AlertedAtStart::No, true);
    CHECK_FALSE(guard.ForRestart());
    CHECK(guard.OnScenePlaying(PlayingScene::FreelancerMission, 0) == ExitGuard::PlayingEffect::FlagsCleared);
}

// The restarted mission's CpdSet saved the death's failure mark cleared
// (np::RestartMarkSavedCleared): the next safehouse visit has nothing to
// protect, so a death restart's bits go, once. A player's exit's bits and the
// protected visit itself are left alone.
TEST_CASE("death restart: the protection is dropped when the mark is saved cleared") {
    ExitGuard guard;
    guard.SetMissionTerritory(SicboIndex());
    guard.Arm(0, true);
    CHECK(MissionSignal(guard).firstBlock);
    guard.OnSceneCleared();
    CHECK(guard.OnMissionPlaying() == DisarmReason::Restarted);
    CHECK(guard.OnScenePlaying(PlayingScene::FreelancerMission, 0) == ExitGuard::PlayingEffect::KeptForRestart);

    CHECK(guard.DropRestartProtection());
    CHECK_FALSE(guard.AnySafehousePending());
    CHECK_FALSE(guard.ForRestart());
    CHECK(guard.PendingUnalert() == np::kNoUnalert);
    CHECK_FALSE(guard.DropRestartProtection());

    // The next safehouse runs as in vanilla.
    CHECK(guard.OnScenePlaying(PlayingScene::Safehouse, 0) == ExitGuard::PlayingEffect::None);
    CHECK_FALSE(SafehouseSignal(guard).block);

    SUBCASE("a player's exit: kept") {
        ExitGuard exit;
        exit.SetMissionTerritory(SicboIndex());
        ExitAfterBlock(exit);
        CHECK_FALSE(exit.DropRestartProtection());
        CHECK(AllPending(exit));
    }

    SUBCASE("in the protected safehouse visit: kept (that visit decides)") {
        ExitGuard visit;
        visit.SetMissionTerritory(SicboIndex());
        visit.Arm(0, true);
        MissionSignal(visit);
        visit.OnSceneCleared();
        visit.OnMissionPlaying();
        visit.OnScenePlaying(PlayingScene::FreelancerMission, 0);
        CHECK(visit.OnScenePlaying(PlayingScene::Safehouse, 0) == ExitGuard::PlayingEffect::SafehousePlaying);
        CHECK_FALSE(visit.DropRestartProtection());
        CHECK(AllPending(visit));
    }

    SUBCASE("nothing set: nothing to drop") {
        ExitGuard idle;
        CHECK_FALSE(idle.DropRestartProtection());
    }
}
