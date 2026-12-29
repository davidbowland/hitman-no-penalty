#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string_view>

#include "EntityIds.h"
#include "Pins.h"
#include "Territory.h"

namespace np {

// A blocked (entity, output pin) pair. The first five are mission-side
// (evergreen_setup.brick); the last three are in the safehouse
// (snug/mission_vanilla.brick).
enum class BlockPair : uint8_t {
    None,
    GateOut,              // f0ce376ff54b97a4 Out: the failure SignalGate into "Adjust Money on abort" (merces)
    PipeOut,              // 6e5496464a2f1395 Out: "SignalPipe_Void_01" into "Adjust Money on abort" (merces)
    ClearInventory,       // 992b01037eac0d76 EventReceived: "Clear inventory items" (carried gear)
    FailureReceiver,      // 92e43c6ca63a4627 EventReceived: "EventChannelReceiver_Failure" into "ValueBool_Set"
                          // 6ba3ea687053e568, which likely sets the "Mission_Failed" flag (not the saved
                          // Mild<Loc>_MissionFailed mark; see FailedRecord). Never starts Blocking.
    TransientClear,       // 0da5e5ea6fe98f94 EventReceived: "Clear transient items" into "Transient items" Clear
                          // (the Freelancer tools, Tools.h). Never starts Blocking.
    SafehousePick,        // 1d2c6b9eed75a007 Out ("Pick Once"), c7f8c5a4958d0d2f Out01 and Out02 ("Pick Twice"):
                          // the only connections into "RandomSelector" Pick, which alerts the picked mission
                          // and counts the failure (OnPickDone -> Inc_CampaignTotalFailed). Each blocked pick
                          // event queues one increment the mod sends in its place (PickCountsFailure).
    SafehouseAlertSwitch, // 7c6f54a0ce484273 Output1 and Output2: "ProbabilitySwitch 4", into the
                          // Helper_Evergreen_SetAlerted_<Location> entities (reached from "Repick" and "Set New
                          // Alerted", not from the selector). A backup; queues no increment.
    SafehouseCampaign,    // b99a6126caf18f41 OnTrue: "CheckCampaignFail" into the campaign reset
};

inline constexpr size_t kMissionBlockPairs = 5;
inline constexpr size_t kSafehouseBlockPairs = 3;

// The pair an output pin signal is, or None when it is never blocked.
// Pin hook, every watched output pin; allocation-free.
BlockPair BlockedPair(uint64_t p_EntityId, uint32_t p_PinId);

// Whether a blocked pick pin counts a failure in vanilla, so its block queues
// one increment: "Pick Once" Out and "Pick Twice" Out01. "Pick Twice" Out02
// counts none; vanilla increments CampaignTotalFailed once per "Pick Twice".
// Pin hook; allocation-free.
bool PickCountsFailure(uint64_t p_EntityId, uint32_t p_PinId);

// GateOut through TransientClear.
bool IsMissionPair(BlockPair p_Pair);

// SafehousePick, SafehouseAlertSwitch or SafehouseCampaign.
bool IsSafehousePair(BlockPair p_Pair);

// The scene resource (any case) is the Freelancer safehouse (under /snug/).
bool IsSafehouseScene(std::string_view p_SceneResource);

// The scene resource (any case) is a front-end scene such as the main menu
// (under /frontend/).
bool IsFrontendScene(std::string_view p_SceneResource);

// The pin id with its two 16-bit halves swapped. The failed counter
// (kIncCampaignTotalFailed, "Inc_CampaignTotalFailed") signals output
// SwapPinHalves(kIncrementPin) right after each increment, likely an echo of
// its input; the mod uses it to confirm a sent increment.
constexpr uint32_t SwapPinHalves(uint32_t p_PinId) {
    return (p_PinId << 16) | (p_PinId >> 16);
}

enum class ExitState : uint8_t { Idle, Armed, Blocking };

// The output pin signal is kPauseExitSender's EventReceived
// ("EventChannelReceiver_void_02" in evergreen_setup.brick, into the failure
// chain's "VoidSignalOnce_Simple"). It is the pause-menu exit's first pin,
// before the rest of the failure chain and ExitToMenu; the chain's other
// senders ("AlertedFailed", "HotFailed", ...) are not the exit's.
bool IsPauseExitSignal(uint64_t p_EntityId, uint32_t p_PinId);

// Whether an output pin signal arms the exit guard by itself (setting
// auto_arm_exit, p_Enabled): the pause menu's exit (IsPauseExitSignal) in a
// Freelancer mission that has finished loading (p_InLoadedMission), while the
// guard is not Blocking. Called before the signal runs, so the failure chain
// it starts sees the guard armed.
bool ShouldAutoArm(bool p_Enabled, bool p_InLoadedMission, ExitState p_State, uint64_t p_EntityId, uint32_t p_PinId);

enum class DisarmReason : uint8_t {
    None,         // never armed, or armed again
    TimedOut,     // armed and no penalty signal within the window
    SceneChanged, // armed and the scene changed with no penalty signal blocked
    MissionLeft,  // penalty signals were blocked, then the next scene loaded (other than a death
                  // restart's reload of its mission, OnRestartSceneLoad)
    ModUnload,    // the mod unloaded while Armed or Blocking
    Restarted,    // penalty signals were blocked, then a Freelancer mission reached playing with no
                  // scene load in between (or only a death restart's reload): the restart's teardown is over
};

// What the log says after "disarmed (...)".
std::string_view DisarmReasonText(DisarmReason p_Reason);

// A pending un-alert (TakeUnalert) is kNoUnalert, kUnknownTerritory (the
// mission's territory is not in the table) or an index into np::Territories().
inline constexpr int kNoUnalert = -2;
inline constexpr int kUnknownTerritory = -1;

// The un-alert's tracked outcome as an exit records it.
constexpr UnalertOutcome UnalertOutcomeFor(int p_Unalert) {
    return p_Unalert == kNoUnalert          ? UnalertOutcome::None
           : p_Unalert == kUnknownTerritory ? UnalertOutcome::UnknownTerritory
                                            : UnalertOutcome::Pending;
}

// What became of keeping the exited mission playable, for the increment hold
// and the log. In the protected safehouse visit, right after the un-alert, the
// exited territory's failed CPD bool ("<Code> Is Failed", saved as
// Mild<Code>_MissionFailed) is written false. The failed-count increments
// queued by the blocked pick are held until then: dropped if the write took (a
// mission no longer failed is not counted), sent if it did not.
enum class KeepPlayableOutcome : uint8_t {
    None,             // no exit, or the exited mission was not a regular one of a known territory
    Pending,          // waiting for the protected safehouse visit
    SetInMemory,      // the failed CPD bool read back false; not yet seen in a CpdSet
    Confirmed,        // a later CpdSet has Mild<Code>_MissionFailed false
    NotFailed,        // it already read false: nothing written
    UnknownTerritory, // the mission's territory is not in the table: left failed
    Showdown,         // a showdown: no known way to clear its _MissionFailed mark, left failed
    NotFound,         // the proxy, its reference or the CPD bool's value was not found (or a fault)
    NoEffect,         // still failed after the write
    Dropped,          // the visit ended (or the game quit) before it ran
};

// Whether the queued failed-count increments are held back: the exit keeps
// the mission playable and its failure is not cleared yet.
bool HoldIncrements(bool p_KeepPlayable, KeepPlayableOutcome p_Outcome);

// The un-alert runs at least this long after the protected safehouse reached
// playing, once its own start-up logic (the pick) has run.
inline constexpr int64_t kUnalertDelayMs = 1'000;

// The kind of scene that reached playing, for ExitGuard::OnScenePlaying.
enum class PlayingScene : uint8_t {
    Safehouse,
    FreelancerMission,
    Other, // the main menu, or a mission outside Freelancer (campaign, contracts, ...)
};

// The kind of the loaded scene, from IsSafehouseScene and IsFreelancerMission.
PlayingScene PlayingSceneOf(bool p_IsSafehouse, bool p_IsFreelancerMission);

// The penalty-free exit. Once armed, it blocks the mission-side BlockPairs
// through the mission's teardown, then the safehouse pairs for the whole next
// safehouse scene. Each blocked pick event queues one failed-count increment
// (TakeIncrements) for the caller to send in the pick's place. The first block
// records the exited mission's territory as a pending un-alert, which
// TakeUnalert hands out once during the protected safehouse visit.
//
//   Idle/Armed -> Armed  Arm; ignored while Blocking
//   Armed -> Blocking    first mission-side signal before the deadline, except
//                        FailureReceiver and TransientClear (they also fire on
//                        genuine failures); sets all safehouse bits
//   Armed -> Idle        ExpireArm (TimedOut); OnSceneCleared, OnSceneLoad or
//                        OnRestartSceneLoad (SceneChanged); Unload
//   Blocking -> Idle     OnSceneLoad (MissionLeft); OnMissionPlaying (Restarted);
//                        Unload. Blocking survives OnSceneCleared and
//                        OnRestartSceneLoad, since the teardown still signals.
//
// Armed past its deadline blocks nothing. The safehouse bits survive scene
// changes and their own blocks; they are cleared (with the pending un-alert)
// by OnSafehouseCleared, by a Freelancer mission reaching playing (unless
// ForRestart), by the failure gate running unblocked while ForRestart, by
// DropRestartProtection, and by Unload.
//
// Thread-safe. The pin hooks (any thread) call OnSignal, Arm and the status
// reads (GetStatus, MissionTerritory, RemainingMs, AnySafehousePending,
// GetFirstBlockRecord, and the pending exit's InSafehouseVisit,
// SafehouseBlocked, QueuedIncrements and PendingUnalert); the scene hooks,
// frame update and overlay call the rest. All state is guarded by m_Mutex except m_Status and m_SafehousePending,
// atomics written under the lock and read without it by GetStatus,
// SafehousePending and AnySafehousePending, which the pin hook may call for any
// pin. OnSignal locks only for a pair that can block in the current scene.
// Times are steady-clock milliseconds.
class ExitGuard {
public:
    static constexpr int64_t kArmWindowMs = 60'000;

    struct Status {
        ExitState state = ExitState::Idle;
        DisarmReason reason = DisarmReason::None; // why it last went Idle
    };

    struct Decision {
        bool block = false;           // return early from the pin signal
        bool firstBlock = false;      // Armed -> Blocking (the safehouse bits were set)
        bool firstOfPair = false;     // this pair's first block since arming (log it)
        uint32_t count = 0;           // mission-side blocks since arming, this one included (0 for safehouse pairs)
        bool queuedIncrement = false; // a blocked pick that queued a failed-count increment
        // The failure gate ran unblocked in a mission while the safehouse bits
        // were a death restart's (ForRestart): the replay failed on its own, so
        // this call cleared them (and the pending un-alert). Once per drop.
        bool restartProtectionDropped = false;
    };

    struct UnloadResult {
        bool disarmed = false;         // was Armed or Blocking
        bool safehouseCleared = false; // a safehouse bit was set
    };

    // SafehousePlaying: the safehouse reached playing with a bit set (once per
    // visit). FlagsCleared: a Freelancer mission reached playing and cleared the
    // bits. KeptForRestart: the restarted mission reached playing with
    // ForRestart bits, which stay for the next safehouse visit.
    enum class PlayingEffect : uint8_t { None, SafehousePlaying, FlagsCleared, KeptForRestart };

    // Arms (again) from Idle or Armed, resetting the block count and the
    // logged and safehouse-blocked marks; returns false while Blocking.
    // p_ForRestart: armed by 47's death for a restart (DeathRestart.h), so the
    // safehouse bits its first block sets survive the restarted mission
    // reaching playing.
    bool Arm(int64_t p_NowMs, bool p_ForRestart = false);

    // The safehouse bits were set by a death's first block (or restored as
    // one): a Freelancer mission reaching playing keeps them. Cleared with the
    // bits.
    bool ForRestart() const;

    Status GetStatus() const;

    // Milliseconds left of the arm window (Armed only; 0 when past).
    int64_t RemainingMs(int64_t p_NowMs) const;

    // Mission-side blocks since arming.
    uint32_t BlockCount() const;
    // The safehouse pair's bit is set: it is blocked for the whole safehouse
    // scene. Lock-free.
    bool SafehousePending(BlockPair p_Pair) const;
    bool AnySafehousePending() const;
    // The safehouse pair was blocked since arming.
    bool SafehouseBlocked(BlockPair p_Pair) const;

    // The failed-count increments queued by blocked picks since the last
    // call; none are left queued.
    uint32_t TakeIncrements();
    // The queued increments, not taken.
    uint32_t QueuedIncrements() const;

    // The protected safehouse visit: the safehouse reached playing with a
    // safehouse bit set, and its scene was not cleared yet.
    bool InSafehouseVisit() const;

    // Sets the safehouse bits and the first-block record as a first block
    // does, from the pending-exit file at mod load; the arm state is left
    // alone. p_Unalert is taken as SetMissionTerritory takes it.
    void RestoreSafehouse(int p_Unalert, AlertedAtStart p_AlertedAtStart = AlertedAtStart::Unknown,
                          bool p_KeepPlayable = false, bool p_ForRestart = false);

    // The last first block (or RestoreSafehouse) keeps its mission playable:
    // a regular mission of a known territory. Showdowns and unknown
    // territories are left failed.
    bool KeepPlayable() const;

    // The loaded mission's territory as SetMissionTerritory stored it.
    int MissionTerritory() const;

    // Armed past the deadline -> Idle (TimedOut); true only for the call that
    // disarmed.
    bool ExpireArm(int64_t p_NowMs);

    // A scene clear: disarms only from Armed (Blocking lasts through the
    // teardown). Returns the reason it disarmed, or None when it did not.
    DisarmReason OnSceneCleared();

    // A scene load. Returns the reason it disarmed, or None when it was
    // already Idle.
    DisarmReason OnSceneLoad();

    // A death restart's reload of its own mission (DeathRestartLoad::SameMission),
    // in place of OnSceneLoad. Blocking stays Blocking, so the restarted
    // mission reaching playing ends it (OnMissionPlaying); Armed -> Idle
    // (SceneChanged).
    DisarmReason OnRestartSceneLoad();

    // A Freelancer mission reached playing: Blocking -> Idle (Restarted), since
    // only a restart reaches playing still Blocking. Armed and Idle are left
    // alone.
    DisarmReason OnMissionPlaying();

    // A pin signal of p_Pair (not None). Mission-side pairs block in a mission
    // or its teardown (p_InMission) while Blocking, or while Armed before the
    // deadline (moving the guard to Blocking); FailureReceiver and
    // TransientClear block only while Blocking. An unblocked GateOut while the
    // bits are ForRestart clears them (Decision::restartProtectionDropped).
    // Safehouse pairs block in the safehouse while their bit is set; a blocked
    // SafehousePick queues one increment when p_CountsFailure. Pin hook, any
    // thread; locks only for a pair that can block here.
    Decision OnSignal(BlockPair p_Pair, bool p_InMission, bool p_InSafehouse, int64_t p_NowMs,
                      bool p_CountsFailure = true);

    // A scene reached eLoading_ScenePlaying. PlayingScene::Other changes
    // nothing: the save still holds the exited mission's failure, and only a
    // safehouse visit settles it.
    PlayingEffect OnScenePlaying(PlayingScene p_Scene, int64_t p_NowMs);

    // At every Freelancer mission's scene load: the scene's territory index,
    // kUnknownTerritory, or kNoUnalert for a showdown (never un-alerted);
    // other negative values count as unknown. The next first block copies it
    // into the pending un-alert. Also resets the alerted-at-start to Unknown.
    void SetMissionTerritory(int p_Territory);

    // Whether the loaded mission's territory was alerted when it began; the
    // next first block records it with the pending un-alert.
    void SetMissionAlertedAtStart(AlertedAtStart p_Value);
    AlertedAtStart MissionAlertedAtStart() const;

    // The pending (or last taken) un-alert's alerted-at-start.
    AlertedAtStart UnalertAlertedAtStart() const;

    // The pending un-alert, without taking it.
    int PendingUnalert() const;

    // PendingUnalert, UnalertAlertedAtStart, KeepPlayable and ForRestart,
    // read under one lock so they come from the same first block.
    struct FirstBlockRecord {
        int unalert = kNoUnalert;
        AlertedAtStart alertedAtStart = AlertedAtStart::Unknown;
        bool keepPlayable = false;
        bool forRestart = false;
    };
    FirstBlockRecord GetFirstBlockRecord() const;

    // The pending un-alert, taken once during the protected safehouse visit
    // (campaign-failed bit still set) and at least kUnalertDelayMs after the
    // safehouse reached playing; otherwise kNoUnalert, and it stays pending.
    int TakeUnalert(int64_t p_NowMs);

    // The safehouse scene was cleared: clears all bits; true when one was set.
    bool OnSafehouseCleared();

    // A CpdSet of the restarted mission saved the death's failure mark cleared
    // (np::RestartMarkSavedCleared), so nothing is left to protect: clears
    // ForRestart bits and the pending un-alert. Does nothing during the
    // protected safehouse visit or for a player's exit. True when it cleared a
    // set bit.
    bool DropRestartProtection();

    UnloadResult Unload();

private:
    // With m_Mutex held. Moves Armed or Blocking to Idle with the matching
    // reason (None leaves that state) and returns it.
    DisarmReason Disarm(DisarmReason p_Armed, DisarmReason p_Blocking);
    bool ClearSafehouseBits();

    mutable std::mutex m_Mutex;

    // Read without the lock; written under it.
    std::atomic<Status> m_Status {};
    // One bit per safehouse pair (bit i: SafehousePick + i).
    std::atomic<uint8_t> m_SafehousePending = 0;

    // Guarded by m_Mutex.
    int64_t m_DeadlineMs = 0;
    uint32_t m_BlockCount = 0;
    std::array<bool, kMissionBlockPairs> m_PairLogged {};
    std::array<bool, kSafehouseBlockPairs> m_SafehouseBlocked {};
    // The safehouse reached playing since the bits were set.
    bool m_InSafehouseVisit = false;
    // Valid while m_InSafehouseVisit.
    int64_t m_SafehousePlayingMs = 0;
    // Queued increments not yet taken.
    uint32_t m_QueuedIncrements = 0;
    // The last mission scene's territory, and the pending un-alert.
    int m_MissionTerritory = kUnknownTerritory;
    int m_Unalert = kNoUnalert;
    // The last mission's alerted-at-start, and the pending un-alert's.
    AlertedAtStart m_MissionAlertedAtStart = AlertedAtStart::Unknown;
    AlertedAtStart m_UnalertAlertedAtStart = AlertedAtStart::Unknown;
    bool m_KeepPlayable = false;
    // The last Arm's p_ForRestart, and the first block's (or restore's) copy.
    bool m_ArmForRestart = false;
    bool m_ForRestart = false;
};

} // namespace np
