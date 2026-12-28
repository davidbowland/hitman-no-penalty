#pragma once

#include "BugReport.h"
#include "DeathRestart.h"
#include "DialogText.h"
#include "ExitGuard.h"
#include "PendingExit.h"
#include "SafehouseArrival.h"
#include "HardcoreToggle.h"
#include "PrestigeRestart.h"
#include "RestartNotice.h"
#include "QuickStart.h"
#include "Territory.h"
#include "Tools.h"
#include "TouchScroll.h"
#include "Update.h"
#include "Debounce.h"
#include "ScreenNotice.h"
#include "Watch.h"
#include "NoPenaltyState.h"
#include "NpLogTopics.h"

#include <IPluginInterface.h>

#include <Glacier/SGameUpdateEvent.h>
#include <Glacier/ZEntity.h>
#include <Glacier/ZLevelManager.h>
#include <Glacier/ZObject.h>
#include <Glacier/ZResource.h>
#include <Glacier/ZScene.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <map>
#include <span>
#include <string>
#include <system_error>
#include <string_view>
#include <thread>
#include <vector>

class ZAchievementManagerSimple;
class ZDynamicPageController;
class ZHttpResultDynamicObject;
class ZUIText;

// The plugin. Each feature sits behind a [settings] key (kNpSettings):
// - auto_arm_exit: the pause menu's Exit arms np::ExitGuard, which blocks the mission's penalties through its
//   teardown and protects the next safehouse visit, surviving a game restart through np::PendingExit. The
//   pause menu's exit confirmations say so (ExitPrompt.h).
// - auto_restart_on_death, auto_restart_on_hardcore_prestige_fail: restart the mission instead of failing it
//   (DeathRestart.h, PrestigeRestart.h), with a notice that says why (RestartNotice.h).
// - keep_tools_on_hardcore_toggle, keep_on_abort_campaign: np::HardcoreToggleGuard. The safehouse's
//   confirmations say so, through the mod's menu package (DialogText.h).
// - pause_restart, freelancer_straight_to_safehouse: menu files in the mod's menu package (PauseRestart.h,
//   QuickStart.h).
// - exit_to_safehouse: the pause menu's Exit to Safehouse, in a patch package of its own (SafehouseExit.h).
// - showdown_reminder: the showdown notice (np::ScreenNotice, drawn in OnDrawUI).
// - check_for_updates, update_channel, auto_update: the updater (Update.h, UpdateGlue.cpp).
// Everything else the hooks see is only logged.
class NoPenalty : public IPluginInterface {
public:
    ~NoPenalty() override;

    void Init() override;
    void OnEngineInitialized() override;
    void OnDrawMenu() override;
    void OnDrawUI(bool p_HasFocus) override;

private:
    // What the overlay shows; written by the hooks, copied by the render
    // thread, both under m_SnapshotMutex.
    struct OverlaySnapshot {
        std::string scene;
        bool isMission = false;
        bool isPlaying = false; // the scene reached eLoading_ScenePlaying
        // The pause-menu Restart's state; set in Init, and may be replaced by the partition detour or at a
        // scene load (MenuPackageGlue.cpp).
        std::string pauseRestart;
        // The main menu's Freelancer shortcut's state; set in Init, and may be replaced at the first scene load
        // (MenuPackageGlue.cpp).
        std::string quickStart;
        // The pause menu's Exit to Safehouse's state; set in Init, and may be replaced by the partition detour
        // (MenuPackageGlue.cpp) or at a scene load (SafehouseExitGlue.cpp).
        std::string safehouseExit;
    };

    DECLARE_PLUGIN_DETOUR(NoPenalty, bool, SignalOutputPin, ZEntityRef entity, uint32_t pinId, const ZObjectRef& data);
    DECLARE_PLUGIN_DETOUR(NoPenalty, bool, SignalInputPin, ZEntityRef entity, uint32_t pinId, const ZObjectRef& data);
    DECLARE_PLUGIN_DETOUR(NoPenalty, bool, ZEntitySceneContext_LoadScene, ZEntitySceneContext* th,
                          SSceneInitParameters& parameters);
    DECLARE_PLUGIN_DETOUR(NoPenalty, void, ZEntitySceneContext_ClearScene, ZEntitySceneContext* th,
                          bool bFullyUnloadScene);
    DECLARE_PLUGIN_DETOUR(NoPenalty, void, ZEntitySceneContext_SetLoadingStage, ZEntitySceneContext* th,
                          ESceneLoadingStage stage);
    DECLARE_PLUGIN_DETOUR(NoPenalty, void, ZLevelManager_SetGameState, ZLevelManager* th,
                          ZLevelManager::EGameState state);
    DECLARE_PLUGIN_DETOUR(NoPenalty, void, ZAchievementManagerSimple_OnEventSent, ZAchievementManagerSimple* th,
                          uint32_t eventIndex, const ZDynamicObject& event);
    DECLARE_PLUGIN_DETOUR(NoPenalty, void, ZDynamicPageController_Expand, ZDynamicPageController* th,
                          ZDynamicObject& data, void* a3, void* a4, void* a5);
    DECLARE_PLUGIN_DETOUR(NoPenalty, void, ZDynamicPageController_HandleActionObject2, ZDynamicPageController* th,
                          ZDynamicObject& actionObj, void* menuNode);
    DECLARE_PLUGIN_DETOUR(NoPenalty, void*, IPackageManager_SPartitionInfo_SPartitionInfo,
                          IPackageManager::SPartitionInfo* th, int32_t index, ZString partitionID,
                          IPackageManager::EPartitionType type, int32_t patchLevel);
    DECLARE_PLUGIN_DETOUR(NoPenalty, void, ZHttpResultDynamicObject_OnBufferReady, ZHttpResultDynamicObject* th);
    DECLARE_PLUGIN_DETOUR(NoPenalty, bool, ZUIText_TryGetTextFromNameHash, ZUIText* th, int32 nNameHash,
                          ZString& sResult, int32_t& outMarkupResult);

    // The overlay section a setting is shown in. Updates: the top of the Settings section, under the version and
    // above the showdown warning.
    enum class NpSection : uint8_t { Updates, Settings, Logs, Testing };

    // One [settings] key. kNpSettings (NoPenaltyUi.cpp) is the single list: Init reads them in `read` order within
    // each of its passes and the overlay's Settings, Logs and Testing tools sections show them. A live setting
    // applies at once, the others at the next game start. Log switches (`topic` set) only gate what is written to
    // the log file.
    struct NpSetting {
        std::string_view key;
        const char* group; // The Settings section's heading above it; update and log ones have none.
        const char* label;
        const char* help;
        bool def;
        bool live;
        size_t read;                                    // Init's order (the log's settings lines)
        std::atomic<bool> NoPenalty::* value = nullptr; // what it sets (none for log ones)
        std::optional<np::LogTopic> topic {};           // a log switch's topic
        NpSection section = NpSection::Settings;
        // The switch this setting needs on (drawn indented under it, disabled while it is off), or empty.
        std::string_view parent {};
        // When non-empty, the row is a dropdown of these (value is nullptr, no topic, def ignored): its default is
        // choices[0], and choice holds the index the running mod uses.
        std::span<const np::SettingChoice> choices {};
        std::atomic<uint8_t> NoPenalty::* choice = nullptr;
    };
    static const std::array<NpSetting, 18> kNpSettings;

    bool LoadBool(std::string_view p_Key, bool p_Default);
    size_t LoadChoice(std::string_view p_Key, std::span<const np::SettingChoice> p_Choices);

    // The menu package (MenuPackageGlue.cpp).
    void InstallPauseRestart();
    void InstallPauseRestartUnguarded();
    void LogRestartJsonResource(std::string_view p_Where);
    void LogDashboardJsonResource();
    // One of the mod's packages holds the resource p_Hash this session (m_InstalledMenuFiles).
    bool IsMenuFileInstalled(uint64_t p_Hash) const;
    void ScanHttpResponse(ZHttpResultDynamicObject* p_Result);
    // The Freelancer text file with the safehouse's confirmations reworded (DialogText.h).
    std::optional<np::MenuFile> PrepareDialogText(const std::vector<np::PatchScan>& p_Scans,
                                                  const std::vector<std::filesystem::path>& p_Paths,
                                                  const std::error_code& p_ListError);
    // Pause-menu Restart (PauseRestartGlue.cpp).
    void SetPauseRestartStatus(std::string p_Status);
    // Main menu Freelancer straight to the safehouse (QuickStartGlue.cpp).
    std::optional<np::MenuFile> PrepareQuickStart(const std::filesystem::path& p_Runtime,
                                                  const std::vector<np::PatchScan>& p_Scans,
                                                  const std::vector<std::filesystem::path>& p_Paths,
                                                  const std::error_code& p_ListError);
    void SetQuickStartStatus(std::string p_Status);
    void NoteQuickStartResponse(uint64_t p_Response, std::string_view p_Text);
    // The pause menu's Exit to Safehouse and its package (SafehouseExitGlue.cpp).
    void InstallSafehouseExit();
    void InstallSafehouseExitUnguarded();
    // Does nothing while the setting is off.
    void SetSafehouseExitStatus(std::string p_Status);
    void LogReplanJsonResource(std::string_view p_Where);
    void TrackRestartEvent(std::string_view p_Name, std::string_view p_Json);
    bool OnPin(bool p_Output, const ZEntityRef& p_Entity, uint32_t p_PinId, const ZObjectRef& p_Data);
    void LogBlock(uint64_t p_EntityId, size_t p_Watched, uint32_t p_PinId, np::BlockPair p_Pair,
                  const np::ExitGuard::Decision& p_Decision);
    void RecordWatchedPin(bool p_Output, uint64_t p_EntityId, size_t p_Watched, uint32_t p_PinId,
                          const ZObjectRef& p_Data, std::string_view p_Note);
    void LogExitPin(bool p_Output, const ZEntityRef& p_Entity, uint32_t p_PinId, size_t p_ExitIndex);
    bool OnToggleSignal(np::ToggleSignal p_Signal, uint32_t p_PinId);
    bool OnAbortSignal(np::ToggleSignal p_Signal);
    void CheckToggleGuardTimers();
    void ResetToggleGuard(std::string_view p_Why);
    void TrackPrestigePin(bool p_Output, uint64_t p_EntityId, uint32_t p_PinId, const ZObjectRef& p_Data);
    void OnPrestigeSignal(bool p_Output, uint64_t p_EntityId, uint32_t p_PinId, std::optional<bool> p_Bool);
    void OnDeathPin(uint64_t p_EntityId, uint32_t p_PinId, np::DeathPin p_Pin);
    void OnDeathEvent(uint32_t p_EventIndex, std::string_view p_Name);
    void CheckDeathCpdSet(uint32_t p_EventIndex, std::string_view p_CpdSet);
    void KeepDeathCpd();
    void RestoreDeathCpd(std::string_view p_Moment);
    void RestoreMissionCpd(std::string_view p_Moment);
    void DeathCpdAtPlaying();
    void OnRestartProtectionDropped();
    void OnStaleFailPin(np::StaleFailPin p_Decision);
    void OnArrivalPin(uint64_t p_EntityId, np::ArrivalBlock p_Block, bool p_Blocked, const ZEntityRef& p_Target,
                      std::string_view p_Missing);
    void RunRequestedWoundedClear();
    void CheckRestartedCpdSet(uint32_t p_EventIndex, std::string_view p_CpdSet);
    void ReadHardcoreAtPlaying();
    std::string PinLabel(uint32_t p_PinId);
    std::atomic<uint32_t>& PinCount(size_t p_Watched, uint32_t p_PinId, bool* p_Overflow);
    void LogLoadedBricks(const ZEntitySceneContext* p_Context);
    void LogSeenSummary();
    void LogSceneCaptures();
    void LogDisarm(np::DisarmReason p_Reason);
    bool ArmExitGuard();
    // Arming's reset of what is tracked of the last armed exit, with the
    // mission-flag reading at arming requested. Atomics only: any thread.
    void ResetExitTracking();
    // The exit guard is blocking, or armed within its window (armed past it
    // counts as idle: nothing would be blocked).
    bool ExitActive();
    void AutoArmOnPauseExit(uint64_t p_EntityId, uint32_t p_PinId);
    void OnScenePlaying();
    void ReadRequestedMissionFlags(std::string_view p_Where);
    void SendQueuedIncrements(std::string_view p_Where);
    void LogDroppedIncrements(uint32_t p_Count, std::string_view p_Why);
    void RunRequestedUnalert();
    void OnToolsPin(bool p_Output, uint32_t p_PinId, const ZObjectRef& p_Data);
    // The tool-list log (ToolsGlue.cpp, the Tools topic).
    void LogServerItemLists(uint64_t p_Response, std::string_view p_Text);
    void LogSavedItemLists(uint32_t p_EventIndex, std::string_view p_CpdSet);
    void LearnItemNames(std::string_view p_Json);
    void OnSafehouseToolsPin(uint32_t p_PinId, const ZObjectRef& p_Data);
    void OnItemLogSceneLoad();
    void CheckExitTools(uint32_t p_EventIndex, std::string_view p_CpdSet);
    void CheckRestoredTools(uint32_t p_EventIndex, std::string_view p_CpdSet);
    void RestoreTools();
    void SyncPendingTools(std::string_view p_Why, bool p_Retry = false);
    void RestorePendingTools();
    bool UnalertTerritory(int p_Territory, std::string* p_Failure);
    void LogDroppedUnalert(int p_Pending, std::string_view p_Why);
    void LogUnalertSummary();
    void WritePendingExit();
    void RestorePendingExit();
    void DeletePendingExit(std::string_view p_Why);
    void CheckCpdSetSavesPendingExit(uint32_t p_EventIndex, std::optional<std::string_view> p_TotalFailed,
                                     bool p_FailedClearSaved);
    void OnFailedCheckNotHigher();
    void RetryPendingFiles();
    // Game thread: RetryPendingFiles runs again no sooner than this.
    static constexpr int64_t kPendingFileRetryMs = 5'000;
    int64_t m_PendingFileRetryDueMs = 0;
    // Keeping the exited mission playable (always on).
    void ClearFailedMark(int p_Territory);
    void DropKeepPlayable(std::string_view p_Why);
    bool CheckKeptPlayableSaved(uint32_t p_EventIndex, std::string_view p_CpdSet);
    // The campaign progress probe (log only).
    void RecordProgressProbePin(size_t p_Probe, bool p_Output, uint32_t p_PinId);
    void LogProgressProbe(uint32_t p_EventIndex, std::string_view p_CpdSet);
    void TrackMissionEndEvent(uint32_t p_EventIndex, std::string_view p_Name, std::string_view p_Json);
    void CheckEndScreen();
    void UpdateFailedRecord(uint32_t p_EventIndex, std::string_view p_CpdSet);

    // The updater (UpdateGlue.cpp; Update.h has the rest). The [settings] key holding the version the player
    // last saw a notice for.
    static constexpr std::string_view kLastVersionKey = "last_version";
    // For testing the updater (README.md), a [settings] key the mod never writes: the version the update check
    // compares the channel's release against, in place of this build's ("1.3.8" is offered 1.4.0).
    static constexpr std::string_view kTestVersionKey = "test_current_version";
    // The [settings] key holding m_GoBackToStable, written only when it changes (SaveGoBack).
    static constexpr std::string_view kGoBackKey = "go_back_to_stable";
    struct UpdateShared {
        np::UpdateStatus status = np::UpdateStatus::Off;
        std::optional<np::UpdateManifest> release; // the channel's newest release, once checked
        uint8_t releaseChannel = 0;                // the channel release came from (an np::UpdateChannel)
        std::string error;                         // InstallFailed: what to tell the player
        bool dllMissing = false; // InstallFailed: the DLL couldn't be put back, so error says how to; no retry
    };
    void InitUpdates(bool p_ExistingInstall);
    void StopUpdates();
    // Runs the check (p_Install false) or the install on m_UpdateThread, unless one is running; false when one is.
    // Nothing on that thread may read or write the ini (GetSetting, SetSetting), only the settings' atomics: the SDK
    // can hold its settings lock while it unloads the mod, and ~NoPenalty waits for the thread.
    bool StartUpdateWork(bool p_Install);
    // Returns the channel it checked. Installs the release itself when auto_update is on or the player asked to go
    // back to it.
    uint8_t RunUpdateCheck(const std::stop_token& p_Stop);
    void RunUpdateInstall(const std::stop_token& p_Stop);
    void SetUpdateStatus(np::UpdateStatus p_Status, std::string p_Error = {}, bool p_DllMissing = false);
    UpdateShared UpdateSnapshot();
    // Render thread, each frame and when the dropdown changes the request: writes m_GoBackToStable to the ini when it
    // differs from the value last read or last tried to write. A failed write is logged, and not tried again until the value
    // changes.
    void SaveGoBack();
    // There is a checked release, and it's older than the version the check compares with: only a player who asked to
    // go back to Stable is shown one.
    bool ReleaseIsOlder(const UpdateShared& p_Update) const;
    static std::string ReleaseUrl(const np::Version& p_Version);
    // Opens p_Url (ASCII) in the browser; false when it can't. A failure is logged as "<p_Tag>: couldn't open
    // <p_What> (error N)", never with p_Url itself: the bug form's link carries the player's description.
    static bool OpenUrl(std::string_view p_Tag, std::string_view p_What, const std::string& p_Url);
    // Render thread: picks the first safehouse visit's notice, draws it, and draws the window's update section.
    void CheckUpdateNotice();
    void DrawUpdateNotice();
    void DrawUpdateSection();

    // The bug report (BugReportGlue.cpp does the work, BugReportUi.cpp draws the Report a bug fold; BugReport.h has
    // the rest).
    // The process's executable's FileVersion ("a.b.c.d"), or "unknown" (Init).
    static std::string GameVersionText();
    // "Windows", "Linux (Proton, Wine 9.0)" or "Steam Deck (Proton, Wine 9.0)" (Init).
    static std::string PlatformText();
    // Deletes the report temp files (np::IsReportTempFileName) a game closed mid-write left in the mod folder (Init).
    static void RemoveReportTempFiles();
    // The latest exit guard disarm, restart decision and kept-items decision, recorded whether or not their log
    // topic is on (any thread). None is ignored. Never throw: the decision around the call stands either way.
    void NoteDisarm(np::DisarmReason p_Reason) noexcept;
    void NoteRestart(std::string p_Text) noexcept;
    void NoteKeptItems(std::string p_Text) noexcept;
    // What became of this launch's latest exit, restart and kept-items decision (any thread).
    np::OutcomeSummary Outcomes();
    // The local time, and local time minus UTC in minutes.
    struct ReportClock {
        np::LocalTime time {};
        int utcOffsetMinutes = 0;
    };
    // What Create takes from the fold and the game, copied on the render thread at the tap: the worker reads
    // nothing live but the files.
    struct ReportInputs {
        np::ReportContext context; // all but otherMods, which the worker reads from mods.ini
        std::string description;
        np::ReportRange range = np::ReportRange::ThisLaunch;
        std::string usernameLeaf; // %USERNAME%
    };
    static ReportClock ReportNow();
    // Render thread: the inputs as they are now.
    ReportInputs SnapshotReportInputs();
    // Render thread: reads both logs on m_ReportScanThread and keeps their summary in m_ReportSummary for the fold's
    // choices, unless a read is under way.
    void StartReportScan();
    // Render thread: makes the report file on m_ReportThread from what the fold shows now. Does nothing while one is
    // being made; the state is Failed when the thread can't start.
    void StartReport();
    void RunReport(const ReportInputs& p_Inputs, const std::stop_token& p_Stop);
    // The destructor, first: stops the report and the read and waits for them.
    void StopReport();
    // Explorer with the file selected (p_Path: UTF-8); false, logged, when it can't be opened.
    static bool OpenReportFolder(const std::string& p_Path);
    // Render thread: the Report a bug fold.
    void DrawReportSection();
    void DrawReportRanges(const std::optional<np::ReportLogSummary>& p_Summary, bool p_ScanFailed, bool p_Busy);
    void DrawReportResult(const np::ReportState& p_State);

    // Registered for play mode: does not run while the game is paused.
    void OnFrameUpdate(const SGameUpdateEvent& p_UpdateEvent);
    // Registered for every update, paused or not: sends a requested restart and runs the restart watchdog.
    void OnRestartUpdate(const SGameUpdateEvent& p_UpdateEvent);
    void SendRestartLevel();
    ZEntityRef GetLevelControlEntity(std::string* p_Reason);
    void FailRestart(const std::string& p_Reason);
    void CheckRestartWatchdog();
    void CheckExitGuardTimers();
    // Render thread: the on-screen notices, one at a time. The bool ones return whether they drew.
    void DrawNotices();
    bool DrawRestartNotice();
    // While showdown_reminder is on.
    bool DrawShowdownNotice();
    static int64_t SteadyNowMs();
    void DrawDetailsSection(const OverlaySnapshot& p_Snapshot);
    // The window's Settings, Logs and Testing tools sections, drawn from kNpSettings; a change is saved at once
    // (render thread).
    void DrawSettingsSection();
    void DrawLogsSection();
    void DrawTestingSection();
    void DrawSettingRows(NpSection p_Section);
    // A dropdown row (NpSetting::choices): its label and list, saving a choice. Returns whether the label is
    // hovered, for the tooltip.
    bool DrawSettingChoice(const NpSetting& p_Setting);
    // A folding section header, closed at first; a touch tap toggles it once (render thread).
    bool Fold(const char* p_Label, bool& p_Open);

    // The overlay snapshot's scene: whether it is a Freelancer mission that
    // finished loading, and its resource. Locks m_SnapshotMutex.
    struct LoadedScene {
        bool inLoadedMission = false;
        std::string scene;
    };
    LoadedScene LoadedMission();

    template <class F>
    void UpdateSnapshot(F&& p_Update) {
        std::lock_guard s_Lock(m_SnapshotMutex);
        p_Update(m_Snapshot);
    }

private:
    // Per-feature state (NoPenaltyState.h).
    npglue::DeathRestartState m_Death;
    npglue::UnalertState m_Unalert;
    npglue::ToolsState m_Tools;
    npglue::ItemLogState m_ItemLog;
    npglue::ProbeCounters m_Probe;
    npglue::KeepPlayableState m_KeepPlayable;
    npglue::ExitTracking m_Exit;

    // State shared by more than one feature.
    bool m_FrameUpdateRegistered = false; // OnFrameUpdate and OnRestartUpdate

    // The settings' values, stored in Init before the hooks that read them are added. The Settings section
    // updates the live ones (render thread); the others take effect at the next game start.
    std::atomic<bool> m_AutoArmExit = true;         // auto_arm_exit
    std::atomic<bool> m_KeepToolsOnToggle = true;   // keep_tools_on_hardcore_toggle
    std::atomic<bool> m_KeepOnAbort = true;         // keep_on_abort_campaign
    std::atomic<bool> m_AutoRestartPrestige = true; // auto_restart_on_hardcore_prestige_fail
    std::atomic<bool> m_AutoRestartDeath = true;    // auto_restart_on_death
    std::atomic<bool> m_ShowdownReminder = true;    // showdown_reminder
    std::atomic<bool> m_CheckForUpdates = true;     // check_for_updates
    std::atomic<bool> m_AutoUpdate = false;         // auto_update
    std::atomic<uint8_t> m_UpdateChannel = 0;       // update_channel (an np::UpdateChannel)
    std::atomic<bool> m_PauseRestart = false;       // pause_restart (start-up only)
    std::atomic<bool> m_QuickStart = false;         // freelancer_straight_to_safehouse (start-up only)
    std::atomic<bool> m_SafehouseExit = false;      // exit_to_safehouse (start-up only)
    // Render thread: the ini's value per setting key, read in Init and written by the Settings section.
    std::map<std::string, bool, std::less<>> m_SettingValues;

    // A Freelancer mission or its teardown: set at a mission's scene load,
    // cleared at the next scene load; read by the pin hooks (mission-side
    // blocks also cover the teardown).
    std::atomic<bool> m_MissionOrTeardown = false;
    // The current scene's kind, set at scene load and cleared at scene clear;
    // read by the pin hooks.
    std::atomic<bool> m_IsSafehouse = false; // the Freelancer safehouse
    std::atomic<bool> m_IsFrontend = false;  // a front-end scene such as the main menu
    // The safehouse reached eLoading_ScenePlaying; cleared at scene load and clear. Read by CheckUpdateNotice.
    std::atomic<bool> m_SafehousePlaying = false;

    // Armed by the pause menu's Exit (pin hooks) or by a death restart, read by the pin hooks, advanced by the
    // scene hooks and timers.
    np::ExitGuard m_ExitGuard;
    np::HardcoreToggleGuard m_ToggleGuard;

    // The entity RestartLevel is sent to, created on first use (GetLevelControlEntity). Game thread; reset on
    // scene load and clear.
    ZEntityRef m_LevelControlEntity;
    // Set by the prestige and death restarts, sent by the next OnRestartUpdate.
    std::atomic<bool> m_RestartRequested = false;
    // steady_clock ms when OnFrameUpdate last ran, 0 before its first run; for SendRestartLevel's log line.
    std::atomic<int64_t> m_LastPlayUpdateMs = 0;
    // Set with m_RestartRequested; while set, further requests are ignored. Cleared on scene load and clear,
    // when the restart could not be sent, and by the restart watchdog.
    std::atomic<bool> m_RestartPending = false;
    // Why the pending restart was requested, stored before m_RestartRequested by the request that set
    // m_RestartPending. Read by DrawRestartNotice. It keeps its value while the notice shows: a new request needs the
    // reloaded mission to play or the restart watchdog to run out, and both take longer than kRestartNoticeSeconds.
    std::atomic<np::RestartCause> m_RestartCause = np::RestartCause::Death;
    // The game reported a restart (np::IsRestartEvent), the mod's or the pause menu's, and its scene clear has not
    // come yet. Set by the event hook; reset on scene load and clear.
    std::atomic<bool> m_RestartEventSeen = false;
    // steady_clock ms when RestartLevel was sent, 0 when none is outstanding. Cleared by the scene hooks on
    // scene load and clear, and by CheckRestartWatchdog on timeout.
    std::atomic<int64_t> m_RestartSentAtMs = 0;
    std::atomic<bool> m_LoggedRestartSignalFault = false;
    // The hardcore state as last seen, empty when unknown; kept across scenes. Tracked from the hardcore
    // entities' pins and read at a mission's eLoading_ScenePlaying (pin hooks, game thread).
    std::atomic<std::optional<bool>> m_Hardcore {};
    static_assert(std::atomic<std::optional<bool>>::is_always_lock_free);
    // A restart was requested for a prestige failure in this scene; reset on scene load and clear.
    std::atomic<bool> m_PrestigeRestartDone = false;
    std::atomic<bool> m_LoggedPrestigeDataFault = false; // TrackPrestigePin

    // The mod's packages. Whether the first scene load's dashboard.json and replan.json checks ran (game thread),
    // the patch level chunk0 is raised to (0: none), and the hashes of the resources put in packages this session,
    // both set in Init before the partition detour can run.
    bool m_QuickStartChecked = false;
    bool m_SafehouseExitChecked = false;
    std::atomic<int> m_PatchLevelTarget = 0;
    std::vector<uint64_t> m_InstalledMenuFiles;
    // The settings the menu package's text file is changed for, set in Init.
    np::DialogTextOptions m_DialogText;
    // Set in Init, read by the partition detour: the numbers of the chunk0 patch packages a raise to
    // m_PatchLevelTarget must not newly mount, and whether MaxPatchLevel is enabled in mods.ini.
    std::vector<int> m_OtherChunk0Patches;
    bool m_MaxPatchLevelEnabled = false;
    // Partition constructions seen (any thread), whether chunk0's was one, and whether the first scene load's
    // checks ran (game thread).
    std::atomic<uint32_t> m_PartitionCalls = 0;
    std::atomic<bool> m_Chunk0PartitionSeen = false;
    bool m_FirstSceneChecked = false;
    // Server responses scanned (HTTP thread) and lines logged.
    std::atomic<uint64_t> m_HttpResponses = 0;
    std::atomic<uint64_t> m_HttpLines = 0;
    std::atomic<bool> m_LoggedHttpFault = false;
    std::atomic<bool> m_LoggedResourceFault = false;
    std::atomic<bool> m_LoggedReplanFault = false; // LogReplanJsonResource
    // A restart's events up to the next ContractStart, for the log (event hook, TrackRestartEvent).
    struct RestartWatch {
        bool active = false;
        bool ours = false; // NoPenalty's restart (death or prestige), else the game's own restart
        uint32_t events = 0;
        std::string flagged;
    };
    std::mutex m_RestartWatchMutex;
    RestartWatch m_RestartWatch;

    std::mutex m_SnapshotMutex;
    OverlaySnapshot m_Snapshot;

    // Posted when RestartLevel is sent (game thread), drawn by DrawRestartNotice (render thread).
    static constexpr double kRestartNoticeSeconds = 6.0;
    np::ScreenNotice m_RestartNotice {kRestartNoticeSeconds};

    // Posted at a showdown's eLoading_ScenePlaying (game thread), drawn by DrawShowdownNotice (render thread).
    static constexpr double kShowdownNoticeSeconds = 6.0;
    np::ScreenNotice m_ShowdownNotice {kShowdownNoticeSeconds};

    // The updater. Set in Init: this build's version, the running ZHMModSDK's (empty when unreadable), and
    // whether this is the first session on a newer version than the player last saw a notice for.
    np::Version m_Version;
    // The version the update check compares against: m_Version, or test_current_version when set.
    np::Version m_CheckVersion;
    std::optional<np::Version> m_SdkVersion;
    bool m_JustUpdated = false;
    // The player picked Stable while on Beta, and that isn't settled yet: the next check of the Stable channel installs
    // its release even when it's older. The render thread sets or cancels it; the updater thread settles it.
    std::atomic<bool> m_GoBackToStable = false;
    bool m_SavedGoBack =
        false; // render thread, after InitUpdates: go_back_to_stable as last read or last tried to write
    // Written by the updater thread, read by the overlay.
    std::mutex m_UpdateMutex;
    UpdateShared m_Update;
    std::atomic<uint64_t> m_UpdateReceived = 0; // the DLL download's bytes so far, and its size
    std::atomic<uint64_t> m_UpdateTotal = 0;
    std::atomic<bool> m_UpdateBusy = false; // m_UpdateThread is running
    // Render thread: the first safehouse visit's notice, once picked.
    static constexpr double kUpdateNoticeSeconds = 12.0;
    np::ScreenNotice m_UpdateNotice {kUpdateNoticeSeconds};
    bool m_UpdateNoticePicked = false;
    np::UpdateNotice m_UpdateNoticeKind = np::UpdateNotice::None;
    std::string m_UpdateNoticeVersion;

    // Render thread only.
    bool m_ShowWindow = false;
    np::TouchScroll m_Window; // the overlay window (drag to scroll)
    np::Debounce m_MenuButtonDebounce {np::kTapDebounceSeconds};
    np::Debounce m_SettingsDebounce {np::kTapDebounceSeconds};
    np::TapGuard m_SettingsGuard {np::kTapGuardSeconds}; // set when a dropdown list closes
    bool m_ComboOpen = false;                            // a settings dropdown's list was open in the last frame drawn
    np::Debounce m_FoldDebounce {np::kTapDebounceSeconds};
    bool m_LogsOpen = false;
    bool m_TestingOpen = false;
    bool m_DetailsOpen = false;

    // The bug report. Set in Init: the game's version and the platform, for the log's startup lines and the report.
    std::string m_GameVersion = "unknown";
    std::string m_Platform = "unknown";
    // The latest outcomes (NoteDisarm, NoteRestart, NoteKeptItems; any thread), and the outcomes line the last
    // scene clear wrote (game thread).
    std::atomic<np::DisarmReason> m_LastDisarm = np::DisarmReason::None;
    std::mutex m_OutcomeMutex;
    np::OutcomeEvent m_LastRestart;
    np::OutcomeEvent m_LastKeptItems;
    std::string m_LastOutcomeLine;
    // Scene loads this session (the LoadScene detour), so the open fold reads the logs again after one.
    std::atomic<uint32_t> m_SceneLoads = 0;
    // Written by the report threads, read by the fold. The scan's result is m_ReportSummary, or m_ReportScanFailed
    // when a log couldn't be read; neither while the first read runs.
    std::mutex m_ReportMutex;
    np::ReportState m_ReportState; // the Create button's state; the result stays until the next Create
    std::optional<np::ReportLogSummary> m_ReportSummary;
    bool m_ReportScanFailed = false;
    std::atomic<bool> m_ReportBusy = false;     // m_ReportThread is making a report
    std::atomic<bool> m_ReportScanBusy = false; // m_ReportScanThread is reading the logs
    // Render thread only: the fold, its fields and its buttons.
    bool m_ReportOpen = false;
    bool m_ReportWasOpen = false; // the fold was open in the last frame drawn, so opening it reads the logs
    std::array<char, 4096> m_ReportDescription {};
    np::ReportRange m_ReportRange = np::ReportRange::ThisLaunch;
    bool m_ReportRangePicked = false;  // the player picked a range (until then it follows np::DefaultRange)
    uint32_t m_ReportScannedLoads = 0; // m_SceneLoads when the fold last started a read of the logs
    np::Debounce m_ReportCreateDebounce {np::kTapDebounceSeconds};
    np::Debounce m_ReportFolderDebounce {np::kTapDebounceSeconds};
    np::Debounce m_ReportFormDebounce {np::kTapDebounceSeconds};
    bool m_ReportOpenFailed = false; // the Created box's last Open folder or Open bug form failed (a Create clears it)
    np::Debounce m_ReportRetryDebounce {np::kTapDebounceSeconds};     // the failed box's Try again
    np::Debounce m_ReportScanRetryDebounce {np::kTapDebounceSeconds}; // the failed read's Try again
    np::Debounce m_ReportScanFormDebounce {np::kTapDebounceSeconds};  // the failed read's Open bug form

    // Last, so they are joined (~NoPenalty stops them first) before the members they use are destroyed.
    std::jthread m_ReportThread;
    std::jthread m_ReportScanThread;
    std::jthread m_UpdateThread;
};

DECLARE_ZHM_PLUGIN(NoPenalty)
