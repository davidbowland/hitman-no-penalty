#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "ExitGuard.h"
#include "Territory.h"
#include "Watch.h"

namespace np {

// The exited mission's failure as the save records it, logged once. The
// exit's CpdSet still carries Mild<Loc>_MissionFailed true: the mission's
// syndicate generator writes it, and the mod does not block that. The
// in-mission "Mission_Failed" flag does not reflect it.
enum class FailedRecord : uint8_t {
    None,        // no armed exit blocked since arming
    NotYetSaved, // blocked; no CpdSet with the mission's _MissionFailed key yet
    Recorded,    // a CpdSet has it true
    NotRecorded, // a CpdSet has it false
};

// The record after a CpdSet whose *_MissionFailed entries are p_Entries.
// Changes only from NotYetSaved, and only when the CpdSet carries p_Key (the
// exited territory's MissionFailedCpdKey). An empty p_Key (unknown territory
// or showdown) matches any *_MissionFailed key; Recorded when one is true.
FailedRecord NextFailedRecord(FailedRecord p_Current, std::span<const JsonKeyValue> p_Entries, std::string_view p_Key);

// The pending-exit file keeps the safehouse protection across a game restart.
// The game saves the failed count only in a CpdSet sent when the player leaves
// the safehouse, so quitting before then would otherwise lose the protection.
// The first block writes the file in the mods folder; the next mod load
// restores the protection from it (ExitGuard::RestoreSafehouse). It is deleted
// once the protected visit is saved (CpdSetSavesPendingExit), has nothing to
// save (FailedCheckEndsPendingExit), or a death restart's protection is dropped
// (DeathRestartGlue.cpp).
inline constexpr std::string_view kPendingExitFileName = "nopenalty-pending-exit.txt";

// A pending-exit file older than this is deleted and ignored.
inline constexpr int64_t kPendingExitMaxAgeSeconds = 7 * 24 * 60 * 60;

struct PendingExit {
    int64_t writtenUnix = 0;  // system clock, seconds since 1970-01-01 UTC
    std::string scene;        // the exited mission's scene resource (for the log)
    int unalert = kNoUnalert; // a territory index, kUnknownTerritory, or kNoUnalert (a showdown)
    AlertedAtStart alertedAtStart = AlertedAtStart::Unknown; // the territory, when the mission began
    bool keepPlayable = false;                               // ExitGuard::KeepPlayable at the first block
    bool deathRestart = false; // ExitGuard::ForRestart at the first block (a death's restart, not an exit)
};

// The file's text: a comment line, then one per line: version=1,
// written=<unix seconds>, scene=<resource> (line breaks dropped),
// unalert=<territory code>|unknown|none, alerted_at_start=yes|no|unknown,
// keep_playable=yes|no and death_restart=yes|no.
std::string FormatPendingExit(const PendingExit& p_Exit);

// The file's text read back (any order; "#" comments, blank lines and CR
// ignored); empty unless it has version=1, a numeric written and a scene. A
// missing or unrecognized unalert is kUnknownTerritory, and alerted_at_start
// is AlertedAtStart::Unknown; keep_playable and death_restart are true only
// for "yes".
std::optional<PendingExit> ParsePendingExit(std::string_view p_Text);

// Older than kPendingExitMaxAgeSeconds at p_NowUnix. A time in the future
// (clock changed) is not stale.
bool PendingExitStale(int64_t p_WrittenUnix, int64_t p_NowUnix);

// Whether a CpdSet saved the pending exit's protection, so its file can be
// deleted: the file is pending, the CpdSet carries CampaignTotalFailed, it
// was sent in the protected safehouse visit or while leaving it, and no
// increment or un-alert is still to run. The caller also sets
// hasCampaignTotalFailed for a CpdSet that saves a kept-playable mission's
// cleared Mild<Code>_MissionFailed, since no increment is sent then.
struct CpdSetSaveInputs {
    bool filePending = false;
    bool hasCampaignTotalFailed = false;
    bool inOrLeavingProtectedVisit = false;
    uint32_t queuedIncrements = 0;
    bool unalertPending = false;
};

bool CpdSetSavesPendingExit(const CpdSetSaveInputs& p_Inputs);

// The output pin signal is kFailedCheck's GetFalse ("not higher").
// "IfCurrentFailedIsHigher" compares the failed count with the saved
// "Previous Failed" as a safehouse visit starts; only GetTrue leads to the
// alert pick. After a showdown's exit it says GetFalse, so no CpdSet would
// ever carry CampaignTotalFailed to end the pending exit.
bool IsFailedCheckNotHigher(uint64_t p_EntityId, uint32_t p_PinId);

// Whether the failed-count check saying "not higher" ends the pending exit,
// so its file can be deleted: the file is pending, the check ran in the
// protected safehouse visit, no pick was blocked and no increment is queued
// (nothing to save), the campaign-failed check was not blocked (else the save
// still holds a failing condition to cover), and no un-alert is still to run.
struct FailedCheckInputs {
    bool filePending = false;
    bool inProtectedVisit = false;
    bool pickBlocked = false;
    uint32_t queuedIncrements = 0;
    bool campaignCheckBlocked = false;
    bool unalertPending = false;
};

bool FailedCheckEndsPendingExit(const FailedCheckInputs& p_Inputs);

} // namespace np
