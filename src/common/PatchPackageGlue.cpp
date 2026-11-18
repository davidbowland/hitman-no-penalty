#include "PatchPackageGlue.h"

#include "Guard.h"

#include <Globals.h>

#include <Glacier/ZResource.h>
#include <Glacier/ZResourceID.h>
#include <Glacier/ZString.h>

#include <algorithm>
#include <cstring>
#include <iterator>
#include <string>
#include <string_view>

namespace pkg {

namespace {

void CopyName(const ZString& p_Name, char* p_Out, size_t p_Size) {
    const std::string_view s_Name = p_Name.ToStringView();
    const size_t s_Length = std::min(s_Name.size(), p_Size - 1);
    std::memcpy(p_Out, s_Name.data(), s_Length);
    p_Out[s_Length] = '\0';
}

struct ResourceChainArgs {
    uint64_t rid;
    ResourceChainOut* out;
};

__declspec(noinline) void ResourceChainOf(ResourceChainArgs* p_Args) {
    ZResourceContainer* s_Container = Globals::ResourceContainer ? *Globals::ResourceContainer : nullptr;

    if (!s_Container)
        return;

    p_Args->out->container = true;
    p_Args->out->packages = s_Container->m_MountedPackages.size();

    const ZRuntimeResourceID s_Rid(p_Args->rid);
    int s_Index = -1;
    const auto s_It = s_Container->m_indices.find(s_Rid);

    if (s_It != s_Container->m_indices.end()) {
        s_Index = s_It->second.val;
    }
    else {
        const size_t s_Count = s_Container->m_resources.size();

        for (size_t i = 0; i < s_Count; ++i) {
            if (s_Container->m_resources[i].rid.GetID() == p_Args->rid) {
                s_Index = static_cast<int>(i);
                p_Args->out->byScan = true;
                break;
            }
        }
    }

    if (s_Index < 0)
        return;

    p_Args->out->found = true;

    while (s_Index >= 0 && static_cast<size_t>(s_Index) < s_Container->m_resources.size() &&
           p_Args->out->hops < static_cast<int>(std::size(p_Args->out->hop))) {
        const ZResourceContainer::SResourceInfo& s_Info = s_Container->m_resources[s_Index];
        ResourceHop& s_Hop = p_Args->out->hop[p_Args->out->hops++];
        s_Hop.index = s_Index;
        s_Hop.packageId = static_cast<int>(s_Info.packageId);
        s_Hop.status = s_Info.status;
        s_Hop.dataSize = s_Info.dataSize;
        s_Hop.package[0] = '\0';

        // The name is looked up by the unsigned byte, so ids past 127 resolve; only 0xFF (-1) means no package.
        const uint8_t s_PackageByte = static_cast<uint8_t>(s_Info.packageId);

        if (s_PackageByte != 0xFF && s_PackageByte < s_Container->m_MountedPackages.size())
            CopyName(s_Container->m_MountedPackages[s_PackageByte], s_Hop.package, sizeof(s_Hop.package));

        const int s_Next = s_Info.nextNewestIndex.val;

        if (s_Next == s_Index)
            break;

        s_Index = s_Next;
    }
}

} // namespace

std::filesystem::path RuntimeFolder() {
    std::wstring s_Exe(32768, L'\0');
    const DWORD s_Length = GetModuleFileNameW(nullptr, s_Exe.data(), static_cast<DWORD>(s_Exe.size()));

    // 0: failed; the whole buffer: the path was cut short.
    if (s_Length == 0 || s_Length >= s_Exe.size())
        return {};

    s_Exe.resize(s_Length);
    return std::filesystem::path(s_Exe).parent_path().parent_path() / "Runtime";
}

DWORD SafeResourceChain(uint64_t p_Rid, ResourceChainOut* p_Out) {
    ResourceChainArgs s_Args {p_Rid, p_Out};
    return np::Guarded<&ResourceChainOf>(&s_Args);
}

const char* ResourceStatusName(int p_Status) {
    switch (p_Status) {
        case RESOURCE_STATUS_UNKNOWN: return "unknown";
        case RESOURCE_STATUS_LOADING: return "loading";
        case RESOURCE_STATUS_INSTALLING: return "installing";
        case RESOURCE_STATUS_FAILED: return "failed";
        case RESOURCE_STATUS_VALID: return "valid";
    }

    return "?";
}

} // namespace pkg
