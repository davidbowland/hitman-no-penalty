#pragma once

#include <Glacier/Hash.h>

#include <cstdint>
#include <string_view>

namespace np {

// A pin's id: the CRC32 of its name, as the pin hooks receive it and
// SignalInputPin/SignalOutputPin take it.
constexpr uint32_t PinId(std::string_view p_Name) {
    return Hash::Crc32(p_Name.data(), p_Name.size());
}

// The pins used in more than one file.
inline constexpr uint32_t kOutPin = PinId("Out");
inline constexpr uint32_t kOnTruePin = PinId("OnTrue");
inline constexpr uint32_t kOnFalsePin = PinId("OnFalse");
inline constexpr uint32_t kEventReceivedPin = PinId("EventReceived");
inline constexpr uint32_t kPollTruePin = PinId("PollTrue");
inline constexpr uint32_t kPollFalsePin = PinId("PollFalse");
inline constexpr uint32_t kEnableHardcorePin = PinId("enableHardcore");
inline constexpr uint32_t kDisableHardcorePin = PinId("disableHardcore");
inline constexpr uint32_t kAbortCampaignPin = PinId("AbortCampaign");
inline constexpr uint32_t kRestartLevelPin = PinId("RestartLevel");

// "Inc_CampaignTotalFailed"'s input pin "Increment" (ExitGuard.h).
inline constexpr uint32_t kIncrementPin = PinId("Increment");

// Known values: AbortCampaign = -1265043877 (as int32) from the SDK notes, and
// the ids the game signals for Increment and the blocked pins.
static_assert(static_cast<int32_t>(kAbortCampaignPin) == -1265043877);
static_assert(kIncrementPin == 0xD779C4ED);
static_assert(kOutPin == 0x81A72B79);
static_assert(PinId("Out01") == 0x9D009E6E);
static_assert(PinId("Out02") == 0x0409CFD4);
static_assert(PinId("Output1") == 0x5B1AB67C);
static_assert(PinId("Output2") == 0xC213E7C6);
static_assert(kEventReceivedPin == 0x727B58B6);

} // namespace np
