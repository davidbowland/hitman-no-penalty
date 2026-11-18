#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace np {

// A repository GUID with the engine's ZGuid layout (data1, data2, data3,
// data4[8]; 16 bytes), so it can be copied byte for byte out of engine memory.
struct Guid {
    uint32_t data1 = 0;
    uint16_t data2 = 0;
    uint16_t data3 = 0;
    uint8_t data4[8] = {};

    bool operator==(const Guid&) const = default;
};

static_assert(sizeof(Guid) == 16, "Guid must match the engine's 16-byte ZGuid layout");

// Lower-case "xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx", the form the game's
// *.repository.json files use (and the SDK's ZGuid::ToString up to case).
std::string FormatGuid(const Guid& p_Guid);

// Parses the dashed form (either case); empty when malformed.
std::optional<Guid> ParseGuid(std::string_view p_Text);

} // namespace np
