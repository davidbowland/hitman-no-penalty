#include "SafehouseExit.h"

#include "EntityIds.h"
#include "QuickStart.h"

#include <algorithm>
#include <array>

namespace np {

namespace {

constexpr std::string_view kConditionPrefix = R"({"$if":{"$condition":)";
constexpr std::string_view kConditionEnd = "}}";

// The page pin Exit to Main Menu fires in Freelancer. The game's replan.json has none.
constexpr std::string_view kExitPin = R"("fire-page-pin":{"name":"ExitEvergreen"})";

// The menu item, up to and after the action it queues for the hub. The dialog's
// text is Exit to Main Menu's own (ExitPromptGlue.cpp rewords it). "onbutton" has
// one entry, for Confirm: queue the action, then what exit.json does for
// Freelancer.
constexpr std::string_view kItemHead =
    R"j({"view":"menu3.basic.ListElementSmall","data":{"showningame":"$isingame","title":"Exit to Safehouse",)j"
    R"j("icon":"exit"},"actions":{"accept":{"show-modal":{"config":{"view":"menu3.modal.ModalDialogGeneric",)j"
    R"j("buttons":["$loc UI_DIALOG_CONFIRM",{"label":"$loc UI_DIALOG_CANCEL","type":"cancel"}],)j"
    R"j("data":{"title":"Exit to Safehouse","description":"$loc UI_DIALOG_EVERGREEN_ABORT_DESCRIPTION"}},)j"
    R"j("onbutton":[[{"set-persistent-context":{"target":"hub","actions":[)j";
constexpr std::string_view kItemTail =
    R"j(]}},{"busystate":{"blockinputs":true,"pausegame":false,"state":"eBusyState_Loading",)j"
    R"j("custommessage":"$loc UI_DIALOG_LOADING"},"exit-to-main-menu":{"skiptransitionhandling":true},)j"
    R"j("fire-page-pin":{"name":"ExitEvergreen"}}]]}}}})j";

constexpr std::string_view kReplanPath = "pausemenu/replan.json";

} // namespace

bool IsVanillaReplan(std::string_view p_Text) {
    return p_Text.size() == kVanillaReplanSize && Fnv1a64(p_Text) == kVanillaReplanFnv;
}

std::optional<std::string> PatchReplanJson(std::string_view p_Text) {
    if (!p_Text.starts_with(kConditionPrefix) || !p_Text.ends_with(kConditionEnd) ||
        p_Text.find(kExitPin) != std::string_view::npos)
        return std::nullopt;

    std::string s_Out(p_Text.substr(0, p_Text.size() - kConditionEnd.size()));
    s_Out += R"(,"$else":{"$if":{"$condition":)";
    s_Out += FreelancerRestartClause();
    s_Out += R"(,"$then":)";
    s_Out += kItemHead;
    s_Out += SafehouseStartAction();
    s_Out += kItemTail;
    s_Out += "}}"; // the "$else"
    s_Out += kConditionEnd;
    return s_Out;
}

bool IsOwnSafehouseExitRpkg(std::span<const uint8_t> p_File) {
    // Larger than any version of the mod's package.
    if (p_File.size() > (1u << 20))
        return false;

    const pkg::ParsedPackage s_Parsed = pkg::ParsePatchPackage(p_File, true);
    constexpr std::array<uint64_t, 1> kOwnHashes = {kReplanJsonHash};

    if (!pkg::HoldsOnly(s_Parsed, kOwnHashes, {}))
        return false;

    const pkg::PackageResource& s_Resource = s_Parsed.resources.front();
    const std::string_view s_Data(reinterpret_cast<const char*>(s_Resource.data.data()), s_Resource.data.size());
    return s_Resource.type == "JSON" && s_Data.find(kExitPin) != std::string_view::npos &&
           s_Data.find(kSafehouseContractId) != std::string_view::npos;
}

std::vector<int> ReplanOverriders(std::span<const PatchScan> p_Scans) {
    std::vector<int> s_Out;

    for (const PatchScan& s_Patch : p_Scans) {
        if (s_Patch.number > kSafehouseExitPatch && s_Patch.scan.ok && (s_Patch.scan.contains || s_Patch.scan.deletes))
            s_Out.push_back(s_Patch.number);
    }

    std::sort(s_Out.begin(), s_Out.end());
    return s_Out;
}

std::vector<int> OtherPatchesForSafehouseExit(std::span<const PatchScan> p_Scans, bool p_MenuPackageInstalled) {
    std::vector<int> s_Out;

    for (const PatchScan& s_Patch : p_Scans) {
        if (s_Patch.number != kSafehouseExitPatch && !(p_MenuPackageInstalled && s_Patch.number == kPauseRestartPatch))
            s_Out.push_back(s_Patch.number);
    }

    return s_Out;
}

MountedMenuFile MountedAs(std::span<const std::string_view> p_Packages, int p_OwnPatch) {
    MountedMenuFile s_Out = MountedMenuFile::NotMounted;

    for (const std::string_view s_Package : p_Packages) {
        // Without its folder; npos + 1 is 0 when there is none.
        const std::optional<int> s_Number = Chunk0PatchNumber(s_Package.substr(s_Package.find_last_of("/\\") + 1));

        if (s_Number && *s_Number > p_OwnPatch)
            return MountedMenuFile::Overridden;

        if (s_Number == p_OwnPatch)
            s_Out = MountedMenuFile::Own;
    }

    return s_Out;
}

std::string SafehouseExitStatus(std::string_view p_Current, MountedMenuFile p_Mounted) {
    if (!p_Current.empty() && p_Current != kReplanMayBeReplacedStatus)
        return std::string(p_Current);

    switch (p_Mounted) {
        case MountedMenuFile::Own: break;
        case MountedMenuFile::Overridden:
            return "Not working: another mod replaces this part of the pause menu (details in the log file).";
        case MountedMenuFile::NotMounted:
            return "Not working: NoPenalty's package was not mounted (details in the log file).";
    }

    return {};
}

bool MentionsReplanJson(std::string_view p_Text) {
    return p_Text.find(kReplanPath) != std::string_view::npos;
}

} // namespace np
