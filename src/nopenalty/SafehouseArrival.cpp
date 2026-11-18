#include "SafehouseArrival.h"

#include "ExitBlocks.h"
#include "Pins.h"

#include <optional>

namespace np {

ArrivalBlock ArrivalBlockOf(uint64_t p_EntityId, uint32_t p_PinId) {
    for (const ArrivalEntry& s_Entry : kArrivalBlocks) {
        if (s_Entry.entityId == p_EntityId && s_Entry.pinId == p_PinId)
            return s_Entry.block;
    }

    return ArrivalBlock::None;
}

bool ShouldBlockArrival(bool p_InSafehouse, bool p_SafehouseBitsSet, ArrivalBlock p_Block) {
    return p_Block != ArrivalBlock::None && p_InSafehouse && p_SafehouseBitsSet;
}

std::optional<ArrivalReplacement> ArrivalReplacementOf(ArrivalBlock p_Block) {
    if (p_Block == ArrivalBlock::Infirmary)
        return ArrivalReplacement {kLostHotCheck, PinId("Poll"), "\"15 Check if lost hot\" Poll"};

    return std::nullopt;
}

std::string_view ArrivalBlockText(ArrivalBlock p_Block) {
    switch (p_Block) {
        case ArrivalBlock::None: return {};
        case ArrivalBlock::LostMildLine:
            return "\"12 Check if Lost Mild\" PollTrue: Diana's mission-failed line (ED080_ClbrtMissonFailPost)";
        case ArrivalBlock::HotLostLine:
            return "\"15 Check if Hot Lost\" PollTrue: Diana's campaign-lost line (\"Lost Campaign\")";
        case ArrivalBlock::AlertedLostLine:
            return "\"17 Check if Alerted Lost\" PollTrue: Diana's campaign-lost line (\"Lost Campaign\")";
        case ArrivalBlock::WoundedLine: return "\"Poll Wounded\" PollTrue: Diana's wounded line (ED028_AnswerWounded)";
        case ArrivalBlock::Infirmary:
            return "\"Wounded\" PollTrue: the wounded outfit and the infirmary spawn (\"Infirmary_Wounded\")";
    }

    return {};
}

bool ArrivalClearsWounded(ArrivalBlock p_Block) {
    return p_Block == ArrivalBlock::WoundedLine || p_Block == ArrivalBlock::Infirmary;
}

bool IsMissionEndedSignal(uint64_t p_EntityId, uint32_t p_PinId) {
    return p_EntityId == kMissionEndedSender && p_PinId == kEventReceivedPin;
}

bool ShouldBlockMissionEnded(bool p_InMission, int p_MissionTerritory, ExitState p_State, bool p_ArmWindowOpen,
                             uint64_t p_EntityId, uint32_t p_PinId) {
    if (!p_InMission || p_MissionTerritory < 0 || !IsMissionEndedSignal(p_EntityId, p_PinId))
        return false;

    return p_State == ExitState::Blocking || (p_State == ExitState::Armed && p_ArmWindowOpen);
}

} // namespace np
