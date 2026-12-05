#include "doctest.h"

#include "PackageFixtures.h"

#include "PatchPackage.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

uint32_t U32(const std::vector<uint8_t>& p_Data, size_t p_At) {
    return p_Data[p_At] | p_Data[p_At + 1] << 8 | p_Data[p_At + 2] << 16 |
           static_cast<uint32_t>(p_Data[p_At + 3]) << 24;
}

uint64_t U64(const std::vector<uint8_t>& p_Data, size_t p_At) {
    return U32(p_Data, p_At) | static_cast<uint64_t>(U32(p_Data, p_At + 4)) << 32;
}

void Put32(std::vector<uint8_t>& p_Out, uint32_t p_Value) {
    for (int i = 0; i < 4; ++i)
        p_Out.push_back(static_cast<uint8_t>(p_Value >> (8 * i)));
}

void Put64(std::vector<uint8_t>& p_Out, uint64_t p_Value) {
    for (int i = 0; i < 8; ++i)
        p_Out.push_back(static_cast<uint8_t>(p_Value >> (8 * i)));
}

std::vector<uint8_t> Bytes(std::string_view p_Text) {
    return std::vector<uint8_t>(p_Text.begin(), p_Text.end());
}

// A fake BIN1 resource: header with a big-endian data size, then that much
// data and a trailing segment.
std::vector<uint8_t> FakeBin1(uint32_t p_DataSize, uint32_t p_Tail) {
    std::vector<uint8_t> s_Out = {'B', 'I', 'N', '1', 0, 8, 2, 0};
    s_Out.push_back(static_cast<uint8_t>(p_DataSize >> 24));
    s_Out.push_back(static_cast<uint8_t>(p_DataSize >> 16));
    s_Out.push_back(static_cast<uint8_t>(p_DataSize >> 8));
    s_Out.push_back(static_cast<uint8_t>(p_DataSize));
    s_Out.insert(s_Out.end(), 4, 0);

    for (uint32_t i = 0; i < p_DataSize + p_Tail; ++i)
        s_Out.push_back(static_cast<uint8_t>(i * 7));

    return s_Out;
}

// Two resources of a multi-resource package: a TEMP with a
// reference table (its blueprint and a template) and a TBLU without.
std::vector<pkg::PackageResource> TwoResources() {
    pkg::PackageResource s_Temp;
    s_Temp.hash = 0x00D1C948471CA87Full;
    s_Temp.type = "TEMP";
    s_Temp.data = FakeBin1(300, 40);
    s_Temp.memSize = 300;
    s_Temp.refs = {{0x1F, 0x00213F98DB592E9Eull}, {0x1F, 0x002325F864882245ull}, {0x5F, 0x00E9F09C3B030590ull}};

    pkg::PackageResource s_Tblu;
    s_Tblu.hash = 0x00B8E74F36928376ull;
    s_Tblu.type = "TBLU";
    s_Tblu.data = FakeBin1(20, 0);
    s_Tblu.memSize = 20;

    return {s_Temp, s_Tblu};
}

// Removes the directory at scope exit, so a failed REQUIRE leaves no files behind.
struct RemoveAllAtExit {
    std::filesystem::path path;

    ~RemoveAllAtExit() {
        std::error_code s_Error;
        std::filesystem::remove_all(path, s_Error);
    }
};

} // namespace

TEST_CASE("patch package: one resource without references keeps NoPenalty's exact layout") {
    const std::vector<uint8_t> s_Rpkg = fixtures::BuildPatchRpkg(0x0011D1E068124651ull, "JSON", "{\"a\":1}");

    // Header 20, index 20, info 24 (no reference table), then the payload.
    REQUIRE(s_Rpkg.size() == 64 + 1 + 7);
    CHECK(std::string_view(reinterpret_cast<const char*>(s_Rpkg.data()), 4) == "GKPR");
    CHECK(U32(s_Rpkg, 4) == 1);
    CHECK(U32(s_Rpkg, 8) == 20);
    CHECK(U32(s_Rpkg, 12) == 24);
    CHECK(U32(s_Rpkg, 16) == 0);
    CHECK(U64(s_Rpkg, 20) == 0x0011D1E068124651ull);
    CHECK(U64(s_Rpkg, 28) == 64);
    CHECK(U32(s_Rpkg, 36) == (0x80000000u | 8u));
    CHECK(std::string_view(reinterpret_cast<const char*>(&s_Rpkg[40]), 4) == "NOSJ");
    CHECK(U32(s_Rpkg, 44) == 0);
    CHECK(U32(s_Rpkg, 48) == 0);
    CHECK(U32(s_Rpkg, 52) == 7);
    CHECK(U32(s_Rpkg, 56) == pkg::kNoMemSize);
    CHECK(U32(s_Rpkg, 60) == pkg::kNoMemSize);
}

TEST_CASE("patch package: several resources with reference tables") {
    const std::vector<pkg::PackageResource> s_In = TwoResources();
    const std::vector<uint8_t> s_Rpkg = pkg::BuildPatchPackage(s_In);

    const uint32_t s_InfoSize = (24 + 4 + 9 * 3) + 24;
    CHECK(U32(s_Rpkg, 4) == 2);
    CHECK(U32(s_Rpkg, 8) == 40);
    CHECK(U32(s_Rpkg, 12) == s_InfoSize);
    CHECK(U32(s_Rpkg, 16) == 0);

    // Data offsets follow each other after the info table.
    const uint64_t s_First = U64(s_Rpkg, 28);
    const uint32_t s_FirstStored = U32(s_Rpkg, 36) & 0x3FFFFFFFu;
    CHECK(s_First == 20 + 40 + s_InfoSize);
    CHECK(U64(s_Rpkg, 48) == s_First + s_FirstStored);
    CHECK(U64(s_Rpkg, 48) + (U32(s_Rpkg, 56) & 0x3FFFFFFFu) == s_Rpkg.size());

    // The first info entry: type, ref table size, final size, memory sizes,
    // then the count with its format bits, the flags and the hashes.
    const size_t s_Info = 60;
    CHECK(std::string_view(reinterpret_cast<const char*>(&s_Rpkg[s_Info]), 4) == "PMET");
    CHECK(U32(s_Rpkg, s_Info + 4) == 4 + 9 * 3);
    CHECK(U32(s_Rpkg, s_Info + 12) == s_In[0].data.size());
    CHECK(U32(s_Rpkg, s_Info + 16) == 300);
    CHECK(U32(s_Rpkg, s_Info + 20) == pkg::kNoMemSize);
    CHECK(U32(s_Rpkg, s_Info + 24) == 0xC0000003u);
    CHECK(s_Rpkg[s_Info + 28] == 0x1F);
    CHECK(s_Rpkg[s_Info + 30] == 0x5F);
    CHECK(U64(s_Rpkg, s_Info + 31) == 0x00213F98DB592E9Eull);
    CHECK(U64(s_Rpkg, s_Info + 47) == 0x00E9F09C3B030590ull);

    const pkg::ParsedPackage s_Parsed = pkg::ParsePatchPackage(s_Rpkg);
    REQUIRE(s_Parsed.ok);
    CHECK(s_Parsed.version1);
    CHECK(s_Parsed.deletions.empty());
    REQUIRE(s_Parsed.resources.size() == 2);

    for (size_t i = 0; i < 2; ++i) {
        CHECK(s_Parsed.resources[i].hash == s_In[i].hash);
        CHECK(s_Parsed.resources[i].type == s_In[i].type);
        CHECK(s_Parsed.resources[i].data == s_In[i].data);
        CHECK(s_Parsed.resources[i].memSize == s_In[i].memSize);
        CHECK(s_Parsed.resources[i].vmemSize == s_In[i].vmemSize);
        CHECK(s_Parsed.resources[i].refs == s_In[i].refs);
    }

    // The header-only scan finds both.
    std::istringstream s_In1(std::string(s_Rpkg.begin(), s_Rpkg.end()));
    const pkg::RpkgScan s_Scan = pkg::ScanRpkg(s_In1, true, 0x00B8E74F36928376ull);
    CHECK(s_Scan.ok);
    CHECK(s_Scan.count == 2);
    CHECK(s_Scan.contains);
}

TEST_CASE("patch package: the parser rejects damaged packages") {
    const std::vector<uint8_t> s_Good = pkg::BuildPatchPackage(TwoResources());

    CHECK_FALSE(pkg::ParsePatchPackage({}).ok);
    CHECK_FALSE(pkg::ParsePatchPackage(Bytes("NOPE and more bytes here")).ok);

    // Cut anywhere: always an error, never a crash.
    for (size_t s_Size = 0; s_Size < s_Good.size(); s_Size += 7) {
        const std::vector<uint8_t> s_Cut(s_Good.begin(), s_Good.begin() + static_cast<ptrdiff_t>(s_Size));
        CHECK_FALSE(pkg::ParsePatchPackage(s_Cut).ok);
    }

    // A reference count that does not match the table size.
    std::vector<uint8_t> s_BadRefs = s_Good;
    s_BadRefs[60 + 24] = 4;
    CHECK(pkg::ParsePatchPackage(s_BadRefs).error == "reference table size does not match its count");

    // A wrong final size: the data no longer decodes to it.
    std::vector<uint8_t> s_BadFinal = s_Good;
    s_BadFinal[60 + 12] ^= 1;
    CHECK_FALSE(pkg::ParsePatchPackage(s_BadFinal).ok);

    // A payload byte changed decodes to other data (still a valid block).
    std::vector<uint8_t> s_Changed = s_Good;
    s_Changed.back() ^= 0xFF;
    const pkg::ParsedPackage s_Parsed = pkg::ParsePatchPackage(s_Changed);
    REQUIRE(s_Parsed.ok);
    CHECK(s_Parsed.resources[1].data != TwoResources()[1].data);
}

TEST_CASE("patch package: the parser reads a version-2 header with deletions and stored data") {
    // 2KPR, 9 header bytes, 1 resource, index 20, info 24, 1 deletion; the
    // data is neither compressed nor ciphered (stored size 0).
    std::vector<uint8_t> s_Rpkg = {'2', 'K', 'P', 'R', 1, 0, 0, 0, 0, 0, 0, 0, 0};
    Put32(s_Rpkg, 1);
    Put32(s_Rpkg, 20);
    Put32(s_Rpkg, 24);
    Put32(s_Rpkg, 1);
    Put64(s_Rpkg, 0x0033);
    const uint64_t s_Data = s_Rpkg.size() + 20 + 24;
    Put64(s_Rpkg, 0x0044);
    Put64(s_Rpkg, s_Data);
    Put32(s_Rpkg, 0);
    s_Rpkg.insert(s_Rpkg.end(), {'N', 'O', 'S', 'J'});
    Put32(s_Rpkg, 0);
    Put32(s_Rpkg, 0);
    Put32(s_Rpkg, 3);
    Put32(s_Rpkg, pkg::kNoMemSize);
    Put32(s_Rpkg, pkg::kNoMemSize);
    s_Rpkg.insert(s_Rpkg.end(), {'a', 'b', 'c'});

    const pkg::ParsedPackage s_Parsed = pkg::ParsePatchPackage(s_Rpkg);
    REQUIRE(s_Parsed.ok);
    CHECK_FALSE(s_Parsed.version1);
    CHECK(s_Parsed.deletions == std::vector<uint64_t> {0x0033});
    REQUIRE(s_Parsed.resources.size() == 1);
    CHECK(s_Parsed.resources[0].hash == 0x0044);
    CHECK(s_Parsed.resources[0].type == "JSON");
    CHECK(s_Parsed.resources[0].data == Bytes("abc"));

    // Not version 1 and has a deletion: never the mod's.
    const std::array<uint64_t, 1> s_Hash {0x0044};
    CHECK_FALSE(pkg::HoldsOnly(s_Parsed, s_Hash, {}));
}

TEST_CASE("patch package: HoldsOnly recognizes the mod's own packages") {
    const std::vector<pkg::PackageResource> s_Resources = TwoResources();
    const std::vector<uint8_t> s_Wanted = pkg::BuildPatchPackage(s_Resources);
    const std::array<uint64_t, 2> s_Own {s_Resources[0].hash, s_Resources[1].hash};
    const auto s_Ours = [](const std::vector<uint8_t>& p_File, std::span<const uint64_t> p_Own,
                           std::span<const uint64_t> p_Former = {}) {
        return pkg::HoldsOnly(pkg::ParsePatchPackage(p_File), p_Own, p_Former);
    };

    // The mod's, and a stale copy of it: the same hashes, other data.
    std::vector<pkg::PackageResource> s_Old = s_Resources;
    s_Old[0].data = FakeBin1(100, 0);
    CHECK(s_Ours(s_Wanted, s_Own));
    CHECK(s_Ours(pkg::BuildPatchPackage(s_Old), s_Own));

    // Someone else's: another hash set, or not a package.
    CHECK_FALSE(s_Ours(fixtures::BuildPatchRpkg(0x1234, "TEMP", "x"), s_Own));
    CHECK_FALSE(s_Ours(Bytes("not a package"), s_Own));

    // An earlier build's package (a former hash, or only some of the hashes).
    const std::vector<uint8_t> s_Former = fixtures::BuildPatchRpkg(0x00D1C948471CA87Full, "TEMP", "x");
    const std::array<uint64_t, 1> s_FormerHashes {0x00D1C948471CA87Full};
    const std::array<uint64_t, 1> s_NewOwn {0x00AAAAAAAAAAAAAAull};
    CHECK_FALSE(s_Ours(s_Former, s_NewOwn));
    CHECK(s_Ours(s_Former, s_NewOwn, s_FormerHashes));
    CHECK(s_Ours(pkg::BuildPatchPackage(std::span(s_Resources).first(1)), s_Own));

    // Ours plus a hash we never had: someone else's.
    std::vector<pkg::PackageResource> s_Mixed = s_Resources;
    s_Mixed.push_back(s_Resources[0]);
    s_Mixed.back().hash = 0x5555;
    CHECK_FALSE(s_Ours(pkg::BuildPatchPackage(s_Mixed), s_Own, s_FormerHashes));

    // The same hash twice, or an empty package: not a package the mod writes.
    const std::vector<pkg::PackageResource> s_Twice = {s_Resources[0], s_Resources[0]};
    CHECK_FALSE(s_Ours(pkg::BuildPatchPackage(s_Twice), s_Own));
    CHECK_FALSE(s_Ours(pkg::BuildPatchPackage({}), s_Own));
}

TEST_CASE("patch package: only the mod's partition is raised, and only when nothing else would mount") {
    using Outcome = pkg::RaiseDecision::Outcome;
    const std::vector<int> s_Deck {1, 2, 3, 4, 300};
    const std::vector<int> s_Stray {1, 2, 3, 4, 120};

    // Partition 0 at level 4: raised to 290 (patch300 stays out).
    pkg::RaiseDecision s_Raise = pkg::DecideRaise(0, 4, 0, 290, s_Deck, false);
    CHECK(s_Raise.outcome == Outcome::Raised);
    CHECK(s_Raise.level == 290);

    // Other partitions are untouched.
    s_Raise = pkg::DecideRaise(26, 4, 0, 290, s_Deck, false);
    CHECK(s_Raise.outcome == Outcome::NotOurs);
    CHECK(s_Raise.level == 4);

    // Not installed: never raised.
    s_Raise = pkg::DecideRaise(0, 4, 0, 0, s_Deck, false);
    CHECK(s_Raise.outcome == Outcome::NotOurs);
    CHECK(s_Raise.level == 4);

    // MaxPatchLevel raises it itself.
    s_Raise = pkg::DecideRaise(0, 4, 0, 290, s_Deck, true);
    CHECK(s_Raise.outcome == Outcome::MaxPatchLevel);
    CHECK(s_Raise.level == 4);

    // Already at or above the target.
    s_Raise = pkg::DecideRaise(0, 1000, 0, 290, s_Deck, false);
    CHECK(s_Raise.outcome == Outcome::AlreadyReaches);
    CHECK(s_Raise.level == 1000);

    // A stray patch between 4 and 290 would also mount: refused.
    s_Raise = pkg::DecideRaise(0, 4, 0, 290, s_Stray, false);
    CHECK(s_Raise.outcome == Outcome::WouldUnlock);
    CHECK(s_Raise.level == 4);
    CHECK(s_Raise.unlocked == std::vector<int> {120});
}

TEST_CASE("patch package: chunk patch numbers and package names") {
    CHECK(pkg::ChunkPatchNumber(26, "chunk26patch4.rpkg") == 4);
    CHECK(pkg::ChunkPatchNumber(26, "CHUNK26PATCH290.RPKG") == 290);
    CHECK_FALSE(pkg::ChunkPatchNumber(26, "chunk2patch4.rpkg").has_value());
    CHECK_FALSE(pkg::ChunkPatchNumber(2, "chunk26patch4.rpkg").has_value());
    CHECK_FALSE(pkg::ChunkPatchNumber(26, "chunk26.rpkg").has_value());
    CHECK_FALSE(pkg::ChunkPatchNumber(26, "chunk26patch290.rpkg.tmp").has_value());
    CHECK(pkg::ChunkPatchNumber(0, "chunk0patch2.rpkg") == 2);

    CHECK(pkg::PackageNameEndsWith("../runtime//chunk26patch290.rpkg", "chunk26patch290.rpkg"));
    CHECK(pkg::PackageNameEndsWith("../Runtime//CHUNK26PATCH290.RPKG", "chunk26patch290.rpkg"));
    CHECK_FALSE(pkg::PackageNameEndsWith("../runtime//chunk26patch4.rpkg", "chunk26patch290.rpkg"));
    CHECK_FALSE(pkg::PackageNameEndsWith("rpkg", "chunk26patch290.rpkg"));
}

TEST_CASE("patch package: atomic write and bounded read") {
    namespace fs = std::filesystem;
    const fs::path s_Dir = fs::temp_directory_path() / "np_patch_package_test";
    fs::remove_all(s_Dir);
    fs::create_directories(s_Dir);
    const RemoveAllAtExit s_Cleanup {s_Dir};
    const fs::path s_File = s_Dir / "chunk26patch290.rpkg";
    const std::vector<uint8_t> s_Data = pkg::BuildPatchPackage(TwoResources());

    std::string s_Error;
    REQUIRE(pkg::WriteFileAtomically(s_File, s_Data, &s_Error));
    CHECK_FALSE(fs::exists(s_Dir / "chunk26patch290.rpkg.tmp"));

    bool s_Ok = false;
    CHECK(pkg::ReadFileBytes(s_File, &s_Ok) == s_Data);
    CHECK(s_Ok);
    CHECK(pkg::ReadFileBytes(s_File, &s_Ok, s_Data.size() - 1).empty());
    CHECK_FALSE(s_Ok);
    pkg::ReadFileBytes(s_Dir / "missing.rpkg", &s_Ok);
    CHECK_FALSE(s_Ok);

    // A write into a folder that does not exist fails cleanly.
    CHECK_FALSE(pkg::WriteFileAtomically(s_Dir / "no" / "x.rpkg", s_Data, &s_Error));
    CHECK_FALSE(s_Error.empty());
}

TEST_CASE("patch package: a resource type that is not 4 characters is rejected") {
    CHECK(fixtures::BuildPatchRpkg(1, "JSO", "{}").empty());
    CHECK(fixtures::BuildPatchRpkg(1, "JSONX", "{}").empty());
    CHECK(fixtures::BuildPatchRpkg(1, "", "{}").empty());
    CHECK_FALSE(fixtures::BuildPatchRpkg(1, "JSON", "{}").empty());

    // One bad resource among good ones rejects the whole package.
    std::vector<pkg::PackageResource> s_Resources = TwoResources();
    s_Resources[1].type = "TBL";
    CHECK(pkg::BuildPatchPackage(s_Resources).empty());
}

TEST_CASE("patch package: LZ4 decode of matches and overlapping copies") {
    // "abcabcabcX": literals "abc", match distance 3 length 6 (overlaps its
    // own output), then literal "X".
    const std::vector<uint8_t> s_Block {0x32, 'a', 'b', 'c', 0x03, 0x00, 0x10, 'X'};
    CHECK(pkg::Lz4Decode(s_Block, 10) == std::optional<std::string>("abcabcabcX"));

    // A run: one literal 'z', match distance 1 length 4 + 15 + 3 = 22.
    const std::vector<uint8_t> s_Run {0x1F, 'z', 0x01, 0x00, 0x03};
    CHECK(pkg::Lz4Decode(s_Run, 23) == std::optional<std::string>(std::string(23, 'z')));

    // A match that ends the block (no trailing literals).
    const std::vector<uint8_t> s_EndsInMatch {0x20, 'a', 'b', 0x02, 0x00};
    CHECK(pkg::Lz4Decode(s_EndsInMatch, 6) == std::optional<std::string>("ababab"));

    // An extended literal length: 15 + 5 = 20 literals.
    std::vector<uint8_t> s_Long {0xF0, 0x05};
    s_Long.insert(s_Long.end(), 20, 'q');
    CHECK(pkg::Lz4Decode(s_Long, 20) == std::optional<std::string>(std::string(20, 'q')));
}

TEST_CASE("patch package: LZ4 decode rejects malformed blocks") {
    // Distance 0.
    const std::vector<uint8_t> s_Zero {0x32, 'a', 'b', 'c', 0x00, 0x00, 0x10, 'X'};
    CHECK_FALSE(pkg::Lz4Decode(s_Zero, 10).has_value());

    // Distance past the start of the output.
    const std::vector<uint8_t> s_Past {0x32, 'a', 'b', 'c', 0x04, 0x00, 0x10, 'X'};
    CHECK_FALSE(pkg::Lz4Decode(s_Past, 10).has_value());

    // A truncated literal length extension (every byte 255, no end).
    const std::vector<uint8_t> s_TruncatedLiterals {0xF0, 0xFF, 0xFF};
    CHECK_FALSE(pkg::Lz4Decode(s_TruncatedLiterals, 600).has_value());

    // A truncated match length extension.
    const std::vector<uint8_t> s_TruncatedMatch {0x1F, 'z', 0x01, 0x00, 0xFF};
    CHECK_FALSE(pkg::Lz4Decode(s_TruncatedMatch, 300).has_value());

    // A truncated distance.
    const std::vector<uint8_t> s_TruncatedDistance {0x10, 'a', 0x01};
    CHECK_FALSE(pkg::Lz4Decode(s_TruncatedDistance, 5).has_value());

    // Literals running past the block, and a wrong final size.
    const std::vector<uint8_t> s_Short {0x50, 'a', 'b'};
    CHECK_FALSE(pkg::Lz4Decode(s_Short, 5).has_value());
    const std::vector<uint8_t> s_Block {0x32, 'a', 'b', 'c', 0x03, 0x00, 0x10, 'X'};
    CHECK_FALSE(pkg::Lz4Decode(s_Block, 9).has_value());
    CHECK_FALSE(pkg::Lz4Decode(s_Block, 11).has_value());
}

TEST_CASE("patch package: LZ4 decode rejects a size the block could not produce") {
    const std::vector<uint8_t> s_Block {0x32, 'a', 'b', 'c', 0x03, 0x00, 0x10, 'X'};
    // Without the bound these would reserve gigabytes (or throw length_error).
    std::optional<std::string> s_Out;
    CHECK_NOTHROW(s_Out = pkg::Lz4Decode(s_Block, 0xFFFFFFFFu));
    CHECK_FALSE(s_Out.has_value());
    CHECK_NOTHROW(s_Out = pkg::Lz4Decode(s_Block, static_cast<size_t>(-1)));
    CHECK_FALSE(s_Out.has_value());
    CHECK_NOTHROW(s_Out = pkg::Lz4Decode({}, 17));
    CHECK_FALSE(s_Out.has_value());
}

TEST_CASE("patch package: an LZ4 block of n bytes may claim at most 255 n + 16 bytes") {
    // A block of n bytes may claim up to 255*n+16 bytes: that size reaches
    // decoding (rejected there only because this block decodes to 10 bytes);
    // one more is rejected by the bound.
    const std::vector<uint8_t> s_Block {0x32, 'a', 'b', 'c', 0x03, 0x00, 0x10, 'X'};
    const size_t n = s_Block.size();
    CHECK(pkg::Lz4SizeWithinBound(n, 255 * n + 16));
    CHECK_FALSE(pkg::Lz4SizeWithinBound(n, 255 * n + 17));
    CHECK(pkg::Lz4SizeWithinBound(0, 16));
    CHECK_FALSE(pkg::Lz4SizeWithinBound(0, 17));

    std::optional<std::string> s_Out;
    CHECK_NOTHROW(s_Out = pkg::Lz4Decode(s_Block, 255 * n + 16));
    CHECK_FALSE(s_Out.has_value());
    CHECK_NOTHROW(s_Out = pkg::Lz4Decode(s_Block, 255 * n + 17));
    CHECK_FALSE(s_Out.has_value());
}
