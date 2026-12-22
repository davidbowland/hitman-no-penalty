#pragma once

#include "EntityIds.h"

#include <cstdint>
#include <optional>
#include <string_view>

namespace np {

// Restart on a failed hardcore prestige objective (setting
// auto_restart_on_hardcore_prestige_fail). On hardcore, failing the prestige
// objective ends the campaign, but the failure is not saved until the next
// CpdSet, so restarting at once keeps the campaign.

// The output pin signal is the prestige objective's failure: kPrestigeObjFailed
// OnTrue, or its EventReceived with bool true (p_BoolData).
bool IsPrestigeFailSignal(uint64_t p_EntityId, uint32_t p_PinId, std::optional<bool> p_BoolData);

enum class PrestigeRestartDecision : uint8_t {
    Ignore,      // not the failure signal, or the setting is off
    Restart,     // restart the mission now
    NotHardcore, // the failure, but hardcore is off (normal mode is not affected)
    UnknownMode, // the failure, but the hardcore state was never read
    NotLoaded,   // the failure, but not in a Freelancer mission that finished loading
    AlreadyDone, // the failure again in the same scene (one restart per scene)
    ExitUsed,    // the failure, but the player's penalty-free exit is armed or under way
    MissionOver, // the failure, but the mission already ended (ContractEnd sent)
};

// Whether an output pin signal restarts the mission. p_Hardcore is empty when
// the hardcore state is unknown. p_PlayerExitActive: the penalty-free exit is
// armed or under way, and not for a death's restart.
PrestigeRestartDecision DecidePrestigeRestart(bool p_Enabled, bool p_InLoadedMission, std::optional<bool> p_Hardcore,
                                              bool p_AlreadyThisScene, bool p_PlayerExitActive, bool p_MissionEnded,
                                              uint64_t p_EntityId, uint32_t p_PinId, std::optional<bool> p_BoolData);

// For the log: why a failure did not restart the mission ("" for Ignore and Restart).
std::string_view PrestigeRestartWhyNot(PrestigeRestartDecision p_Decision);

// What a pin signal says about hardcore being enabled, or empty: the
// "HardcoreEnabled" entities' OnTrue/OnFalse or bool data, kIsHardcore's
// PollTrue/PollFalse, the toggle's enableHardcore/disableHardcore and
// kCpdHardcore's bool data. Pin hook; allocation-free.
std::optional<bool> HardcoreFromPin(uint64_t p_EntityId, uint32_t p_PinId, std::optional<bool> p_BoolData);

// The hardcore state as tracked: "on", "off", or "unknown" when empty.
std::string_view HardcoreText(std::optional<bool> p_State);

} // namespace np
