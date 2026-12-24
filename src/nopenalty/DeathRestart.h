#pragma once

#include "EntityIds.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace np {

// Restart when 47 dies (setting auto_restart_on_death).
//
// The mission brick runs its whole failure chain (merces, gear, campaign step)
// in the death's frame, before the death event fires. So the first death pin
// (DeathPinOf) arms the exit guard for a restart (ExitGuard::Arm with
// p_ForRestart), and the restart is sent at the event only if that happened
// (DecideDeathRestart). The guard ends when the restarted mission reaches
// playing; the CPD values the death reset are written back (DeathCpdValues,
// MissionCpdValues) and the stale failure mark is kept from zeroing the payout
// (StaleFailWatch). DeathRestartTracker carries all that from one restart to the
// next.
inline constexpr std::string_view kDeathEvent = "MissionWounded_Event";

// The game event is 47's death (kDeathEvent).
bool IsDeathEvent(std::string_view p_EventName);

// kDeathOutcomeEntity's pin that fires only at a death, first in the death's
// frame. The entity's other pins are ExitToMenu and the mission-complete pins.
inline constexpr uint32_t kDeathOutcomePin = 0xB8D3BA27;

// kDeathFailureSender's EventReceived is true only at a death. It fires after
// the campaign-step signal, so it is a fallback for a death without
// kDeathOutcomePin: it protects merces, gear and tools but not the step.

enum class DeathPin : uint8_t {
    None,
    Outcome,       // kDeathOutcomeEntity kDeathOutcomePin
    FailureSender, // kDeathFailureSender EventReceived with data true
};

// Whether the pin is kDeathFailureSender's EventReceived, the one death pin
// whose bool data must be read. Pin hook; allocation-free.
bool IsDeathFailureSenderPin(uint64_t p_EntityId, uint32_t p_PinId);

// The output pin signal as a death pin. p_Bool is the signal's bool data
// (empty when it has none or was not read). Pin hook; allocation-free.
DeathPin DeathPinOf(uint64_t p_EntityId, uint32_t p_PinId, std::optional<bool> p_Bool);

enum class DeathProtect : uint8_t {
    Ignore,      // not a death pin
    Protect,     // arm the guard for the restart now
    Off,         // the setting is off
    NotLoaded,   // not in a Freelancer mission that finished loading
    NotMild,     // a showdown or a location not in the table: its failure mark cannot be cleared
    ExitUsed,    // the penalty-free exit is armed or under way (it protects this death itself)
    MissionOver, // the mission already ended (ContractEnd sent)
    AlreadyDone, // already protected in this scene (the death's second pin)
};

// Whether a death pin arms the guard for a restart. Only a regular mission of
// a known location qualifies (p_KnownMildTerritory), because only its failure
// mark can be cleared at the next safehouse visit.
DeathProtect DecideDeathProtect(bool p_Enabled, bool p_InLoadedMission, bool p_KnownMildTerritory,
                                bool p_ExitArmedOrBlocking, bool p_MissionEnded, bool p_AlreadyThisScene,
                                DeathPin p_Pin);

// For the log: why a death pin did not arm the guard ("" for Ignore and Protect).
std::string_view DeathProtectWhyNot(DeathProtect p_Decision);

enum class DeathRestartDecision : uint8_t {
    Ignore,      // not the death event
    Restart,     // restart the mission now
    Off,         // the death, but the setting is off
    NotLoaded,   // the death, but not in a Freelancer mission that finished loading (the safehouse, menus)
    ExitUsed,    // the death, but the player's penalty-free exit is armed or under way (it handles the death)
    MissionOver, // the death, but the mission already ended (ContractEnd sent)
    AlreadyDone, // the death event again in the same scene (one restart per scene)
    Unprotected, // the death, but no death pin armed the guard first: the save holds the death, and a
                 // restart would only add a second campaign step
};

// Whether the death event restarts the mission. p_ExitArmedOrBlocking is
// ignored when p_Protected, since the guard is then the death's own. Each
// restart is a new scene, so every death of a replay is handled again.
DeathRestartDecision DecideDeathRestart(bool p_Enabled, bool p_InLoadedMission, bool p_ExitArmedOrBlocking,
                                        bool p_MissionEnded, bool p_AlreadyThisScene, bool p_Protected,
                                        std::string_view p_EventName);

// For the log: why a death did not restart the mission ("" for Ignore and Restart).
std::string_view DeathRestartWhyNot(DeathRestartDecision p_Decision);

// The evergreen_setup.brick CPD values the death's failure resets and the
// restarted mission reads back (wounded flag, prestige objective, gameflow
// index). The guard cannot block these writes, so they are read when an
// attempt reaches playing and written back at the restart's scene clear, at
// the restarted mission's eLoading_SceneActivated and at its playing.
enum class CpdKind : uint8_t { Bool, Int };

struct DeathCpdValue {
    uint64_t entity;         // the CPD entity in evergreen_setup.brick
    std::string_view name;   // its name in the brick
    std::string_view cpdKey; // the key it is saved under (CpdSet)
    CpdKind kind;            // m_bValue (read and written as 0 or 1) or m_nValue
};

inline constexpr size_t kDeathCpdCount = 3;

std::span<const DeathCpdValue, kDeathCpdCount> DeathCpdValues();

// Whether a value is written back: the value kept when the attempt reached
// playing (p_Kept) and the value now (p_Now) are both known and differ.
bool DeathCpdNeedsRestore(std::optional<int32_t> p_Kept, std::optional<int32_t> p_Now);

enum class DeathCpdStep : uint8_t {
    None,
    Keep,    // read and keep the values (a mission's attempt reached playing)
    Restore, // the restarted mission reached playing: write back what is still off
    Drop,    // a restore was pending but another scene reached playing
};

// A death restart usually replays the scene without a load, but on some maps
// RestartLevel loads the same mission's scene again. A Freelancer mission load
// between the restart's scene clear and the restarted mission reaching playing
// is the restart itself when it is the same scene (any case) or a scene of the
// same mild territory (a stand-in, Territory.h). It then keeps all restart
// state: the kept values, the stale failure block, the CpdSet watch and the
// exit guard's Blocking. Any other load leaves the mission.
enum class DeathRestartLoad : uint8_t {
    None,        // no death restart between its scene clear and the restarted mission's playing
    SameMission, // the restarted mission's own scene load: still the restart
    Left,        // another scene: the mission was left
};

// p_RestartUnderWay: a death restart's scene clear happened and no scene has
// reached playing since; p_RestartScene: the restarted mission's scene resource;
// p_LoadScene and p_LoadIsMission: the scene now loading.
DeathRestartLoad DecideDeathRestartLoad(bool p_RestartUnderWay, std::string_view p_RestartScene,
                                        std::string_view p_LoadScene, bool p_LoadIsMission);

// For the log.
std::string_view DeathRestartLoadText(DeathRestartLoad p_Decision);

// The restarted mission's payout. The payout HUD's "MissionFailed"
// (kPayoutFailedChanged) fires OnTrue when the mission loads the death's
// Mild<Loc>_MissionFailed mark, which zeroes the payout and shuts the payout
// gate for the whole attempt. The mark loads after playing, too late for a
// write-back alone, so StaleFailWatch blocks that OnTrue and the values are
// written back once the mark has loaded (MissionCpdValues).

// One of the generator's per-location CPD values: a sub-entity of its
// helper_evergreen_cpd_mildmission (kMildMissionCpdHelper), saved as
// Mild<Code><keySuffix>.
struct MissionCpdValue {
    uint64_t entity;            // the ValueBool or ValueInt in helper_evergreen_cpd_mildmission
    std::string_view name;      // its name there
    std::string_view keySuffix; // the CPD key after Mild<Code>
    CpdKind kind;
};

inline constexpr size_t kMissionCpdCount = 2;

// "Failed" (Mild<Code>_MissionFailed) and "ClientReqsFailed"
// (Mild<Code>_ClientReqsFailed), in that order.
std::span<const MissionCpdValue, kMissionCpdCount> MissionCpdValues();

// The CPD key of a mission value for a territory code: "Mild" + code + suffix.
std::string MissionCpdKey(std::string_view p_Code, std::string_view p_Suffix);

// The output pin is the payout HUD's "MissionFailed" OnTrue. Pin hook; allocation-free.
bool IsPayoutFailedOnTrue(uint64_t p_EntityId, uint32_t p_PinId);

// A sent event's top-level "Timestamp" (game seconds; 0 while a mission
// loads), the first "Timestamp" key in its single-line JSON; empty when there
// is none or it is not a number.
std::optional<double> EventTimestamp(std::string_view p_Json);

// The event's Timestamp is above 0: the mission's clock runs, so the player
// can act (and fail) in it.
bool EventClockStarted(std::string_view p_Json);

enum class StaleFailPin : uint8_t {
    Ignore, // another pin, or not watching
    Block,  // the restarted mission is loading its stale failure mark: block it
    Pass,   // the first such pin after the watch ended: a failure of the attempt's own (logged, not blocked)
};

// Blocks the payout HUD's "MissionFailed" OnTrue across a death restart.
// Armed at the restart's scene clear, live from the restarted mission's
// eLoading_SceneStarted, ended by its first event with a running clock (a
// failure after that is the attempt's own). Off at any other scene clear or
// load. Thread-safe: pin hook, event hook and scene hooks.
class StaleFailWatch {
public:
    enum class State : uint8_t { Off, Armed, Live, Ended };

    void Arm();
    void Off();

    // eLoading_SceneStarted: Armed -> Live.
    void OnSceneStarted();

    // A sent event while live: p_ClockStarted (EventClockStarted) ends it.
    // True only for the call that ended it.
    bool OnEvent(bool p_ClockStarted);

    // An output pin signal: Block while Armed or Live; Pass once (then Off)
    // after the watch ended; Ignore otherwise or for other pins.
    StaleFailPin OnPin(uint64_t p_EntityId, uint32_t p_PinId);

    State GetState() const;

private:
    std::atomic<State> m_State = State::Off;
};

// The values read when an attempt reached playing, in the order of DeathCpdValues
// and MissionCpdValues; empty for one that could not be read.
struct KeptCpd {
    std::array<std::optional<int32_t>, kDeathCpdCount> death {};
    std::array<std::optional<int32_t>, kMissionCpdCount> mission {};

    bool Any() const;
};

// The death restart from one scene to the next. A death restart is any restart
// of a mission whose save may hold a death's values: the one after the death,
// and any later one (the pause menu's or the prestige restart), which loads them
// from the save again. Game thread, except OnOwnFailure and StaleFail (any thread).
class DeathRestartTracker {
public:
    struct Clear {
        bool isDeathRestart = false;
        bool restore = false; // write the kept values back now, while the mission is still loaded
    };

    // A scene clear. p_DiedProtected: 47 died in this scene with the save
    // protected (DeathProtect::Protect). p_RestartStarted: RestartLevel was sent,
    // or the game reported a restart. p_Scene: the scene resource being cleared.
    Clear OnSceneClear(bool p_DiedProtected, bool p_RestartStarted, std::string_view p_Scene);

    struct Load {
        DeathRestartLoad kind = DeathRestartLoad::None;
        bool droppedRestore = false; // a write-back was pending for the mission that was left
    };

    // A scene load. Any but the death restart's own (DeathRestartLoad::SameMission)
    // leaves the mission and forgets everything.
    Load OnSceneLoad(std::string_view p_Scene, bool p_IsMission);

    // eLoading_ScenePlaying. A death restart's mission never has its values kept,
    // since they may be the death's.
    DeathCpdStep OnPlaying(bool p_IsMission);

    // The values read for DeathCpdStep::Keep.
    void Keep(const KeptCpd& p_Kept);
    const KeptCpd& Kept() const;

    // A death restart's mission has not reached playing yet, and values were kept.
    bool RestorePending() const;

    // The attempt failed on its own (the failure gate ran unblocked), so a later
    // restart must not undo it. True when there was a death to forget.
    bool OnOwnFailure();

    StaleFailWatch& StaleFail();

private:
    KeptCpd m_Kept;
    // An earlier attempt ended in a death restart, and none has failed on its own since.
    std::atomic<bool> m_DeathInSave = false;
    bool m_RestorePending = false;
    // From a death restart's scene clear until a scene reaches playing.
    bool m_RestartUnderWay = false;
    std::string m_RestartScene;
    StaleFailWatch m_StaleFail;
};

// Whether a CpdSet drops the death restart's safehouse protection: outside the
// safehouse, it saves the death territory's Mild<Code>_MissionFailed false
// (p_MarkSaved, empty when absent). The save then no longer holds the death's
// failure, so the next safehouse visit needs no protection.
bool RestartMarkSavedCleared(bool p_ForRestart, bool p_BitsSet, bool p_InSafehouse, std::optional<bool> p_MarkSaved);

// A CpdSet's scalar value for p_Key exactly, as a bool ("true" or "false");
// empty when the key is missing or its value is not a bool.
std::optional<bool> CpdSetBool(std::string_view p_CpdSet, std::string_view p_Key);

} // namespace np
