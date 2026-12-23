// The pin hooks (SignalOutputPin/SignalInputPin) and OnPin's dispatch.
#include "NoPenalty.h"

#include "NoPenaltyInternal.h"
#include "EntityRead.h"
#include "ModLog.h"
#include "NpLogTopics.h"
#include "ObjectValue.h"
#include "Pins.h"

#include <Glacier/ZObject.h>

#include <optional>
#include <string_view>

using namespace npglue;

namespace npglue {

thread_local bool t_SendingRestart = false;

thread_local bool t_SendingIncrement = false;
thread_local bool t_IncrementEchoed = false;

thread_local uint64_t t_SendingArrival = 0;

thread_local UnalertCapture* t_Unalert = nullptr;

} // namespace npglue

// A blocked signal returns early: the engine skips the pin and all its
// connections, and later detours in the chain do not run.
DEFINE_PLUGIN_DETOUR(NoPenalty, bool, SignalOutputPin, ZEntityRef entity, uint32_t pinId, const ZObjectRef& data) {
    (void)p_Hook; // declared by DEFINE_PLUGIN_DETOUR
    bool s_Block = false;

    GuardedHook("SignalOutputPin hook", [&] { s_Block = OnPin(true, entity, pinId, data); });

    // The bool's meaning is unknown; the callers seen ignore it.
    if (s_Block)
        return HookResult<bool>(HookAction::Return(), false);

    return HookResult<bool>(HookAction::Continue());
}

// Input pins are never blocked (OnPin decides blocks for output pins only).
DEFINE_PLUGIN_DETOUR(NoPenalty, bool, SignalInputPin, ZEntityRef entity, uint32_t pinId, const ZObjectRef& data) {
    (void)p_Hook; // declared by DEFINE_PLUGIN_DETOUR
    GuardedHook("SignalInputPin hook", [&] { OnPin(false, entity, pinId, data); });

    return HookResult<bool>(HookAction::Continue());
}

// Pin hook, any thread; every pin signal in the game. Nothing is allocated or
// logged for a pin that passes none of the cheap id checks: the exit pins, a
// few unwatched entities (the tools' list, the prestige pins, the payout HUD),
// then the watched check. Returns whether to block the signal (output pins
// only), decided before anything is recorded or logged.
bool NoPenalty::OnPin(bool p_Output, const ZEntityRef& p_Entity, uint32_t p_PinId, const ZObjectRef& p_Data) {
    if (const auto s_Exit = np::ExitPinIndex(p_PinId))
        LogExitPin(p_Output, p_Entity, p_PinId, *s_Exit);

    if (!p_Entity.m_pObj)
        return false;

    // The un-alert's CPD bool (not watched) answering its write on this thread.
    if (t_Unalert && p_Output && p_Entity.m_pObj == t_Unalert->target) {
        if (t_Unalert->targetOutputCount < t_Unalert->targetOutputs.size())
            t_Unalert->targetOutputs[t_Unalert->targetOutputCount] = p_PinId;

        ++t_Unalert->targetOutputCount;
        t_Unalert->targetOnFalse |= p_PinId == np::kOnFalsePin;
    }

    EntityIdent s_Entity {};

    if (const DWORD s_Code = SafeGetEntityIdent(p_Entity.m_pObj, &s_Entity)) {
        LogFaultOnce(m_Probe.loggedTypeFault, "pin hook: reading an entity's type", s_Code);
        return false;
    }

    if (!s_Entity.hasType)
        return false;

    // The Freelancer tools' list in a mission (the safety net, Tools.h), and in
    // the safehouse (the tool-list log only).
    if (s_Entity.id == np::kTransientItemsList) {
        if (m_MissionOrTeardown.load(std::memory_order_relaxed))
            OnToolsPin(p_Output, p_PinId, p_Data);
        else if (p_Output && m_IsSafehouse.load(std::memory_order_relaxed))
            OnSafehouseToolsPin(p_PinId, p_Data);
    }

    // The hardcore state and the prestige failure, for the restart; its own
    // cheap id checks come first.
    TrackPrestigePin(p_Output, s_Entity.id, p_PinId, p_Data);

    // A mission restarted after 47's death loads the death's failure mark, and
    // its payout HUD's "MissionFailed" OnTrue would zero the payout for the
    // whole attempt (np::StaleFailWatch).
    if (p_Output && s_Entity.id == np::kPayoutFailedChanged) {
        const np::StaleFailPin s_Stale = m_Death.tracker.StaleFail().OnPin(s_Entity.id, p_PinId);

        if (s_Stale != np::StaleFailPin::Ignore)
            OnStaleFailPin(s_Stale);

        if (s_Stale == np::StaleFailPin::Block)
            return true;
    }

    const auto s_Index = np::WatchedIndex(s_Entity.id);

    if (!s_Index)
        return false;

    if (const auto s_Probe = np::ProgressProbeIndex(s_Entity.id))
        RecordProgressProbePin(*s_Probe, p_Output, p_PinId);

    // The mod's own Increment (SendQueuedIncrements) and the counter's echo of it.
    const bool s_Counter = t_SendingIncrement && s_Entity.id == np::kIncCampaignTotalFailed;
    const bool s_SentByUs = (s_Counter && !p_Output && p_PinId == np::kIncrementPin) ||
                            (t_SendingArrival != 0 && !p_Output && s_Entity.id == t_SendingArrival);

    if (s_Counter && p_Output && p_PinId == np::SwapPinHalves(np::kIncrementPin))
        t_IncrementEchoed = true;

    // The campaign-fail condition and check turning false after the un-alert.
    const bool s_ConditionOnFalse =
        p_Output && p_PinId == np::kOnFalsePin && s_Entity.id == np::kAnyCampaignFailCondition;
    const bool s_CheckOnFalse = p_Output && p_PinId == np::kOnFalsePin && s_Entity.id == np::kCheckCampaignFail;

    if (t_Unalert) {
        t_Unalert->conditionOnFalse |= s_ConditionOnFalse;
        t_Unalert->checkOnFalse |= s_CheckOnFalse;
    }

    // Before the signal runs (this hook precedes the original), so the failure
    // chain it starts sees the exit chosen and the guard armed.
    if (p_Output && np::IsPauseExitSignal(s_Entity.id, p_PinId)) {
        m_Exit.pauseExitChosen.store(true);

        if (m_AutoArmExit)
            AutoArmOnPauseExit(s_Entity.id, p_PinId);
    }

    // 47's death (setting auto_restart_on_death): its first pin arms the
    // guard for a restart before the failure chain it starts runs. Only the
    // failure sender's EventReceived needs its bool read.
    if (p_Output && m_AutoRestartDeath.load(std::memory_order_relaxed)) {
        std::optional<bool> s_Bool;

        if (np::IsDeathFailureSenderPin(s_Entity.id, p_PinId)) {
            np::ObjectValue s_Value {};

            if (np::SafeReadObjectValue(&p_Data, &s_Value) == 0 && s_Value.kind == np::ObjectValue::Kind::Bool)
                s_Bool = s_Value.bits != 0;
        }

        if (const np::DeathPin s_DeathPin = np::DeathPinOf(s_Entity.id, p_PinId, s_Bool);
            s_DeathPin != np::DeathPin::None)
            OnDeathPin(s_Entity.id, p_PinId, s_DeathPin);
    }

    const np::BlockPair s_Pair = p_Output ? np::BlockedPair(s_Entity.id, p_PinId) : np::BlockPair::None;
    const np::ExitGuard::Decision s_Decision =
        s_Pair == np::BlockPair::None
            ? np::ExitGuard::Decision {}
            : m_ExitGuard.OnSignal(s_Pair, m_MissionOrTeardown.load(std::memory_order_relaxed),
                                   m_IsSafehouse.load(std::memory_order_relaxed), SteadyNowMs(),
                                   np::PickCountsFailure(s_Entity.id, p_PinId));

    // The attempt failed on its own: a later restart must not undo it.
    if (s_Pair == np::BlockPair::GateOut && !s_Decision.block && m_Death.tracker.OnOwnFailure())
        LogTo(np::LogTopic::Restart,
              "death restart: this attempt failed on its own ({:016x} Out ran unblocked): a later restart "
              "writes nothing back",
              s_Entity.id);

    // The hardcore toggle guard and the abort's blocks: the toggle and
    // AbortCampaign are seen before they run, so the signals they start find
    // the guard set.
    const bool s_ToggleGuard = m_KeepToolsOnToggle || m_KeepOnAbort;
    const np::ToggleSignal s_Toggle =
        p_Output && s_ToggleGuard ? np::ToggleSignalOf(s_Entity.id, p_PinId) : np::ToggleSignal::None;
    const bool s_ToggleBlock = s_Toggle != np::ToggleSignal::None && OnToggleSignal(s_Toggle, p_PinId);
    // Keeping the exited mission playable: the progress helper's MissionEnded
    // while the exit is armed or blocking (its own cheap id check first).
    const bool s_StepBlock =
        p_Output && s_Entity.id == np::kMissionEndedSender &&
        np::ShouldBlockMissionEnded(m_MissionOrTeardown.load(std::memory_order_relaxed), m_ExitGuard.MissionTerritory(),
                                    m_ExitGuard.GetStatus().state, m_ExitGuard.RemainingMs(SteadyNowMs()) > 0,
                                    s_Entity.id, p_PinId);
    // The protected safehouse arrival (np::ArrivalBlock). A pin with a
    // replacement (the infirmary) is blocked only when the replacement's
    // target is found, so the spawn choice always goes on. Rare (once per
    // arrival).
    const np::ArrivalBlock s_Arrival = p_Output ? np::ArrivalBlockOf(s_Entity.id, p_PinId) : np::ArrivalBlock::None;
    bool s_ArrivalBlock =
        s_Arrival != np::ArrivalBlock::None && np::ShouldBlockArrival(m_IsSafehouse.load(std::memory_order_relaxed),
                                                                      m_ExitGuard.AnySafehousePending(), s_Arrival);
    ZEntityRef s_ArrivalTarget;
    std::string s_ArrivalMissing;

    if (s_ArrivalBlock) {
        if (const auto s_Replacement = np::ArrivalReplacementOf(s_Arrival)) {
            s_ArrivalTarget = FindBrickEntity(np::kSafehouseBrick, s_Replacement->entity, &s_ArrivalMissing);
            s_ArrivalBlock = static_cast<bool>(s_ArrivalTarget);
        }
    }

    const bool s_Block = s_Decision.block || s_ToggleBlock || s_StepBlock || s_ArrivalBlock;

    // Before the watched pin is recorded below; never throws, so the block stands.
    if (s_Arrival != np::ArrivalBlock::None && (s_ArrivalBlock || !s_ArrivalMissing.empty()))
        OnArrivalPin(s_Entity.id, s_Arrival, s_ArrivalBlock, s_ArrivalTarget, s_ArrivalMissing);

    // The mission flags are read later, on the game thread.
    if (s_Decision.firstBlock) {
        m_Exit.missionFlagReads.fetch_or(ExitTracking::kReadAfterFirstBlock);

        // The first block's record, tracked for the outcomes the log and
        // later CpdSets report (a showdown shows its territory instead).
        const np::ExitGuard::FirstBlockRecord s_Record = m_ExitGuard.GetFirstBlockRecord();
        const int s_Unalert = s_Record.unalert;
        const int s_Hot = m_Exit.missionHotTerritory.load();

        // The exit's CpdSet will show whether the failure was saved: the
        // mild territory's key, else any _MissionFailed key.
        m_Exit.failedRecordTerritory.store(s_Unalert >= 0 ? s_Unalert : -1);
        m_Exit.failedRecord.store(np::FailedRecord::NotYetSaved);

        // Showdowns and unknown territories are left failed.
        if (s_Record.keepPlayable) {
            m_KeepPlayable.territory.store(s_Unalert);
            m_KeepPlayable.outcome.store(np::KeepPlayableOutcome::Pending);
        }
        else {
            m_KeepPlayable.territory.store(s_Hot);
            m_KeepPlayable.outcome.store(s_Hot >= 0 ? np::KeepPlayableOutcome::Showdown
                                                    : np::KeepPlayableOutcome::UnknownTerritory);
        }

        if (s_Unalert == np::kNoUnalert && s_Hot >= 0) {
            m_Unalert.shown.store(s_Hot);
            m_Unalert.outcome.store(np::UnalertOutcome::Showdown);
        }
        else {
            m_Unalert.shown.store(s_Unalert);
            m_Unalert.outcome.store(np::UnalertOutcomeFor(s_Unalert));
        }
    }

    // A failure to log must not undo the decision.
    GuardedHook("pin hook: recording a watched pin", [&] {
        if (s_ConditionOnFalse || s_CheckOnFalse) {
            std::atomic<bool>& s_Seen =
                s_ConditionOnFalse ? m_Unalert.conditionOnFalseSeen : m_Unalert.checkOnFalseSeen;
            const int64_t s_SentAt = m_Unalert.sentAtMs.load();

            if (s_SentAt != 0 && !s_Seen.exchange(true))
                LogTo(np::LogTopic::Exit, "unalert: {:016x} ({}) OnFalse {} ms after the un-alert", s_Entity.id,
                      s_ConditionOnFalse ? "\"AnyCampaignFailCondition\"" : "\"CheckCampaignFail\"",
                      SteadyNowMs() - s_SentAt);
        }

        if (s_Decision.block)
            LogBlock(s_Entity.id, *s_Index, p_PinId, s_Pair, s_Decision);

        if (s_Decision.restartProtectionDropped)
            OnRestartProtectionDropped();

        // Logged once per arm; the progress probe shows whether the campaign
        // step still advanced.
        if (s_StepBlock && !m_KeepPlayable.missionEndedBlocked.exchange(true))
            LogTo(np::LogTopic::Exit, "keep playable: blocked {:016x} EventReceived -> {:016x} MissionEnded",
                  np::kMissionEndedSender, np::kProgressHelper);

        // The protected visit's failed-count check found no new failure
        // (after a showdown's exit): nothing will save the pending exit.
        if (p_Output && np::IsFailedCheckNotHigher(s_Entity.id, p_PinId) && m_Exit.pendingExitFile.load())
            OnFailedCheckNotHigher();

        // The safehouse bits were just set: kept on disk too, so quitting
        // before the game saves does not lose the protection. Rare (once per
        // exit), so it may write a file here.
        if (s_Decision.firstBlock) {
            WritePendingExit();

            switch (m_KeepPlayable.outcome.load()) {
                case np::KeepPlayableOutcome::Pending: {
                    const np::Territory* s_Kept = np::TerritoryAt(m_KeepPlayable.territory.load());
                    LogTo(np::LogTopic::Exit, "keep playable: {}: failed mark to clear at the next safehouse visit",
                          s_Kept ? s_Kept->code : std::string_view("<unknown>"));
                    break;
                }
                case np::KeepPlayableOutcome::Showdown:
                    // No known proxy for a showdown's _MissionFailed mark; its
                    // campaign step is not blocked either.
                    LogTo(np::LogTopic::Exit, "keep playable: showdown: left failed");
                    break;
                case np::KeepPlayableOutcome::UnknownTerritory:
                    LogTo(np::LogTopic::Exit, "keep playable: the mission's territory is unknown: left failed");
                    break;
                default: break;
            }
        }

        RecordWatchedPin(p_Output, s_Entity.id, *s_Index, p_PinId, p_Data,
                         s_Block      ? " (blocked by NoPenalty)"
                         : s_SentByUs ? " (sent by NoPenalty)"
                                      : "");
    });

    return s_Block;
}

// The signal counter for a (watched entity, pin) pair. Lock-free: claims an
// empty slot in the entity's table with a compare-exchange. When the table is
// full, returns the entity's overflow counter and sets *p_Overflow.
std::atomic<uint32_t>& NoPenalty::PinCount(size_t p_Watched, uint32_t p_PinId, bool* p_Overflow) {
    auto& s_Table = m_Probe.pinCounters[p_Watched];
    const uint64_t s_Key = static_cast<uint64_t>(p_PinId) + 1;

    for (size_t i = 0; i < ProbeCounters::kPinSlots; ++i) {
        ProbeCounters::PinCounter& s_Slot = s_Table[(p_PinId + i) & (ProbeCounters::kPinSlots - 1)];
        uint64_t s_Found = s_Slot.key.load(std::memory_order_acquire);

        if (s_Found == 0 && s_Slot.key.compare_exchange_strong(s_Found, s_Key, std::memory_order_acq_rel))
            return s_Slot.count;

        if (s_Found == s_Key)
            return s_Slot.count;
    }

    *p_Overflow = true;
    return m_Probe.pinOverflow[p_Watched];
}

// The SDK's pin name, else the embedded candidate, else the id in hex.
std::string NoPenalty::PinLabel(uint32_t p_PinId) {
    ZString s_Name;

    if (SDK()->GetPinName(static_cast<int32_t>(p_PinId), s_Name))
        return std::string(s_Name.ToStringView());

    if (const std::string_view s_Candidate = np::PinName(p_PinId); !s_Candidate.empty())
        return std::string(s_Candidate);

    return fmt::format("0x{:08X}", p_PinId);
}
