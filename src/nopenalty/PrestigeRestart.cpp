#include "PrestigeRestart.h"

#include "Pins.h"

namespace np {

bool IsPrestigeFailSignal(uint64_t p_EntityId, uint32_t p_PinId, std::optional<bool> p_BoolData) {
    if (p_EntityId != kPrestigeObjFailed)
        return false;

    if (p_PinId == kOnTruePin)
        return true;

    return p_PinId == kEventReceivedPin && p_BoolData == true;
}

PrestigeRestartDecision DecidePrestigeRestart(bool p_Enabled, bool p_InLoadedMission, std::optional<bool> p_Hardcore,
                                              bool p_AlreadyThisScene, bool p_PlayerExitActive, bool p_MissionEnded,
                                              uint64_t p_EntityId, uint32_t p_PinId, std::optional<bool> p_BoolData) {
    if (!p_Enabled || !IsPrestigeFailSignal(p_EntityId, p_PinId, p_BoolData))
        return PrestigeRestartDecision::Ignore;

    if (!p_InLoadedMission)
        return PrestigeRestartDecision::NotLoaded;

    if (!p_Hardcore)
        return PrestigeRestartDecision::UnknownMode;

    if (!*p_Hardcore)
        return PrestigeRestartDecision::NotHardcore;

    if (p_AlreadyThisScene)
        return PrestigeRestartDecision::AlreadyDone;

    if (p_PlayerExitActive)
        return PrestigeRestartDecision::ExitUsed;

    if (p_MissionEnded)
        return PrestigeRestartDecision::MissionOver;

    return PrestigeRestartDecision::Restart;
}

std::string_view PrestigeRestartWhyNot(PrestigeRestartDecision p_Decision) {
    switch (p_Decision) {
        case PrestigeRestartDecision::Ignore:
        case PrestigeRestartDecision::Restart: return "";
        case PrestigeRestartDecision::NotHardcore: return "hardcore is off (normal mode is not affected)";
        case PrestigeRestartDecision::UnknownMode: return "the hardcore state was never read";
        case PrestigeRestartDecision::NotLoaded: return "not in a Freelancer mission that has finished loading";
        case PrestigeRestartDecision::AlreadyDone: return "the mission is already restarting for it";
        case PrestigeRestartDecision::ExitUsed: return "the penalty-free exit is armed or under way";
        case PrestigeRestartDecision::MissionOver: return "the mission already ended (ContractEnd was sent)";
    }

    return "";
}

std::optional<bool> HardcoreFromPin(uint64_t p_EntityId, uint32_t p_PinId, std::optional<bool> p_BoolData) {
    if (p_EntityId == kMissionHardcoreEnabled || p_EntityId == kSafehouseHardcoreEnabled) {
        if (p_PinId == kOnTruePin)
            return true;

        if (p_PinId == kOnFalsePin)
            return false;

        return p_BoolData;
    }

    if (p_EntityId == kIsHardcore) {
        if (p_PinId == kPollTruePin)
            return true;

        if (p_PinId == kPollFalsePin)
            return false;

        return std::nullopt;
    }

    if (p_EntityId == kHardcoreToggle) {
        if (p_PinId == kEnableHardcorePin)
            return true;

        if (p_PinId == kDisableHardcorePin)
            return false;

        return std::nullopt;
    }

    if (p_EntityId == kCpdHardcore)
        return p_BoolData;

    return std::nullopt;
}

std::string_view HardcoreText(std::optional<bool> p_State) {
    return !p_State ? "unknown" : !*p_State ? "off" : "on";
}

} // namespace np
