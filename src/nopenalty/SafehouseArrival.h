#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "ExitGuard.h"

namespace np {

// The safehouse arrival pins after a protected exit or death restart: Diana's
// failure lines and the infirmary. The exit's (or death's) CpdSet saves
// CPDGameflowIndex 12 "Lost Mild" (15 "Hot lost" after a showdown, 17
// "Alerted Lost" after an alerted one) and, after a death, HeroWounded true;
// the safehouse's arrival logic reads them before the un-alert runs. They
// block under the same condition as the safehouse pairs (ShouldBlockArrival)
// but are not BlockPairs: a visit may never signal them, so they cannot
// decide when the protection ends.
enum class ArrivalBlock : uint8_t {
    None,
    LostMildLine,    // 4733b3cd119105dc "12 Check if Lost Mild" PollTrue -> "ED080_ClbrtMissonFailPost" Trigger
    HotLostLine,     // 837e5a649bc5a234 "15 Check if Hot Lost" PollTrue -> "Lost Campaign" Trigger
    AlertedLostLine, // e1f3c8d1147dfcaf "17 Check if Alerted Lost" PollTrue -> "Lost Campaign" Trigger
    WoundedLine,     // a3a682f65dcd16e9 "Poll Wounded" PollTrue -> "ED028_AnswerWounded" Trigger (HeroWounded true)
    Infirmary,       // f2039c9adc783ab1 "Wounded" (snug) PollTrue -> "Set Wounded outfit" GiveOutfit and
                     // "Infirmary_Wounded" TransmitEvent (the infirmary spawn); replaced by its PollFalse's
                     // connection (ArrivalReplacementOf)
};

inline constexpr size_t kArrivalBlockCount = 5;

// The output pin signal as an arrival block, or None. Pin hook, every watched
// output pin; allocation-free.
ArrivalBlock ArrivalBlockOf(uint64_t p_EntityId, uint32_t p_PinId);

// Whether an arrival pin (not None) is blocked: in the safehouse scene with a
// safehouse bit set (ExitGuard::AnySafehousePending). A blocked voice line
// ends the poll chain silently, as when no line applies.
bool ShouldBlockArrival(bool p_InSafehouse, bool p_SafehouseBitsSet, ArrivalBlock p_Block);

// The input pin signal sent in a blocked arrival pin's place: the target of
// its PollFalse connection, so the chain goes on as when the poll is false.
struct ArrivalReplacement {
    uint64_t entity;       // in snug/mission_vanilla.brick
    uint32_t pinId;        // input pin (CRC32 of the name)
    std::string_view name; // for the log
};

// The infirmary's replacement is 05e2e1aabd22f9a5 "15 Check if lost hot"
// Poll ("Wounded" PollFalse's target), so a normal spawn is chosen. Empty for
// the voice lines: nothing replaces them.
std::optional<ArrivalReplacement> ArrivalReplacementOf(ArrivalBlock p_Block);

// For the log: what the blocked pin would have done.
std::string_view ArrivalBlockText(ArrivalBlock p_Block);

// The block means HeroWounded is true (Diana's wounded line or the
// infirmary), so it is written false in the protected visit.
bool ArrivalClearsWounded(ArrivalBlock p_Block);

// The output pin signal is kMissionEndedSender's EventReceived, the one
// connection into the campaign progress helper's MissionEnded.
bool IsMissionEndedSignal(uint64_t p_EntityId, uint32_t p_PinId);

// Whether to block kMissionEndedSender's EventReceived, so the progress helper
// does not count the exited mission as a campaign step: in a regular mission
// of a known territory (p_MissionTerritory >= 0) or its teardown, while the
// exit is Blocking or Armed within its window. Never moves the guard to
// Blocking. That this signal is what advances CPD_CampaignStep is unverified;
// the progress probe logs it.
bool ShouldBlockMissionEnded(bool p_InMission, int p_MissionTerritory, ExitState p_State, bool p_ArmWindowOpen,
                             uint64_t p_EntityId, uint32_t p_PinId);

} // namespace np
