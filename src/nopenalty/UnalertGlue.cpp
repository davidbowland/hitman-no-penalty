// The un-alert and keeping the exited mission playable.
#include "NoPenalty.h"

#include "CpdWrite.h"
#include "NoPenaltyInternal.h"
#include "EntityRead.h"
#include "ModLog.h"
#include "NpLogTopics.h"

#include <algorithm>
#include <string_view>

using namespace npglue;

namespace {

// "<Code> Is Failed" for the log: its referenced CPD bool's and its own
// m_bValue, or why they could not be read.
std::string FailedText(const np::Territory& p_Territory) {
    std::string s_Reason;
    const ZEntityRef s_Proxy = FindBrickEntity(np::kSafehouseBrick, p_Territory.isFailed, &s_Reason);

    if (!s_Proxy)
        return fmt::format("{:016x} not found: {}", p_Territory.isFailed, s_Reason);

    std::string s_RefText;
    std::string s_TargetText = "<no target>";
    std::string s_ProxyText;
    const ZEntityRef s_Target = ReadEntityRefProperty(s_Proxy, kValueEntityProperty, &s_RefText);

    if (s_Target)
        ReadBoolProperty(s_Target, kBoolValueName, &s_TargetText);

    ReadBoolProperty(s_Proxy, kBoolValueName, &s_ProxyText);
    return fmt::format("{}; target {}, proxy {}", s_RefText, s_TargetText, s_ProxyText);
}

// The captured output pins, named where known.
std::string CapturedOutputs(const UnalertCapture& p_Capture) {
    if (p_Capture.targetOutputCount == 0)
        return "none";

    std::string s_Text;
    const size_t s_Kept = std::min(p_Capture.targetOutputCount, p_Capture.targetOutputs.size());

    for (size_t i = 0; i < s_Kept; ++i) {
        const uint32_t s_Pin = p_Capture.targetOutputs[i];
        const std::string_view s_Name = np::PinName(s_Pin);
        s_Text += (s_Text.empty() ? "" : " ") + (s_Name.empty() ? fmt::format("0x{:08X}", s_Pin) : std::string(s_Name));
    }

    if (p_Capture.targetOutputCount > s_Kept)
        s_Text += fmt::format(" (+{} more)", p_Capture.targetOutputCount - s_Kept);

    return s_Text;
}

} // namespace

// Game thread, every frame. Runs the pending un-alert in the protected
// safehouse visit (np::ExitGuard::TakeUnalert). A failed lookup is retried
// every frame while np::UnalertRetryAllowed, then given up with nothing
// changed.
void NoPenalty::RunRequestedUnalert() {
    const int64_t s_Now = SteadyNowMs();
    int s_Territory = m_ExitGuard.TakeUnalert(s_Now);

    if (s_Territory != np::kNoUnalert) {
        m_Unalert.attempts = 0;
        m_Unalert.firstAttemptMs = s_Now;
    }
    else {
        s_Territory = m_Unalert.retry.exchange(np::kNoUnalert);

        if (s_Territory == np::kNoUnalert)
            return;
    }

    if (!m_IsSafehouse.load()) {
        LogDroppedUnalert(s_Territory, "the safehouse is no longer loaded");
        return;
    }

    const uint32_t s_Attempt = ++m_Unalert.attempts;
    std::string s_Failure;

    if (UnalertTerritory(s_Territory, &s_Failure)) {
        ClearFailedMark(s_Territory);
        return;
    }

    const np::Territory& s_Known = np::Territories()[s_Territory];
    const int64_t s_Elapsed = s_Now - m_Unalert.firstAttemptMs;

    if (np::UnalertRetryAllowed(s_Attempt, s_Elapsed)) {
        if (s_Attempt == 1)
            LogTo(np::LogTopic::Exit, "unalert: {}: {}; retrying every frame (at least {} frames and {} ms)",
                  s_Known.code, s_Failure, np::kUnalertRetryFrames, np::kUnalertRetryMs);

        m_Unalert.retry.store(s_Territory);
        return;
    }

    m_Unalert.outcome.store(np::UnalertOutcome::NotFound);
    LogTo(np::LogTopic::Exit, "unalert: {}: {} (gave up after {} attempts over {} ms); nothing changed", s_Known.code,
          s_Failure, s_Attempt, s_Elapsed);
    ClearFailedMark(s_Territory);
}

// Game thread, in the protected safehouse visit. Takes the exited territory
// off alert: if its alerted CPD bool (the one "<Code> Is Alerted" reads) is
// true, sets its m_bValue false through the engine's property setter, which
// runs the change handlers. The SetFalse and WriteBool input pins have no
// effect on this bool. A later CpdSet confirms the save (OnEventSent).
// Returns false, with *p_Failure set and nothing changed, when the lookup
// failed, so the caller may retry; true otherwise.
bool NoPenalty::UnalertTerritory(int p_Territory, std::string* p_Failure) {
    const np::Territory* s_Known = np::TerritoryAt(p_Territory);

    if (!s_Known) {
        m_Unalert.outcome.store(np::UnalertOutcome::UnknownTerritory);
        LogTo(np::LogTopic::Exit, "unalert: territory unknown (not in the {}-location table); nothing un-alerted",
              np::kTerritoryCount);
        return true;
    }

    const np::Territory& s_Territory = *s_Known;
    const std::string_view s_Code = s_Territory.code;
    CpdBool s_Bool = FindCpdBool(s_Territory.isAlerted);

    if (!s_Bool.proxy) {
        *p_Failure =
            fmt::format("\"{} Is Alerted\" {:016x} not found: {}", s_Code, s_Territory.isAlerted, s_Bool.reason);
        return false;
    }

    if (!s_Bool.target) {
        *p_Failure = fmt::format("\"{} Is Alerted\" {}: {}; no CPD bool to write", s_Code, EntityText(s_Bool.proxy),
                                 s_Bool.refText);
        return false;
    }

    // Only the CPD bool's own value decides; the proxy's is for the log.
    if (!s_Bool.value) {
        *p_Failure = fmt::format("\"{} Is Alerted\" {}: {}; the CPD bool's value is not readable ({}; proxy {})",
                                 s_Code, EntityText(s_Bool.proxy), s_Bool.refText, s_Bool.targetText, s_Bool.proxyText);
        return false;
    }

    // Every location's CPD bool has the same entity id (one CPD helper
    // template per location); the address tells the instances apart.
    LogTo(np::LogTopic::Exit,
          "unalert: {}: \"{} Is Alerted\" {}: {} at {}; before: target {}, proxy {}; \"{} Is Failed\": {}", s_Code,
          s_Code, EntityText(s_Bool.proxy), s_Bool.refText, fmt::ptr(s_Bool.target.m_pObj), s_Bool.targetText,
          s_Bool.proxyText, s_Code, FailedText(s_Territory));

    const np::AlertedAtStart s_Start = m_ExitGuard.UnalertAlertedAtStart();

    // Alerted now: cleared whether or not it was at the mission's start (the
    // exit's failure mark plus an alert would end the campaign).
    if (!*s_Bool.value) {
        m_Unalert.outcome.store(np::UnalertOutcome::NotAlerted);
        LogTo(np::LogTopic::Exit, "unalert: {}: not alerted (alerted at the mission's start: {}); nothing written",
              s_Code, np::AlertedAtStartLabel(s_Start));
        return true;
    }

    LogTo(np::LogTopic::Exit, "unalert: {}: alerted (alerted at the mission's start: {}); clearing it", s_Code,
          np::AlertedAtStartLabel(s_Start));

    m_Unalert.conditionOnFalseSeen.store(false);
    m_Unalert.checkOnFalseSeen.store(false);
    m_Unalert.sentAtMs.store(std::max<int64_t>(SteadyNowMs(), 1));

    // The pin hook's capture covers the write.
    UnalertCapture s_Capture;
    s_Capture.target = s_Bool.target.m_pObj;
    const CpdBoolClear s_Clear = ClearCpdBool(s_Bool, &s_Capture);
    const bool s_Effect = s_Clear.after == false;

    LogTo(np::LogTopic::Exit,
          "unalert: {}: alerted now: {} set false (setter returned {}{}); after: target {}, "
          "proxy {}; during it: target outputs {} (OnFalse {}), "
          "{:016x} OnFalse {}, {:016x} OnFalse {}; {}",
          s_Code, kBoolValueName, s_Clear.ok ? "true" : "false",
          s_Clear.fault ? fmt::format(", fault 0x{:08X}", static_cast<uint32_t>(s_Clear.fault)) : std::string(),
          s_Bool.targetText, s_Bool.proxyText, CapturedOutputs(s_Capture), s_Capture.targetOnFalse ? "yes" : "no",
          np::kAnyCampaignFailCondition, s_Capture.conditionOnFalse ? "yes" : "no", np::kCheckCampaignFail,
          s_Capture.checkOnFalse ? "yes" : "no", s_Effect ? "took effect" : "no effect");

    if (s_Effect) {
        m_Unalert.outcome.store(np::UnalertOutcome::SetInMemory);
        LogTo(np::LogTopic::Exit, "unalert: {}: set in memory; waiting for a CpdSet with {} false", s_Code,
              np::AlertedCpdKey(s_Code));
        return true;
    }

    m_Unalert.outcome.store(np::UnalertOutcome::NoEffect);
    LogTo(np::LogTopic::Exit, "unalert: {}: still alerted after the {} write", s_Code, kBoolValueName);
    return true;
}

// Game thread, right after the un-alert, when the exit kept its mission
// playable. Clears the exited territory's failed CPD bool (the one "<Code> Is
// Failed" reads, saved as Mild<Code>_MissionFailed) the way UnalertTerritory
// clears the alerted one. If it reads back false, the queued failed-count
// increments are dropped; otherwise SendQueuedIncrements sends them as usual.
// Runs once per exit, while the outcome is Pending.
void NoPenalty::ClearFailedMark(int p_Territory) {
    if (!m_ExitGuard.KeepPlayable() || m_KeepPlayable.outcome.load() != np::KeepPlayableOutcome::Pending)
        return;

    const np::Territory* s_Known = np::TerritoryAt(p_Territory);

    if (!s_Known) {
        m_KeepPlayable.outcome.store(np::KeepPlayableOutcome::UnknownTerritory);
        LogTo(np::LogTopic::Exit, "keep playable: the exited mission's territory is unknown; left failed");
        return;
    }

    const np::Territory& s_Territory = *s_Known;
    const std::string_view s_Code = s_Territory.code;
    const std::string s_Key = np::MissionFailedCpdKey(s_Code);
    CpdBool s_Bool = FindCpdBool(s_Territory.isFailed);

    if (!s_Bool.proxy) {
        m_KeepPlayable.outcome.store(np::KeepPlayableOutcome::NotFound);
        LogTo(np::LogTopic::Exit, "keep playable: {}: \"{} Is Failed\" {:016x} not found: {}; left failed", s_Code,
              s_Code, s_Territory.isFailed, s_Bool.reason);
        return;
    }

    if (!s_Bool.target) {
        m_KeepPlayable.outcome.store(np::KeepPlayableOutcome::NotFound);
        LogTo(np::LogTopic::Exit, "keep playable: {}: \"{} Is Failed\" {}: {}; no CPD bool to write; left failed",
              s_Code, s_Code, EntityText(s_Bool.proxy), s_Bool.refText);
        return;
    }

    LogTo(np::LogTopic::Exit, "keep playable: {}: \"{} Is Failed\" {}: {} at {}; before: target {}, proxy {}", s_Code,
          s_Code, EntityText(s_Bool.proxy), s_Bool.refText, fmt::ptr(s_Bool.target.m_pObj), s_Bool.targetText,
          s_Bool.proxyText);

    if (!s_Bool.value) {
        m_KeepPlayable.outcome.store(np::KeepPlayableOutcome::NotFound);
        LogTo(np::LogTopic::Exit,
              "keep playable: {}: the failed CPD bool's value is not readable; nothing written, left failed", s_Code);
        return;
    }

    if (!*s_Bool.value) {
        m_KeepPlayable.outcome.store(np::KeepPlayableOutcome::NotFailed);
        LogTo(np::LogTopic::Exit, "keep playable: {}: not marked failed; nothing written", s_Code);
        return;
    }

    const CpdBoolClear s_Clear = ClearCpdBool(s_Bool);

    LogTo(np::LogTopic::Exit, "keep playable: {}: {} set false (setter returned {}{}); after: target {}, proxy {}; {}",
          s_Code, kBoolValueName, s_Clear.ok ? "true" : "false",
          s_Clear.fault ? fmt::format(", fault 0x{:08X}", static_cast<uint32_t>(s_Clear.fault)) : std::string(),
          s_Bool.targetText, s_Bool.proxyText, s_Clear.after == false ? "took effect" : "no effect");

    if (s_Clear.after != false) {
        m_KeepPlayable.outcome.store(np::KeepPlayableOutcome::NoEffect);
        LogTo(np::LogTopic::Exit, "keep playable: {}: still failed after the {} write; left failed", s_Code,
              kBoolValueName);
        return;
    }

    m_KeepPlayable.outcome.store(np::KeepPlayableOutcome::SetInMemory);
    const uint32_t s_Dropped = m_ExitGuard.TakeIncrements();
    LogTo(np::LogTopic::Exit,
          "keep playable: {}: failed mark cleared in memory; waiting for a CpdSet with {} false; {} "
          "queued increment(s) dropped",
          s_Code, s_Key, s_Dropped);
}

// The kept-playable clear will not run (the visit ended or the game quit
// first). Logs once.
void NoPenalty::DropKeepPlayable(std::string_view p_Why) {
    if (!m_ExitGuard.KeepPlayable() || m_KeepPlayable.outcome.load() != np::KeepPlayableOutcome::Pending)
        return;

    m_KeepPlayable.outcome.store(np::KeepPlayableOutcome::Dropped);
    LogTo(np::LogTopic::Exit, "keep playable: failed mark not cleared: {}", p_Why);
}

// After the kept-playable clear, whether the CpdSet saves the territory's
// Mild<Code>_MissionFailed as false. The first such CpdSet confirms the
// clear; one that still has it true is logged.
bool NoPenalty::CheckKeptPlayableSaved(uint32_t p_EventIndex, std::string_view p_CpdSet) {
    const auto s_Outcome = m_KeepPlayable.outcome.load();
    const np::Territory* s_Territory = np::TerritoryAt(m_KeepPlayable.territory.load());

    if ((s_Outcome != np::KeepPlayableOutcome::SetInMemory && s_Outcome != np::KeepPlayableOutcome::Confirmed) ||
        !s_Territory)
        return false;

    const std::string_view s_Code = s_Territory->code;
    const std::string s_Key = np::MissionFailedCpdKey(s_Code);

    for (const np::JsonKeyValue& s_Entry : np::ScalarKeysWithSuffix(p_CpdSet, "_MissionFailed")) {
        if (s_Entry.key != s_Key)
            continue;

        if (s_Entry.value == "false") {
            if (s_Outcome == np::KeepPlayableOutcome::SetInMemory) {
                m_KeepPlayable.outcome.store(np::KeepPlayableOutcome::Confirmed);
                LogTo(np::LogTopic::Exit, "keep playable: {}: confirmed in the save (CpdSet #{} {} false)", s_Code,
                      p_EventIndex, s_Key);
            }

            return true;
        }

        LogTo(np::LogTopic::Exit, "keep playable: {}: CpdSet #{} has {} {} after the clear", s_Code, p_EventIndex,
              s_Key, s_Entry.value);
        return false;
    }

    return false;
}

// Logs a pending un-alert that will never run.
void NoPenalty::LogDroppedUnalert(int p_Pending, std::string_view p_Why) {
    if (p_Pending == np::kNoUnalert)
        return;

    const np::Territory* s_Territory = np::TerritoryAt(p_Pending);

    if (!s_Territory) {
        LogTo(np::LogTopic::Exit, "unalert: not done (territory unknown): {}", p_Why);
        return;
    }

    m_Unalert.outcome.store(np::UnalertOutcome::Dropped);
    LogTo(np::LogTopic::Exit, "unalert: {} not done: {}", s_Territory->code, p_Why);
    DropKeepPlayable(p_Why);
}

// At the safehouse's scene clear after an un-alert: whether the campaign-fail
// condition and check turned false in that scene.
void NoPenalty::LogUnalertSummary() {
    if (m_Unalert.sentAtMs.exchange(0) == 0)
        return;

    LogTo(np::LogTopic::Exit,
          "unalert: in this safehouse scene after the un-alert: {:016x} (\"AnyCampaignFailCondition\") "
          "OnFalse {}, {:016x} (\"CheckCampaignFail\") OnFalse {}",
          np::kAnyCampaignFailCondition, m_Unalert.conditionOnFalseSeen.exchange(false) ? "seen" : "not seen",
          np::kCheckCampaignFail, m_Unalert.checkOnFalseSeen.exchange(false) ? "seen" : "not seen");
}
