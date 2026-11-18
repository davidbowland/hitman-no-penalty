#include "doctest.h"

#include "PackageFixtures.h"

#include "Inflate.h"
#include "PauseRestart.h"
#include "QuickStart.h"

#include <cstdint>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

// The menu file after the patch, written out in full.
constexpr std::string_view kExpectedPatched =
    R"j({"$if":{"$condition":{"$or":[{"$and":["$not $eq({$currentcontractcontext}.ContractType,elusive)",)j"
    R"j("$not $eq({$currentcontractcontext}.ContractType,arcade)",)j"
    R"j("$not $eq({$currentcontractcontext}.ContractType,evergreen)"]},"$isallowedtorestart",)j"
    R"j({"$and":["$eq({$currentcontractcontext}.ContractType,evergreen)",)j"
    R"j("$not $eq({$currentcontractcontext}.ContractLocation,LOCATION_SNUG)"]}]},)j"
    R"j("$then":{"$include":{"$path":"menusystem/pages/pause/pausemenu/restartnoconditions.json"}}}})j";

uint32_t U32(const std::vector<uint8_t>& p_Data, size_t p_At) {
    return p_Data[p_At] | p_Data[p_At + 1] << 8 | p_Data[p_At + 2] << 16 |
           static_cast<uint32_t>(p_Data[p_At + 3]) << 24;
}

uint64_t U64(const std::vector<uint8_t>& p_Data, size_t p_At) {
    return U32(p_Data, p_At) | static_cast<uint64_t>(U32(p_Data, p_At + 4)) << 32;
}

// An independent LZ4 block decoder (literals and matches), as the game's
// loader would read the resource.
std::string Lz4Decode(const std::vector<uint8_t>& p_Src) {
    std::string s_Out;
    size_t i = 0;

    while (i < p_Src.size()) {
        const uint8_t s_Token = p_Src[i++];
        size_t s_Literals = s_Token >> 4;

        if (s_Literals == 15) {
            uint8_t b = 0;

            do {
                b = p_Src[i++];
                s_Literals += b;
            } while (b == 255);
        }

        s_Out.append(reinterpret_cast<const char*>(p_Src.data() + i), s_Literals);
        i += s_Literals;

        if (i >= p_Src.size())
            break;

        const size_t s_Offset = p_Src[i] | p_Src[i + 1] << 8;
        i += 2;
        size_t s_Match = (s_Token & 15) + 4;

        if ((s_Token & 15) == 15) {
            uint8_t b = 0;

            do {
                b = p_Src[i++];
                s_Match += b;
            } while (b == 255);
        }

        const size_t s_From = s_Out.size() - s_Offset;

        for (size_t k = 0; k < s_Match; ++k)
            s_Out.push_back(s_Out[s_From + k]);
    }

    return s_Out;
}

std::istringstream Stream(const std::vector<uint8_t>& p_Data) {
    return std::istringstream(std::string(p_Data.begin(), p_Data.end()));
}

void PutU32(std::vector<uint8_t>& p_Out, uint32_t p_Value) {
    for (int i = 0; i < 4; ++i)
        p_Out.push_back(static_cast<uint8_t>(p_Value >> (8 * i)));
}

void PutU64(std::vector<uint8_t>& p_Out, uint64_t p_Value) {
    for (int i = 0; i < 8; ++i)
        p_Out.push_back(static_cast<uint8_t>(p_Value >> (8 * i)));
}

// A version-2 patch package header and index like the game's chunk0patch2
// (magic, 1, chunk 0, type 0, patch 2, "xx"), with the given resources and
// deletions; the info table and data are left out (ScanRpkg never reads them).
std::vector<uint8_t> Version2Patch(const std::vector<uint64_t>& p_Hashes, const std::vector<uint64_t>& p_Deletions) {
    std::vector<uint8_t> s_Out {'2', 'K', 'P', 'R', 1, 0, 0, 0, 0, 0, 2, 'x', 'x'};
    PutU32(s_Out, static_cast<uint32_t>(p_Hashes.size()));
    PutU32(s_Out, static_cast<uint32_t>(p_Hashes.size() * 20));
    PutU32(s_Out, 0);
    PutU32(s_Out, static_cast<uint32_t>(p_Deletions.size()));

    for (const uint64_t s_Hash : p_Deletions)
        PutU64(s_Out, s_Hash);

    for (const uint64_t s_Hash : p_Hashes) {
        PutU64(s_Out, s_Hash);
        PutU64(s_Out, 0);
        PutU32(s_Out, 0);
    }

    return s_Out;
}

np::PatchScan Scan(int p_Number, bool p_Contains, bool p_Deletes = false, bool p_Ok = true) {
    np::PatchScan s_Scan;
    s_Scan.number = p_Number;
    s_Scan.scan.ok = p_Ok;
    s_Scan.scan.contains = p_Contains;
    s_Scan.scan.deletes = p_Deletes;
    s_Scan.scan.error = p_Ok ? "" : "bad magic";
    return s_Scan;
}

// The restart.json package alone, as BuildPatchRpkg writes it.
std::vector<uint8_t> RestartRpkg() {
    return fixtures::BuildPatchRpkg(np::kRestartJsonHash, "JSON", np::PatchedRestartJson());
}

std::string Text(std::span<const uint8_t> p_Data) {
    return std::string(p_Data.begin(), p_Data.end());
}

// zlib-generated fixtures (Python zlib 1.3): A as a gzip member with one fixed
// Huffman block and as a zlib stream with one stored block; B as a gzip member
// with a dynamic Huffman block.
constexpr std::string_view kTextA =
    R"(["menusystem/pages/pause/pausemenu/restart.json","menusystem/pages/hub/hub.json"])";

std::string TextB() {
    std::string s_Out;

    for (int i = 0; i < 200; ++i)
        s_Out +=
            R"({"id":)" + std::to_string(i) + R"(,"path":"menusystem/x)" + std::to_string(i * 7 % 13) + R"(.json"},)";

    return s_Out;
}

constexpr uint8_t kGzipFixed[] = {0x1f, 0x8b, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x13, 0x8b, 0x56, 0xca, 0x4d,
                                  0xcd, 0x2b, 0x2d, 0xae, 0x2c, 0x2e, 0x49, 0xcd, 0xd5, 0x2f, 0x48, 0x4c, 0x4f, 0x2d,
                                  0x06, 0x92, 0xa5, 0xc5, 0xa9, 0x10, 0x12, 0x24, 0xa7, 0x5f, 0x94, 0x5a, 0x5c, 0x92,
                                  0x58, 0x54, 0xa2, 0x97, 0x55, 0x9c, 0x9f, 0xa7, 0xa4, 0x83, 0xa9, 0x3e, 0xa3, 0x34,
                                  0x09, 0x84, 0x21, 0xf2, 0xb1, 0x00, 0x44, 0x57, 0xcc, 0xb3, 0x51, 0x00, 0x00, 0x00};

constexpr uint8_t kGzipDynamic[] = {
    0x1f, 0x8b, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x13, 0x8d, 0xd9, 0xcb, 0x6a, 0x55, 0x41, 0x14, 0x45, 0xd1,
    0x7f, 0xb9, 0xed, 0xa0, 0xb5, 0x6a, 0xd7, 0x7e, 0xe5, 0x6f, 0x04, 0x03, 0x2a, 0x24, 0x0a, 0x89, 0xa0, 0x04, 0xff,
    0x5d, 0xb0, 0x77, 0xce, 0x3d, 0x85, 0xb3, 0xbf, 0x09, 0x49, 0x0d, 0xf2, 0x58, 0x33, 0xef, 0xb7, 0xaf, 0x9f, 0x6f,
    0x8f, 0xe3, 0xe1, 0xf6, 0xe3, 0xd3, 0xdb, 0x97, 0xdb, 0xe3, 0xed, 0xf9, 0xe9, 0xe5, 0xe7, 0xeb, 0xef, 0xd7, 0xb7,
    0xa7, 0xe7, 0x8f, 0xbf, 0xc6, 0x87, 0x6f, 0xaf, 0xdf, 0x5f, 0x6e, 0x7f, 0x1e, 0xde, 0xff, 0x1d, 0xe9, 0xf2, 0x28,
    0x8f, 0x47, 0xf3, 0xf2, 0x48, 0xc7, 0x23, 0xbb, 0x3c, 0xaa, 0xe3, 0xd1, 0xba, 0x3c, 0x9a, 0xc7, 0x23, 0xbf, 0x3c,
    0xea, 0xe3, 0x51, 0x5c, 0x1e, 0xd9, 0xf1, 0x28, 0xaf, 0x3f, 0xf1, 0xd3, 0x1b, 0xd4, 0xe5, 0xd5, 0x3a, 0x1e, 0xf5,
    0xf5, 0x87, 0x3a, 0x3d, 0x82, 0xae, 0x1f, 0xdd, 0x4f, 0x57, 0xd7, 0xaf, 0xae, 0xd3, 0x3b, 0xe8, 0xfa, 0xdd, 0xe3,
    0x74, 0x65, 0xc8, 0x79, 0x11, 0x68, 0x39, 0x91, 0x56, 0x10, 0x6a, 0x25, 0xb1, 0x56, 0x11, 0x6c, 0x35, 0xd1, 0x9e,
    0x03, 0x71, 0x4f, 0x11, 0xef, 0x39, 0x11, 0xf8, 0x34, 0x02, 0x3e, 0x17, 0x02, 0x9f, 0x4e, 0xc0, 0x67, 0x10, 0xf0,
    0x99, 0xe8, 0x3b, 0xbb, 0x08, 0xf8, 0x6c, 0x02, 0x6e, 0x83, 0x80, 0x9b, 0x08, 0xb8, 0x4d, 0x02, 0x6e, 0x86, 0xc0,
    0x6d, 0x11, 0x70, 0x73, 0x04, 0x6e, 0x41, 0xc0, 0x2d, 0x11, 0xb8, 0x15, 0x01, 0xb7, 0x26, 0xe0, 0x6b, 0x10, 0xf0,
    0x25, 0x02, 0xbe, 0x26, 0xfa, 0x61, 0x6e, 0x04, 0x7c, 0x2d, 0x02, 0xbe, 0x9c, 0x80, 0xaf, 0x40, 0xe0, 0x2b, 0x09,
    0xf8, 0x2a, 0x04, 0xbe, 0x9a, 0x80, 0xfb, 0x40, 0xe0, 0x2e, 0x02, 0xee, 0x93, 0x80, 0xbb, 0x11, 0x70, 0x5f, 0x04,
    0xdc, 0x9d, 0x80, 0x7b, 0xa0, 0x5f, 0xdf, 0x49, 0xc0, 0xbd, 0x08, 0xb8, 0x37, 0x02, 0x8f, 0x41, 0xc0, 0x43, 0x08,
    0x3c, 0x26, 0x01, 0x0f, 0x43, 0xe0, 0xb1, 0x08, 0x78, 0x38, 0x01, 0x8f, 0x20, 0xe0, 0x91, 0x04, 0x3c, 0x8a, 0x80,
    0x47, 0x13, 0xf0, 0x1c, 0x04, 0x3c, 0x85, 0xfe, 0x62, 0x9b, 0x08, 0x3c, 0x8d, 0x80, 0xe7, 0x42, 0xe0, 0xe9, 0x04,
    0x3c, 0x03, 0x81, 0x67, 0x12, 0xf0, 0x2c, 0x02, 0x9e, 0x4d, 0xc0, 0x6b, 0x10, 0xf0, 0x12, 0x01, 0xaf, 0x49, 0xc0,
    0xcb, 0x08, 0x78, 0x2d, 0x02, 0x5e, 0xce, 0xfe, 0x46, 0x0f, 0x02, 0x5e, 0x89, 0xc0, 0xab, 0x08, 0x78, 0x35, 0x02,
    0xef, 0x41, 0xc0, 0x5b, 0x04, 0xbc, 0x27, 0x01, 0x6f, 0x23, 0xe0, 0xbd, 0x08, 0x78, 0x3b, 0x01, 0xef, 0x20, 0xe0,
    0x9d, 0x04, 0xbc, 0x0b, 0x81, 0x77, 0x13, 0x70, 0x8d, 0x01, 0x77, 0x99, 0xd0, 0x30, 0x1b, 0x93, 0x2d, 0xb3, 0x61,
    0x68, 0x9a, 0x8d, 0x85, 0xb6, 0xd9, 0x70, 0x34, 0xce, 0x46, 0xa0, 0x75, 0x36, 0x12, 0xcd, 0xb3, 0x51, 0x68, 0x9f,
    0x8d, 0x46, 0x03, 0x6d, 0x33, 0x7c, 0xed, 0x7c, 0x26, 0x84, 0xaf, 0xcd, 0xf4, 0x3d, 0xeb, 0x6f, 0xb6, 0xef, 0x9d,
    0xfe, 0x66, 0xfd, 0xde, 0xcd, 0x72, 0x67, 0xfa, 0x9b, 0x01, 0x7c, 0xd6, 0xdf, 0x2c, 0xe0, 0xbb, 0xaf, 0xb5, 0x90,
    0xfe, 0x66, 0x03, 0x9f, 0xbf, 0xd4, 0xcd, 0x08, 0x3e, 0xeb, 0x6f, 0x46, 0xf0, 0x5d, 0x81, 0x98, 0x48, 0x7f, 0xb3,
    0x82, 0xcf, 0xfa, 0xbb, 0x19, 0x7c, 0x7e, 0x91, 0xcd, 0x0e, 0x3e, 0xeb, 0x6f, 0x86, 0xf0, 0x9d, 0xfe, 0x66, 0x0a,
    0x9f, 0xf5, 0x77, 0x5b, 0xf8, 0xee, 0x4d, 0x9a, 0x65, 0x19, 0xd6, 0xdf, 0x0c, 0x15, 0x38, 0x19, 0x6a, 0x70, 0x32,
    0x54, 0xe1, 0x64, 0xa8, 0xc3, 0xc9, 0x50, 0x89, 0x93, 0xa1, 0x16, 0x27, 0x63, 0x35, 0x4e, 0x86, 0x7a, 0x9c, 0x0c,
    0x16, 0xb9, 0xc5, 0x92, 0xdc, 0x82, 0x4d, 0x6e, 0xb1, 0x28, 0xb7, 0x60, 0x95, 0x63, 0x59, 0x6e, 0xb1, 0x2e, 0xb7,
    0x58, 0x98, 0x5b, 0xac, 0xcc, 0x2d, 0x96, 0xe6, 0x16, 0x6a, 0x73, 0x72, 0x16, 0xe7, 0xe4, 0xa8, 0xce, 0xc9, 0x59,
    0x9e, 0x93, 0xa3, 0x3e, 0x27, 0x67, 0x81, 0x4e, 0x8e, 0x0a, 0x9d, 0x1c, 0x25, 0x3a, 0x79, 0xb2, 0x28, 0x8b, 0x22,
    0x9d, 0x1c, 0x55, 0x3a, 0x05, 0xca, 0x74, 0x0a, 0xd4, 0xe9, 0x14, 0x28, 0xd4, 0x29, 0x58, 0xa9, 0x53, 0xa0, 0x54,
    0xa7, 0x60, 0xad, 0x4e, 0x81, 0x62, 0x9d, 0x82, 0xd5, 0x3a, 0x05, 0xca, 0x75, 0x0a, 0xd4, 0xeb, 0x94, 0x28, 0xd8,
    0x29, 0x51, 0xb1, 0x53, 0x4e, 0x16, 0xe5, 0x51, 0xb3, 0x53, 0xa2, 0x68, 0xa7, 0x44, 0xd5, 0x4e, 0xc9, 0xb2, 0x9d,
    0x12, 0x75, 0x3b, 0x25, 0x0b, 0x77, 0x4a, 0x54, 0xee, 0x54, 0x2c, 0xdd, 0xa9, 0x50, 0xbb, 0x53, 0xa1, 0x78, 0xa7,
    0x42, 0xf5, 0x4e, 0x85, 0xf2, 0x9d, 0x0a, 0xf5, 0x3b, 0x55, 0xb0, 0xff, 0xc9, 0xa0, 0x82, 0xa7, 0x42, 0x09, 0x4f,
    0xc5, 0x1a, 0x9e, 0x1a, 0x45, 0x3c, 0x35, 0xab, 0x78, 0x6a, 0x94, 0xf1, 0xd4, 0xac, 0xe3, 0xa9, 0x51, 0xc8, 0x53,
    0xa3, 0x92, 0xa7, 0x46, 0x29, 0x4f, 0x8d, 0x5a, 0x9e, 0x1a, 0xc5, 0x3c, 0xf5, 0x7f, 0x6a, 0xde, 0x5f, 0x04, 0xfb,
    0xe8, 0x26, 0x37, 0x1e, 0x00, 0x00};

constexpr uint8_t kZlibStored[] = {
    0x78, 0x01, 0x01, 0x51, 0x00, 0xae, 0xff, 0x5b, 0x22, 0x6d, 0x65, 0x6e, 0x75, 0x73, 0x79, 0x73, 0x74, 0x65, 0x6d,
    0x2f, 0x70, 0x61, 0x67, 0x65, 0x73, 0x2f, 0x70, 0x61, 0x75, 0x73, 0x65, 0x2f, 0x70, 0x61, 0x75, 0x73, 0x65, 0x6d,
    0x65, 0x6e, 0x75, 0x2f, 0x72, 0x65, 0x73, 0x74, 0x61, 0x72, 0x74, 0x2e, 0x6a, 0x73, 0x6f, 0x6e, 0x22, 0x2c, 0x22,
    0x6d, 0x65, 0x6e, 0x75, 0x73, 0x79, 0x73, 0x74, 0x65, 0x6d, 0x2f, 0x70, 0x61, 0x67, 0x65, 0x73, 0x2f, 0x68, 0x75,
    0x62, 0x2f, 0x68, 0x75, 0x62, 0x2e, 0x6a, 0x73, 0x6f, 0x6e, 0x22, 0x5d, 0x01, 0xb5, 0x1e, 0xce};

} // namespace

TEST_CASE("pause restart: the vanilla menu file is the game's 334 bytes") {
    CHECK(np::VanillaRestartJson().size() == 334);
    CHECK(np::VanillaRestartJson().find("$not $eq({$currentcontractcontext}.ContractType,evergreen)") !=
          std::string_view::npos);
}

TEST_CASE("pause restart: the patch appends the Freelancer clause to the condition's $or") {
    CHECK(np::PatchedRestartJson() == kExpectedPatched);
    REQUIRE(np::PatchRestartJson(np::VanillaRestartJson()).has_value());
    CHECK(*np::PatchRestartJson(np::VanillaRestartJson()) == kExpectedPatched);
}

TEST_CASE("pause restart: the patch keeps the vanilla text around the insertion") {
    const std::string s_Patched = np::PatchedRestartJson();
    const std::string_view s_Vanilla = np::VanillaRestartJson();
    const size_t s_Insert =
        s_Vanilla.find(R"("$isallowedtorestart")") + std::string_view(R"("$isallowedtorestart")").size();

    CHECK(s_Patched.substr(0, s_Insert) == s_Vanilla.substr(0, s_Insert));
    CHECK(s_Patched.substr(s_Patched.size() - (s_Vanilla.size() - s_Insert)) == s_Vanilla.substr(s_Insert));
    CHECK(s_Patched.size() == s_Vanilla.size() + 1 + np::FreelancerRestartClause().size());
}

TEST_CASE("pause restart: brackets and escaped quotes inside strings do not end the $or array") {
    const std::string_view s_Input = R"({"$if":{"$condition":{"$or":["a]\"]",{"b":["c"]}]},"$then":1}})";
    const auto s_Out = np::PatchRestartJson(s_Input);
    REQUIRE(s_Out.has_value());
    CHECK(*s_Out == std::string(R"({"$if":{"$condition":{"$or":["a]\"]",{"b":["c"]},)") +
                        std::string(np::FreelancerRestartClause()) + R"(]},"$then":1}})");
}

TEST_CASE("pause restart: an empty $or array gets the clause alone") {
    const auto s_Out = np::PatchRestartJson(R"({"$if":{"$condition":{"$or":[]},"$then":1}})");
    REQUIRE(s_Out.has_value());
    CHECK(*s_Out == std::string(R"({"$if":{"$condition":{"$or":[)") + std::string(np::FreelancerRestartClause()) +
                        R"(]},"$then":1}})");
}

TEST_CASE("pause restart: unexpected shapes and an already patched file are refused") {
    CHECK_FALSE(np::PatchRestartJson("").has_value());
    CHECK_FALSE(np::PatchRestartJson(R"({"$if":{"$condition":{"$and":["x"]},"$then":1}})").has_value());
    CHECK_FALSE(np::PatchRestartJson(R"({"$if":{"$condition":{"$or":["x")").has_value());   // never closed
    CHECK_FALSE(np::PatchRestartJson(R"({"$if":{"$condition":{"$or":["x"}})").has_value()); // closed by }
    CHECK_FALSE(np::PatchRestartJson(np::PatchedRestartJson()).has_value());
}

TEST_CASE("pause restart: an LZ4 literal block decodes back to its input") {
    for (const size_t s_Size : {size_t {0}, size_t {1}, size_t {14}, size_t {15}, size_t {16}, size_t {269},
                                size_t {270}, size_t {271}, size_t {600}}) {
        std::string s_Data;

        for (size_t i = 0; i < s_Size; ++i)
            s_Data.push_back(static_cast<char>('a' + i % 26));

        CAPTURE(s_Size);
        CHECK(Lz4Decode(pkg::Lz4LiteralBlock(s_Data)) == s_Data);
    }

    CHECK(pkg::Lz4LiteralBlock("abc") == std::vector<uint8_t> {0x30, 'a', 'b', 'c'});
    CHECK(pkg::Lz4LiteralBlock(std::string(15, 'x'))[0] == 0xF0);
    CHECK(pkg::Lz4LiteralBlock(std::string(15, 'x'))[1] == 0x00);
}

TEST_CASE("pause restart: the XOR cipher is its own inverse and uses the rpkg key") {
    std::vector<uint8_t> s_Data(10, 0);
    pkg::XorRpkgData(s_Data);
    CHECK(s_Data == std::vector<uint8_t> {0xDC, 0x45, 0xA6, 0x9C, 0xD3, 0x72, 0x4C, 0xAB, 0xDC, 0x45});
    pkg::XorRpkgData(s_Data);
    CHECK(s_Data == std::vector<uint8_t>(10, 0));
}

TEST_CASE("pause restart: the package holds the patched menu file and reads back") {
    const std::vector<uint8_t> s_Rpkg = RestartRpkg();
    const std::string s_Json = np::PatchedRestartJson();

    REQUIRE(s_Rpkg.size() > 64);
    CHECK(Text(std::span(s_Rpkg).first(4)) == "GKPR");
    CHECK(U32(s_Rpkg, 4) == 1);   // resources
    CHECK(U32(s_Rpkg, 8) == 20);  // index size
    CHECK(U32(s_Rpkg, 12) == 24); // info table size
    CHECK(U32(s_Rpkg, 16) == 0);  // deletions
    CHECK(U64(s_Rpkg, 20) == np::kRestartJsonHash);
    CHECK(U64(s_Rpkg, 28) == 64); // data offset
    const uint32_t s_Stored = U32(s_Rpkg, 36);
    CHECK((s_Stored & 0x80000000u) != 0); // XOR-ciphered
    CHECK((s_Stored & 0x3FFFFFFFu) == s_Rpkg.size() - 64);
    CHECK(Text(std::span(s_Rpkg).subspan(40, 4)) == "NOSJ");
    CHECK(U32(s_Rpkg, 44) == 0); // no references
    CHECK(U32(s_Rpkg, 52) == s_Json.size());

    std::vector<uint8_t> s_Payload(s_Rpkg.begin() + 64, s_Rpkg.end());
    pkg::XorRpkgData(s_Payload);
    CHECK(Lz4Decode(s_Payload) == s_Json);
}

TEST_CASE("pause restart: the info entry matches the game's own for the vanilla file") {
    // chunk0patch2.rpkg's info entry for 0011D1E068124651: "NOSJ", no
    // references, 0, final size 334, then two all-ones memory sizes.
    const std::vector<uint8_t> s_Game {0x4e, 0x4f, 0x53, 0x4a, 0,    0,    0,    0,    0,    0,    0,    0,
                                       0x4e, 0x01, 0,    0,    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    const std::vector<uint8_t> s_Rpkg =
        fixtures::BuildPatchRpkg(np::kRestartJsonHash, "JSON", np::VanillaRestartJson());
    CHECK(std::vector<uint8_t>(s_Rpkg.begin() + 40, s_Rpkg.begin() + 64) == s_Game);
}

TEST_CASE("pause restart: ScanRpkg reads the mod's package and recognizes it as the mod's") {
    const std::vector<uint8_t> s_Rpkg = RestartRpkg();
    auto s_In = Stream(s_Rpkg);
    const pkg::RpkgScan s_Scan = pkg::ScanRpkg(s_In, true, np::kRestartJsonHash);
    CHECK(s_Scan.ok);
    CHECK(s_Scan.count == 1);
    CHECK(s_Scan.contains);
    CHECK_FALSE(s_Scan.deletes);

    CHECK(np::IsOwnMenuRpkg(s_Rpkg));
}

TEST_CASE("pause restart: ScanRpkg reads a version-2 patch header with deletions") {
    const std::vector<uint8_t> s_Rpkg = Version2Patch({0x0011, np::kRestartJsonHash, 0x0022}, {0x0033});

    auto s_In = Stream(s_Rpkg);
    const pkg::RpkgScan s_Scan = pkg::ScanRpkg(s_In, true, np::kRestartJsonHash);
    CHECK(s_Scan.ok);
    CHECK(s_Scan.count == 3);
    CHECK(s_Scan.contains);
    CHECK_FALSE(s_Scan.deletes);

    auto s_In2 = Stream(s_Rpkg);
    const pkg::RpkgScan s_Deleted = pkg::ScanRpkg(s_In2, true, 0x0033);
    CHECK(s_Deleted.ok);
    CHECK_FALSE(s_Deleted.contains);
    CHECK(s_Deleted.deletes);

    // A version-2 package is never the mod's.
    CHECK_FALSE(np::IsOwnMenuRpkg(Version2Patch({np::kRestartJsonHash}, {})));
}

TEST_CASE("pause restart: ScanRpkg reports bad and short packages") {
    std::istringstream s_Empty("");
    CHECK_FALSE(pkg::ScanRpkg(s_Empty, true, 1).ok);

    std::istringstream s_Magic("XXXX0000000000000000");
    const pkg::RpkgScan s_Bad = pkg::ScanRpkg(s_Magic, true, 1);
    CHECK_FALSE(s_Bad.ok);
    CHECK(s_Bad.error == "not a resource package (bad magic)");

    std::vector<uint8_t> s_Short = RestartRpkg();
    s_Short.resize(30); // cut inside the index
    auto s_In = Stream(s_Short);
    const pkg::RpkgScan s_Cut = pkg::ScanRpkg(s_In, true, np::kRestartJsonHash);
    CHECK_FALSE(s_Cut.ok);
    CHECK(s_Cut.error == "file shorter than its resource index");
}

TEST_CASE("pause restart: a package with other content is not the mod's") {
    CHECK_FALSE(np::IsOwnMenuRpkg(fixtures::BuildPatchRpkg(0x0012, "JSON", "{}")));
}

TEST_CASE("pause restart: chunk0 patch file names") {
    CHECK(np::Chunk0PatchNumber("chunk0patch4.rpkg") == 4);
    CHECK(np::Chunk0PatchNumber("CHUNK0PATCH290.RPKG") == 290);
    CHECK(np::Chunk0PatchNumber("chunk0patch300.rpkg") == 300);
    CHECK_FALSE(np::Chunk0PatchNumber("chunk0.rpkg").has_value());
    CHECK_FALSE(np::Chunk0PatchNumber("chunk10patch4.rpkg").has_value());
    CHECK_FALSE(np::Chunk0PatchNumber("chunk0patch.rpkg").has_value());
    CHECK_FALSE(np::Chunk0PatchNumber("chunk0patch4.rpkg.tmp").has_value());
    CHECK_FALSE(np::Chunk0PatchNumber("chunk0patchx.rpkg").has_value());
}

TEST_CASE("pause restart: install only when chunk0patch2 holds the latest restart.json") {
    // Patches 1-4 and SMF's 300; only 2 holds it.
    const std::vector<np::PatchScan> s_Deck {Scan(1, false), Scan(2, true), Scan(3, false), Scan(4, false),
                                             Scan(300, false)};
    const np::InstallDecision s_Install = np::DecideInstall(s_Deck);
    CHECK(s_Install.install);
    CHECK(s_Install.reason.empty());
    CHECK(s_Install.overriddenBy.empty());

    // The mod's own package is ignored.
    const std::vector<np::PatchScan> s_WithOwn {Scan(2, true), Scan(np::kPauseRestartPatch, true)};
    CHECK(np::DecideInstall(s_WithOwn).install);
}

TEST_CASE("pause restart: a newer game patch holding or deleting restart.json stops the install") {
    const std::vector<np::PatchScan> s_Newer {Scan(2, true), Scan(5, true)};
    const np::InstallDecision s_Decision = np::DecideInstall(s_Newer);
    CHECK_FALSE(s_Decision.install);
    CHECK(s_Decision.reason.find("chunk0patch5.rpkg replaces restart.json") != std::string::npos);

    const std::vector<np::PatchScan> s_Deleted {Scan(2, true), Scan(5, false, true)};
    const np::InstallDecision s_Deletes = np::DecideInstall(s_Deleted);
    CHECK_FALSE(s_Deletes.install);
    CHECK(s_Deletes.reason.find("chunk0patch5.rpkg deletes restart.json") != std::string::npos);
}

TEST_CASE("pause restart: no holder or an unreadable patch stops the install") {
    const std::vector<np::PatchScan> s_None {Scan(1, false), Scan(3, false)};
    const np::InstallDecision s_NoHolder = np::DecideInstall(s_None);
    CHECK_FALSE(s_NoHolder.install);
    CHECK(s_NoHolder.reason.find("no chunk0 patch package holds restart.json") != std::string::npos);

    const std::vector<np::PatchScan> s_Unreadable {Scan(2, true), Scan(3, false, false, false)};
    const np::InstallDecision s_Bad = np::DecideInstall(s_Unreadable);
    CHECK_FALSE(s_Bad.install);
    CHECK(s_Bad.reason.find("chunk0patch3.rpkg could not be read") != std::string::npos);

    // Of several unreadable patches, the newest is named.
    const std::vector<np::PatchScan> s_TwoBad {Scan(4, false, false, false), Scan(2, true),
                                               Scan(3, false, false, false)};
    CHECK(np::DecideInstall(s_TwoBad).reason.find("chunk0patch4.rpkg could not be read") != std::string::npos);

    // An unreadable patch below the vanilla holder does not matter.
    const std::vector<np::PatchScan> s_Low {Scan(1, false, false, false), Scan(2, true)};
    CHECK(np::DecideInstall(s_Low).install);
}

TEST_CASE("pause restart: packages above the mod's that hold restart.json are listed") {
    const std::vector<np::PatchScan> s_Above {Scan(2, true), Scan(400, true), Scan(300, true), Scan(301, false)};
    const np::InstallDecision s_Decision = np::DecideInstall(s_Above);
    CHECK(s_Decision.install);
    CHECK(s_Decision.overriddenBy == std::vector<int> {300, 400});
}

TEST_CASE("pause restart: menu scan of a blob diff list and of restart.json itself") {
    const np::MenuScan s_List = np::ScanMenuText(kTextA);
    CHECK(s_List.menuPaths == 2);
    CHECK(s_List.restartListed);
    CHECK_FALSE(s_List.restartBody);
    CHECK(s_List.pausePaths == std::vector<std::string> {"menusystem/pages/pause/pausemenu/restart.json"});

    const np::MenuScan s_Body = np::ScanMenuText(np::VanillaRestartJson());
    CHECK(s_Body.restartBody);
    CHECK_FALSE(s_Body.restartListed);

    const np::MenuScan s_Other = np::ScanMenuText(R"({"token":"abc","dynamic_resources_pc_release_rpkg":"x"})");
    CHECK(s_Other.menuPaths == 0);
    CHECK(s_Other.dynamicResources);
}

TEST_CASE("pause restart: menu scan keeps at most 16 distinct pause paths") {
    std::string s_Text;

    for (int i = 0; i < 40; ++i)
        s_Text += "\"menusystem/pages/pause/p" + std::to_string(i % 20) + ".json\",";

    const np::MenuScan s_Scan = np::ScanMenuText(s_Text);
    CHECK(s_Scan.menuPaths == 40);
    CHECK(s_Scan.pausePaths.size() == 16);
    CHECK(s_Scan.pausePaths[0] == "menusystem/pages/pause/p0.json");
    CHECK(s_Scan.menuFiles.size() == 16);
}

TEST_CASE("pause restart: menu scan lists the menu files of any menu") {
    const np::MenuScan s_Scan =
        np::ScanMenuText(R"(["menusystem/pages/hub/dashboard/dashboard.json","menusystem/data/x.json",)"
                         R"("menusystem/pages/hub/dashboard/dashboard.json"])");
    CHECK(s_Scan.menuPaths == 3);
    CHECK(s_Scan.pausePaths.empty());
    CHECK(s_Scan.menuFiles ==
          std::vector<std::string> {"menusystem/pages/hub/dashboard/dashboard.json", "menusystem/data/x.json"});
}

TEST_CASE("inflate: gzip with a fixed Huffman block") {
    CHECK(np::IsGzip(kGzipFixed));
    const auto s_Out = np::Decompress(kGzipFixed, 1 << 20);
    REQUIRE(s_Out.has_value());
    CHECK(*s_Out == kTextA);
}

TEST_CASE("inflate: gzip with a dynamic Huffman block") {
    const auto s_Out = np::Decompress(kGzipDynamic, 1 << 20);
    REQUIRE(s_Out.has_value());
    CHECK(*s_Out == TextB());
}

TEST_CASE("inflate: zlib with a stored block") {
    CHECK(np::IsZlib(kZlibStored));
    CHECK_FALSE(np::IsGzip(kZlibStored));
    const auto s_Out = np::Decompress(kZlibStored, 1 << 20);
    REQUIRE(s_Out.has_value());
    CHECK(*s_Out == kTextA);
}

TEST_CASE("inflate: output cap, truncation and plain text") {
    CHECK_FALSE(np::Decompress(kGzipDynamic, 100).has_value());
    CHECK_FALSE(np::Decompress(std::span(kGzipDynamic).first(200), 1 << 20).has_value());

    const std::string s_Plain = R"({"a":1})";
    const std::vector<uint8_t> s_Bytes(s_Plain.begin(), s_Plain.end());
    CHECK_FALSE(np::IsGzip(s_Bytes));
    CHECK_FALSE(np::IsZlib(s_Bytes));
    CHECK_FALSE(np::Decompress(s_Bytes, 1 << 20).has_value());
}

TEST_CASE("pause restart: restart events and penalty-looking events") {
    CHECK(np::IsRestartEvent("ContractFailed",
                             R"({"Name":"ContractFailed","Value":"Contract ended manually: OnRestartLevel"})"));
    CHECK_FALSE(np::IsRestartEvent("ContractFailed", R"({"Name":"ContractFailed","Value":"Contract ended manually"})"));
    CHECK_FALSE(np::IsRestartEvent("ContractStart", "OnRestartLevel"));

    for (const std::string_view s_Name : {"CpdSet", "MissionFailed_Event", "Evergreen_MissionPayout", "SetPayout",
                                          "Evergreen_Merces_Data", "ContractEnd", "ExitInventory"})
        CHECK_MESSAGE(np::IsPenaltyLookingEvent(s_Name), s_Name);

    for (const std::string_view s_Name :
         {"ContractFailed", "ContractStart", "HeroSpawn_Location", "ItemPickedUp", "ObjectiveCompleted"})
        CHECK_FALSE_MESSAGE(np::IsPenaltyLookingEvent(s_Name), s_Name);
}

TEST_CASE("pause restart: ownership needs the payload to be a patched menu file") {
    CHECK(np::IsOwnMenuRpkg(RestartRpkg()));

    // Right hash and layout, wrong content.
    CHECK_FALSE(np::IsOwnMenuRpkg(fixtures::BuildPatchRpkg(np::kRestartJsonHash, "JSON", "{}")));
    CHECK_FALSE(np::IsOwnMenuRpkg(fixtures::BuildPatchRpkg(np::kRestartJsonHash, "JSON", np::VanillaRestartJson())));
    CHECK_FALSE(np::IsOwnMenuRpkg(fixtures::BuildPatchRpkg(np::kRestartJsonHash, "TEMP", np::PatchedRestartJson())));

    // A corrupted payload byte.
    std::vector<uint8_t> s_Bad = RestartRpkg();
    s_Bad[66] ^= 0x01;
    CHECK_FALSE(np::IsOwnMenuRpkg(s_Bad));
}

TEST_CASE("pause restart: LZ4 decode handles matches and rejects bad blocks") {
    // "abcabcabcX": literals "abc", match offset 3 length 6, then literal "X".
    const std::vector<uint8_t> s_Block {0x32, 'a', 'b', 'c', 0x03, 0x00, 0x10, 'X'};
    CHECK(pkg::Lz4Decode(s_Block, 10) == std::optional<std::string>("abcabcabcX"));
    CHECK_FALSE(pkg::Lz4Decode(s_Block, 11).has_value());
    const std::vector<uint8_t> s_BadOffset {0x32, 'a', 'b', 'c', 0x09, 0x00, 0x10, 'X'};
    CHECK_FALSE(pkg::Lz4Decode(s_BadOffset, 10).has_value());
    const std::vector<uint8_t> s_Short {0x50, 'a', 'b'};
    CHECK_FALSE(pkg::Lz4Decode(s_Short, 5).has_value());
}

TEST_CASE("pause restart: patches a raise would newly mount") {
    const std::vector<int> s_Deck {1, 2, 3, 4, 300};
    CHECK(pkg::PatchesUnlockedByRaise(s_Deck, 4, 290).empty());
    CHECK(pkg::PatchesUnlockedByRaise(s_Deck, 2, 290) == std::vector<int> {3, 4});
    const std::vector<int> s_Stray {1, 2, 3, 4, 50, 289, 290, 300};
    CHECK(pkg::PatchesUnlockedByRaise(s_Stray, 4, 290) == std::vector<int> {50, 289});
}

TEST_CASE("pause restart: mods.ini sections") {
    const std::string_view s_Ini =
        "[sdk]\r\ncrash_reporting = false\r\n\r\n[skipintro]\r\n  [MaxPatchLevel]  \r\n[nopenalty]";
    CHECK(pkg::IniHasSection(s_Ini, "maxpatchlevel"));
    CHECK(pkg::IniHasSection(s_Ini, "nopenalty"));
    CHECK_FALSE(pkg::IniHasSection(s_Ini, "freelancerrandomizer"));
    CHECK_FALSE(pkg::IniHasSection("[maxpatchlevel2]\n; [maxpatchlevel]\n", "maxpatchlevel"));
    CHECK_FALSE(pkg::IniHasSection("", "maxpatchlevel"));
}

TEST_CASE("pause restart: menu paths end at query and fragment characters; body logging is limited") {
    const np::MenuScan s_Scan =
        np::ScanMenuText("/resources-8-17/menusystem/pages/pause/a.json?sig=x&b=1 menusystem/pages/pause/b.json#frag");
    CHECK(s_Scan.pausePaths ==
          std::vector<std::string> {"menusystem/pages/pause/a.json", "menusystem/pages/pause/b.json"});

    const np::MenuScan s_Body = np::ScanMenuText(np::VanillaRestartJson());
    CHECK(np::IsLoggableRestartBody(s_Body, np::VanillaRestartJson()));

    const std::string s_Wrapped = std::string("{\"profile\":") + std::string(np::VanillaRestartJson()) + "}";
    CHECK_FALSE(np::IsLoggableRestartBody(np::ScanMenuText(s_Wrapped), s_Wrapped));

    std::string s_Large(np::VanillaRestartJson());
    s_Large += std::string(4096, ' ');
    CHECK_FALSE(np::IsLoggableRestartBody(np::ScanMenuText(s_Large), s_Large));
}
