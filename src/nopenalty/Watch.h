#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace np {

// A penalty-logic sub-entity (ZEntityType::m_nEntityID) and what it does.
// Count-only entities signal too often to log each pin signal: their signals
// are counted per scene and logged as one line headed by countLabel.
struct WatchedEntity {
    uint64_t id;
    std::string_view role;
    std::string_view countLabel = {}; // non-empty only for count-only entities

    constexpr bool IsCountOnly() const { return !countLabel.empty(); }
};

inline constexpr size_t kWatchedCount = 81;

// Every watched sub-entity (kWatchedCount of them), sorted by id.
std::span<const WatchedEntity> WatchedEntities();

// The campaign progress probe (log only). Every mission end, won or lost,
// adds 1 to the saved CPD_CampaignStep, so a mission left with the
// penalty-free exit still uses up a step. The probe watches the four likely
// writers in evergreen_setup.brick and logs when each last signaled with
// every CpdSet that carries a CPD_Campaign* key: kMissionEndedSender (the
// EventChannelReceiver_bool into the progress helper's MissionEnded),
// kProgressHelper, kCampaignStepValue and kCampaignProgressValue.
struct ProgressProbeEntity {
    uint64_t id;
    std::string_view name;
};

inline constexpr size_t kProgressProbeCount = 4;

// The four probe entities, in the order above. All are watched.
std::span<const ProgressProbeEntity> ProgressProbeEntities();

// Position of the id in ProgressProbeEntities(), or empty. Called from the pin
// hook for watched entities; allocation-free.
std::optional<size_t> ProgressProbeIndex(uint64_t p_Id);

// A mission-brick entity whose m_bValue the probe log reads after the
// penalty-free exit arms and after its first block (at the next loading stage
// or frame update), and at the mission scene clear. At eLoading_SceneDeleted
// only the loaded bricks are listed.
struct MissionFlag {
    uint64_t id;
    std::string_view name;
};

// The six mission flags, Mission_Failed first (kMissionFailedEntity, the
// in-mission "Mission_Failed" flag, not the saved Mild<Loc>_MissionFailed
// mark). All are watched.
std::span<const MissionFlag> MissionFlagEntities();

// Position of the id in WatchedEntities(), or empty when it is not watched.
std::optional<size_t> WatchedIndex(uint64_t p_Id);

// Short name of a watched brick, or empty for any other brick.
std::string_view BrickLabel(uint64_t p_RuntimeResourceId);

// A candidate pin name and its id (CRC32 of the name, as the pin hooks receive it).
struct PinNameEntry {
    uint32_t id;
    std::string_view name;
};

// The candidate name for a pin id, or empty when it is not in the table.
std::string_view PinName(uint32_t p_PinId);

inline constexpr size_t kExitPinCount = 6;

// The pins logged on any entity as possible mission exits: LoadScene, QuitGame,
// AbortMission, Abort, ExitToMenu and RestartLevel.
std::span<const PinNameEntry> ExitPins();

// Position of the pin id in ExitPins(), or empty when it is not an exit pin.
// Called from the pin hook for every pin signal in the game; allocation-free.
std::optional<size_t> ExitPinIndex(uint32_t p_PinId);

// The string value of the first "Name" key in single-line JSON (no unescaping),
// or empty when there is none or it is not a non-empty string.
std::string_view EventName(std::string_view p_Json);

// Whether the event hook must serialize a sent event to JSON
// (ZDynamicObject_ToString is costly). True when the event is logged
// (p_Logged), the death restart's clock watch needs its Timestamp
// (p_ClockWatched), its name is unknown (empty p_Name), or a consumer reads
// its JSON: CpdSet, ContractFailed, exit_gate or Evergreen_Mission_Data.
bool EventTextNeeded(std::string_view p_Name, bool p_Logged, bool p_ClockWatched);

// A key and its value's text in single-line JSON.
struct JsonKeyValue {
    std::string_view key;
    std::string_view value;
};

// The keys containing p_Part whose value is a scalar (true, false, null, a
// number, or a string with its quotes), in order, in compact single-line JSON
// such as a CpdSet's ("CampaignTotalFailed":0.000000; no whitespace around the
// colon, no unescaping). Keys whose value is an object or array are skipped.
std::vector<JsonKeyValue> ScalarKeysContaining(std::string_view p_Json, std::string_view p_Part);

// The keys ending in p_Suffix (longer than it) whose value is a scalar, with
// their values, in order, as ScalarKeysContaining finds them (e.g. a CpdSet's
// "MildSicbo_Alerted":false for "_Alerted").
std::vector<JsonKeyValue> ScalarKeysWithSuffix(std::string_view p_Json, std::string_view p_Suffix);

// The text cut into consecutive chunks of at most p_MaxChars characters that
// join back to it; none for empty text. A p_MaxChars of 0 is treated as 1.
// Each cut is just after the last ',', '{', '[', '}' or ']' that fits and is
// outside a JSON string, so a member ("UserId":"...") stays on one log line
// and Redact still finds it; a chunk with none is cut at p_MaxChars.
std::vector<std::string> SplitChunks(std::string_view p_Text, size_t p_MaxChars);

} // namespace np
