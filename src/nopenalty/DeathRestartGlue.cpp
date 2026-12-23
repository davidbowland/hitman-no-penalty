// The death restart: death pins and events, keeping and restoring the death's CPD values.
#include "NoPenalty.h"

#include "CpdWrite.h"
#include "NoPenaltyInternal.h"
#include "ModLog.h"
#include "NpLogTopics.h"

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

using namespace npglue;

namespace {

// "Failed (MildPoker_MissionFailed)", or "Failed (Mild<Loc>_MissionFailed)"
// when the mission's territory is unknown.
std::string MissionCpdLabel(const np::MissionCpdValue& p_Value, int p_Territory) {
    const np::Territory* s_Known = np::TerritoryAt(p_Territory);
    const std::string_view s_Code = s_Known ? s_Known->code : std::string_view("<Loc>");
    return fmt::format("{} ({})", p_Value.name, np::MissionCpdKey(s_Code, p_Value.keySuffix));
}

// "Wounded (HeroWounded)": a death CPD value as the log names it.
std::string DeathCpdLabel(const np::DeathCpdValue& p_Value) {
    return fmt::format("{} ({})", p_Value.name, p_Value.cpdKey);
}

// What RestoreCpdValues did: one part per value, and the counts.
struct CpdRestore {
    std::string line;
    uint32_t written = 0;
    uint32_t took = 0;
};

// Game thread. Writes back each CPD value that differs from the one kept at
// the attempt's start, through the property setter with change handlers, and
// reads it back. p_Label names a value in the log line.
template <class V, size_t N, class L>
CpdRestore RestoreCpdValues(std::span<const V, N> p_Values, const std::array<std::optional<int32_t>, N>& p_Kept,
                            const L& p_Label) {
    CpdRestore s_Result;

    for (size_t i = 0; i < p_Values.size(); ++i) {
        const V& s_Value = p_Values[i];
        const std::optional<int32_t> s_Kept = p_Kept[i];
        ZEntityRef s_Entity;
        std::string s_Text;
        const std::optional<int32_t> s_Now = ReadCpd(s_Value, &s_Entity, &s_Text);
        std::string s_Part;

        if (!s_Kept)
            s_Part = "not kept at the attempt's start; left alone";
        else if (!s_Now)
            s_Part = fmt::format("<not read: {}>; left alone", s_Text);
        else if (!np::DeathCpdNeedsRestore(s_Kept, s_Now))
            s_Part = fmt::format("{}, as at the attempt's start", CpdNumberText(s_Value.kind, *s_Now));
        else {
            CpdWriteArgs s_Write {s_Entity.m_pObj, s_Value.kind, *s_Kept, false};
            const DWORD s_Fault = SafeSetCpdValue(&s_Write);
            std::string s_AfterText;
            ZEntityRef s_Again;
            const std::optional<int32_t> s_After = ReadCpd(s_Value, &s_Again, &s_AfterText);
            const bool s_Effect = s_After == s_Kept;
            ++s_Result.written;
            s_Result.took += s_Effect ? 1 : 0;
            s_Part = fmt::format(
                "{} -> {} (setter returned {}{}); read back {}: {}", CpdNumberText(s_Value.kind, *s_Now),
                CpdNumberText(s_Value.kind, *s_Kept), s_Write.ok ? "true" : "false",
                s_Fault ? fmt::format(", fault 0x{:08X}", static_cast<uint32_t>(s_Fault)) : std::string(),
                s_After ? CpdNumberText(s_Value.kind, *s_After) : fmt::format("<not read: {}>", s_AfterText),
                s_Effect ? "took effect" : "no effect");
        }

        s_Result.line += fmt::format("{}{} {}", s_Result.line.empty() ? "" : "; ", p_Label(s_Value), s_Part);
    }

    return s_Result;
}

} // namespace

// A death pin arms the exit guard for a restart before the failure chain runs,
// so its penalty pins are blocked as at a penalty-free exit and the next
// safehouse visit is protected (np::DecideDeathProtect). Pin hook, any thread;
// rare, so it may lock and log.
void NoPenalty::OnDeathPin(uint64_t p_EntityId, uint32_t p_PinId, np::DeathPin p_Pin) {
    const LoadedScene s_Loaded = LoadedMission();
    const np::DeathProtect s_Decision = np::DecideDeathProtect(
        m_AutoRestartDeath, s_Loaded.inLoadedMission && !m_IsSafehouse.load(), m_ExitGuard.MissionTerritory() >= 0,
        ExitActive(), m_Probe.contractEndAtMs.load() != 0, m_Death.isProtected.load(), p_Pin);

    if (s_Decision == np::DeathProtect::Ignore || s_Decision == np::DeathProtect::AlreadyDone)
        return;

    const std::string s_Where = fmt::format("{:016x} {} in {}", p_EntityId, PinLabel(p_PinId),
                                            s_Loaded.scene.empty() ? "<no scene>" : s_Loaded.scene);

    if (s_Decision != np::DeathProtect::Protect) {
        LogTo(np::LogTopic::Restart, "death restart: 47 died ({}); save not protected: {}", s_Where,
              np::DeathProtectWhyNot(s_Decision));
        return;
    }

    // Arm does nothing once Blocking (the status may change after the check).
    if (!m_ExitGuard.Arm(SteadyNowMs(), true)) {
        LogTo(np::LogTopic::Restart,
              "death restart: 47 died ({}); save not protected: the exit guard is already blocking", s_Where);
        return;
    }

    // Same follow-up as ArmExitGuard.
    ResetExitTracking();
    m_Death.isProtected.store(true);

    // Without the death's first pin (np::DeathPin::Outcome) the campaign
    // step's signal may already have run.
    LogTo(np::LogTopic::Restart, "death restart: 47 died ({}); exit guard armed for a restart{}", s_Where,
          p_Pin == np::DeathPin::Outcome ? "" : " (campaign step not covered: the death's first pin was not seen)");
}

// The death event requests a restart for the next restart update, but only if
// OnDeathPin protected the save; restarting an unprotected death would count
// the mission twice (np::DecideDeathRestart). Event hook; rare, so it may lock
// and log.
void NoPenalty::OnDeathEvent(uint32_t p_EventIndex, std::string_view p_Name) {
    if (!np::IsDeathEvent(p_Name))
        return;

    const LoadedScene s_Loaded = LoadedMission();
    const np::DeathRestartDecision s_Decision = np::DecideDeathRestart(
        m_AutoRestartDeath, s_Loaded.inLoadedMission && !m_IsSafehouse.load(), ExitActive(),
        m_Probe.contractEndAtMs.load() != 0, m_Death.restartDone.load(), m_Death.isProtected.load(), p_Name);

    if (s_Decision == np::DeathRestartDecision::Ignore)
        return;

    const std::string s_Where =
        fmt::format("event #{} {} in {}, hardcore {}", p_EventIndex, p_Name,
                    s_Loaded.scene.empty() ? "<no scene>" : s_Loaded.scene, np::HardcoreText(m_Hardcore.load()));

    if (s_Decision != np::DeathRestartDecision::Restart) {
        std::string s_Line =
            fmt::format("death restart: 47 died ({}); not restarted: {}", s_Where, np::DeathRestartWhyNot(s_Decision));
        LogTo(np::LogTopic::Restart, "{}", s_Line);
        NoteRestart(std::move(s_Line));
        return;
    }

    m_Death.restartEvent.store(p_EventIndex);
    m_Death.cpdWatch.store(true);
    m_Death.restartDone.store(true);

    // The prestige restart's pending restart (or one already sent) covers it.
    if (m_RestartPending.exchange(true)) {
        std::string s_Line =
            fmt::format("death restart: 47 died ({}); a restart is already under way, so no second one", s_Where);
        LogTo(np::LogTopic::Restart, "{}", s_Line);
        NoteRestart(std::move(s_Line));
        return;
    }

    m_RestartCause.store(np::RestartCause::Death);
    m_RestartRequested.store(true);
    std::string s_Line = fmt::format("death restart: 47 died ({}); restart requested", s_Where);
    LogTo(np::LogTopic::Restart, "{}", s_Line);
    NoteRestart(std::move(s_Line));
}

// Logs a CpdSet's death, merces, gear and campaign keys while a death restart
// is under way, to show what the death put in the save. Event hook.
void NoPenalty::CheckDeathCpdSet(uint32_t p_EventIndex, std::string_view p_CpdSet) {
    if (!m_Death.cpdWatch.load())
        return;

    std::string s_Keys;

    for (const std::string_view s_Part :
         {std::string_view("Wounded"), std::string_view("MissionFailed"), std::string_view("ClientReqsFailed"),
          std::string_view("OptinPayoutObjective"), std::string_view("GameflowIndex"), std::string_view("MyPayout")}) {
        for (const np::JsonKeyValue& s_Entry : np::ScalarKeysContaining(p_CpdSet, s_Part))
            s_Keys += fmt::format("{}{} {}", s_Keys.empty() ? "" : ", ", s_Entry.key, s_Entry.value);
    }

    // What the protection should keep out of the save: none of these, or
    // their values from before the death.
    std::string s_Kept;

    for (const std::string_view s_Part : {std::string_view("MyMoney"), std::string_view("CPD_Campaign")}) {
        for (const np::JsonKeyValue& s_Entry : np::ScalarKeysContaining(p_CpdSet, s_Part))
            s_Kept += fmt::format("{}{} {}", s_Kept.empty() ? "" : ", ", s_Entry.key, s_Entry.value);
    }

    if (const auto s_Inventory = np::JsonStringArray(p_CpdSet, "InventoryItems"))
        s_Kept += fmt::format("{}InventoryItems {} items", s_Kept.empty() ? "" : ", ", s_Inventory->size());

    // The death keys are written back at the restart's scene clear, the
    // restarted mission's activation and its playing (RestoreDeathCpd); the
    // next safehouse visit clears the mark if a save still has it.
    LogTo(np::LogTopic::Restart,
          "death restart: CpdSet #{} after 47 died (event #{}): {}; merces, gear and campaign "
          "keys: {}; save protected: {}",
          p_EventIndex, m_Death.restartEvent.load(),
          s_Keys.empty()
              ? std::string(
                    "no Wounded, MissionFailed, ClientReqsFailed, OptinPayoutObjective, GameflowIndex or MyPayout key")
              : s_Keys,
          s_Kept.empty() ? std::string("none") : s_Kept, m_Death.isProtected.load() ? "yes" : "no");
}

// Game thread, when a mission attempt (not a restarted one) reaches playing.
// Keeps the death and mission CPD values to write back after a death restart.
void NoPenalty::KeepDeathCpd() {
    const auto s_Values = np::DeathCpdValues();
    std::string s_Line;
    bool s_Any = false;

    for (size_t i = 0; i < s_Values.size(); ++i) {
        ZEntityRef s_Entity;
        std::string s_Text;
        m_Death.cpdKept[i] = ReadCpd(s_Values[i], &s_Entity, &s_Text);
        s_Any |= m_Death.cpdKept[i].has_value();
        s_Line += fmt::format("{}{} ({}) {}", s_Line.empty() ? "" : ", ", s_Values[i].name, s_Values[i].cpdKey,
                              m_Death.cpdKept[i] ? CpdNumberText(s_Values[i].kind, *m_Death.cpdKept[i])
                                                 : fmt::format("<not read: {}>", s_Text));
    }

    // The mission brick's CPD may load after playing, so these may still be
    // the defaults (false, 0), which are also a playable mission's start values.
    const auto s_Mission = np::MissionCpdValues();
    const int s_Territory = m_ExitGuard.MissionTerritory();
    std::string s_MissionLine;

    for (size_t i = 0; i < s_Mission.size(); ++i) {
        ZEntityRef s_Entity;
        std::string s_Text;
        m_Death.missionCpdKept[i] = ReadCpd(s_Mission[i], &s_Entity, &s_Text);
        s_Any |= m_Death.missionCpdKept[i].has_value();
        s_MissionLine +=
            fmt::format("{}{} {}", s_MissionLine.empty() ? "" : ", ", MissionCpdLabel(s_Mission[i], s_Territory),
                        m_Death.missionCpdKept[i] ? CpdNumberText(s_Mission[i].kind, *m_Death.missionCpdKept[i])
                                                  : fmt::format("<not read: {}>", s_Text));
    }

    m_Death.haveKept = s_Any;
    LogTo(np::LogTopic::Restart, "death restart: CPD kept at the attempt's start: {}; mission brick: {}", s_Line,
          s_MissionLine);
}

// Game thread. Writes back the death and mission CPD values at a death
// restart's scene clear, the restarted mission's eLoading_SceneActivated and
// its playing.
void NoPenalty::RestoreDeathCpd(std::string_view p_Moment) {
    const auto s_Values = np::DeathCpdValues();
    const CpdRestore s_Restore = RestoreCpdValues(s_Values, m_Death.cpdKept, DeathCpdLabel);

    LogTo(np::LogTopic::Restart, "death restart: CPD written back at {}: {} of {} written, {} took effect: {}",
          p_Moment, s_Restore.written, s_Values.size(), s_Restore.took, s_Restore.line);
    RestoreMissionCpd(p_Moment);
}

// Game thread. Writes back the mission CPD values (np::MissionCpdValues). Runs
// with RestoreDeathCpd, and at the frame update after the stale
// "MissionFailed" OnTrue was blocked, when the mark has loaded.
void NoPenalty::RestoreMissionCpd(std::string_view p_Moment) {
    const auto s_Values = np::MissionCpdValues();
    const int s_Territory = m_ExitGuard.MissionTerritory();
    const CpdRestore s_Restore =
        RestoreCpdValues(s_Values, m_Death.missionCpdKept, [s_Territory](const np::MissionCpdValue& p_Value) {
            return MissionCpdLabel(p_Value, s_Territory);
        });

    LogTo(np::LogTopic::Restart, "death restart: mission CPD written back at {}: {} of {} written, {} took effect: {}",
          p_Moment, s_Restore.written, s_Values.size(), s_Restore.took, s_Restore.line);
}

// The payout HUD's "MissionFailed" OnTrue around a death restart
// (np::StaleFailWatch). A block requests the mark's write-back at the next
// frame update. Pin hook; rare, so it may log.
void NoPenalty::OnStaleFailPin(np::StaleFailPin p_Decision) {
    GuardedHook("death restart: logging the payout failure pin", [&] {
        if (p_Decision == np::StaleFailPin::Block) {
            // Only in the restarted mission (not the dying one's teardown).
            if (m_Death.staleFailWatch.GetState() == np::StaleFailWatch::State::Live)
                m_Death.missionCpdRestoreRequested.store(true);

            if (m_Death.staleFailBlocks.fetch_add(1) == 0)
                LogTo(np::LogTopic::Restart,
                      "death restart: blocked {:016x} OnTrue (payout HUD \"MissionFailed\") in the "
                      "restarted mission's load; mark written back at the next frame update",
                      np::kPayoutFailedChanged);
            return;
        }

        if (p_Decision == np::StaleFailPin::Pass)
            LogTo(np::LogTopic::Restart,
                  "death restart: {:016x} OnTrue (payout HUD \"MissionFailed\") after the restarted "
                  "mission's clock started: not blocked",
                  np::kPayoutFailedChanged);
    });
}

// Drops the death restart's safehouse protection once a CpdSet saves the
// death territory's failure mark cleared (np::RestartMarkSavedCleared). Event hook.
void NoPenalty::CheckRestartedCpdSet(uint32_t p_EventIndex, std::string_view p_CpdSet) {
    if (!m_ExitGuard.ForRestart())
        return;

    const np::Territory* s_Territory = np::TerritoryAt(m_ExitGuard.PendingUnalert());

    if (!s_Territory)
        return;

    const std::string s_Key = np::MissionFailedCpdKey(s_Territory->code);
    const std::optional<bool> s_Saved = np::CpdSetBool(p_CpdSet, s_Key);

    if (!np::RestartMarkSavedCleared(true, m_ExitGuard.AnySafehousePending(), m_IsSafehouse.load(), s_Saved))
        return;

    if (!m_ExitGuard.DropRestartProtection()) {
        LogTo(np::LogTopic::Restart,
              "death restart: CpdSet #{} saved {} false, but the death's safehouse protection was "
              "already gone or its visit under way; nothing dropped",
              p_EventIndex, s_Key);
        return;
    }

    m_KeepPlayable.outcome.store(np::KeepPlayableOutcome::None);
    m_KeepPlayable.territory.store(-1);
    m_Unalert.outcome.store(np::UnalertOutcome::None);
    m_Unalert.shown.store(np::kNoUnalert);
    m_Exit.failedRecord.store(np::FailedRecord::None);

    LogTo(np::LogTopic::Restart,
          "death restart: CpdSet #{} saved {} false: the death's safehouse protection is dropped", p_EventIndex, s_Key);
    DeletePendingExit(fmt::format("CpdSet #{} saved {} false", p_EventIndex, s_Key));
}

// Game thread, at eLoading_ScenePlaying (np::DeathCpdAtPlaying).
void NoPenalty::DeathCpdAtPlaying() {
    const np::DeathCpdStep s_Step =
        np::DeathCpdAtPlaying(m_AutoRestartDeath.load(), m_MissionOrTeardown.load(), m_Death.restorePending);

    switch (s_Step) {
        case np::DeathCpdStep::None: break;
        case np::DeathCpdStep::Keep: KeepDeathCpd(); break;
        case np::DeathCpdStep::Restore:
            m_Death.restorePending = false;
            RestoreDeathCpd("the restarted mission reaching playing");
            break;
        case np::DeathCpdStep::Drop:
            m_Death.restorePending = false;
            LogTo(np::LogTopic::Restart,
                  "death restart: a scene other than the restarted mission reached playing; the CPD "
                  "check for the restarted mission is dropped");
            break;
    }
}

// The restarted mission failed on its own, so its failure counts as in the
// base game: clears the tracked outcomes and the pending-exit file. Pin hook,
// any thread; rare, so it may log and delete the file.
void NoPenalty::OnRestartProtectionDropped() {
    m_KeepPlayable.outcome.store(np::KeepPlayableOutcome::None);
    m_KeepPlayable.territory.store(-1);
    m_Unalert.outcome.store(np::UnalertOutcome::None);
    m_Unalert.shown.store(np::kNoUnalert);

    LogTo(np::LogTopic::Restart,
          "death restart: the restarted mission failed on its own ({:016x} Out ran unblocked): "
          "the death's safehouse protection is dropped",
          np::kFailureGate);
    DeletePendingExit("the restarted mission failed on its own");
}
