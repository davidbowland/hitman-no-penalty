#include "QuickStart.h"

#include "DialogText.h"

namespace np {

namespace {

constexpr std::string_view kTileAccept =
    R"j("accept":[{"link":{"page":"gamemode_evergreen","args":{"locationId":"LOCATION_PARENT_SNUG"}}}])j";

// The game's own auto-start (hub_page.json, application option
// AutoStartContractId): open the planning page for the contract and press
// its Play once the page is open.
constexpr std::string_view kSafehouseAccept =
    R"j("accept":[{"set-menu-context":{"value":{"onpageopened":{"set-selected":{"target":"PLANNING_BUTTON_PLAY"},)j"
    R"j("trigger-input":{"action":"accept"}}}},"link":{"page":"planning","args":{"url":"planning","args":)j"
    R"j({"contractid":"f8ec92c2-4fa2-471e-ae08-545480c746ee"},"contractid":"f8ec92c2-4fa2-471e-ae08-545480c746ee"}}}])j";

// An earlier version's action (start-contract by id, no planning page). Still
// recognized in an existing package, so it is replaced.
constexpr std::string_view kEarlierSafehouseAccept =
    R"j("accept":[{"start-contract":{"contractid":"f8ec92c2-4fa2-471e-ae08-545480c746ee"}}])j";

constexpr std::string_view kDashboardPath = "hub/dashboard/dashboard.json";

size_t Count(std::string_view p_Text, std::string_view p_Needle) {
    size_t s_Count = 0;

    for (size_t s_At = p_Text.find(p_Needle); s_At != std::string_view::npos; s_At = p_Text.find(p_Needle, s_At + 1))
        ++s_Count;

    return s_Count;
}

} // namespace

uint64_t Fnv1a64(std::string_view p_Data) {
    uint64_t s_Hash = 0xCBF29CE484222325ull;

    for (const char c : p_Data) {
        s_Hash ^= static_cast<uint8_t>(c);
        s_Hash *= 0x100000001B3ull;
    }

    return s_Hash;
}

bool IsVanillaDashboard(std::string_view p_Text) {
    return p_Text.size() == kVanillaDashboardSize && Fnv1a64(p_Text) == kVanillaDashboardFnv;
}

std::string_view SafehouseStartAccept() {
    return kSafehouseAccept;
}

std::string_view SafehouseStartAction() {
    constexpr std::string_view kOpen = R"("accept":[)";
    static_assert(kSafehouseAccept.starts_with(kOpen) && kSafehouseAccept.ends_with(']'));
    return kSafehouseAccept.substr(kOpen.size(), kSafehouseAccept.size() - kOpen.size() - 1);
}

std::optional<std::string> PatchDashboardJson(std::string_view p_Text) {
    if (Count(p_Text, kTileAccept) != static_cast<size_t>(kFreelancerTiles) ||
        p_Text.find(kSafehouseAccept) != std::string_view::npos)
        return std::nullopt;

    std::string s_Out;
    s_Out.reserve(p_Text.size() + kFreelancerTiles * (kSafehouseAccept.size() + 1));
    size_t s_From = 0;

    for (size_t s_At = p_Text.find(kTileAccept); s_At != std::string_view::npos;
         s_At = p_Text.find(kTileAccept, s_From)) {
        s_Out.append(p_Text.substr(s_From, s_At - s_From));
        s_Out.append(kSafehouseAccept);
        s_From = s_At + kTileAccept.size();
    }

    s_Out.append(p_Text.substr(s_From));
    return s_Out;
}

MenuSource DecideMenuSource(std::span<const PatchScan> p_Scans, int p_OwnPatch, std::string_view p_Name) {
    MenuSource s_Out;
    const NewestHolder s_Holder = FindNewestHolder(p_Scans, p_OwnPatch);

    if (s_Holder.unreadable > s_Holder.patch) {
        s_Out.reason = "chunk0patch" + std::to_string(s_Holder.unreadable) + ".rpkg could not be read (" +
                       s_Holder.unreadableError + "), so whether it changes " + std::string(p_Name) + " is unknown";
        return s_Out;
    }

    if (s_Holder.patch < 0) {
        s_Out.reason = "no chunk0 patch package holds " + std::string(p_Name) +
                       "; the game files differ from what the mod was built against";
        return s_Out;
    }

    if (s_Holder.deletes) {
        s_Out.reason = "chunk0patch" + std::to_string(s_Holder.patch) + ".rpkg deletes " + std::string(p_Name) +
                       " (a game update changed the menus; the mod needs an update)";
        return s_Out;
    }

    s_Out.ok = true;
    s_Out.patch = s_Holder.patch;
    return s_Out;
}

bool IsOwnMenuRpkg(std::span<const uint8_t> p_File) {
    // Larger than any version of the mod's menu package.
    if (p_File.size() > (1u << 20))
        return false;

    const pkg::ParsedPackage s_Parsed = pkg::ParsePatchPackage(p_File, true);

    if (!pkg::HoldsOnly(s_Parsed, kOwnMenuHashes, {}))
        return false;

    for (const pkg::PackageResource& s_Resource : s_Parsed.resources) {
        const std::string_view s_Data(reinterpret_cast<const char*>(s_Resource.data.data()), s_Resource.data.size());
        const bool s_IsText = s_Resource.hash == kDialogTextHash;

        if (s_Resource.type != (s_IsText ? "LOCR" : "JSON"))
            return false;

        const bool s_Marked = s_IsText ? IsPatchedDialogText(s_Data)
                              : s_Resource.hash == kRestartJsonHash
                                  ? s_Data.find(FreelancerRestartClause()) != std::string_view::npos
                                  : s_Data.find(kSafehouseAccept) != std::string_view::npos ||
                                        s_Data.find(kEarlierSafehouseAccept) != std::string_view::npos;

        if (!s_Marked)
            return false;
    }

    return true;
}

std::vector<uint8_t> MenuPackage(std::span<const MenuFile> p_Files) {
    std::vector<pkg::PackageResource> s_Resources;

    for (const MenuFile& s_File : p_Files) {
        pkg::PackageResource s_Resource;
        s_Resource.hash = s_File.hash;
        s_Resource.type = s_File.type;
        s_Resource.data.assign(s_File.data.begin(), s_File.data.end());
        s_Resources.push_back(std::move(s_Resource));
    }

    return pkg::BuildPatchPackage(s_Resources);
}

bool MentionsDashboardJson(std::string_view p_Text) {
    return p_Text.find(kDashboardPath) != std::string_view::npos;
}

} // namespace np
