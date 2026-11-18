#pragma once

// The exit guard's block tables, in a header so Watch.cpp can check at
// compile time that every entity in them is watched (OnPin decides blocks
// after its watched check). Only ExitGuard.cpp, SafehouseArrival.cpp and
// Watch.cpp include it.

#include "EntityIds.h"
#include "ExitGuard.h"
#include "Pins.h"
#include "SafehouseArrival.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace np {

struct BlockEntry {
    uint64_t entityId;
    uint32_t pinId;
    BlockPair pair;
};

// See BlockPair. Mission-side pairs first, in BlockPair order; the pick has
// three pins and the alert switch two.
inline constexpr std::array<BlockEntry, kMissionBlockPairs + kSafehouseBlockPairs + 3> kBlocks {{
    {kFailureGate, kOutPin, BlockPair::GateOut},
    {kAbortMoneyPipe, kOutPin, BlockPair::PipeOut},
    {kClearInventoryItems, kEventReceivedPin, BlockPair::ClearInventory},
    {kFailureReceiver, kEventReceivedPin, BlockPair::FailureReceiver},
    {kClearTransientItems, kEventReceivedPin, BlockPair::TransientClear},
    {kPickOnce, kOutPin, BlockPair::SafehousePick},
    {kPickTwice, PinId("Out01"), BlockPair::SafehousePick},
    {kPickTwice, PinId("Out02"), BlockPair::SafehousePick},
    {kAlertSwitch, PinId("Output1"), BlockPair::SafehouseAlertSwitch},
    {kAlertSwitch, PinId("Output2"), BlockPair::SafehouseAlertSwitch},
    {kCheckCampaignFail, kOnTruePin, BlockPair::SafehouseCampaign},
}};

static_assert(static_cast<size_t>(BlockPair::TransientClear) == kMissionBlockPairs);
static_assert(static_cast<size_t>(BlockPair::SafehouseCampaign) - static_cast<size_t>(BlockPair::SafehousePick) + 1 ==
              kSafehouseBlockPairs);

struct ArrivalEntry {
    uint64_t entityId;
    uint32_t pinId;
    ArrivalBlock block;
};

// See ArrivalBlock. Kept apart from kBlocks, whose pairs own the safehouse bits.
inline constexpr std::array<ArrivalEntry, kArrivalBlockCount> kArrivalBlocks {{
    {kCheckLostMild, kPollTruePin, ArrivalBlock::LostMildLine},
    {kCheckHotLost, kPollTruePin, ArrivalBlock::HotLostLine},
    {kCheckAlertedLost, kPollTruePin, ArrivalBlock::AlertedLostLine},
    {kPollWounded, kPollTruePin, ArrivalBlock::WoundedLine},
    {kSafehouseWounded, kPollTruePin, ArrivalBlock::Infirmary},
}};

static_assert(static_cast<size_t>(ArrivalBlock::Infirmary) == kArrivalBlockCount);

} // namespace np
