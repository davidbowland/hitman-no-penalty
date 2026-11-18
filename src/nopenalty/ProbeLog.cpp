// Log-only probes: watched pins, exit pins, the progress probe, mission ends, scene summaries and the menu
// detours. None of them changes the game.
#include "NoPenalty.h"

#include "NoPenaltyInternal.h"
#include "EntityRead.h"
#include "ModLog.h"
#include "NpLogTopics.h"
#include "ObjectValue.h"
#include "Pins.h"
#include "Text.h"

#include <Glacier/ZObject.h>

#include <algorithm>
#include <string_view>

using np::Log;
using namespace npglue;

namespace {

constexpr uint32_t kMaxExitPinLines = 100; // per exit pin name, per scene
constexpr uint64_t kMaxExpandLines = 200;  // menu expands logged per scene (all parts of one count once)

} // namespace

// Pin hooks, any thread. Marks a watched entity's pin signal seen and counts it; logs a line unless the
// entity is count-only, GameEvents is off or a line cap was reached. p_Note ends the line (" (blocked by
// NoPenalty)", " (sent by NoPenalty)" or empty).
void NoPenalty::RecordWatchedPin(bool p_Output, uint64_t p_EntityId, size_t p_Watched, uint32_t p_PinId,
                                 const ZObjectRef& p_Data, std::string_view p_Note) {
    m_Probe.seen[p_Watched].store(true, std::memory_order_relaxed);
    const uint64_t s_Sequence = m_Probe.pinEvents.fetch_add(1, std::memory_order_relaxed) + 1;

    if (np::WatchedEntities()[p_Watched].IsCountOnly()) {
        m_Probe.sceneSignals[p_Watched].fetch_add(1, std::memory_order_relaxed);
        return;
    }

    // Before the caps and the data read, so a disabled topic costs nothing more.
    if (!np::LogTopicOn(np::LogTopic::GameEvents))
        return;

    bool s_Overflow = false;
    const uint32_t s_PinCount = PinCount(p_Watched, p_PinId, &s_Overflow).fetch_add(1, std::memory_order_relaxed) + 1;

    if (s_PinCount > kMaxLinesPerPin) {
        if (s_PinCount == kMaxLinesPerPin + 1) {
            LogTo(np::LogTopic::GameEvents,
                  "pin line cap of {} reached for {:016x} {}; its further signals are counted but not logged",
                  kMaxLinesPerPin, p_EntityId,
                  s_Overflow ? std::string("(pins past the pin table, sharing one cap)") : PinLabel(p_PinId));
        }

        return;
    }

    // Past the log's size cap the line would be dropped, so it is not counted as written.
    if (np::LogTruncated())
        return;

    const uint64_t s_Line = m_Probe.pinLines.fetch_add(1, std::memory_order_relaxed) + 1;

    if (s_Line > kMaxPinLines) {
        if (s_Line == kMaxPinLines + 1)
            LogTo(np::LogTopic::GameEvents,
                  "session pin line cap of {} reached; further pin signals are counted but not logged", kMaxPinLines);

        return;
    }

    np::ObjectValue s_Value {};
    std::string s_Data;

    if (const DWORD s_Code = np::SafeReadObjectValue(&p_Data, &s_Value)) {
        LogFaultOnce(m_Probe.loggedPinDataFault, "pin hook: reading pin data", s_Code);
        s_Data = "<fault>";
    }
    else {
        s_Data = np::FormatObjectValue(s_Value);
    }

    LogTo(np::LogTopic::GameEvents, "pin {} #{} {:016x} {} data={}{}", p_Output ? "out" : "in", s_Sequence, p_EntityId,
          PinLabel(p_PinId), s_Data, p_Note);
}

// An exit pin (np::ExitPins()) signaled on any entity: counted, and with GameEvents on, the entity's id and
// class name are logged, up to kMaxExitPinLines lines per pin name per scene.
void NoPenalty::LogExitPin(bool p_Output, const ZEntityRef& p_Entity, uint32_t p_PinId, size_t p_ExitIndex) {
    m_Probe.sceneExitPins.fetch_add(1, std::memory_order_relaxed);

    const bool s_SentByUs = t_SendingRestart && p_PinId == np::kRestartLevelPin && !p_Output;

    if (s_SentByUs)
        t_SendingRestart = false;

    if (!np::LogTopicOn(np::LogTopic::GameEvents))
        return;

    const std::string_view s_Pin = np::ExitPins()[p_ExitIndex].name;
    const uint32_t s_Count = m_Probe.exitPinLines[p_ExitIndex].fetch_add(1, std::memory_order_relaxed) + 1;

    if (s_Count > kMaxExitPinLines) {
        if (s_Count == kMaxExitPinLines + 1)
            LogTo(np::LogTopic::GameEvents,
                  "exit pin line cap of {} reached for {}; its further signals are counted but not logged",
                  kMaxExitPinLines, s_Pin);

        return;
    }

    std::string s_Entity = "<no entity>";
    ClassName s_Class {};

    if (p_Entity.m_pObj) {
        EntityIdent s_Id {};

        if (const DWORD s_Code = SafeGetEntityIdent(p_Entity.m_pObj, &s_Id))
            LogFaultOnce(m_Probe.loggedTypeFault, "pin hook: reading an entity's type", s_Code);

        if (const DWORD s_Code = SafeReadClassName(p_Entity.m_pObj, &s_Class))
            LogFaultOnce(m_Probe.loggedClassFault, "exit pin: reading an entity's class name", s_Code);

        s_Entity = s_Id.hasType ? fmt::format("{:016x}", s_Id.id) : std::string("<no type>");
    }

    LogTo(np::LogTopic::GameEvents, "exit pin {} {} {} {}{}", p_Output ? "out" : "in", s_Entity,
          s_Class.text[0] ? s_Class.text : "<no class>", s_Pin, s_SentByUs ? " (sent by NoPenalty)" : "");
}

// Pin hooks: a watched campaign progress entity's pin signal (log only).
void NoPenalty::RecordProgressProbePin(size_t p_Probe, bool p_Output, uint32_t p_PinId) {
    m_Probe.progressLastPin[p_Probe].store(p_PinId, std::memory_order_relaxed);
    m_Probe.progressLastOutput[p_Probe].store(p_Output, std::memory_order_relaxed);
    m_Probe.progressSignals[p_Probe].fetch_add(1, std::memory_order_relaxed);
    m_Probe.progressLastMs[p_Probe].store(std::max<int64_t>(SteadyNowMs(), 1), std::memory_order_relaxed);
}

// Logs a CpdSet's CPD_Campaign* keys (such as CPD_CampaignStep) with the exit guard's state and each progress
// entity's last signal since the scene loaded, to show which entity signals right before the step is saved.
void NoPenalty::LogProgressProbe(uint32_t p_EventIndex, std::string_view p_CpdSet) {
    const std::vector<np::JsonKeyValue> s_Keys = np::ScalarKeysContaining(p_CpdSet, "CPD_Campaign");

    if (s_Keys.empty())
        return;

    std::string s_KeyText;

    for (const np::JsonKeyValue& s_Entry : s_Keys)
        s_KeyText += fmt::format("{}{} {}", s_KeyText.empty() ? "" : ", ", s_Entry.key, s_Entry.value);

    const int64_t s_Now = SteadyNowMs();
    std::string s_Signals;
    const auto s_Probe = np::ProgressProbeEntities();

    for (size_t i = 0; i < s_Probe.size(); ++i) {
        const int64_t s_At = m_Probe.progressLastMs[i].load(std::memory_order_relaxed);
        s_Signals += fmt::format("{}{:016x} ({}): ", i ? "; " : "", s_Probe[i].id, s_Probe[i].name);

        if (s_At == 0) {
            s_Signals += "none since the scene loaded";
            continue;
        }

        s_Signals += fmt::format("{} {} {} ms before ({} signals since the scene loaded)",
                                 m_Probe.progressLastOutput[i].load(std::memory_order_relaxed) ? "out" : "in",
                                 PinLabel(m_Probe.progressLastPin[i].load(std::memory_order_relaxed)), s_Now - s_At,
                                 m_Probe.progressSignals[i].load(std::memory_order_relaxed));
    }

    const np::ExitGuard::Status s_Status = m_ExitGuard.GetStatus();
    const std::string_view s_State = s_Status.state == np::ExitState::Armed      ? "armed"
                                     : s_Status.state == np::ExitState::Blocking ? "blocking"
                                                                                 : "idle";

    LogTo(np::LogTopic::Exit,
          "progress probe: CpdSet #{} {}; exit guard {}, MissionEnded blocked by NoPenalty {}; "
          "last signals: {}",
          p_EventIndex, s_KeyText, s_State, m_KeepPlayable.missionEndedBlocked.load() ? "yes" : "no", s_Signals);
}

// Mission end check (event hook). In a Freelancer mission, notes Freelancer's own exit chain
// (EvergreenExitTriggered, then MissionCompleted_Event and the mission's CpdSet) and the exit gate, and at the
// ContractEnd logs which of them ran. A ContractEnd without EvergreenExitTriggered came through an exit that is
// not Freelancer's, such as a map variant's story exit, which gives the campaign no completion, payout or save.
void NoPenalty::TrackMissionEndEvent(uint32_t p_EventIndex, std::string_view p_Name, std::string_view p_Json) {
    if (!m_MissionOrTeardown.load() || m_IsSafehouse.load())
        return;

    if (p_Name == "EvergreenExitTriggered") {
        m_Probe.sceneEvergreenExit.store(true);
    }
    else if (p_Name == "MissionCompleted_Event") {
        m_Probe.sceneMissionCompleted.store(true);
    }
    else if (p_Name == "CpdSet") {
        m_Probe.sceneCpdSets.fetch_add(1);
    }
    else if (p_Name == "exit_gate") {
        const auto s_Gate = np::ScalarKeysContaining(p_Json, "ExitGate");
        const auto s_Repo = np::ScalarKeysContaining(p_Json, "RepositoryId");
        std::lock_guard s_Lock(m_Probe.exitGateMutex);
        m_Probe.sceneExitGate =
            fmt::format("#{} {} {}", p_EventIndex, s_Gate.empty() ? "<no gate name>" : s_Gate.front().value,
                        s_Repo.empty() ? "<no repository id>" : s_Repo.front().value);
    }
    else if (p_Name == "ContractEnd") {
        std::string s_Gate;
        {
            std::lock_guard s_Lock(m_Probe.exitGateMutex);
            s_Gate = m_Probe.sceneExitGate.empty() ? "none" : m_Probe.sceneExitGate;
        }

        uint32_t s_MissionEnded = 0;

        if (const auto s_Probe = np::ProgressProbeIndex(np::kMissionEndedSender))
            s_MissionEnded = m_Probe.progressSignals[*s_Probe].load(std::memory_order_relaxed);

        const bool s_Freelancer = m_Probe.sceneEvergreenExit.load();
        LogTo(np::LogTopic::Exit,
              "mission end: ContractEnd #{}: EvergreenExitTriggered {}, MissionCompleted_Event {}, "
              "{} CpdSet(s) and {} MissionEnded receiver signal(s) since the scene loaded; exit gate {}; {}",
              p_EventIndex, s_Freelancer ? "yes" : "no", m_Probe.sceneMissionCompleted.load() ? "yes" : "no",
              m_Probe.sceneCpdSets.load(), s_MissionEnded, s_Gate,
              s_Freelancer ? "Freelancer's own exit" : "not Freelancer's exit");
        m_Probe.contractEndActions.store(m_Probe.sceneActions.load(std::memory_order_relaxed));
        m_Probe.endScreenBeats.store(0);
        m_Probe.contractEndAtMs.store(std::max<int64_t>(SteadyNowMs(), 1));
    }
}

// Overlay draw, every rendered frame, menus included. After a mission's ContractEnd with no scene load yet,
// logs one line every 30 s (at most 20) with the menu actions so far, to tell a waiting end screen from a
// frozen game.
void NoPenalty::CheckEndScreen() {
    constexpr int64_t kBeatMs = 30'000;
    constexpr int kMaxBeats = 20;
    const int64_t s_EndAt = m_Probe.contractEndAtMs.load();

    if (s_EndAt == 0)
        return;

    int s_Beats = m_Probe.endScreenBeats.load();

    if (s_Beats >= kMaxBeats || SteadyNowMs() - s_EndAt < kBeatMs * (s_Beats + 1))
        return;

    if (!m_Probe.endScreenBeats.compare_exchange_strong(s_Beats, s_Beats + 1))
        return;

    const uint64_t s_Actions = m_Probe.sceneActions.load(std::memory_order_relaxed);
    const uint64_t s_AtEnd = m_Probe.contractEndActions.load();
    LogTo(np::LogTopic::Exit,
          "mission end: still on the end screen {} s after the ContractEnd; {} menu action(s) "
          "since{}",
          (SteadyNowMs() - s_EndAt) / 1000, s_Actions >= s_AtEnd ? s_Actions - s_AtEnd : s_Actions,
          s_Beats + 1 == kMaxBeats ? " (last such line)" : "");
}

// Logs every loaded brick's runtime resource id on one line (watched ones labeled), then whether each watched
// brick is loaded.
void NoPenalty::LogLoadedBricks(const ZEntitySceneContext* p_Context) {
    if (!np::LogTopicOn(np::LogTopic::GameEvents))
        return;

    const auto& s_Bricks = p_Context->m_aLoadedBricks;
    std::string s_List;
    bool s_SafehouseLoaded = false;
    bool s_SetupLoaded = false;

    for (size_t i = 0; i < s_Bricks.size(); ++i) {
        const uint64_t s_Rid = s_Bricks[i].m_RuntimeResourceID.GetID();
        const std::string_view s_Label = np::BrickLabel(s_Rid);
        s_SafehouseLoaded |= s_Rid == np::kSafehouseBrick;
        s_SetupLoaded |= s_Rid == np::kSetupBrick;
        s_List += fmt::format("{}{:016X}", s_List.empty() ? "" : " ", s_Rid);

        if (!s_Label.empty())
            s_List += fmt::format(" ({})", s_Label);
    }

    LogTo(np::LogTopic::GameEvents, "scene started: {} loaded bricks: {}", s_Bricks.size(), s_List);
    LogTo(np::LogTopic::GameEvents, "watched bricks loaded: {} {}, {} {}", np::BrickLabel(np::kSafehouseBrick),
          s_SafehouseLoaded ? "yes" : "no", np::BrickLabel(np::kSetupBrick), s_SetupLoaded ? "yes" : "no");
}

// Which watched entities have signaled a pin this session.
void NoPenalty::LogSeenSummary() {
    if (!np::LogTopicOn(np::LogTopic::GameEvents))
        return;

    std::string s_Summary;
    const auto s_Watched = np::WatchedEntities();

    for (size_t i = 0; i < s_Watched.size(); ++i) {
        s_Summary += fmt::format("{}{:016x}: {}", s_Summary.empty() ? "" : ", ", s_Watched[i].id,
                                 m_Probe.seen[i].load(std::memory_order_relaxed) ? "yes" : "no");
    }

    LogTo(np::LogTopic::GameEvents, "seen this session: {} ({} watched pin signals, {} logged)", s_Summary,
          m_Probe.pinEvents.load(std::memory_order_relaxed),
          std::min(m_Probe.pinLines.load(std::memory_order_relaxed), kMaxPinLines));
}

// Logs the scene's count-only signals and exit captures, then resets those counts and the per-scene line caps
// (menu expands, exit pins) for the next scene.
void NoPenalty::LogSceneCaptures() {
    const auto s_Watched = np::WatchedEntities();

    for (size_t i = 0; i < s_Watched.size(); ++i) {
        if (s_Watched[i].IsCountOnly()) {
            LogTo(np::LogTopic::GameEvents, "{}: {} signals this scene", s_Watched[i].countLabel,
                  m_Probe.sceneSignals[i].exchange(0, std::memory_order_relaxed));
        }
    }

    LogTo(np::LogTopic::GameEvents, "exit capture this scene: expand={} action={} exit pins={}",
          m_Probe.sceneExpands.exchange(0, std::memory_order_relaxed),
          m_Probe.sceneActions.exchange(0, std::memory_order_relaxed),
          m_Probe.sceneExitPins.exchange(0, std::memory_order_relaxed));

    for (auto& s_Lines : m_Probe.exitPinLines)
        s_Lines.store(0, std::memory_order_relaxed);
}

DEFINE_PLUGIN_DETOUR(NoPenalty, void, ZDynamicPageController_Expand, ZDynamicPageController* /*th*/,
                     ZDynamicObject& data, void* /*a3*/, void* /*a4*/, void* /*a5*/
) {
    (void)p_Hook; // declared by DEFINE_PLUGIN_DETOUR
    GuardedHook("Expand hook", [&] {
        // Always counted; with GameEvents off or past the per-scene cap, neither converted to JSON (ToString is
        // costly) nor logged.
        const uint64_t s_Index = m_Probe.sceneExpands.fetch_add(1, std::memory_order_relaxed) + 1;

        if (np::LogTopicOn(np::LogTopic::GameEvents)) {
            if (s_Index > kMaxExpandLines) {
                if (s_Index == kMaxExpandLines + 1)
                    LogTo(
                        np::LogTopic::GameEvents,
                        "menu expand line cap of {} reached for this scene; further expands are counted but not logged",
                        kMaxExpandLines);
            }
            else {
                const ZString s_Json = DynamicObjectText(data);
                const std::string_view s_Text = s_Json.ToStringView();
                const auto s_Parts = np::SplitChunks(np::SingleLine(s_Text, s_Text.size()), kLogChunkChars);

                if (s_Parts.empty())
                    LogTo(np::LogTopic::GameEvents, "menu expand #{}: <empty>", s_Index);

                for (size_t i = 0; i < s_Parts.size(); ++i)
                    LogTo(np::LogTopic::GameEvents, "menu expand #{} part {}/{}: {}", s_Index, i + 1, s_Parts.size(),
                          s_Parts[i]);
            }
        }
    });

    return HookResult<void>(HookAction::Continue());
}

DEFINE_PLUGIN_DETOUR(NoPenalty, void, ZDynamicPageController_HandleActionObject2, ZDynamicPageController* /*th*/,
                     ZDynamicObject& actionObj, void* /*menuNode*/
) {
    (void)p_Hook; // declared by DEFINE_PLUGIN_DETOUR
    GuardedHook("HandleActionObject2 hook", [&] {
        const ZString s_Json = DynamicObjectText(actionObj);
        const std::string_view s_Text = s_Json.ToStringView();

        if (s_Text != "null")
            m_Probe.sceneActions.fetch_add(1, std::memory_order_relaxed);

        LogTo(np::LogTopic::GameEvents, "menu action: {}", np::SingleLine(s_Text, kMaxJsonChars));
    });

    return HookResult<void>(HookAction::Continue());
}
