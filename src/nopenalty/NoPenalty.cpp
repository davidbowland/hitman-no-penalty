#include "NoPenalty.h"

#include "NoPenaltyInternal.h"
#include "EntityRead.h"
#include "ModLog.h"
#include "NpLogTopics.h"
#include "NpRetiredSettings.h"
#include "ObjectValue.h"
#include "Scene.h"
#include "SceneStage.h"
#include "Text.h"

#include <Functions.h>
#include <Globals.h>
#include <Hooks.h>
#include <ModSDKVersion.h>

#include <Glacier/CompileReflection.h>
#include <Glacier/ZObject.h>
#include <Glacier/ZTypeRegistry.h>
#include <Glacier/ZGameLoopManager.h>

#include <chrono>
#include <exception>
#include <optional>
#include <string_view>
#include <utility>

using np::Log;
using np::LogError;
using namespace npglue;

namespace npglue {

void DynamicObjectText(const ZDynamicObject& p_Object, ZString& p_Json) {
    // ZDynamicObject_ToString takes a non-const pointer and only reads it.
    Functions::ZDynamicObject_ToString->Call(const_cast<ZDynamicObject*>(&p_Object), p_Json);
}

ZString DynamicObjectText(const ZDynamicObject& p_Object) {
    ZString s_Json;
    DynamicObjectText(p_Object, s_Json);
    return s_Json;
}

void LogFaultOnce(std::atomic<bool>& p_Logged, const char* p_What, DWORD p_Code) {
    if (!p_Logged.exchange(true))
        LogError("{}: fault (exception 0x{:08X}); logged once per session", p_What, static_cast<uint32_t>(p_Code));
}

} // namespace npglue

namespace {

constexpr const char* kVersion = NP_VERSION;

constexpr auto kSafehouseBrickRid = ResId<"[assembly:/_pro/scenes/missions/snug/mission_vanilla.brick].pc_entitytype">;
constexpr auto kSetupBrickRid = ResId<"[assembly:/_pro/scenes/bricks/evergreen_setup.brick].pc_entitytype">;

// operator== and GetID() are not constexpr; compare the public fields.
static_assert((static_cast<uint64_t>(kSafehouseBrickRid.m_IDHigh) << 32 | kSafehouseBrickRid.m_IDLow) ==
              np::kSafehouseBrick);
static_assert((static_cast<uint64_t>(kSetupBrickRid.m_IDHigh) << 32 | kSetupBrickRid.m_IDLow) == np::kSetupBrick);

// The mild mission generator's blueprint, whose payout HUD and CPD helper the
// death restart reads (DeathRestart.h, kMissionGeneratorBlueprint).
constexpr auto kGeneratorBlueprintRid =
    ResId<"[assembly:/_pro/design/setpieces/setpieces_evergreen.template?/"
          "setpiece_evergreen_syndicatemissiongenerator_unique.entitytemplate].pc_entityblueprint">;
static_assert((static_cast<uint64_t>(kGeneratorBlueprintRid.m_IDHigh) << 32 | kGeneratorBlueprintRid.m_IDLow) ==
              np::kMissionGeneratorBlueprint);

const char* GameStateName(ZLevelManager::EGameState p_State) {
    using S = ZLevelManager::EGameState;

    switch (p_State) {
        case S::EGS_Disabled: return "EGS_Disabled";
        case S::EGS_PreloadAssets: return "EGS_PreloadAssets";
        case S::EGS_WaitingForLoadVideo: return "EGS_WaitingForLoadVideo";
        case S::EGS_Precaching: return "EGS_Precaching";
        case S::EGS_Preparing: return "EGS_Preparing";
        case S::EGS_WaitingForPrecache: return "EGS_WaitingForPrecache";
        case S::EGS_LoadSaveGame: return "EGS_LoadSaveGame";
        case S::EGS_Activating: return "EGS_Activating";
        case S::EGS_ActivatedStart: return "EGS_ActivatedStart";
        case S::EGS_Activated: return "EGS_Activated";
        case S::EGS_Playing: return "EGS_Playing";
        case S::EGS_Deactivating: return "EGS_Deactivating";
    }

    return nullptr;
}

// An enum's name, or its integer when the name is unknown.
template <class E>
std::string EnumLabel(const char* p_Name, E p_Value) {
    return p_Name ? std::string(p_Name) : fmt::format("{}", static_cast<int>(p_Value));
}

} // namespace

NoPenalty::~NoPenalty() {
    StopReport();
    StopUpdates();

    if (m_FrameUpdateRegistered) {
        const ZMemberDelegate<NoPenalty, void(const SGameUpdateEvent&)> s_Delegate(this, &NoPenalty::OnFrameUpdate);
        Globals::GameLoopManager->UnregisterFrameUpdate(s_Delegate, 1, EUpdateMode::eUpdatePlayMode);
        const ZMemberDelegate<NoPenalty, void(const SGameUpdateEvent&)> s_RestartDelegate(this,
                                                                                          &NoPenalty::OnRestartUpdate);
        Globals::GameLoopManager->UnregisterFrameUpdate(s_RestartDelegate, 1, EUpdateMode::eUpdateAlways);
    }

    try {
        int s_PendingUnalert = m_ExitGuard.PendingUnalert();

        if (s_PendingUnalert == np::kNoUnalert)
            s_PendingUnalert = m_Unalert.retry.exchange(np::kNoUnalert);

        const auto s_Unload = m_ExitGuard.Unload();

        if (s_Unload.disarmed)
            LogTo(np::LogTopic::Exit, "exit guard: disarmed ({})", np::DisarmReasonText(np::DisarmReason::ModUnload));

        if (s_Unload.safehouseCleared)
            LogTo(np::LogTopic::Exit, "exit guard: safehouse bits cleared: mod unload");

        LogDroppedIncrements(m_ExitGuard.TakeIncrements(), "mod unload");
        LogDroppedUnalert(s_PendingUnalert, "mod unload before the un-alert ran");

        if (m_Exit.pendingExitFile.load())
            LogTo(np::LogTopic::Exit,
                  "pending exit: {} kept at unload; the next game start restores the safehouse protection",
                  np::kPendingExitFileName);
    }
    catch (...) {
        // Logging during unload is best effort.
    }
}

void NoPenalty::Init() {
    np::InitModLog("NoPenalty");

    GuardedHook("Init", [&] {
        Log("NoPenalty {} loaded (SDK {})", kVersion, ZHMMODSDK_VER); // always: startup
        // In every log, so a bug report made in a later launch still says which game build and platform it was.
        // A throw keeps "unknown" rather than skipping the rest of Init.
        try {
            m_GameVersion = GameVersionText();
            m_Platform = PlatformText();
        }
        catch (...) {
        }

        Log("game {} on {}", m_GameVersion, m_Platform); // always: startup
        // Before the settings are read (reading writes absent keys): whether the ini is from an earlier install.
        const bool s_ExistingInstall = HasSetting(kSettings, "auto_arm_exit");

        // One line per setting as read; what each does is in the settings'
        // tooltips.
        const auto s_LogSetting = [](std::string_view p_Key, bool p_On) {
            Log("settings: {} = {}", p_Key, p_On); // always: startup
        };

        // The settings of kNpSettings that p_Which picks, in read order; the
        // ini as read is what the Settings section starts from.
        const auto s_ReadSettings = [&](const auto& p_Which) {
            for (size_t s_Read = 0; s_Read < kNpSettings.size(); ++s_Read) {
                for (const NpSetting& s_Setting : kNpSettings) {
                    if (s_Setting.read != s_Read || !p_Which(s_Setting))
                        continue;

                    // A dropdown holds an index, not a bool, so it stays out of m_SettingValues.
                    if (!s_Setting.choices.empty()) {
                        const size_t s_Index = LoadChoice(s_Setting.key, s_Setting.choices);

                        if (s_Setting.choice)
                            (this->*s_Setting.choice).store(static_cast<uint8_t>(s_Index));

                        Log("settings: {} = {}", s_Setting.key, s_Setting.choices[s_Index].value); // always: settings
                        continue;
                    }

                    const bool s_On = LoadBool(s_Setting.key, s_Setting.def);

                    if (s_Setting.value)
                        (this->*s_Setting.value).store(s_On);

                    if (s_Setting.topic)
                        np::SetLogTopicOn(*s_Setting.topic, s_On);

                    m_SettingValues[std::string(s_Setting.key)] = s_On;
                    s_LogSetting(s_Setting.key, s_On);
                }
            }
        };

        // Before any partition is created (the detour below raises chunk0's
        // patch level only once the package is in place).
        s_ReadSettings([](const NpSetting& p_Setting) { return !p_Setting.live; });
        InstallPauseRestart();

        // Before the hooks that read them are added.
        s_ReadSettings([](const NpSetting& p_Setting) { return p_Setting.live && !p_Setting.topic; });

        // Retired keys (np::kRetiredSettings) in an older ini are logged once and otherwise ignored. The SDK
        // cannot remove a key, so they stay in the file.
        for (const np::RetiredSetting& s_Retired : np::kRetiredSettings) {
            if (HasSetting(kSettings, s_Retired.key))
                Log("settings: {} = \"{}\" is retired and ignored ({})", s_Retired.key, // always: startup
                    GetSetting(kSettings, s_Retired.key, "").ToStringView(), s_Retired.why);
        }

        // The log switches (NpLogTopics.h), applied at once when changed.
        s_ReadSettings([](const NpSetting& p_Setting) { return p_Setting.topic.has_value(); });

        // Before the detours, so a session where they fail can still fetch a fix.
        InitUpdates(s_ExistingInstall);
        RemoveReportTempFiles();

        // Each detour in its own guard, so a throw in one does not skip the
        // ones after it; one line lists what was installed and what failed.
        std::string s_Installed;
        std::string s_Failed;
        const auto s_Install = [&](std::string_view p_Name, const auto& p_Add) -> bool {
            std::string s_Error;

            try {
                p_Add();
            }
            catch (const std::exception& e) {
                s_Error = e.what();
            }
            catch (...) {
                s_Error = "unknown exception";
            }

            if (s_Error.empty())
                s_Installed += fmt::format("{}{}", s_Installed.empty() ? "" : ", ", p_Name);
            else
                s_Failed += fmt::format("{}{} ({})", s_Failed.empty() ? "" : ", ", p_Name, s_Error);

            return s_Error.empty();
        };

#define NP_INSTALL_DETOUR(p_Hook) s_Install(#p_Hook, [this] { Hooks::p_Hook->AddDetour(this, &NoPenalty::p_Hook); })

        NP_INSTALL_DETOUR(IPackageManager_SPartitionInfo_SPartitionInfo);
        NP_INSTALL_DETOUR(ZHttpResultDynamicObject_OnBufferReady);

        // The pin hooks carry the protection; without both, the scene and event hooks would act (and delete a
        // pending-exit file) with none of it. A failed pin detour therefore leaves the mod inactive: the other
        // pin's detour is removed and nothing after it is installed or restored.
        const bool s_OutputPin = NP_INSTALL_DETOUR(SignalOutputPin);
        const bool s_InputPin = s_OutputPin && NP_INSTALL_DETOUR(SignalInputPin);

        if (!s_InputPin) {
            try {
                Hooks::SignalOutputPin->RemoveDetoursWithContext(this);
                Hooks::SignalInputPin->RemoveDetoursWithContext(this);
            }
            catch (...) {
            }

            LogError("detours: installed [{}]; failed: {}; mod inactive this session", s_Installed, s_Failed);
            return;
        }

        // Before the scene hooks are added: until they track a scene, the pin
        // hooks above have no safehouse visit to protect.
        RestorePendingExit();
        RestorePendingTools();

        NP_INSTALL_DETOUR(ZEntitySceneContext_LoadScene);
        NP_INSTALL_DETOUR(ZEntitySceneContext_ClearScene);
        // The mod must be enabled in mods.ini before the game starts: enabled
        // later from the in-game mod list, it misses this hook.
        NP_INSTALL_DETOUR(ZEntitySceneContext_SetLoadingStage);
        NP_INSTALL_DETOUR(ZLevelManager_SetGameState);
        NP_INSTALL_DETOUR(ZAchievementManagerSimple_OnEventSent);
        NP_INSTALL_DETOUR(ZDynamicPageController_Expand);
        NP_INSTALL_DETOUR(ZDynamicPageController_HandleActionObject2);

#undef NP_INSTALL_DETOUR

        if (s_Failed.empty())
            Log("detours: installed {}", s_Installed); // always: startup
        else
            LogError("detours: installed [{}]; failed: {}", s_Installed, s_Failed);
    });
}

// A [settings] boolean. An absent key is written back with its default so the player can find it; a value
// that is not a boolean is logged and the default used.
bool NoPenalty::LoadBool(std::string_view p_Key, bool p_Default) {
    if (!HasSetting(kSettings, p_Key)) {
        SetSettingBool(kSettings, p_Key, p_Default);
        return p_Default;
    }

    // The SDK returns the default for unparsable values; two different
    // defaults disagree exactly when the stored value is unparsable.
    const bool s_IfTrue = GetSettingBool(kSettings, p_Key, true);

    if (s_IfTrue != GetSettingBool(kSettings, p_Key, false)) {
        Log("settings: {} = \"{}\" is not a boolean; using {}", p_Key, // always: settings
            GetSetting(kSettings, p_Key, "").ToStringView(), p_Default);
        return p_Default;
    }

    return s_IfTrue;
}

// A [settings] dropdown's index among p_Choices. An absent key is written back as the first choice (the default)
// so the player can find it; a value that is not one of the choices is logged and the default used.
size_t NoPenalty::LoadChoice(std::string_view p_Key, std::span<const np::SettingChoice> p_Choices) {
    if (!HasSetting(kSettings, p_Key)) {
        SetSetting(kSettings, p_Key, p_Choices[0].value);
        return 0;
    }

    const std::string s_Text(GetSetting(kSettings, p_Key, "").ToStringView());

    if (const std::optional<size_t> s_Index = np::ChoiceIndex(p_Choices, s_Text))
        return *s_Index;

    std::string s_Values;

    for (const np::SettingChoice& s_Choice : p_Choices)
        s_Values += fmt::format("{}{}", s_Values.empty() ? "" : ", ", s_Choice.value);

    Log("settings: {} = \"{}\" is not one of {}; using {}", p_Key, s_Text, s_Values, // always: settings
        p_Choices[0].value);
    return 0;
}

void NoPenalty::OnEngineInitialized() {
    const ZMemberDelegate<NoPenalty, void(const SGameUpdateEvent&)> s_Delegate(this, &NoPenalty::OnFrameUpdate);
    Globals::GameLoopManager->RegisterFrameUpdate(s_Delegate, 1, EUpdateMode::eUpdatePlayMode);
    const ZMemberDelegate<NoPenalty, void(const SGameUpdateEvent&)> s_RestartDelegate(this,
                                                                                      &NoPenalty::OnRestartUpdate);
    Globals::GameLoopManager->RegisterFrameUpdate(s_RestartDelegate, 1, EUpdateMode::eUpdateAlways);
    m_FrameUpdateRegistered = true;
}

DEFINE_PLUGIN_DETOUR(NoPenalty, bool, ZEntitySceneContext_LoadScene, ZEntitySceneContext* /*th*/,
                     SSceneInitParameters& parameters) {
    (void)p_Hook; // declared by DEFINE_PLUGIN_DETOUR
    m_SceneLoads.fetch_add(1);
    GuardedHook("LoadScene hook", [&] {
        const std::string_view s_SceneView = parameters.m_SceneResource.ToStringView();
        const std::string_view s_Type = parameters.m_Type.ToStringView();
        // Whether this load is a death restart's own (the game's RestartLevel
        // reloading the same mission on some maps; np::DecideDeathRestartLoad).
        // Taken as leaving the mission if the decision itself fails.
        bool s_IsMission = false;
        np::DeathRestartLoad s_RestartLoad =
            m_Death.restartUnderWay ? np::DeathRestartLoad::Left : np::DeathRestartLoad::None;

        try {
            s_IsMission = np::IsFreelancerMission(s_Type, s_SceneView);
            s_RestartLoad =
                np::DecideDeathRestartLoad(m_Death.restartUnderWay, m_Death.restartScene, s_SceneView, s_IsMission);
        }
        catch (...) {
            // Keep the defaults above: the load counts as leaving the mission.
        }

        const bool s_RestartReload = s_RestartLoad == np::DeathRestartLoad::SameMission;

        // The guard and the scene flags first, so a failed copy or log below
        // cannot leave them stale. This load ends a mission's teardown, except
        // a death restart's reload of its mission: the guard then blocks on
        // until the restarted mission plays, as through a restart with no load.
        const np::DisarmReason s_Disarm =
            s_RestartReload ? m_ExitGuard.OnRestartSceneLoad() : m_ExitGuard.OnSceneLoad();
        const bool s_LeftProtectedVisit = m_Exit.leavingProtectedVisit.exchange(false);
        const bool s_ProtectedVisitSaved = m_Exit.protectedVisitSaved.exchange(false);

        // The protection lasts one safehouse visit: once a visit with a save
        // in it is left, its file must not protect another visit.
        if (s_LeftProtectedVisit && s_ProtectedVisitSaved)
            DeletePendingExit("the protected safehouse visit was left after a save in it");

        if (!s_RestartReload) {
            m_Death.restartUnderWay = false;
            m_Death.deathInSave.store(false);
        }

        const std::optional<np::SceneTerritory> s_Territory =
            s_IsMission ? np::TerritoryFromScene(s_SceneView) : std::optional<np::SceneTerritory>();

        // Only a regular (mild) mission's territory is recorded for the
        // un-alert; a showdown's never is.
        if (s_IsMission) {
            const int s_Index = s_Territory ? static_cast<int>(s_Territory->index) : np::kUnknownTerritory;
            const bool s_Hot = s_Territory && s_Territory->hot;
            m_ExitGuard.SetMissionTerritory(s_Hot ? np::kNoUnalert : s_Index);
            m_Exit.missionHotTerritory.store(s_Hot ? s_Index : -1);

            // A new mission: its own values are kept when it plays. A death
            // restart's reload of its mission is not one: the first attempt's
            // values stay (the restarted mission would read the death's), as
            // through a restart with no load.
            if (!s_RestartReload) {
                m_Death.cpdKept = {};
                m_Death.missionCpdKept = {};
                m_Death.haveKept = false;
            }

            std::lock_guard s_Lock(m_Tools.mutex);
            m_Tools.list.OnMissionLoad();
        }

        m_MissionOrTeardown.store(s_IsMission);
        m_IsSafehouse.store(np::IsSafehouseScene(s_SceneView));
        m_SafehousePlaying.store(false);
        OnItemLogSceneLoad();

        for (size_t i = 0; i < np::kProgressProbeCount; ++i) {
            m_Probe.progressLastMs[i].store(0);
            m_Probe.progressSignals[i].store(0);
        }
        m_PrestigeRestartDone.store(false);
        m_Exit.pauseExitChosen.store(false);
        m_Death.restartDone.store(false);
        m_Death.isProtected.store(false);
        m_Death.missionCpdRestoreRequested.store(false);

        // A death restart's reload of its mission keeps the CpdSet watch, the
        // stale-failure block and the pending write-back until the restarted
        // mission plays, as a restart with no load does; any other load ends
        // them.
        if (s_RestartReload) {
            LogTo(np::LogTopic::Restart,
                  "death restart: load of {} after the restart's scene clear: {}; write-back {}, "
                  "stale-fail watch {}",
                  s_SceneView, np::DeathRestartLoadText(s_RestartLoad),
                  m_Death.restorePending ? "pending" : "none kept",
                  m_Death.staleFailWatch.GetState() == np::StaleFailWatch::State::Armed ? "armed" : "not armed");
        }
        else {
            m_Death.cpdWatch.store(false);
            m_Death.staleFailWatch.Off();

            if (std::exchange(m_Death.restorePending, false))
                LogTo(np::LogTopic::Restart,
                      "death restart: {} ({}); the CPD check for the restarted mission is dropped",
                      np::DeathRestartLoadText(np::DeathRestartLoad::Left), s_SceneView);
        }

        ResetToggleGuard("a scene is loading");
        m_IsFrontend.store(np::IsFrontendScene(s_SceneView));
        m_Probe.sceneCampaignName.store(false);

        if (const int64_t s_EndAt = m_Probe.contractEndAtMs.exchange(0); s_EndAt != 0) {
            LogTo(np::LogTopic::Exit, "mission end: the end screen led to this scene load {} ms after the ContractEnd",
                  SteadyNowMs() - s_EndAt);
        }
        m_Probe.sceneEvergreenExit.store(false);
        m_Probe.sceneMissionCompleted.store(false);
        m_Probe.sceneCpdSets.store(0);
        m_Probe.endScreenBeats.store(0);
        {
            std::lock_guard s_GateLock(m_Probe.exitGateMutex);
            m_Probe.sceneExitGate.clear();
        }

        m_LevelControlEntity = {};
        m_RestartRequested.store(false);
        m_RestartSentAtMs.store(0);
        m_RestartPending.store(false);
        m_RestartEventSeen.store(false);

        const std::string s_Scene(s_SceneView);

        Log("load scene {} (type \"{}\", {} additional bricks): {}", s_Scene, s_Type, // always: scenes
            parameters.m_aAdditionalBrickResources.size(),
            s_IsMission ? "Freelancer mission" : "not a Freelancer mission");

        if (s_IsMission && s_Territory && s_Territory->hot) {
            LogTo(np::LogTopic::Exit, "territory: {} showdown (hot mission): no death restart or penalty-free exit",
                  np::Territories()[s_Territory->index].code);
        }
        else if (s_IsMission && s_Territory) {
            const np::Territory& s_Known = np::Territories()[s_Territory->index];
            LogTo(np::LogTopic::Exit, "territory: {} (\"{} Is Alerted\" {:016x}, \"{} Is Failed\" {:016x})",
                  s_Known.code, s_Known.code, s_Known.isAlerted, s_Known.code, s_Known.isFailed);
        }
        else if (s_IsMission) {
            LogTo(np::LogTopic::Exit, "territory: unknown for this scene (not in the {}-location table)",
                  np::kTerritoryCount);
        }

        LogDisarm(s_Disarm);

        // Not deleted: no save has carried the protection yet, so the next game start restores it.
        if (s_IsMission && m_Exit.pendingExitFile.load())
            LogTo(np::LogTopic::Exit, "pending exit: {} kept: a mission is loading and no save carried the protection",
                  np::kPendingExitFileName);

        if (m_PauseRestart && (!m_FirstSceneChecked || s_IsMission))
            LogRestartJsonResource(s_IsMission ? "Freelancer mission load" : "first scene load");

        if (m_QuickStart)
            LogDashboardJsonResource();

        UpdateSnapshot([&](OverlaySnapshot& p_Snapshot) {
            p_Snapshot.scene = s_Scene;
            p_Snapshot.isMission = s_IsMission;
            p_Snapshot.isPlaying = false;
        });
    });

    return HookResult<bool>(HookAction::Continue());
}

DEFINE_PLUGIN_DETOUR(NoPenalty, void, ZEntitySceneContext_ClearScene, ZEntitySceneContext* th, bool bFullyUnloadScene) {
    (void)p_Hook; // declared by DEFINE_PLUGIN_DETOUR
    GuardedHook("ClearScene hook", [&] {
        // The guard and the scene flags first, before anything that can fail.
        // A mission's teardown keeps m_MissionOrTeardown (and a Blocking
        // guard) until the next scene load.
        const np::DisarmReason s_Disarm = m_ExitGuard.OnSceneCleared();
        const bool s_WasSafehouse = m_IsSafehouse.exchange(false);
        m_SafehousePlaying.store(false);
        // An un-alert not yet run, or still retrying its lookup.
        const int s_UnalertRetry = s_WasSafehouse ? m_Unalert.retry.exchange(np::kNoUnalert) : np::kNoUnalert;
        int s_PendingUnalert = s_WasSafehouse ? m_ExitGuard.PendingUnalert() : np::kNoUnalert;

        if (s_PendingUnalert == np::kNoUnalert)
            s_PendingUnalert = s_UnalertRetry;
        // A CpdSet between this clear and the next load still saves the
        // pending exit (np::CpdSetSavesPendingExit).
        const bool s_ProtectedVisit = s_WasSafehouse && m_ExitGuard.InSafehouseVisit();
        m_Exit.leavingProtectedVisit.store(s_ProtectedVisit);
        // Ends that safehouse visit's protection (the safehouse pairs are
        // blocked for the whole safehouse scene) and drops an un-alert not
        // yet run.
        const bool s_SafehouseBitsCleared = s_WasSafehouse && m_ExitGuard.OnSafehouseCleared();
        // Never sent into a scene being cleared or a later one.
        const uint32_t s_DroppedIncrements = m_ExitGuard.TakeIncrements();
        m_IsFrontend.store(false);
        const bool s_CampaignName = m_Probe.sceneCampaignName.exchange(false);
        const bool s_RestartEvent = m_RestartEventSeen.exchange(false);

        // The mission replays, maybe with no scene load, so its ContractEnd no longer holds.
        if (s_RestartEvent)
            m_Probe.contractEndAtMs.store(0);

        // A death restart's clear: the kept CPD values are written back over the
        // death's below, before the scene goes (np::DeathCpdAtClear). After the death, the
        // pause menu's Restart counts too, in case the mod's did not work. So does
        // any restart of a later attempt, which loads the death's values from the save.
        np::DeathClearInputs s_Clear {
            .diedProtected = m_Death.isProtected.load(),
            .restartStarted = m_RestartSentAtMs.load() != 0 || s_RestartEvent,
            .haveKept = m_Death.haveKept,
            .deathInSave = m_Death.deathInSave.load(),
        };
        const bool s_DeathCpdRestore = np::DeathCpdAtClear(s_Clear);
        // Any death restart's clear, whether or not values were kept: the restarted mission will load the
        // death's failure mark (np::StaleFailWatch). Any other clear ends a watch. Until a scene reaches playing,
        // the restart is under way and a load of the same mission is its own (on some maps RestartLevel reloads
        // the scene; np::DecideDeathRestartLoad).
        s_Clear.haveKept = true;
        const bool s_DeathRestartClear = np::DeathCpdAtClear(s_Clear);
        m_Death.restartUnderWay = s_DeathRestartClear;

        if (s_DeathRestartClear) {
            m_Death.deathInSave.store(true);
            m_Death.staleFailBlocks.store(0);
            m_Death.staleFailWatch.Arm();
        }
        else {
            m_Death.staleFailWatch.Off();
        }

        m_Death.missionCpdRestoreRequested.store(false);
        m_PrestigeRestartDone.store(false);
        m_Exit.pauseExitChosen.store(false);
        m_Death.restartDone.store(false);
        m_Death.isProtected.store(false);

        m_LevelControlEntity = {};
        m_RestartRequested.store(false);
        m_RestartSentAtMs.store(0);
        m_RestartPending.store(false);

        UpdateSnapshot([](OverlaySnapshot& p_Snapshot) { p_Snapshot.isPlaying = false; });

        const std::string_view s_Scene =
            th ? th->m_SceneInitParameters.m_SceneResource.ToStringView() : std::string_view("<no scene context>");
        Log("clear scene {} (fully unload: {})", s_Scene, bFullyUnloadScene); // always: scenes
        LogDisarm(s_Disarm);

        // After LogDisarm, so this clear's disarm is in it. Written only when something happened this launch and
        // it changed since the last one, so a later launch's bug report still has this launch's outcomes.
        if (const np::OutcomeSummary s_Outcomes = Outcomes(); np::ShouldLogOutcomes(s_Outcomes, m_LastOutcomeLine)) {
            m_LastOutcomeLine = np::OutcomeLine(s_Outcomes);
            Log("{}", m_LastOutcomeLine); // always: outcomes
        }

        ResetToggleGuard("the scene was cleared");

        if (m_ExitGuard.GetStatus().state == np::ExitState::Blocking)
            LogTo(np::LogTopic::Exit, "exit guard: still blocking through the mission's teardown");

        if (m_MissionOrTeardown.load())
            LogMissionFlags("mission scene clear");

        // The mission brick is still loaded here (the flags above read it).
        if (s_DeathCpdRestore) {
            m_Death.restorePending = true;
            RestoreDeathCpd("the death restart's scene clear");
        }

        if (s_DeathRestartClear) {
            if (!s_Clear.diedProtected)
                LogTo(np::LogTopic::Restart,
                      "death restart: 47 did not die in this attempt, but the save may still hold an earlier "
                      "attempt's death: handled as a death restart");

            {
                std::lock_guard s_Lock(m_SnapshotMutex);
                m_Death.restartScene = m_Snapshot.scene;
            }

            LogTo(np::LogTopic::Restart,
                  "death restart: stale-fail watch armed ({:016x} OnTrue blocked until the restarted "
                  "mission's clock runs); restart scene {}",
                  np::kPayoutFailedChanged,
                  m_Death.restartScene.empty() ? std::string("<no scene>") : m_Death.restartScene);
        }

        if (s_WasSafehouse)
            LogTo(np::LogTopic::Exit, "campaign: CampaignName event {} in this safehouse scene",
                  s_CampaignName ? "seen" : "not seen");

        if (s_SafehouseBitsCleared)
            LogTo(np::LogTopic::Exit, "exit guard: safehouse bits cleared: the safehouse scene was cleared");

        if (s_ProtectedVisit && m_Exit.pendingExitFile.load())
            LogTo(np::LogTopic::Exit, "pending exit: {} kept so far: no save carried the protection in this visit",
                  np::kPendingExitFileName);

        LogDroppedIncrements(s_DroppedIncrements, "the scene was cleared before they were sent");
        LogDroppedUnalert(s_PendingUnalert, "the safehouse scene was cleared before it ran");

        if (s_WasSafehouse)
            LogUnalertSummary();

        LogSeenSummary();
        LogSceneCaptures();
    });

    return HookResult<void>(HookAction::Continue());
}

DEFINE_PLUGIN_DETOUR(NoPenalty, void, ZEntitySceneContext_SetLoadingStage, ZEntitySceneContext* th,
                     ESceneLoadingStage stage) {
    (void)p_Hook; // declared by DEFINE_PLUGIN_DETOUR
    GuardedHook("SetLoadingStage hook", [&] {
        LogTo(np::LogTopic::GameEvents, "loading stage {}", EnumLabel(StageName(stage), stage));
        // Before this stage changes anything (OnFrameUpdate does not run
        // while the pause menu is open, where the exit happens).
        ReadRequestedMissionFlags("loading stage");
        SendQueuedIncrements("loading stage");

        if (stage == ESceneLoadingStage::eLoading_SceneStarted)
            m_Death.staleFailWatch.OnSceneStarted();

        if (stage == ESceneLoadingStage::eLoading_SceneStarted && th) {
            LogLoadedBricks(th);
        }
        else if (stage == ESceneLoadingStage::eLoading_SceneDeleted && m_MissionOrTeardown.load()) {
            LogMissionBricksListed("mission teardown eLoading_SceneDeleted");
        }
        else if (stage == ESceneLoadingStage::eLoading_SceneActivated && m_Death.restorePending &&
                 m_MissionOrTeardown.load()) {
            // The restarted mission's bricks are loaded and activated (with or
            // without a scene load), before its mission brick's CPD loads and
            // the payout HUD reads it: write back what is off already here;
            // playing checks again.
            RestoreDeathCpd("the restarted mission's scene activation");
        }
        else if (stage == ESceneLoadingStage::eLoading_ScenePlaying) {
            UpdateSnapshot([](OverlaySnapshot& p_Snapshot) { p_Snapshot.isPlaying = true; });
            m_Death.cpdWatch.store(false);
            // The death restart (with or without a scene load) is over: the
            // next load is never its own.
            m_Death.restartUnderWay = false;
            OnScenePlaying();

            if (m_IsSafehouse.load())
                m_SafehousePlaying.store(true);

            if (m_ShowdownReminder.load() && m_MissionOrTeardown.load() && m_Exit.missionHotTerritory.load() >= 0) {
                m_ShowdownNotice.Post();
                LogTo(np::LogTopic::GameEvents, "showdown reminder shown");
            }

            DeathCpdAtPlaying();

            if (m_MissionOrTeardown.load())
                ReadHardcoreAtPlaying();
        }
    });

    return HookResult<void>(HookAction::Continue());
}

DEFINE_PLUGIN_DETOUR(NoPenalty, void, ZLevelManager_SetGameState, ZLevelManager* /*th*/,
                     ZLevelManager::EGameState state) {
    (void)p_Hook; // declared by DEFINE_PLUGIN_DETOUR
    GuardedHook("SetGameState hook",
                [&] { LogTo(np::LogTopic::GameEvents, "game state {}", EnumLabel(GameStateName(state), state)); });

    return HookResult<void>(HookAction::Continue());
}

// Events are logged as single-line JSON cut at kMaxJsonChars, except CpdSet
// (progression data), which is logged in full as numbered parts. The JSON is
// built only when logged or read (np::EventTextNeeded); otherwise only the
// name is read.
DEFINE_PLUGIN_DETOUR(NoPenalty, void, ZAchievementManagerSimple_OnEventSent, ZAchievementManagerSimple* /*th*/,
                     uint32_t eventIndex, const ZDynamicObject& event) {
    (void)p_Hook; // declared by DEFINE_PLUGIN_DETOUR
    GuardedHook("OnEventSent hook", [&] {
        const bool s_Logged = np::LogTopicOn(np::LogTopic::GameEvents);
        np::DynamicObjectName s_Read {};

        if (const DWORD s_Code = np::SafeReadDynamicObjectName(&event, &s_Read)) {
            LogFaultOnce(m_Probe.loggedEventNameFault, "event hook: reading an event's name", s_Code);
            s_Read.found = false;
        }

        // Once, so the in-game log shows whether the fast name read works.
        if (s_Logged && !m_Probe.loggedEventNameRead.exchange(true))
            LogTo(np::LogTopic::GameEvents, "event names: {}",
                  s_Read.found ? "read directly" : "unreadable, using JSON");

        // Armed covers the switch to Live in the same scene start.
        const bool s_ClockWatched = m_Death.staleFailWatch.GetState() != np::StaleFailWatch::State::Off &&
                                    m_Death.staleFailWatch.GetState() != np::StaleFailWatch::State::Ended;
        const std::string_view s_ReadName = s_Read.found ? std::string_view(s_Read.text) : std::string_view();
        // The Tools topic reads the events that may name items (np::ItemNameEvent).
        const bool s_ItemNames = np::LogTopicOn(np::LogTopic::Tools) && np::ItemNameEvent(s_ReadName);
        const bool s_NeedText = np::EventTextNeeded(s_ReadName, s_Logged, s_ClockWatched) || s_ItemNames;
        ZString s_Json;

        if (s_NeedText)
            DynamicObjectText(event, s_Json);

        const std::string_view s_Text = s_NeedText ? s_Json.ToStringView() : std::string_view();
        const std::string_view s_Name = s_NeedText ? np::EventName(s_Text) : std::string_view(s_Read.text);

        if (s_Name == "CpdSet") {
            if (s_Logged) {
                const auto s_Parts = np::SplitChunks(np::SingleLine(s_Text, s_Text.size()), kLogChunkChars);

                for (size_t i = 0; i < s_Parts.size(); ++i)
                    LogTo(np::LogTopic::GameEvents, "event sent #{} CpdSet part {}/{}: {}", eventIndex, i + 1,
                          s_Parts.size(), s_Parts[i]);
            }

            // The marks and counts a later safehouse visit may act on,
            // findable without reading the parts: every failed key (such as
            // <Loc>_MissionFailed and CampaignTotalFailed) with its value, and
            // the alerted marks with any value (false after an un-alert).
            std::optional<std::string_view> s_TotalFailed;

            for (const np::JsonKeyValue& s_Entry : np::ScalarKeysContaining(s_Text, "Failed")) {
                LogTo(np::LogTopic::GameEvents, "cpd: #{} {} {}", eventIndex, s_Entry.key, s_Entry.value);

                if (s_Entry.key == "CampaignTotalFailed")
                    s_TotalFailed = s_Entry.value;
            }

            CheckDeathCpdSet(eventIndex, s_Text);

            // The arrival's HeroWounded write-back reaching the save.
            if (m_Exit.heroWoundedWritten.load()) {
                if (const std::optional<bool> s_Wounded = np::CpdSetBool(s_Text, "HeroWounded")) {
                    m_Exit.heroWoundedWritten.store(false);
                    LogTo(np::LogTopic::Exit, "arrival: CpdSet #{} saved HeroWounded {}", eventIndex,
                          *s_Wounded ? "true" : "false");
                }
            }
            CheckRestartedCpdSet(eventIndex, s_Text);
            const bool s_FailedClearSaved = CheckKeptPlayableSaved(eventIndex, s_Text);
            CheckCpdSetSavesPendingExit(eventIndex, s_TotalFailed, s_FailedClearSaved);
            LogProgressProbe(eventIndex, s_Text);
            UpdateFailedRecord(eventIndex, s_Text);
            CheckExitTools(eventIndex, s_Text);
            CheckRestoredTools(eventIndex, s_Text);
            LogSavedItemLists(eventIndex, s_Text);

            const auto s_Outcome = m_Unalert.outcome.load();
            const np::Territory* s_Shown = np::TerritoryAt(m_Unalert.shown.load());
            const bool s_Awaiting =
                (s_Outcome == np::UnalertOutcome::SetInMemory || s_Outcome == np::UnalertOutcome::Confirmed) &&
                s_Shown != nullptr;
            const std::string s_UnalertKey = s_Awaiting ? np::AlertedCpdKey(s_Shown->code) : std::string();

            for (const np::JsonKeyValue& s_Entry : np::ScalarKeysWithSuffix(s_Text, "_Alerted")) {
                LogTo(np::LogTopic::GameEvents, "cpd: #{} {} {}", eventIndex, s_Entry.key, s_Entry.value);

                // The un-alert reaching (or being undone in) the save.
                if (!s_Awaiting || s_Entry.key != s_UnalertKey)
                    continue;

                if (s_Entry.value == "false" && s_Outcome == np::UnalertOutcome::SetInMemory) {
                    m_Unalert.outcome.store(np::UnalertOutcome::Confirmed);
                    LogTo(np::LogTopic::Exit, "unalert: {}: confirmed in the save (CpdSet #{} {} false)", s_Shown->code,
                          eventIndex, s_Entry.key);
                }
                else if (s_Entry.value != "false") {
                    LogTo(np::LogTopic::Exit, "unalert: {}: CpdSet #{} has {} {} after the un-alert", s_Shown->code,
                          eventIndex, s_Entry.key, s_Entry.value);
                }
            }
        }
        else if (s_Logged) {
            LogTo(np::LogTopic::GameEvents, "event sent #{} {}: {}", eventIndex, s_Name.empty() ? "<no name>" : s_Name,
                  np::SingleLine(s_Text, kMaxJsonChars));
        }

        if (np::ItemNameEvent(s_Name))
            LearnItemNames(s_Text);

        TrackRestartEvent(s_Name, s_Text);
        OnDeathEvent(eventIndex, s_Name);
        TrackMissionEndEvent(eventIndex, s_Name, s_Text);

        // The restarted mission's clock runs: a failure from now on is its
        // own (np::StaleFailWatch).
        if (m_Death.staleFailWatch.GetState() == np::StaleFailWatch::State::Live &&
            m_Death.staleFailWatch.OnEvent(np::EventClockStarted(s_Text)))
            LogTo(np::LogTopic::Restart,
                  "death restart: the restarted mission's clock runs (event #{} {}); payout HUD "
                  "\"MissionFailed\" OnTrue blocked {} time(s){}",
                  eventIndex, s_Name.empty() ? "<no name>" : s_Name, m_Death.staleFailBlocks.load(),
                  m_Death.staleFailBlocks.load() == 0 ? " (no stale failure mark loaded)" : "");

        // The mission's start: whether its location was already alerted (the
        // un-alert logs it; it clears the alert either way).
        if (s_Name == "Evergreen_Mission_Data" && !m_IsSafehouse.load()) {
            const np::AlertedAtStart s_Start = np::MissionAlertedAtStart(s_Text);
            m_ExitGuard.SetMissionAlertedAtStart(s_Start);
            LogTo(np::LogTopic::Exit, "territory: alerted at the mission's start: {} (event #{} MissionAlerted)",
                  np::AlertedAtStartLabel(s_Start), eventIndex);
        }

        // Sent in the safehouse while the campaign goes on; missing after a
        // campaign-failed reset.
        if (s_Name == "CampaignName") {
            m_Probe.sceneCampaignName.store(true);
            LogTo(np::LogTopic::Exit, "campaign: CampaignName event sent{}",
                  m_IsSafehouse.load() ? " in the safehouse" : "");
        }
    });

    return HookResult<void>(HookAction::Continue());
}

void NoPenalty::OnFrameUpdate(const SGameUpdateEvent& /*p_UpdateEvent*/) {
    GuardedHook("frame update", [&] {
        m_LastPlayUpdateMs.store(SteadyNowMs());
        ReadRequestedMissionFlags("frame update");

        // The restarted mission loaded the death's stale failure mark (its
        // payout HUD's OnTrue was just blocked): write it back now.
        if (m_Death.missionCpdRestoreRequested.exchange(false))
            RestoreMissionCpd("the restarted mission's load of the death's failure mark");

        SendQueuedIncrements("frame update");
        RunRequestedUnalert();
        RunRequestedWoundedClear();
        RestoreTools();
        RetryPendingFiles();
        CheckExitGuardTimers();
    });
}

void NoPenalty::OnRestartUpdate(const SGameUpdateEvent& /*p_UpdateEvent*/) {
    GuardedHook("restart update", [&] {
        if (m_RestartRequested.exchange(false))
            SendRestartLevel();

        CheckRestartWatchdog();
    });
}

NoPenalty::LoadedScene NoPenalty::LoadedMission() {
    std::lock_guard s_Lock(m_SnapshotMutex);
    return {m_Snapshot.isMission && m_Snapshot.isPlaying, m_Snapshot.scene};
}

int64_t NoPenalty::SteadyNowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

DEFINE_ZHM_PLUGIN(NoPenalty)
