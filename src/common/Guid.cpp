#include "Guid.h"

#include <cstdio>

namespace np {

std::string FormatGuid(const Guid& p_Guid) {
    char s_Text[40] = {};
    std::snprintf(s_Text, sizeof(s_Text), "%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x",
                  static_cast<unsigned>(p_Guid.data1), static_cast<unsigned>(p_Guid.data2),
                  static_cast<unsigned>(p_Guid.data3), p_Guid.data4[0], p_Guid.data4[1], p_Guid.data4[2],
                  p_Guid.data4[3], p_Guid.data4[4], p_Guid.data4[5], p_Guid.data4[6], p_Guid.data4[7]);
    return s_Text;
}

namespace {

int HexDigit(char p_Char) {
    if (p_Char >= '0' && p_Char <= '9')
        return p_Char - '0';
    if (p_Char >= 'a' && p_Char <= 'f')
        return p_Char - 'a' + 10;
    if (p_Char >= 'A' && p_Char <= 'F')
        return p_Char - 'A' + 10;
    return -1;
}

// Reads 2 * p_Bytes hex digits at p_Text[p_Pos] into *p_Value (big-endian digits).
bool ReadHex(std::string_view p_Text, size_t p_Pos, size_t p_Bytes, uint64_t* p_Value) {
    *p_Value = 0;

    for (size_t i = 0; i < p_Bytes * 2; ++i) {
        const int s_Digit = HexDigit(p_Text[p_Pos + i]);

        if (s_Digit < 0)
            return false;

        *p_Value = *p_Value << 4 | static_cast<uint64_t>(s_Digit);
    }

    return true;
}

} // namespace

std::optional<Guid> ParseGuid(std::string_view p_Text) {
    // xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx
    if (p_Text.size() != 36 || p_Text[8] != '-' || p_Text[13] != '-' || p_Text[18] != '-' || p_Text[23] != '-')
        return std::nullopt;

    Guid s_Guid;
    uint64_t s_Value = 0;

    if (!ReadHex(p_Text, 0, 4, &s_Value))
        return std::nullopt;
    s_Guid.data1 = static_cast<uint32_t>(s_Value);

    if (!ReadHex(p_Text, 9, 2, &s_Value))
        return std::nullopt;
    s_Guid.data2 = static_cast<uint16_t>(s_Value);

    if (!ReadHex(p_Text, 14, 2, &s_Value))
        return std::nullopt;
    s_Guid.data3 = static_cast<uint16_t>(s_Value);

    for (size_t i = 0; i < 8; ++i) {
        const size_t s_Pos = i < 2 ? 19 + i * 2 : 24 + (i - 2) * 2;

        if (!ReadHex(p_Text, s_Pos, 1, &s_Value))
            return std::nullopt;
        s_Guid.data4[i] = static_cast<uint8_t>(s_Value);
    }

    return s_Guid;
}

} // namespace np
