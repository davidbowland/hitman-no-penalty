#pragma once

// NoPenalty's per-feature state; NoPenalty owns one of each (m_Death, m_Unalert, m_Tools, m_Probe,
// m_KeepPlayable, m_Exit). State used by more than one feature stays on NoPenalty itself.

#include "DeathRestart.h"
#include "ExitGuard.h"
#include "ItemLog.h"
#include "PendingExit.h"
#include "Territory.h"
#include "Tools.h"
#include "Watch.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace npglue {

// The death restart (setting auto_restart_on_death).
// - isProtected: a death pin armed the exit guard in this scene; the death event restarts only then.
// - restartDone: a restart was requested for a death in this scene. Both reset on scene load and clear.
// - cpdWatch: from that request (event restartEvent) until the next scene reaches playing or loads, a death
//   restart's reload of its own mission excepted, every CpdSet is logged with its death keys.
struct DeathRestartState {
    std::atomic<bool> isProtected = false;
    std::atomic<bool> restartDone = false;
    std::atomic<bool> cpdWatch = false;
    std::atomic<uint32_t> restartEvent = 0;
    // Game thread. The CPD values the death's failure resets (np::DeathCpdValues), read when a mission's
    // attempt reaches playing and kept until a mission scene load that is not a death restart's own, so the
    // first attempt's values survive the restart. restorePending: a death restart's scene clear wrote them
    // back, and the restarted mission's activation and playing check them again.
    std::array<std::optional<int32_t>, np::kDeathCpdCount> cpdKept {};
    bool haveKept = false;
    bool restorePending = false;
    // The save may hold a death's values, so every restart of the mission writes the kept ones back. Set at a
    // death restart's scene clear (game thread); reset when the mission is left (game thread) or a restarted
    // attempt fails on its own (pin hooks, any thread).
    std::atomic<bool> deathInSave = false;
    // Game thread. From a death restart's scene clear until the next scene reaches playing, the restart is
    // under way and restartScene is the restarted mission's scene resource. A load of that same mission in between
    // is the restart's own (np::DecideDeathRestartLoad), not the mission being left.
    bool restartUnderWay = false;
    std::string restartScene;
    // The mission brick's per-location values the death's failure sets (np::MissionCpdValues:
    // Mild<Loc>_MissionFailed and _ClientReqsFailed), kept and written back with the ones above (game thread).
    std::array<std::optional<int32_t>, np::kMissionCpdCount> missionCpdKept {};
    // While the restarted mission loads the death's stale failure mark, its payout HUD's "MissionFailed"
    // OnTrue is blocked (pin hooks, event hook, scene hooks). staleFailBlocks counts the blocks since the last
    // arm; missionCpdRestoreRequested asks the next frame update to write the mission values back once the mark
    // has loaded.
    np::StaleFailWatch staleFailWatch;
    std::atomic<uint32_t> staleFailBlocks = 0;
    std::atomic<bool> missionCpdRestoreRequested = false;
};

// The un-alert of the exited territory. outcome and shown (an index into np::Territories(), or
// np::kUnknownTerritory / np::kNoUnalert) feed the CpdSet check that logs the un-alert reaching the save;
// reset at arming, set at the first block and by the un-alert or its drop.
struct UnalertState {
    std::atomic<np::UnalertOutcome> outcome = np::UnalertOutcome::None;
    std::atomic<int> shown = np::kNoUnalert;
    // steady_clock ms when the un-alert first signaled the CPD bool, 0 when none in this safehouse scene. The
    // first OnFalse of "AnyCampaignFailCondition" and "CheckCampaignFail" after it is logged once (pin hooks,
    // any thread).
    std::atomic<int64_t> sentAtMs = 0;
    std::atomic<bool> conditionOnFalseSeen = false;
    std::atomic<bool> checkOnFalseSeen = false;
    // An un-alert whose lookup failed, retried at the next frame update (np::kNoUnalert: none); dropped at the
    // safehouse's scene clear.
    std::atomic<int> retry = np::kNoUnalert;
    // Game thread: the current un-alert's attempts and first attempt time.
    uint32_t attempts = 0;
    int64_t firstAttemptMs = 0;
};

// The Freelancer tools' safety net (Tools.h). Under mutex (pin hooks, any thread): the mission's tool list as
// it loaded, the tools an armed exit's CpdSet dropped (pushed back in the next protected safehouse visit), and
// the ones pushed back, awaiting a CpdSet.
struct ToolsState {
    std::mutex mutex;
    np::ToolSnapshot list;
    std::vector<std::string> toRestore;
    std::vector<std::string> restored;
    // Under mutex: toRestore came from the pending-tools file at mod load, so the push back runs in the first
    // safehouse visit, protected or not (a protected visit's pending-exit file may already be gone).
    bool restoreInAnyVisit = false;
    // The pending-tools file (np::kPendingToolsFileName): fileIds are the ids it holds (empty: no file).
    // fileMutex serializes its writes and deletes, and is taken before mutex.
    std::mutex fileMutex;
    std::vector<std::string> fileIds;
    // Writing or deleting the file failed; NoPenalty::RetryPendingFiles retries SyncPendingTools.
    std::atomic<bool> syncRetry = false;
    // Game thread: when the push back is due (0: not scheduled yet).
    int64_t restoreDueMs = 0;
    // The ZRepositoryID type (for the list's OnRepositoryId payloads).
    std::atomic<const void*> repoIdType = nullptr;
    // A fault signaling PushRepositoryId (SafeSignalInputPin).
    std::atomic<bool> loggedRepositorySignalFault = false;
};

// The tool-list log (ItemLog.h, log_tools). Under mutex (the http, event and pin hooks, any thread): the log
// itself and the safehouse "Transient items" iteration in progress.
struct ItemLogState {
    std::mutex mutex;
    np::ItemLog log;
    std::vector<std::string> listing;
};

// The log-only probe's counters and marks.
struct ProbeCounters {
    // Pin hooks, any thread. pinEvents counts watched pin signals and numbers the log lines; pinLines counts
    // the lines written. A signal past its (entity, pin) cap or the session cap is counted but not logged.
    std::atomic<uint64_t> pinEvents = 0;
    std::atomic<uint64_t> pinLines = 0;
    std::array<std::atomic<bool>, np::kWatchedCount> seen {};
    std::atomic<bool> loggedTypeFault = false;
    std::atomic<bool> loggedPinDataFault = false; // RecordWatchedPin
    std::atomic<bool> loggedClassFault = false;
    std::atomic<bool> loggedEventNameFault = false; // the event hook
    std::atomic<bool> loggedEventNameRead = false;  // the event hook: whether the fast read worked

    // Signals of count-only watched entities this scene (other slots unused).
    std::array<std::atomic<uint32_t>, np::kWatchedCount> sceneSignals {};

    // Exit capture (any thread), reset at each scene clear: lines logged per exit pin, menu expands (also
    // their line cap), non-null menu actions and exit-pin signals.
    std::array<std::atomic<uint32_t>, np::kExitPinCount> exitPinLines {};
    std::atomic<uint64_t> sceneExpands = 0;
    std::atomic<uint64_t> sceneActions = 0;
    std::atomic<uint64_t> sceneExitPins = 0;

    // Signals per (watched entity, pin), lock-free: per watched entity, an open-addressing table keyed by pin
    // id + 1 (0 = empty slot). Pins that find their entity's table full share its overflow counter.
    static constexpr size_t kPinSlots = 64; // a power of two
    struct PinCounter {
        std::atomic<uint64_t> key = 0;
        std::atomic<uint32_t> count = 0;
    };
    std::array<std::array<PinCounter, kPinSlots>, np::kWatchedCount> pinCounters {};
    std::array<std::atomic<uint32_t>, np::kWatchedCount> pinOverflow {};

    // The campaign progress probe (log only): per np::ProgressProbeEntities() entry, its last pin signal since
    // the scene loaded (steady ms, 0: none), the pin, and whether it was an output (pin hooks, any thread).
    std::array<std::atomic<int64_t>, np::kProgressProbeCount> progressLastMs {};
    std::array<std::atomic<uint32_t>, np::kProgressProbeCount> progressLastPin {};
    std::array<std::atomic<bool>, np::kProgressProbeCount> progressLastOutput {};
    std::array<std::atomic<uint32_t>, np::kProgressProbeCount> progressSignals {};

    // A CampaignName event was sent in this scene; reset at scene load and clear.
    std::atomic<bool> sceneCampaignName = false;

    // Mission end check (log only, except contractEndAtMs; reset at scene load): which of Freelancer's own exit
    // chain ran before a mission's ContractEnd (a map variant's story exit ends the contract without it), and
    // whether the end screen leads to a scene load (beats logged from the overlay draw, which also runs on menus).
    std::atomic<bool> sceneEvergreenExit = false;    // EvergreenExitTriggered sent
    std::atomic<bool> sceneMissionCompleted = false; // MissionCompleted_Event sent
    std::atomic<uint32_t> sceneCpdSets = 0;
    std::mutex exitGateMutex;
    std::string sceneExitGate; // the last exit_gate event's gate name and repository id
    // A mission's ContractEnd, until the next scene load or restart (0: none); no restart is requested after it.
    std::atomic<int64_t> contractEndAtMs = 0;
    std::atomic<uint64_t> contractEndActions = 0; // menu actions of the scene at the ContractEnd
    std::atomic<int> endScreenBeats = 0;
};

// Keeping the exited mission playable (always on; the guard decides at the first block). outcome and
// territory (an index into np::Territories(), or -1) are set at the first block (or the pending-exit restore)
// and by the failed-mark clear, and read by the increment hold and the logs. missionEndedBlocked: the exit
// blocked the progress helper's MissionEnded; reset at arming.
struct KeepPlayableState {
    std::atomic<np::KeepPlayableOutcome> outcome = np::KeepPlayableOutcome::None;
    std::atomic<int> territory = -1;
    std::atomic<bool> missionEndedBlocked = false;
};

// What is tracked of the player's exit, past the guard itself: the pause menu's Exit being chosen, and the last
// armed exit.
struct ExitTracking {
    // The player chose the pause menu's Exit (np::IsPauseExitSignal), whether or not auto_arm_exit is on; a
    // prestige failure then requests no restart. Reset at scene load and clear.
    std::atomic<bool> pauseExitChosen = false;

    // Mission-flag readings (LogMissionFlags) requested at arming or at the first block (kRead* bits), run on
    // the game thread at the next frame update or loading stage.
    static constexpr uint8_t kReadAtArm = 1;
    static constexpr uint8_t kReadAfterFirstBlock = 2;
    std::atomic<uint8_t> missionFlagReads = 0;

    // The exited mission's failure as the save records it (np::FailedRecord), logged once: reset at arming,
    // NotYetSaved at the first block, then set by the first CpdSet carrying its _MissionFailed key.
    // failedRecordTerritory is that key's territory (an index into np::Territories(), or -1 to match any
    // _MissionFailed key, for an unknown territory or a showdown), set first.
    std::atomic<np::FailedRecord> failedRecord = np::FailedRecord::None;
    std::atomic<int> failedRecordTerritory = -1;

    // The loaded mission's territory when it is a showdown (hot) mission, else -1. The first block reports it
    // in the keep-playable and un-alert outcomes; a showdown's territory is never un-alerted.
    std::atomic<int> missionHotTerritory = -1;

    // The pending-exit file (np::kPendingExitFileName) exists: set when it is written (the first block) or
    // restored at mod load, cleared when it is deleted (a CpdSet saved the protection, or it was stale or
    // unreadable at mod load). pendingExitMutex serializes its writes and deletes (pin hooks, game thread).
    std::atomic<bool> pendingExitFile = false;
    std::mutex pendingExitMutex;
    // Set at the protected safehouse visit's scene clear, cleared at the next scene load: a CpdSet sent in
    // between, as the safehouse is left, still saves the protection.
    std::atomic<bool> leavingProtectedVisit = false;
    // A CpdSet was sent in the protected safehouse visit or while leaving it, with the file pending; the next
    // scene load after leaving that visit deletes the file. Cleared at each scene load.
    std::atomic<bool> protectedVisitSaved = false;
    // Deleting the file failed; NoPenalty::RetryPendingFiles retries it until it succeeds or a new file is
    // written.
    std::atomic<bool> pendingExitDeleteRetry = false;

    // The protected safehouse arrival (np::ArrivalBlock): a blocked wounded line or infirmary (pin hooks) asks
    // the next frame update to write HeroWounded false; once written, the next CpdSet carrying HeroWounded is
    // logged.
    std::atomic<bool> heroWoundedClearRequested = false;
    std::atomic<bool> heroWoundedWritten = false;

    // A fault signaling an input pin into a game entity (SafeSignalInputPin), one flag per site.
    std::atomic<bool> loggedArrivalSignalFault = false;
    std::atomic<bool> loggedIncrementSignalFault = false;
};

} // namespace npglue
