#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <istream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Patch packages (rpkg files): NoPenalty's packages in the game's Runtime folder
// (chunk0patch290.rpkg and chunk0patch291.rpkg) and the checks around them.
// Everything here is pure (no engine calls, no platform calls);
// PatchPackageGlue.h has the engine parts.
//
// Package layout (version 1, magic GKPR, as the mod writes it):
//   header:  "GKPR" | resource count u32 | index size u32 | info size u32 | deletion count u32 (patch packages)
//            [version 2 (2KPR) has 9 more bytes after the magic]
//   index:   per resource: hash u64 | data offset u64 | stored size u32 (bit 31: XOR-ciphered; low 30 bits:
//            compressed size, 0 = stored uncompressed)
//   info:    per resource: type[4] (reversed) | reference table size u32 | 0 u32 | final size u32 |
//            memory size u32 | video memory size u32 | reference table
//   refs:    count u32 (0xC0000000 | n) | n flag bytes | n hashes u64
//   data:    each resource's stored bytes, in index order
namespace pkg {

// The memory sizes the game's JSON resources carry (and NoPenalty's packages).
inline constexpr uint32_t kNoMemSize = 0xFFFFFFFFu;

// The reference flags most of the game's brick references carry (0x1F: no
// language, type bits 0).
inline constexpr uint8_t kRefFlagsNormal = 0x1F;

struct PackageRef {
    uint8_t flags = kRefFlagsNormal;
    uint64_t hash = 0;

    bool operator==(const PackageRef&) const = default;
};

// One resource of a package, decoded (data is the final, uncompressed bytes).
struct PackageResource {
    uint64_t hash = 0;
    std::string type; // 4 characters, e.g. "TEMP"
    std::vector<uint8_t> data;
    uint32_t memSize = kNoMemSize; // for TEMP/TBLU: the BIN1 header's data size
    uint32_t vmemSize = kNoMemSize;
    std::vector<PackageRef> refs;
};

// An LZ4 block holding p_Data as one literal run (a valid block the LZ4
// decoder expands back to p_Data).
std::vector<uint8_t> Lz4LiteralBlock(std::string_view p_Data);
std::vector<uint8_t> Lz4LiteralBlock(std::span<const uint8_t> p_Data);

// Applies (or removes: it is its own inverse) the rpkg resource XOR cipher.
void XorRpkgData(std::span<uint8_t> p_Data);

// Whether a block of p_BlockSize bytes could decode to p_Size bytes at all:
// each input byte yields at most 255 output bytes, plus 16 per block.
// Lz4Decode rejects a larger p_Size before decoding.
bool Lz4SizeWithinBound(size_t p_BlockSize, size_t p_Size);

// Decodes an LZ4 block (literals and matches) of known decoded size; empty
// when it is malformed or does not decode to exactly p_Size bytes.
std::optional<std::string> Lz4Decode(std::span<const uint8_t> p_Block, size_t p_Size);

// A version-1 patch package (magic GKPR, no deletions) holding p_Resources in
// order: each one's data LZ4-compressed (one literal run) and XOR-ciphered,
// with its type, sizes and reference table. Empty when a resource's type is
// not exactly 4 characters.
std::vector<uint8_t> BuildPatchPackage(std::span<const PackageResource> p_Resources);

// A whole package, parsed and every resource decoded.
struct ParsedPackage {
    bool ok = false;
    std::string error;     // why not, when !ok
    bool version1 = false; // GKPR (mod tools); false: 2KPR (the game's own)
    std::vector<uint64_t> deletions;
    std::vector<PackageResource> resources;
};

// Parses p_File (a patch package when p_IsPatch: it has a deletion list).
// Fails on any inconsistency: sizes, offsets outside the file, a reference
// table whose size is not 4 + 9 n, data that does not decode to its final
// size.
ParsedPackage ParsePatchPackage(std::span<const uint8_t> p_File, bool p_IsPatch = true);

// One resource read out of a package file.
struct ResourceRead {
    bool ok = false;
    std::string error;
    std::string type; // 4 characters, e.g. "JSON"
    std::string data; // decoded (XOR removed, LZ4 decompressed)
};

// Reads p_Hash from a package (version 1 or 2 header; a patch package when
// p_IsPatch): finds it in the index, walks the info table to its final size
// and type, reads its stored bytes and decodes them. Fails when the hash is
// not there, its final size exceeds p_MaxSize, or anything is inconsistent.
ResourceRead ReadRpkgResource(std::istream& p_In, bool p_IsPatch, uint64_t p_Hash, size_t p_MaxSize);

// What a package's header and resource index say about one resource.
struct RpkgScan {
    bool ok = false;    // the header and index were read
    std::string error;  // why not, when !ok
    uint32_t count = 0; // resources in the package
    bool contains = false;
    bool deletes = false; // in the patch deletion list
};

// Reads a package's header, deletion list (patch packages only) and resource
// index from p_In (positioned at the start) and looks for p_Hash. Version 1
// (GKPR) and 2 (2KPR) headers. Never reads resource data.
RpkgScan ScanRpkg(std::istream& p_In, bool p_IsPatch, uint64_t p_Hash);

// The patch number of a patch package file name of chunk p_Chunk, any case
// (ChunkPatchNumber(26, "chunk26patch4.rpkg") -> 4), or empty for any other
// name.
std::optional<int> ChunkPatchNumber(int p_Chunk, std::string_view p_FileName);

// The other patch packages raising a partition's patch level from p_Original
// to p_Target would newly mount (p_Original < n < p_Target), in the order
// given. The mod refuses the raise when there is any.
std::vector<int> PatchesUnlockedByRaise(std::span<const int> p_Numbers, int p_Original, int p_Target);

// The ini text has the section (any case; "[name]" alone on a line, spaces
// around it allowed), e.g. [maxpatchlevel] in mods.ini when the SDK's
// MaxPatchLevel mod is enabled.
bool IniHasSection(std::string_view p_Ini, std::string_view p_Section);

// p_Package (a mounted package's name, e.g. "../runtime//chunk0patch290.rpkg")
// ends with p_FileName, any case.
bool PackageNameEndsWith(std::string_view p_Package, std::string_view p_FileName);

// p_Parsed is a version-1 package with no deletions holding at least one
// resource, each once, every one of them in p_Own or p_Former.
bool HoldsOnly(const ParsedPackage& p_Parsed, std::span<const uint64_t> p_Own, std::span<const uint64_t> p_Former);

// The partition detour's decision for one partition.
struct RaiseDecision {
    enum class Outcome : uint8_t {
        NotOurs,        // another partition (or no package of the mod's is installed): never raised
        AlreadyReaches, // the partition's own level already mounts the mod's packages
        MaxPatchLevel,  // not raised: MaxPatchLevel is enabled and raises every partition itself
        WouldUnlock,    // not raised: the raise would also mount the patches in unlocked
        Raised,         // raised to the mod's highest patch number
    };

    Outcome outcome = Outcome::NotOurs;
    int32_t level = 0;         // the level to create it with (the original when not raised)
    std::vector<int> unlocked; // WouldUnlock: the other patches a raise would mount
};

// Whether partition p_Index, created at p_Level, is raised to the mod's highest
// patch number p_Target (0 when no package of the mod's is installed).
RaiseDecision DecideRaise(int32_t p_Index, int32_t p_Level, int32_t p_OwnIndex, int p_Target,
                          std::span<const int> p_OtherPatches, bool p_MaxPatchLevel);

// The file's bytes; *p_Ok false when it cannot be opened, or is larger than
// p_MaxSize (then nothing is returned).
std::vector<uint8_t> ReadFileBytes(const std::filesystem::path& p_Path, bool* p_Ok, size_t p_MaxSize = size_t(1) << 30);

// Writes through a temporary file renamed over the target, so a failed write
// never leaves a cut package for the game to mount; the temporary file is
// removed on any failure.
bool WriteFileAtomically(const std::filesystem::path& p_Path, const std::vector<uint8_t>& p_Data, std::string* p_Error);

} // namespace pkg
