#include "Inflate.h"

#include <array>

namespace np {

namespace {

constexpr int kMaxBits = 15;
constexpr int kMaxLengthCodes = 286;
constexpr int kMaxDistanceCodes = 30;
constexpr int kFixedLengthCodes = 288;

struct State {
    std::span<const uint8_t> in;
    size_t inPos = 0;
    uint32_t bitBuffer = 0;
    int bitCount = 0;
    bool failed = false;
    std::string out;
    size_t maxOut = 0;
};

// The next p_Need bits (at most 16), least significant first.
int Bits(State& s, int p_Need) {
    uint32_t s_Value = s.bitBuffer;

    while (s.bitCount < p_Need) {
        if (s.inPos >= s.in.size()) {
            s.failed = true;
            return 0;
        }

        s_Value |= static_cast<uint32_t>(s.in[s.inPos++]) << s.bitCount;
        s.bitCount += 8;
    }

    s.bitBuffer = s_Value >> p_Need;
    s.bitCount -= p_Need;
    return static_cast<int>(s_Value & ((1u << p_Need) - 1));
}

// Canonical Huffman code: symbol counts per length and symbols by code.
struct Huffman {
    std::array<uint16_t, kMaxBits + 1> count {};
    std::array<uint16_t, kFixedLengthCodes> symbol {};
};

// Builds the code from code lengths; returns 0 for a complete code, > 0 for
// an incomplete one, < 0 for an over-subscribed one.
int Construct(Huffman& h, const uint16_t* p_Lengths, int p_Count) {
    h.count.fill(0);

    for (int i = 0; i < p_Count; ++i)
        ++h.count[p_Lengths[i]];

    if (h.count[0] == p_Count)
        return 0;

    int s_Left = 1;

    for (int len = 1; len <= kMaxBits; ++len) {
        s_Left <<= 1;
        s_Left -= h.count[len];

        if (s_Left < 0)
            return s_Left;
    }

    std::array<uint16_t, kMaxBits + 1> s_Offsets {};

    for (int len = 1; len < kMaxBits; ++len)
        s_Offsets[len + 1] = static_cast<uint16_t>(s_Offsets[len] + h.count[len]);

    for (int i = 0; i < p_Count; ++i) {
        if (p_Lengths[i] != 0)
            h.symbol[s_Offsets[p_Lengths[i]]++] = static_cast<uint16_t>(i);
    }

    return s_Left;
}

// The next symbol, or -1 on a bad code or end of input.
int Decode(State& s, const Huffman& h) {
    int s_Code = 0;
    int s_First = 0;
    int s_Index = 0;

    for (int len = 1; len <= kMaxBits; ++len) {
        s_Code |= Bits(s, 1);

        if (s.failed)
            return -1;

        const int s_Count = h.count[len];

        if (s_Code - s_Count < s_First)
            return h.symbol[s_Index + (s_Code - s_First)];

        s_Index += s_Count;
        s_First += s_Count;
        s_First <<= 1;
        s_Code <<= 1;
    }

    return -1;
}

bool Stored(State& s) {
    s.bitBuffer = 0;
    s.bitCount = 0;

    if (s.inPos + 4 > s.in.size())
        return false;

    const unsigned s_Length = s.in[s.inPos] | (s.in[s.inPos + 1] << 8);
    const unsigned s_Check = s.in[s.inPos + 2] | (s.in[s.inPos + 3] << 8);
    s.inPos += 4;

    if (s_Length != (~s_Check & 0xFFFFu) || s.inPos + s_Length > s.in.size() || s.out.size() + s_Length > s.maxOut)
        return false;

    s.out.append(reinterpret_cast<const char*>(s.in.data() + s.inPos), s_Length);
    s.inPos += s_Length;
    return true;
}

bool Codes(State& s, const Huffman& p_Lengths, const Huffman& p_Distances) {
    static constexpr std::array<uint16_t, 29> kLengthBase {3,  4,  5,  6,   7,   8,   9,   10,  11, 13,
                                                           15, 17, 19, 23,  27,  31,  35,  43,  51, 59,
                                                           67, 83, 99, 115, 131, 163, 195, 227, 258};
    static constexpr std::array<uint8_t, 29> kLengthExtra {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                                           2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static constexpr std::array<uint16_t, 30> kDistanceBase {
        1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
        193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static constexpr std::array<uint8_t, 30> kDistanceExtra {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                                             6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

    for (;;) {
        int s_Symbol = Decode(s, p_Lengths);

        if (s_Symbol < 0)
            return false;

        if (s_Symbol < 256) {
            if (s.out.size() >= s.maxOut)
                return false;

            s.out.push_back(static_cast<char>(s_Symbol));
            continue;
        }

        if (s_Symbol == 256)
            return true;

        s_Symbol -= 257;

        if (s_Symbol >= 29)
            return false;

        const size_t s_Length = kLengthBase[s_Symbol] + Bits(s, kLengthExtra[s_Symbol]);
        const int s_DistanceSymbol = Decode(s, p_Distances);

        if (s_DistanceSymbol < 0 || s_DistanceSymbol >= 30)
            return false;

        const size_t s_Distance = kDistanceBase[s_DistanceSymbol] + Bits(s, kDistanceExtra[s_DistanceSymbol]);

        if (s.failed || s_Distance > s.out.size() || s.out.size() + s_Length > s.maxOut)
            return false;

        const size_t s_From = s.out.size() - s_Distance;

        for (size_t i = 0; i < s_Length; ++i)
            s.out.push_back(s.out[s_From + i]);
    }
}

bool Fixed(State& s) {
    static const auto kTables = [] {
        std::array<Huffman, 2> s_Tables {};
        std::array<uint16_t, kFixedLengthCodes> s_Lengths {};

        for (int i = 0; i < kFixedLengthCodes; ++i)
            s_Lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;

        Construct(s_Tables[0], s_Lengths.data(), kFixedLengthCodes);

        for (int i = 0; i < kMaxDistanceCodes; ++i)
            s_Lengths[i] = 5;

        Construct(s_Tables[1], s_Lengths.data(), kMaxDistanceCodes);
        return s_Tables;
    }();

    return Codes(s, kTables[0], kTables[1]);
}

bool Dynamic(State& s) {
    static constexpr std::array<uint8_t, 19> kOrder {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};

    const int s_LengthCount = Bits(s, 5) + 257;
    const int s_DistanceCount = Bits(s, 5) + 1;
    const int s_CodeCount = Bits(s, 4) + 4;

    if (s.failed || s_LengthCount > kMaxLengthCodes || s_DistanceCount > kMaxDistanceCodes)
        return false;

    std::array<uint16_t, kMaxLengthCodes + kMaxDistanceCodes> s_Lengths {};

    for (int i = 0; i < s_CodeCount; ++i)
        s_Lengths[kOrder[i]] = static_cast<uint16_t>(Bits(s, 3));

    Huffman s_CodeLengths;

    if (s.failed || Construct(s_CodeLengths, s_Lengths.data(), 19) != 0)
        return false;

    int s_Index = 0;

    while (s_Index < s_LengthCount + s_DistanceCount) {
        int s_Symbol = Decode(s, s_CodeLengths);

        if (s_Symbol < 0)
            return false;

        if (s_Symbol < 16) {
            s_Lengths[s_Index++] = static_cast<uint16_t>(s_Symbol);
            continue;
        }

        uint16_t s_Repeat = 0;
        int s_Times = 0;

        if (s_Symbol == 16) {
            if (s_Index == 0)
                return false;

            s_Repeat = s_Lengths[s_Index - 1];
            s_Times = 3 + Bits(s, 2);
        }
        else if (s_Symbol == 17) {
            s_Times = 3 + Bits(s, 3);
        }
        else {
            s_Times = 11 + Bits(s, 7);
        }

        if (s.failed || s_Index + s_Times > s_LengthCount + s_DistanceCount)
            return false;

        while (s_Times--)
            s_Lengths[s_Index++] = s_Repeat;
    }

    if (s_Lengths[256] == 0)
        return false;

    Huffman s_LengthCode;
    Huffman s_DistanceCode;
    const int s_LengthResult = Construct(s_LengthCode, s_Lengths.data(), s_LengthCount);

    if (s_LengthResult < 0 || (s_LengthResult > 0 && s_LengthCount - s_LengthCode.count[0] != 1))
        return false;

    const int s_DistanceResult = Construct(s_DistanceCode, s_Lengths.data() + s_LengthCount, s_DistanceCount);

    if (s_DistanceResult < 0 || (s_DistanceResult > 0 && s_DistanceCount - s_DistanceCode.count[0] != 1))
        return false;

    return Codes(s, s_LengthCode, s_DistanceCode);
}

std::optional<std::string> Inflate(std::span<const uint8_t> p_Data, size_t p_MaxOutput) {
    State s;
    s.in = p_Data;
    s.maxOut = p_MaxOutput;

    for (;;) {
        const int s_Last = Bits(s, 1);
        const int s_Type = Bits(s, 2);

        if (s.failed)
            return std::nullopt;

        bool s_Ok = false;

        if (s_Type == 0)
            s_Ok = Stored(s);
        else if (s_Type == 1)
            s_Ok = Fixed(s);
        else if (s_Type == 2)
            s_Ok = Dynamic(s);

        if (!s_Ok || s.failed)
            return std::nullopt;

        if (s_Last)
            return std::move(s.out);
    }
}

} // namespace

bool IsGzip(std::span<const uint8_t> p_Data) {
    return p_Data.size() >= 2 && p_Data[0] == 0x1F && p_Data[1] == 0x8B;
}

bool IsZlib(std::span<const uint8_t> p_Data) {
    return p_Data.size() >= 2 && (p_Data[0] & 0x0F) == 8 && (p_Data[0] >> 4) <= 7 &&
           ((p_Data[0] << 8) | p_Data[1]) % 31 == 0;
}

std::optional<std::string> Decompress(std::span<const uint8_t> p_Data, size_t p_MaxOutput) {
    if (IsGzip(p_Data)) {
        if (p_Data.size() < 18 || p_Data[2] != 8)
            return std::nullopt;

        const uint8_t s_Flags = p_Data[3];
        size_t s_Pos = 10;

        if (s_Flags & 0x04) { // FEXTRA
            if (s_Pos + 2 > p_Data.size())
                return std::nullopt;

            s_Pos += 2 + (p_Data[s_Pos] | (p_Data[s_Pos + 1] << 8));
        }

        for (const uint8_t s_Flag : {uint8_t {0x08}, uint8_t {0x10}}) { // FNAME, FCOMMENT
            if (s_Flags & s_Flag) {
                while (s_Pos < p_Data.size() && p_Data[s_Pos] != 0)
                    ++s_Pos;

                ++s_Pos;
            }
        }

        if (s_Flags & 0x02) // FHCRC
            s_Pos += 2;

        if (s_Pos >= p_Data.size())
            return std::nullopt;

        return Inflate(p_Data.subspan(s_Pos), p_MaxOutput);
    }

    if (IsZlib(p_Data)) {
        if (p_Data[1] & 0x20) // preset dictionary
            return std::nullopt;

        return Inflate(p_Data.subspan(2), p_MaxOutput);
    }

    return std::nullopt;
}

} // namespace np
