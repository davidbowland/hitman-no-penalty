// The prestige restart, and the RestartLevel signal, its watchdog and the level-control entity that the
// prestige and death restarts share.
#include "NoPenalty.h"

#include "CpdWrite.h"
#include "NoPenaltyInternal.h"
#include "EntityRead.h"
#include "Guard.h"
#include "ModLog.h"
#include "NpLogTopics.h"
#include "ObjectValue.h"
#include "Pins.h"

#include <Functions.h>
#include <Globals.h>

#include <Glacier/CompileReflection.h>
#include <Glacier/EntityFactory.h>
#include <Glacier/ZObject.h>
#include <Glacier/SExternalReferences.h>
#include <Glacier/ZResource.h>

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

using namespace npglue;

namespace {

constexpr int64_t kRestartWatchdogMs = 10'000;

} // namespace

// Tracks the hardcore state and hands the prestige failure to
// OnPrestigeSignal. Pin hook, any thread, every signal: nothing is read unless
// the id checks match.
void NoPenalty::TrackPrestigePin(bool p_Output, uint64_t p_EntityId, uint32_t p_PinId, const ZObjectRef& p_Data) {
    // Non-empty exactly for the hardcore entities' pins that can say something.
    const bool s_HardcorePin = np::HardcoreFromPin(p_EntityId, p_PinId, true).has_value();

    if (p_EntityId != np::kPrestigeObjFailed && !s_HardcorePin)
        return;

    GuardedHook("prestige restart: reading a pin", [&] {
        np::ObjectValue s_Value {};

        if (const DWORD s_Code = np::SafeReadObjectValue(&p_Data, &s_Value)) {
            LogFaultOnce(m_LoggedPrestigeDataFault, "prestige restart: reading pin data", s_Code);
            s_Value.kind = np::ObjectValue::Kind::Other;
        }

        const std::optional<bool> s_Bool =
            s_Value.kind == np::ObjectValue::Kind::Bool ? std::optional<bool>(s_Value.bits != 0) : std::nullopt;

        if (const std::optional<bool> s_Hardcore = np::HardcoreFromPin(p_EntityId, p_PinId, s_Bool))
            m_Hardcore.store(s_Hardcore);

        if (p_EntityId == np::kPrestigeObjFailed)
            OnPrestigeSignal(p_Output, p_EntityId, p_PinId, s_Bool);
    });
}

// The prestige objective's failure on hardcore requests a restart for the next
// restart update (np::DecidePrestigeRestart). The exit guard is not armed: the
// restart already drops the unsaved failure, and a block would write a
// pending-exit file that later counts a failure that never happened. Pin hook,
// any thread; rare, so it may lock and log.
void NoPenalty::OnPrestigeSignal(bool p_Output, uint64_t p_EntityId, uint32_t p_PinId, std::optional<bool> p_Bool) {
    if (!p_Output)
        return;

    const LoadedScene s_Loaded = LoadedMission();
    const std::string& s_Scene = s_Loaded.scene;
    const np::PrestigeRestartDecision s_Decision = np::DecidePrestigeRestart(
        m_AutoRestartPrestige, s_Loaded.inLoadedMission, m_Hardcore.load(), m_PrestigeRestartDone.load(),
        m_Exit.pauseExitChosen.load() || (ExitActive() && !m_Death.isProtected.load()),
        m_Probe.contractEndAtMs.load() != 0, p_EntityId, p_PinId, p_Bool);

    if (s_Decision == np::PrestigeRestartDecision::Ignore)
        return;

    if (s_Decision != np::PrestigeRestartDecision::Restart) {
        // The second signal of the same failure (EventReceived, then OnTrue) is expected: not logged.
        if (s_Decision != np::PrestigeRestartDecision::AlreadyDone) {
            std::string s_Line =
                fmt::format("prestige restart: the prestige objective failed ({:016x} {}) in {}, not restarted: {}",
                            p_EntityId, PinLabel(p_PinId), s_Scene, np::PrestigeRestartWhyNot(s_Decision));
            LogTo(np::LogTopic::Restart, "{}", s_Line);
            NoteRestart(std::move(s_Line));
        }

        return;
    }

    m_PrestigeRestartDone.store(true);

    // A death restart's pending restart (or one already sent) covers it.
    if (m_RestartPending.exchange(true)) {
        std::string s_Line = fmt::format("prestige restart: the prestige objective failed on hardcore ({:016x} {}) in "
                                         "{}; a restart is already under way",
                                         p_EntityId, PinLabel(p_PinId), s_Scene);
        LogTo(np::LogTopic::Restart, "{}", s_Line);
        NoteRestart(std::move(s_Line));
        return;
    }

    m_RestartRequested.store(true);
    std::string s_Line = fmt::format("prestige restart: the prestige objective failed on hardcore ({:016x} {}) in {}; "
                                     "restart requested",
                                     p_EntityId, PinLabel(p_PinId), s_Scene);
    LogTo(np::LogTopic::Restart, "{}", s_Line);
    NoteRestart(std::move(s_Line));
}

// Game thread, at a Freelancer mission's eLoading_ScenePlaying: the mission
// brick's "HardcoreEnabled" and "CPD_Hardcore" m_bValue; the first one read
// sets the tracked hardcore state.
void NoPenalty::ReadHardcoreAtPlaying() {
    constexpr std::array<std::pair<uint64_t, std::string_view>, 2> kReads {{
        {np::kMissionHardcoreEnabled, "HardcoreEnabled"},
        {np::kCpdHardcore, "CPD_Hardcore"},
    }};

    std::string s_Line;
    std::optional<bool> s_Hardcore;

    for (const auto& [s_Id, s_Name] : kReads) {
        std::string s_Text;
        const ZEntityRef s_Entity = FindBrickEntity(np::kSetupBrick, s_Id, &s_Text);

        if (s_Entity) {
            const std::optional<bool> s_Value = ReadBoolProperty(s_Entity, kBoolValueName, &s_Text);

            if (s_Value && !s_Hardcore)
                s_Hardcore = s_Value;
        }

        s_Line += fmt::format("{}{} {:016x}: {}", s_Line.empty() ? "" : "; ", s_Name, s_Id, s_Text);
    }

    if (s_Hardcore)
        m_Hardcore.store(s_Hardcore);

    LogTo(np::LogTopic::Restart, "prestige restart: mission playing: {}; hardcore {}", s_Line,
          np::HardcoreText(m_Hardcore.load()));
}

// Game thread, OnRestartUpdate, so also while paused: signals RestartLevel on
// the level-control entity.
void NoPenalty::SendRestartLevel() {
    OverlaySnapshot s_Snapshot;
    {
        std::lock_guard s_Lock(m_SnapshotMutex);
        s_Snapshot = m_Snapshot;
    }

    if (!s_Snapshot.isMission) {
        FailRestart("not in a Freelancer mission");
        return;
    }

    if (!s_Snapshot.isPlaying) {
        FailRestart("mission still loading");
        return;
    }

    std::string s_Reason;
    const ZEntityRef s_Entity = GetLevelControlEntity(&s_Reason);

    if (!s_Entity) {
        FailRestart(s_Reason);
        return;
    }

    // Tags this signal's exit-pin line; cleared even if the call throws.
    struct SendingRestart {
        SendingRestart() { t_SendingRestart = true; }
        ~SendingRestart() { t_SendingRestart = false; }
    };

    // Much longer than a frame: play-mode updates were stopped, as when paused.
    const int64_t s_LastPlay = m_LastPlayUpdateMs.load();
    LogTo(np::LogTopic::Restart,
          "restart: sending RestartLevel to the level-control entity in {}; last play-mode update: {}",
          s_Snapshot.scene,
          s_LastPlay == 0 ? std::string("none yet") : fmt::format("{} ms ago", SteadyNowMs() - s_LastPlay));
    // Before the signal, so a scene clear inside it still resets this.
    m_RestartResend.OnSend(SteadyNowMs(), s_LastPlay);
    DWORD s_Fault = 0;
    {
        const SendingRestart s_Tag;
        const PinSignal s_Signal {s_Entity.m_pObj, np::kRestartLevelPin, PinPayload::None, {}};
        s_Fault = SafeSignalInputPin(&s_Signal);
    }

    // Armed before the lines below, so a throw while writing them can't leave
    // the restart pending with no watchdog to clear it.
    m_RestartSentAtMs.store(std::max<int64_t>(SteadyNowMs(), 1));

    // A fault is inside the game's handlers, after the signal went out: the
    // restart may have half-started, so the watchdog covers it as a sent one.
    if (s_Fault) {
        std::string s_Line = fmt::format("restart: sent, but RestartLevel faulted in the game's handlers (exception "
                                         "0x{:08X}); waiting for a reload as after any restart",
                                         static_cast<uint32_t>(s_Fault));
        // Here, not through LogFaultLineOnce, which writes its error line only once a session.
        NoteRestart(s_Line);
        LogFaultLineOnce(m_LoggedRestartSignalFault, np::LogTopic::Restart, "{}", s_Line);
    }
    else {
        LogTo(np::LogTopic::Restart, "restart: sent");
        NoteRestart("restart: sent");
    }
}

// Play-mode frame update: sends a restart the game ignored while paused once
// more (np::RestartResend), unless the player is leaving or the mission ended.
void NoPenalty::ResendRestart() {
    if (m_Exit.pauseExitChosen.load() || m_Probe.contractEndAtMs.load() != 0) {
        m_RestartResend.Reset();
        return;
    }

    if (!m_RestartResend.OnPlayUpdate(SteadyNowMs()))
        return;

    m_RestartPending.store(true);
    LogTo(np::LogTopic::Restart, "restart: no reload since the restart sent while paused; sending it once more");
    SendRestartLevel();
}

// OnRestartUpdate and overlay draw, so it also runs while paused.
// Allows a new restart once kRestartWatchdogMs pass after RestartLevel with no
// scene clear or load.
void NoPenalty::CheckRestartWatchdog() {
    int64_t s_SentAt = m_RestartSentAtMs.load();

    if (s_SentAt == 0 || SteadyNowMs() - s_SentAt < kRestartWatchdogMs)
        return;

    if (!m_RestartSentAtMs.compare_exchange_strong(s_SentAt, 0))
        return;

    // Cleared first, so a throw while writing the line can't leave restarts blocked.
    m_RestartPending.store(false);
    std::string s_Line = fmt::format("restart: sent but no reload seen within {} s; a new restart can be requested",
                                     kRestartWatchdogMs / 1000);
    LogTo(np::LogTopic::Restart, "{}", s_Line);
    NoteRestart(std::move(s_Line));
}

// The level-control entity, created under the scene on first use after a
// scene load (the SDK QuickSave mod's pattern). Empty, with *p_Reason set,
// when there is no scene or the entity's resource is not loaded.
ZEntityRef NoPenalty::GetLevelControlEntity(std::string* p_Reason) {
    if (m_LevelControlEntity)
        return m_LevelControlEntity;

    const ZEntitySceneContext* s_Context = np::CurrentSceneContext();

    if (!s_Context) {
        *p_Reason = "no scene context";
        return {};
    }

    const auto& s_Scene = s_Context->m_pScene;

    if (!s_Scene) {
        *p_Reason = "scene not loaded";
        return {};
    }

    const auto s_ResId = ResId<"[modules:/zlevelcontrolentity.class].pc_entitytype">;
    TResourcePtr<ZTemplateEntityFactory> s_Resource;
    Globals::ResourceManager->GetResourcePtr(s_Resource, s_ResId, 0);

    if (!s_Resource) {
        *p_Reason = "level-control entity resource not loaded";
        return {};
    }

    SExternalReferences s_ExternalRefs;
    Functions::ZEntityManager_NewEntity->Call(Globals::EntityManager, m_LevelControlEntity, "", s_Resource,
                                              s_Scene.m_entityRef, s_ExternalRefs, -1);

    if (!m_LevelControlEntity)
        *p_Reason = "creating the level-control entity failed";

    return m_LevelControlEntity;
}

// Nothing was sent: logs why, and allows a new restart request.
void NoPenalty::FailRestart(const std::string& p_Reason) {
    // Cleared first, so a throw while writing the line can't leave restarts blocked.
    m_RestartPending.store(false);
    std::string s_Line = fmt::format("restart: could not restart: {}; nothing sent", p_Reason);
    LogTo(np::LogTopic::Restart, "{}", s_Line);
    NoteRestart(std::move(s_Line));
}
