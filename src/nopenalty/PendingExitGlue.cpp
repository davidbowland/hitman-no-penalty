// The pending-exit file: writing, restoring and deleting it, and the failed record.
#include "NoPenalty.h"

#include "NoPenaltyInternal.h"
#include "ModLog.h"
#include "NpLogTopics.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string_view>
#include <system_error>

using np::LogError;
using namespace npglue;

namespace {

// The pending-exit file in the mods folder; empty when that folder is unknown.
std::filesystem::path PendingExitPath() {
    const std::filesystem::path s_Directory = np::ModDirectory();
    return s_Directory.empty() ? s_Directory : s_Directory / np::kPendingExitFileName;
}

int64_t UnixNowSeconds() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
        .count();
}

// The un-alert as the log says it.
std::string UnalertLabel(int p_Unalert) {
    if (p_Unalert == np::kNoUnalert)
        return "none (showdown)";

    if (const np::Territory* s_Territory = np::TerritoryAt(p_Unalert))
        return std::string(s_Territory->code);

    return "territory unknown";
}

} // namespace

// Writes the pending-exit file from the first-block record, through a
// temporary file renamed over any earlier one. Pin hook, any thread; once per
// exit. Never throws; on failure the protection is in memory only.
void NoPenalty::WritePendingExit() {
    GuardedHook("pending exit: writing", [&] {
        const std::filesystem::path s_Path = PendingExitPath();

        if (s_Path.empty()) {
            LogError("pending exit: not written: the mods folder is unknown");
            return;
        }

        np::PendingExit s_Exit;
        s_Exit.writtenUnix = UnixNowSeconds();
        const np::ExitGuard::FirstBlockRecord s_Record = m_ExitGuard.GetFirstBlockRecord();
        s_Exit.unalert = s_Record.unalert;
        s_Exit.alertedAtStart = s_Record.alertedAtStart;
        s_Exit.keepPlayable = s_Record.keepPlayable;
        s_Exit.deathRestart = s_Record.forRestart;
        {
            std::lock_guard s_Lock(m_SnapshotMutex);
            s_Exit.scene = m_Snapshot.scene;
        }

        const std::string s_Text = np::FormatPendingExit(s_Exit);
        std::filesystem::path s_Temp = s_Path;
        s_Temp += ".tmp";
        std::error_code s_Error;
        std::lock_guard s_Lock(m_Exit.pendingExitMutex);
        // This file replaces the one whose delete failed.
        m_Exit.pendingExitDeleteRetry.store(false);
        bool s_Written = false;
        {
            std::ofstream s_Out(s_Temp, std::ios::binary | std::ios::trunc);

            if (s_Out) {
                s_Out.write(s_Text.data(), static_cast<std::streamsize>(s_Text.size()));
                s_Out.close();
                s_Written = static_cast<bool>(s_Out);
            }
        }

        if (s_Written)
            std::filesystem::rename(s_Temp, s_Path, s_Error);

        if (!s_Written || s_Error) {
            std::filesystem::remove(s_Temp, s_Error);
            LogError("pending exit: could not write {}{}", s_Path.string(), s_Written ? " (rename failed)" : "");
            return;
        }

        m_Exit.pendingExitFile.store(true);
        LogTo(np::LogTopic::Exit, "pending exit: wrote {} (scene {}, un-alert {}, alerted at the mission's start {})",
              s_Path.string(), s_Exit.scene.empty() ? "<unknown>" : s_Exit.scene, UnalertLabel(s_Exit.unalert),
              np::AlertedAtStartLabel(s_Exit.alertedAtStart));
    });
}

// At init, before the hooks: restores the safehouse protection from a
// pending-exit file left by an earlier run, however old. An unreadable file is
// deleted and ignored.
void NoPenalty::RestorePendingExit() {
    GuardedHook("pending exit: restoring", [&] {
        const std::filesystem::path s_Path = PendingExitPath();
        std::error_code s_Error;

        if (s_Path.empty() || !std::filesystem::exists(s_Path, s_Error)) {
            LogTo(np::LogTopic::Exit, "pending exit: no {}", np::kPendingExitFileName);
            return;
        }

        std::string s_Text;
        {
            std::ifstream s_In(s_Path, std::ios::binary);
            s_Text.assign(std::istreambuf_iterator<char>(s_In), std::istreambuf_iterator<char>());
        }

        const std::optional<np::PendingExit> s_Exit = np::ParsePendingExit(s_Text);

        if (!s_Exit) {
            std::filesystem::remove(s_Path, s_Error);
            LogError("pending exit: {} is unreadable ({} bytes); deleted", s_Path.string(), s_Text.size());
            return;
        }

        const int64_t s_AgeSeconds = UnixNowSeconds() - s_Exit->writtenUnix;

        m_ExitGuard.RestoreSafehouse(s_Exit->unalert, s_Exit->alertedAtStart, s_Exit->keepPlayable,
                                     s_Exit->deathRestart);
        m_Exit.pendingExitFile.store(true);

        // As at the exit's first block.
        m_KeepPlayable.territory.store(s_Exit->keepPlayable ? m_ExitGuard.PendingUnalert() : -1);
        m_KeepPlayable.outcome.store(s_Exit->keepPlayable ? np::KeepPlayableOutcome::Pending
                                                          : np::KeepPlayableOutcome::None);

        if (s_Exit->keepPlayable)
            LogTo(np::LogTopic::Exit, "keep playable: restored from the pending exit");

        const int s_Unalert = m_ExitGuard.PendingUnalert();
        m_Unalert.shown.store(s_Unalert);
        m_Unalert.outcome.store(np::UnalertOutcomeFor(s_Unalert));

        LogTo(np::LogTopic::Exit,
              "pending exit: {} found (scene {}, written {} min ago, un-alert {}, alerted at the "
              "mission's start {}): safehouse protection restored",
              s_Path.string(), s_Exit->scene, s_AgeSeconds / 60, UnalertLabel(s_Unalert),
              np::AlertedAtStartLabel(s_Exit->alertedAtStart));
    });
}

// Deletes the pending-exit file if this run wrote or restored it. Never throws.
void NoPenalty::DeletePendingExit(std::string_view p_Why) {
    GuardedHook("pending exit: deleting", [&] {
        if (!m_Exit.pendingExitFile.exchange(false))
            return;

        const std::filesystem::path s_Path = PendingExitPath();
        std::error_code s_Error;
        std::lock_guard s_Lock(m_Exit.pendingExitMutex);

        if (s_Path.empty() || (!std::filesystem::remove(s_Path, s_Error) && s_Error)) {
            // Left behind, the file would protect a safehouse scene at the next
            // game start: retried (RetryPendingFiles).
            m_Exit.pendingExitDeleteRetry.store(!s_Path.empty());
            LogError("pending exit: could not delete {} ({}): {}; retrying", s_Path.string(), s_Error.message(), p_Why);
            return;
        }

        LogTo(np::LogTopic::Exit, "pending exit: deleted {}: {}", s_Path.string(), p_Why);
    });
}

// Game thread, every frame: retries a failed delete of the pending-exit file
// and a failed write or delete of the pending-tools file, each at most every
// kPendingFileRetryMs. Logs only the retry that succeeds.
void NoPenalty::RetryPendingFiles() {
    const bool s_ExitRetry = m_Exit.pendingExitDeleteRetry.load();
    const bool s_ToolsRetry = m_Tools.syncRetry.load();

    if (!s_ExitRetry && !s_ToolsRetry)
        return;

    const int64_t s_Now = SteadyNowMs();

    if (s_Now < m_PendingFileRetryDueMs)
        return;

    m_PendingFileRetryDueMs = s_Now + kPendingFileRetryMs;

    if (s_ToolsRetry)
        SyncPendingTools("retry", true);

    if (!s_ExitRetry)
        return;

    GuardedHook("pending exit: retrying the delete", [&] {
        std::lock_guard s_Lock(m_Exit.pendingExitMutex);

        // Rewritten since (a new exit): that file is wanted.
        if (!m_Exit.pendingExitDeleteRetry.load() || m_Exit.pendingExitFile.load())
            return;

        const std::filesystem::path s_Path = PendingExitPath();
        std::error_code s_Error;

        if (!std::filesystem::remove(s_Path, s_Error) && s_Error)
            return;

        m_Exit.pendingExitDeleteRetry.store(false);
        LogTo(np::LogTopic::Exit, "pending exit: deleted {} on retry", s_Path.string());
    });
}

// At each CpdSet: deletes the pending-exit file once the protection is saved
// (np::CpdSetSavesPendingExit). p_TotalFailed is its CampaignTotalFailed
// value, if any.
void NoPenalty::CheckCpdSetSavesPendingExit(uint32_t p_EventIndex, std::optional<std::string_view> p_TotalFailed,
                                            bool p_FailedClearSaved) {
    const bool s_InVisit = m_IsSafehouse.load() && m_ExitGuard.InSafehouseVisit();
    const bool s_Leaving = m_Exit.leavingProtectedVisit.load();
    const uint32_t s_Queued = m_ExitGuard.QueuedIncrements();
    // Not run yet, or still retrying its lookup.
    const bool s_UnalertPending =
        m_ExitGuard.PendingUnalert() != np::kNoUnalert || m_Unalert.retry.load() != np::kNoUnalert;

    if (np::CpdSetSavesPendingExit({
            .filePending = m_Exit.pendingExitFile.load(),
            .hasCampaignTotalFailed = p_TotalFailed.has_value() || p_FailedClearSaved,
            .inOrLeavingProtectedVisit = s_InVisit || s_Leaving,
            .queuedIncrements = s_Queued,
            .unalertPending = s_UnalertPending,
        })) {
        DeletePendingExit(fmt::format("CpdSet #{} saved {} {}", p_EventIndex,
                                      p_TotalFailed ? fmt::format("CampaignTotalFailed {}", *p_TotalFailed)
                                                    : std::string("the kept-playable mission's cleared failed mark"),
                                      s_InVisit ? "in the protected safehouse visit" : "as the safehouse was left"));
        return;
    }

    // Any save in the protected visit: once the visit is left, the file is
    // deleted even if the protection was incomplete (it lasts one visit).
    if (m_Exit.pendingExitFile.load() && (s_InVisit || s_Leaving))
        m_Exit.protectedVisitSaved.store(true);

    if (m_Exit.pendingExitFile.load() && p_TotalFailed && (s_InVisit || s_Leaving))
        LogTo(np::LogTopic::Exit,
              "pending exit: CpdSet #{} has CampaignTotalFailed {} before the protection is complete ({} increment(s) "
              "still queued, un-alert {}); {} kept",
              p_EventIndex, *p_TotalFailed, s_Queued, s_UnalertPending ? "not run yet" : "done or none",
              np::kPendingExitFileName);
}

// The failed-count check said GetFalse with the pending-exit file present:
// deletes the file when nothing is left for a save to carry
// (np::FailedCheckEndsPendingExit). Pin hook, any thread; once per visit.
void NoPenalty::OnFailedCheckNotHigher() {
    const bool s_InVisit = m_IsSafehouse.load() && m_ExitGuard.InSafehouseVisit();

    if (!s_InVisit)
        return;

    const bool s_PickBlocked = m_ExitGuard.SafehouseBlocked(np::BlockPair::SafehousePick);
    const uint32_t s_Queued = m_ExitGuard.QueuedIncrements();
    const bool s_CampaignBlocked = m_ExitGuard.SafehouseBlocked(np::BlockPair::SafehouseCampaign);
    const bool s_UnalertPending =
        m_ExitGuard.PendingUnalert() != np::kNoUnalert || m_Unalert.retry.load() != np::kNoUnalert;

    if (np::FailedCheckEndsPendingExit({
            .filePending = m_Exit.pendingExitFile.load(),
            .inProtectedVisit = s_InVisit,
            .pickBlocked = s_PickBlocked,
            .queuedIncrements = s_Queued,
            .campaignCheckBlocked = s_CampaignBlocked,
            .unalertPending = s_UnalertPending,
        })) {
        DeletePendingExit(fmt::format(
            "{:016x} (\"IfCurrentFailedIsHigher\") GetFalse with nothing left for a save to carry", np::kFailedCheck));
        return;
    }

    LogTo(np::LogTopic::Exit,
          "pending exit: {:016x} GetFalse in the protected safehouse visit; {} kept (pick blocked {}, {} "
          "increment(s) queued, campaign-failed check blocked {}, un-alert {})",
          np::kFailedCheck, np::kPendingExitFileName, s_PickBlocked ? "yes" : "no", s_Queued,
          s_CampaignBlocked ? "yes" : "no", s_UnalertPending ? "not run yet" : "done or none");
}

// At each CpdSet (p_CpdSet, its JSON): after an exit's first block, the first
// CpdSet carrying the exited mission's _MissionFailed key logs whether the
// save recorded the failure (np::NextFailedRecord). Once per arm.
void NoPenalty::UpdateFailedRecord(uint32_t p_EventIndex, std::string_view p_CpdSet) {
    auto s_Current = m_Exit.failedRecord.load();

    if (s_Current != np::FailedRecord::NotYetSaved)
        return;

    const np::Territory* s_Territory = np::TerritoryAt(m_Exit.failedRecordTerritory.load());
    const std::string s_Key = s_Territory ? np::MissionFailedCpdKey(s_Territory->code) : std::string();
    const std::vector<np::JsonKeyValue> s_Entries = np::ScalarKeysWithSuffix(p_CpdSet, "_MissionFailed");
    const np::FailedRecord s_Next = np::NextFailedRecord(np::FailedRecord::NotYetSaved, s_Entries, s_Key);

    if (s_Next == np::FailedRecord::NotYetSaved)
        return;

    // Fails when a new arm or first block changed it meanwhile.
    if (!m_Exit.failedRecord.compare_exchange_strong(s_Current, s_Next))
        return;

    LogTo(np::LogTopic::Exit, "exit guard: CpdSet #{} saved the exited mission's failure mark ({}): {}", p_EventIndex,
          s_Key.empty() ? std::string("any _MissionFailed key") : s_Key,
          s_Next == np::FailedRecord::Recorded ? "recorded as failed" : "not recorded as failed");
}
