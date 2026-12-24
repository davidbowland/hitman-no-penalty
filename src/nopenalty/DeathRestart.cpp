#include "DeathRestart.h"

#include "Pins.h"
#include "Territory.h"
#include "Watch.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <system_error>
#include <utility>

namespace np {

bool IsDeathEvent(std::string_view p_EventName) {
    return p_EventName == kDeathEvent;
}

bool IsDeathFailureSenderPin(uint64_t p_EntityId, uint32_t p_PinId) {
    return p_EntityId == kDeathFailureSender && p_PinId == kEventReceivedPin;
}

DeathPin DeathPinOf(uint64_t p_EntityId, uint32_t p_PinId, std::optional<bool> p_Bool) {
    if (p_EntityId == kDeathOutcomeEntity && p_PinId == kDeathOutcomePin)
        return DeathPin::Outcome;

    if (IsDeathFailureSenderPin(p_EntityId, p_PinId) && p_Bool == true)
        return DeathPin::FailureSender;

    return DeathPin::None;
}

DeathProtect DecideDeathProtect(bool p_Enabled, bool p_InLoadedMission, bool p_KnownMildTerritory,
                                bool p_ExitArmedOrBlocking, bool p_MissionEnded, bool p_AlreadyThisScene,
                                DeathPin p_Pin) {
    if (p_Pin == DeathPin::None)
        return DeathProtect::Ignore;

    if (!p_Enabled)
        return DeathProtect::Off;

    if (!p_InLoadedMission)
        return DeathProtect::NotLoaded;

    if (p_AlreadyThisScene)
        return DeathProtect::AlreadyDone;

    if (p_ExitArmedOrBlocking)
        return DeathProtect::ExitUsed;

    if (p_MissionEnded)
        return DeathProtect::MissionOver;

    if (!p_KnownMildTerritory)
        return DeathProtect::NotMild;

    return DeathProtect::Protect;
}

std::string_view DeathProtectWhyNot(DeathProtect p_Decision) {
    switch (p_Decision) {
        case DeathProtect::Ignore:
        case DeathProtect::Protect: return "";
        case DeathProtect::Off: return "the setting auto_restart_on_death is off";
        case DeathProtect::NotLoaded: return "not in a Freelancer mission that has finished loading";
        case DeathProtect::NotMild:
            return "a showdown or a location not in the table: its failure mark cannot be cleared, so the death "
                   "counts as in the base game";
        case DeathProtect::ExitUsed: return "the penalty-free exit is armed or under way; it protects this death";
        case DeathProtect::MissionOver: return "the mission already ended (ContractEnd was sent)";
        case DeathProtect::AlreadyDone: return "this death is already protected";
    }

    return "";
}

DeathRestartDecision DecideDeathRestart(bool p_Enabled, bool p_InLoadedMission, bool p_ExitArmedOrBlocking,
                                        bool p_MissionEnded, bool p_AlreadyThisScene, bool p_Protected,
                                        std::string_view p_EventName) {
    if (!IsDeathEvent(p_EventName))
        return DeathRestartDecision::Ignore;

    if (!p_Enabled)
        return DeathRestartDecision::Off;

    if (!p_InLoadedMission)
        return DeathRestartDecision::NotLoaded;

    if (p_AlreadyThisScene)
        return DeathRestartDecision::AlreadyDone;

    if (p_ExitArmedOrBlocking && !p_Protected)
        return DeathRestartDecision::ExitUsed;

    if (p_MissionEnded)
        return DeathRestartDecision::MissionOver;

    if (!p_Protected)
        return DeathRestartDecision::Unprotected;

    return DeathRestartDecision::Restart;
}

std::string_view DeathRestartWhyNot(DeathRestartDecision p_Decision) {
    switch (p_Decision) {
        case DeathRestartDecision::Ignore:
        case DeathRestartDecision::Restart: return "";
        case DeathRestartDecision::Off: return "the setting auto_restart_on_death is off";
        case DeathRestartDecision::NotLoaded: return "not in a Freelancer mission that has finished loading";
        case DeathRestartDecision::ExitUsed:
            return "the penalty-free exit is armed or under way; it handles this death";
        case DeathRestartDecision::MissionOver: return "the mission already ended (ContractEnd was sent)";
        case DeathRestartDecision::AlreadyDone: return "the mission is already restarting for a death";
        case DeathRestartDecision::Unprotected:
            return "no death pin armed the protection before the game's failure ran, so the save already holds "
                   "the death; a restart would only make the mission count twice";
    }

    return "";
}

namespace {

// evergreen_setup.brick sub-entities: "Wounded" (sub 955, a CPD bool),
// "OptinPayoutObjective" (sub 1900) and "CPD_GameflowIndex" (sub 1374, CPD ints).
constexpr std::array<DeathCpdValue, kDeathCpdCount> kDeathCpdValues {{
    {kWoundedCpd, "Wounded", "HeroWounded", CpdKind::Bool},
    {kOptinPayoutObjectiveCpd, "OptinPayoutObjective", "OptinPayoutObjective", CpdKind::Int},
    {kGameflowIndexCpd, "CPD_GameflowIndex", "CPDGameflowIndex", CpdKind::Int},
}};

} // namespace

std::span<const DeathCpdValue, kDeathCpdCount> DeathCpdValues() {
    return kDeathCpdValues;
}

bool DeathCpdNeedsRestore(std::optional<int32_t> p_Kept, std::optional<int32_t> p_Now) {
    return p_Kept && p_Now && *p_Kept != *p_Now;
}

namespace {

bool SameTextAnyCase(std::string_view p_A, std::string_view p_B) {
    if (p_A.size() != p_B.size())
        return false;

    for (size_t i = 0; i < p_A.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(p_A[i])) != std::tolower(static_cast<unsigned char>(p_B[i])))
            return false;
    }

    return true;
}

} // namespace

DeathRestartLoad DecideDeathRestartLoad(bool p_RestartUnderWay, std::string_view p_RestartScene,
                                        std::string_view p_LoadScene, bool p_LoadIsMission) {
    if (!p_RestartUnderWay)
        return DeathRestartLoad::None;

    if (!p_LoadIsMission || p_RestartScene.empty() || p_LoadScene.empty())
        return DeathRestartLoad::Left;

    if (SameTextAnyCase(p_RestartScene, p_LoadScene))
        return DeathRestartLoad::SameMission;

    // A stand-in scene of the same mild territory (Territory.h). A showdown is
    // never death-restarted, and an unknown territory proves nothing.
    const std::optional<SceneTerritory> s_Restart = TerritoryFromScene(p_RestartScene);
    const std::optional<SceneTerritory> s_Load = TerritoryFromScene(p_LoadScene);

    if (s_Restart && s_Load && !s_Restart->hot && !s_Load->hot && s_Restart->index == s_Load->index)
        return DeathRestartLoad::SameMission;

    return DeathRestartLoad::Left;
}

std::string_view DeathRestartLoadText(DeathRestartLoad p_Decision) {
    switch (p_Decision) {
        case DeathRestartLoad::None: return "";
        case DeathRestartLoad::SameMission:
            return "the game's RestartLevel reloads the same mission's scene: still the death restart";
        case DeathRestartLoad::Left:
            return "another scene loads before the restarted mission reached playing: the mission was left";
    }

    return "";
}

namespace {

// helper_evergreen_cpd_mildmission's TBLU (00AB1C0BA1F1206B): "Failed" sub 69
// (a ValueBool behind the CPD bool helper sub 72) and "ClientReqsFailed" sub 3
// (a ValueInt behind the CPD int helper sub 0).
constexpr std::array<MissionCpdValue, kMissionCpdCount> kMissionCpdValues {{
    {kMildMissionFailedValue, "Failed", "_MissionFailed", CpdKind::Bool},
    {kMildClientReqsFailedValue, "ClientReqsFailed", "_ClientReqsFailed", CpdKind::Int},
}};

constexpr std::string_view kTimestampKey = "\"Timestamp\":";

} // namespace

std::span<const MissionCpdValue, kMissionCpdCount> MissionCpdValues() {
    return kMissionCpdValues;
}

std::string MissionCpdKey(std::string_view p_Code, std::string_view p_Suffix) {
    std::string s_Key = "Mild";
    s_Key += p_Code;
    s_Key += p_Suffix;
    return s_Key;
}

bool IsPayoutFailedOnTrue(uint64_t p_EntityId, uint32_t p_PinId) {
    return p_EntityId == kPayoutFailedChanged && p_PinId == kOnTruePin;
}

std::optional<double> EventTimestamp(std::string_view p_Json) {
    const size_t s_At = p_Json.find(kTimestampKey);

    if (s_At == std::string_view::npos)
        return std::nullopt;

    const std::string_view s_Rest = p_Json.substr(s_At + kTimestampKey.size());
    size_t s_End = 0;

    while (s_End < s_Rest.size() && s_End < 64 &&
           (std::isdigit(static_cast<unsigned char>(s_Rest[s_End])) || s_Rest[s_End] == '-' || s_Rest[s_End] == '+' ||
            s_Rest[s_End] == '.' || s_Rest[s_End] == 'e' || s_Rest[s_End] == 'E'))
        ++s_End;

    if (s_End == 0)
        return std::nullopt;

    // from_chars ignores the C locale, unlike strtod. It takes no leading '+',
    // so one is skipped, and it rejects underflow such as "1e-400".
    const char* s_First = s_Rest.data();
    const char* const s_Last = s_Rest.data() + s_End;

    if (*s_First == '+' && s_First + 1 != s_Last && s_First[1] != '-' && s_First[1] != '+')
        ++s_First;

    double s_Value = 0.0;
    const std::from_chars_result s_Parsed = std::from_chars(s_First, s_Last, s_Value);

    if (s_Parsed.ec != std::errc() || s_Parsed.ptr != s_Last || !std::isfinite(s_Value))
        return std::nullopt;

    return s_Value;
}

bool EventClockStarted(std::string_view p_Json) {
    const std::optional<double> s_Time = EventTimestamp(p_Json);
    return s_Time && *s_Time > 0.0;
}

void StaleFailWatch::Arm() {
    m_State.store(State::Armed);
}

void StaleFailWatch::Off() {
    m_State.store(State::Off);
}

void StaleFailWatch::OnSceneStarted() {
    State s_Armed = State::Armed;
    m_State.compare_exchange_strong(s_Armed, State::Live);
}

bool StaleFailWatch::OnEvent(bool p_ClockStarted) {
    if (!p_ClockStarted)
        return false;

    State s_Live = State::Live;
    return m_State.compare_exchange_strong(s_Live, State::Ended);
}

StaleFailPin StaleFailWatch::OnPin(uint64_t p_EntityId, uint32_t p_PinId) {
    if (!IsPayoutFailedOnTrue(p_EntityId, p_PinId))
        return StaleFailPin::Ignore;

    State s_State = m_State.load();

    if (s_State == State::Armed || s_State == State::Live)
        return StaleFailPin::Block;

    // Reported once: the one that moves Ended to Off.
    if (s_State == State::Ended && m_State.compare_exchange_strong(s_State, State::Off))
        return StaleFailPin::Pass;

    return StaleFailPin::Ignore;
}

StaleFailWatch::State StaleFailWatch::GetState() const {
    return m_State.load();
}

bool KeptCpd::Any() const {
    const auto s_Read = [](const std::optional<int32_t>& p_Value) { return p_Value.has_value(); };
    return std::any_of(death.begin(), death.end(), s_Read) || std::any_of(mission.begin(), mission.end(), s_Read);
}

DeathRestartTracker::Clear DeathRestartTracker::OnSceneClear(bool p_DiedProtected, bool p_RestartStarted,
                                                             std::string_view p_Scene) {
    Clear s_Clear;
    s_Clear.isDeathRestart = p_RestartStarted && (p_DiedProtected || m_DeathInSave.load());
    s_Clear.restore = s_Clear.isDeathRestart && m_Kept.Any();
    m_RestartUnderWay = s_Clear.isDeathRestart;

    if (!s_Clear.isDeathRestart) {
        m_StaleFail.Off();
        return s_Clear;
    }

    m_DeathInSave.store(true);
    m_StaleFail.Arm();
    m_RestorePending = s_Clear.restore;
    m_RestartScene = p_Scene;
    return s_Clear;
}

DeathRestartTracker::Load DeathRestartTracker::OnSceneLoad(std::string_view p_Scene, bool p_IsMission) {
    // Taken as leaving the mission if the decision itself fails.
    Load s_Load {m_RestartUnderWay ? DeathRestartLoad::Left : DeathRestartLoad::None, false};

    try {
        s_Load.kind = DecideDeathRestartLoad(m_RestartUnderWay, m_RestartScene, p_Scene, p_IsMission);
    }
    catch (...) {
    }

    if (s_Load.kind == DeathRestartLoad::SameMission)
        return s_Load;

    m_RestartUnderWay = false;
    m_DeathInSave.store(false);
    m_StaleFail.Off();
    m_Kept = {};
    s_Load.droppedRestore = std::exchange(m_RestorePending, false);
    return s_Load;
}

DeathCpdStep DeathRestartTracker::OnPlaying(bool p_IsMission) {
    const bool s_DeathRestart = std::exchange(m_RestartUnderWay, false);

    if (std::exchange(m_RestorePending, false))
        return p_IsMission ? DeathCpdStep::Restore : DeathCpdStep::Drop;

    return p_IsMission && !s_DeathRestart ? DeathCpdStep::Keep : DeathCpdStep::None;
}

void DeathRestartTracker::Keep(const KeptCpd& p_Kept) {
    m_Kept = p_Kept;
}

const KeptCpd& DeathRestartTracker::Kept() const {
    return m_Kept;
}

bool DeathRestartTracker::RestorePending() const {
    return m_RestorePending;
}

bool DeathRestartTracker::OnOwnFailure() {
    return m_DeathInSave.exchange(false);
}

StaleFailWatch& DeathRestartTracker::StaleFail() {
    return m_StaleFail;
}

bool RestartMarkSavedCleared(bool p_ForRestart, bool p_BitsSet, bool p_InSafehouse, std::optional<bool> p_MarkSaved) {
    return p_ForRestart && p_BitsSet && !p_InSafehouse && p_MarkSaved == false;
}

std::optional<bool> CpdSetBool(std::string_view p_CpdSet, std::string_view p_Key) {
    for (const JsonKeyValue& s_Entry : ScalarKeysContaining(p_CpdSet, p_Key)) {
        if (s_Entry.key != p_Key)
            continue;

        if (s_Entry.value == "true")
            return true;

        if (s_Entry.value == "false")
            return false;

        return std::nullopt;
    }

    return std::nullopt;
}

} // namespace np
