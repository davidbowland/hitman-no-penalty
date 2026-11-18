#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace np {

// A Freelancer location: its codename (as in the CPD key Mild<Code>_Alerted
// and the mission scene names) and its two ValueBool_Proxy entities in
// snug/mission_vanilla.brick. Each proxy's m_rValueEntity is a CPD bool of
// Helper_Evergreen_CPD_MildMission_<Code>.
struct Territory {
    std::string_view code;
    uint64_t isAlerted; // "<Code> Is Alerted"
    uint64_t isFailed;  // "<Code> Is Failed"
};

inline constexpr size_t kTerritoryCount = 19;

// All Freelancer locations, sorted by code.
std::span<const Territory> Territories();

// The territory at p_Index in Territories(), or nullptr when p_Index is not
// an index into it (an unknown territory, a showdown's kNoUnalert).
const Territory* TerritoryAt(int p_Index);

// A mission scene's territory: an index into Territories(), and whether the
// scene is the location's hot (showdown) mission rather than its mild one.
struct SceneTerritory {
    size_t index;
    bool hot;
};

// The territory of a mission scene or brick path, any case: the file name's
// token after its last "_mild_" or "_hot_" (scene_tiger_mild_sicbo.entity and
// mission_mild_sicbo.brick are mild Sicbo, scene_tiger_hot_sicbo.entity hot
// Sicbo); empty for the safehouse, the menu, or an unknown code.
// FreelancerRandomizer can load a full-game scene in place of a mild mission's
// scene; in Freelancer it is still that mild mission. Its stand-ins are the
// full Landslide, Author and Icon scenes for mild Bingo, the Marrakesh night
// scene for mild Mancala, and the Patient Zero scene for mild Shogi.
std::optional<SceneTerritory> TerritoryFromScene(std::string_view p_Scene);

// The CPD key of the territory's alerted mark, "Mild<Code>_Alerted".
std::string AlertedCpdKey(std::string_view p_Code);

// The CPD key of the territory's failure mark, "Mild<Code>_MissionFailed".
std::string MissionFailedCpdKey(std::string_view p_Code);

// Whether the exited mission's location was alerted when the mission began,
// for the log and the pending-exit file. The un-alert clears an alert either
// way, because the exit still saves Mild<Code>_MissionFailed and a location
// both failed and alerted ends the campaign.
enum class AlertedAtStart : uint8_t { Unknown, No, Yes };

// "yes", "no" or "unknown" (the pending-exit file and the log).
std::string_view AlertedAtStartLabel(AlertedAtStart p_Value);

// The "MissionAlerted" flag of an "Evergreen_Mission_Data" event (sent as a
// Freelancer mission starts), from its single-line JSON. Unknown for any other
// event or a missing or non-bool flag.
AlertedAtStart MissionAlertedAtStart(std::string_view p_Json);

// The un-alert's lookup (proxy, reference, readable value) is retried every
// frame while it fails, until at least kUnalertRetryFrames attempts were made
// and kUnalertRetryMs passed since the first.
inline constexpr uint32_t kUnalertRetryFrames = 30;
inline constexpr int64_t kUnalertRetryMs = 2'000;

// Whether a failed lookup may be tried again after p_Attempts attempts, the
// first p_ElapsedMs ago.
bool UnalertRetryAllowed(uint32_t p_Attempts, int64_t p_ElapsedMs);

// What became of the armed exit's un-alert of its territory.
enum class UnalertOutcome : uint8_t {
    None,             // no armed exit blocked since arming
    Pending,          // waiting for the protected safehouse visit
    SetInMemory,      // the CPD bool read back false (or signaled OnFalse); not yet seen in a CpdSet
    Confirmed,        // a later CpdSet has Mild<Code>_Alerted false
    NotAlerted,       // the CPD bool read false: nothing sent
    UnknownTerritory, // the mission's territory is not in the table
    Showdown,         // a hot (showdown) mission: its territory is not un-alerted
    NotFound,         // the proxy, its reference or the CPD bool's value was not found (or a fault)
    NoEffect,         // still alerted after the m_bValue write
    Dropped,          // the visit ended (or the game quit) before it ran
};

} // namespace np
