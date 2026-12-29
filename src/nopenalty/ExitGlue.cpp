// The exit guard: arming, block and disarm logging, mission flags and the queued increments.
#include "NoPenalty.h"

#include "CpdWrite.h"
#include "NoPenaltyInternal.h"
#include "EntityRead.h"
#include "ModLog.h"
#include "NpLogTopics.h"
#include "Pins.h"

#include <string_view>

using namespace npglue;

// Arms the exit guard and resets the last exit's tracked outcomes; false when
// already Blocking. Pin hook (the pause menu's exit), any thread.
bool NoPenalty::ArmExitGuard() {
    if (!m_ExitGuard.Arm(SteadyNowMs()))
        return false;

    ResetExitTracking();
    return true;
}

void NoPenalty::ResetExitTracking() {
    m_Exit.missionFlagReads.fetch_or(ExitTracking::kReadAtArm);
    m_Exit.failedRecord.store(np::FailedRecord::None);
    m_Unalert.outcome.store(np::UnalertOutcome::None);
    m_Unalert.shown.store(np::kNoUnalert);
    m_KeepPlayable.outcome.store(np::KeepPlayableOutcome::None);
    m_KeepPlayable.territory.store(-1);
    m_KeepPlayable.missionEndedBlocked.store(false);
}

bool NoPenalty::ExitActive() {
    const np::ExitGuard::Status s_Exit = m_ExitGuard.GetStatus();
    return s_Exit.state == np::ExitState::Blocking ||
           (s_Exit.state == np::ExitState::Armed && m_ExitGuard.RemainingMs(SteadyNowMs()) > 0);
}

// The pause menu's exit with setting auto_arm_exit: arms the guard when
// np::ShouldAutoArm says so. Pin hook, any thread; rare (once per exit), so
// it may lock and log.
void NoPenalty::AutoArmOnPauseExit(uint64_t p_EntityId, uint32_t p_PinId) {
    const LoadedScene s_Loaded = LoadedMission();

    if (!np::ShouldAutoArm(m_AutoArmExit, s_Loaded.inLoadedMission, m_ExitGuard.GetStatus().state, p_EntityId, p_PinId))
        return;

    // Arm does nothing once Blocking (the status may change after the check).
    if (ArmExitGuard())
        LogTo(np::LogTopic::Exit, "exit guard: auto-armed by the pause menu's exit ({:016x} EventReceived) in {}",
              p_EntityId, s_Loaded.scene);
}

// A blocked signal: logs the switch to Blocking, the first block of each
// mission-side pair since arming, and every safehouse block.
void NoPenalty::LogBlock(uint64_t p_EntityId, size_t p_Watched, uint32_t p_PinId, np::BlockPair p_Pair,
                         const np::ExitGuard::Decision& p_Decision) {
    const std::string_view s_Role = np::WatchedEntities()[p_Watched].role;

    if (p_Pair == np::BlockPair::SafehousePick) {
        LogTo(np::LogTopic::Exit, "exit guard: blocked {:016x} {} ({}): {}{}", p_EntityId, PinLabel(p_PinId), s_Role,
              p_Decision.queuedIncrement ? "one failed-count increment queued"
                                         : "no increment (the same pick as Out01, which vanilla counts once)",
              p_Decision.firstOfPair ? "" : " (again in this safehouse scene)");
        return;
    }

    if (p_Pair == np::BlockPair::SafehouseAlertSwitch) {
        LogTo(np::LogTopic::Exit, "exit guard: blocked {:016x} {} ({}): no increment{}", p_EntityId, PinLabel(p_PinId),
              s_Role, p_Decision.firstOfPair ? "" : " (again in this safehouse scene)");
        return;
    }

    if (p_Pair == np::BlockPair::SafehouseCampaign) {
        LogTo(np::LogTopic::Exit, "exit guard: blocked {:016x} {} ({}){}", p_EntityId, PinLabel(p_PinId), s_Role,
              p_Decision.firstOfPair ? "" : " (again in this safehouse scene)");
        return;
    }

    if (p_Decision.firstBlock)
        LogTo(np::LogTopic::Exit, "exit guard: first penalty signal blocked; safehouse bits set");

    if (p_Decision.firstOfPair)
        LogTo(np::LogTopic::Exit, "exit guard: blocked {:016x} {} ({}); {} blocks since arming", p_EntityId,
              PinLabel(p_PinId), s_Role, p_Decision.count);
}

void NoPenalty::LogDisarm(np::DisarmReason p_Reason) {
    NoteDisarm(p_Reason);

    if (p_Reason == np::DisarmReason::MissionLeft)
        LogTo(np::LogTopic::Exit, "exit guard: disarmed ({}; {} penalty signals blocked)",
              np::DisarmReasonText(p_Reason), m_ExitGuard.BlockCount());
    else if (p_Reason != np::DisarmReason::None)
        LogTo(np::LogTopic::Exit, "exit guard: disarmed ({}; no penalty signal was blocked)",
              np::DisarmReasonText(p_Reason));
}

// A scene reached playing. The safehouse's first playing is logged. A
// Freelancer mission ends a guard still Blocking (a restart's teardown) and
// clears the safehouse bits unless they are a death restart's. Any other scene
// changes nothing.
void NoPenalty::OnScenePlaying() {
    const int s_PendingUnalert = m_ExitGuard.PendingUnalert();

    const np::PlayingScene s_Scene = m_IsSafehouse.load()         ? np::PlayingScene::Safehouse
                                     : m_MissionOrTeardown.load() ? np::PlayingScene::FreelancerMission
                                                                  : np::PlayingScene::Other;

    if (s_Scene == np::PlayingScene::FreelancerMission) {
        if (const np::DisarmReason s_Disarm = m_ExitGuard.OnMissionPlaying(); s_Disarm != np::DisarmReason::None) {
            NoteDisarm(s_Disarm);
            LogTo(np::LogTopic::Exit,
                  "exit guard: disarmed ({}; {} penalty signals blocked): the restarted mission plays",
                  np::DisarmReasonText(s_Disarm), m_ExitGuard.BlockCount());
        }
    }

    switch (m_ExitGuard.OnScenePlaying(s_Scene, SteadyNowMs())) {
        case np::ExitGuard::PlayingEffect::SafehousePlaying: {
            std::string s_Unalert = "none";

            if (const np::Territory* s_Territory = np::TerritoryAt(s_PendingUnalert))
                s_Unalert = fmt::format("{} in {} ms", s_Territory->code, np::kUnalertDelayMs);
            else if (s_PendingUnalert != np::kNoUnalert)
                s_Unalert = "territory unknown";

            LogTo(np::LogTopic::Exit,
                  "exit guard: safehouse playing; alert pick {}, \"ProbabilitySwitch 4\" {}, campaign-failed check {}; "
                  "un-alert: {}",
                  m_ExitGuard.SafehousePending(np::BlockPair::SafehousePick) ? "pending" : "not pending",
                  m_ExitGuard.SafehousePending(np::BlockPair::SafehouseAlertSwitch) ? "pending" : "not pending",
                  m_ExitGuard.SafehousePending(np::BlockPair::SafehouseCampaign) ? "pending" : "not pending",
                  s_Unalert);
            break;
        }
        case np::ExitGuard::PlayingEffect::FlagsCleared:
            LogTo(np::LogTopic::Exit,
                  "exit guard: safehouse bits cleared: a Freelancer mission reached playing before the safehouse");
            LogDroppedUnalert(s_PendingUnalert, "a Freelancer mission reached playing before the safehouse");
            // Kept until a CpdSet saves the protection: the game still owes
            // this failure's pick.
            if (m_Exit.pendingExitFile.load())
                LogTo(np::LogTopic::Exit, "pending exit: {} kept; the next game start restores the protection",
                      np::kPendingExitFileName);
            break;
        case np::ExitGuard::PlayingEffect::KeptForRestart:
            // The death's failure mark is still in the save. The protection
            // stays unless this attempt fails on its own or a CpdSet saves
            // the mark cleared.
            LogTo(np::LogTopic::Exit,
                  "exit guard: safehouse bits kept: the mission restarted after 47's death reached playing");
            break;
        case np::ExitGuard::PlayingEffect::None:
            if (s_Scene == np::PlayingScene::Other && !m_IsFrontend.load() && m_ExitGuard.AnySafehousePending())
                LogTo(np::LogTopic::Exit, "exit guard: safehouse bits kept: not a Freelancer mission");
            break;
    }
}

// Game thread: runs the mission-flag readings requested since the last call
// (arming, the first block), each logged as one line.
void NoPenalty::ReadRequestedMissionFlags(std::string_view p_Where) {
    const uint8_t s_Reads = m_Exit.missionFlagReads.exchange(0);

    if (s_Reads & ExitTracking::kReadAtArm)
        LogMissionFlags(fmt::format("armed; read at the next {}", p_Where));

    if (s_Reads & ExitTracking::kReadAfterFirstBlock)
        LogMissionFlags(fmt::format("first block; read at the next {}", p_Where));
}

// Game thread: sends the failed-count increments queued by blocked picks, one
// Increment each to "Inc_CampaignTotalFailed" in the safehouse brick, as the
// selector's OnPickDone would have. If the counter is not found, none is sent
// and the failure stays uncounted.
void NoPenalty::SendQueuedIncrements(std::string_view p_Where) {
    // Held while a kept-playable mission's failed mark is not cleared yet.
    if (np::HoldIncrements(m_ExitGuard.KeepPlayable(), m_KeepPlayable.outcome.load()))
        return;

    const uint32_t s_Count = m_ExitGuard.TakeIncrements();

    if (s_Count == 0)
        return;

    if (!m_IsSafehouse.load()) {
        LogTo(np::LogTopic::Exit, "increment: {} queued, none sent at the next {}: not in the safehouse", s_Count,
              p_Where);
        return;
    }

    std::string s_Reason;
    const ZEntityRef s_Counter = FindBrickEntity(np::kSafehouseBrick, np::kIncCampaignTotalFailed, &s_Reason);

    if (!s_Counter) {
        LogTo(np::LogTopic::Exit,
              "increment: {} queued, none sent at the next {}: {:016x} (\"Inc_CampaignTotalFailed\") not found: {}",
              s_Count, p_Where, np::kIncCampaignTotalFailed, s_Reason);
        return;
    }

    // Tags the counter's echo; cleared even if the call throws.
    struct SendingIncrement {
        SendingIncrement() {
            t_SendingIncrement = true;
            t_IncrementEchoed = false;
        }
        ~SendingIncrement() { t_SendingIncrement = false; }
    };

    const PinSignal s_Signal {s_Counter.m_pObj, np::kIncrementPin, PinPayload::None, {}};

    for (uint32_t i = 1; i <= s_Count; ++i) {
        bool s_Echoed = false;
        DWORD s_Fault = 0;
        {
            const SendingIncrement s_Tag;
            s_Fault = SafeSignalInputPin(&s_Signal);
            s_Echoed = t_IncrementEchoed;
        }

        if (s_Fault) {
            LogFaultLineOnce(m_Exit.loggedIncrementSignalFault, np::LogTopic::Exit,
                             "increment: {}/{} at the next {} faulted (0x{:08X}); {} more dropped", i, s_Count, p_Where,
                             static_cast<uint32_t>(s_Fault), s_Count - i);
            return;
        }

        LogTo(np::LogTopic::Exit,
              "increment: {}/{} sent at the next {} to {:016x} Increment (0x{:08X}); counter echoed 0x{:08X}: {}", i,
              s_Count, p_Where, np::kIncCampaignTotalFailed, np::kIncrementPin, np::SwapPinHalves(np::kIncrementPin),
              s_Echoed ? "yes" : "no");
    }
}

void NoPenalty::LogDroppedIncrements(uint32_t p_Count, std::string_view p_Why) {
    if (p_Count == 0)
        return;

    LogTo(np::LogTopic::Exit, "increment: {} queued, none sent: {}", p_Count, p_Why);
}

// Expires the arm window and the toggle guard's timers. Called from the frame
// update and the overlay draw, so it also runs while paused.
void NoPenalty::CheckExitGuardTimers() {
    if (m_ExitGuard.ExpireArm(SteadyNowMs())) {
        NoteDisarm(np::DisarmReason::TimedOut);
        LogTo(np::LogTopic::Exit, "exit guard: disarmed ({}): no penalty signal within {} s of arming",
              np::DisarmReasonText(np::DisarmReason::TimedOut), np::ExitGuard::kArmWindowMs / 1000);
    }

    CheckToggleGuardTimers();
}
