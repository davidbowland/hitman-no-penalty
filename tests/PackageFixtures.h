#pragma once

#include "PatchPackage.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fixtures {

// pkg::BuildPatchPackage of one resource of type p_Type (4 characters, e.g.
// "JSON"), no references and memory sizes pkg::kNoMemSize. Empty when p_Type
// is not 4 characters.
inline std::vector<uint8_t> BuildPatchRpkg(uint64_t p_Hash, std::string_view p_Type, std::string_view p_Data) {
    pkg::PackageResource s_Resource;
    s_Resource.hash = p_Hash;
    s_Resource.type = std::string(p_Type);
    s_Resource.data.assign(p_Data.begin(), p_Data.end());
    return pkg::BuildPatchPackage(std::span<const pkg::PackageResource>(&s_Resource, 1));
}

} // namespace fixtures
