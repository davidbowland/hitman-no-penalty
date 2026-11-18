// The main menu's Freelancer tile goes straight to the safehouse (setting
// freelancer_straight_to_safehouse): the patched dashboard.json for the mod's
// menu package, which MenuPackageGlue.cpp writes, and the log-only check of
// whether the server lists the file. Lines go to the log_game_events topic,
// except why the change was skipped (LogError).
#include "NoPenalty.h"

#include "ModLog.h"
#include "NpLogTopics.h"
#include "PatchPackageGlue.h"
#include "QuickStart.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

using np::LogError;

namespace {

namespace fs = std::filesystem;

constexpr np::LogTopic kTopic = np::LogTopic::GameEvents;

// dashboard.json is about 5.5 KB; anything much larger is not it.
constexpr size_t kMaxDashboardSize = 1u << 20;

} // namespace

void NoPenalty::SetQuickStartStatus(std::string p_Status) {
    UpdateSnapshot([&](OverlaySnapshot& p_Snapshot) { p_Snapshot.quickStart = std::move(p_Status); });
}

// Init, from InstallPauseRestartUnguarded. The patched dashboard.json, or empty
// when the setting is off or the game's file is not the one the mod was built
// against. p_Scans are the chunk0 patches' dashboard.json scans, read from
// p_Paths; p_ListError is set when listing p_Runtime failed.
std::optional<np::MenuFile> NoPenalty::PrepareQuickStart(const fs::path& p_Runtime,
                                                         const std::vector<np::PatchScan>& p_Scans,
                                                         const std::vector<fs::path>& p_Paths,
                                                         const std::error_code& p_ListError) {
    if (!m_QuickStart) {
        SetQuickStartStatus("");
        return std::nullopt;
    }

    const auto s_Skip = [&](const std::string& p_Why) {
        LogError("quick start: not installed: {}", p_Why);
        SetQuickStartStatus(
            "Not working: the main menu could not be safely changed; a game update or another mod may have "
            "changed it (details in the log file).");
        return std::nullopt;
    };

    for (size_t i = 0; i < p_Scans.size(); ++i) {
        const np::PatchScan& s_Scan = p_Scans[i];

        if (s_Scan.scan.ok && (s_Scan.scan.contains || s_Scan.scan.deletes))
            LogTo(kTopic, "quick start: {}: dashboard.json {}{}", p_Paths[i].filename().string(),
                  s_Scan.scan.contains ? "held" : "not held", s_Scan.scan.deletes ? ", deleted" : "");
    }

    if (p_ListError)
        return s_Skip("listing " + p_Runtime.string() + " failed: " + p_ListError.message());

    const np::MenuSource s_Source = np::DecideMenuSource(p_Scans, np::kPauseRestartPatch, "dashboard.json");

    if (!s_Source.ok)
        return s_Skip(s_Source.reason);

    const auto s_It = std::find_if(p_Scans.begin(), p_Scans.end(),
                                   [&](const np::PatchScan& p_Scan) { return p_Scan.number == s_Source.patch; });
    const fs::path& s_Path = p_Paths[static_cast<size_t>(s_It - p_Scans.begin())];
    std::ifstream s_In(s_Path, std::ios::binary);

    if (!s_In)
        return s_Skip("could not open " + s_Path.string());

    const pkg::ResourceRead s_Read = pkg::ReadRpkgResource(s_In, true, np::kDashboardJsonHash, kMaxDashboardSize);

    if (!s_Read.ok)
        return s_Skip("reading dashboard.json from " + s_Path.filename().string() + " failed: " + s_Read.error);

    if (s_Read.type != "JSON")
        return s_Skip("dashboard.json in " + s_Path.filename().string() + " is of type " + s_Read.type + ", not JSON");

    if (!np::IsVanillaDashboard(s_Read.data))
        return s_Skip(fmt::format("dashboard.json in {} ({} bytes, FNV-1a {:016X}) is not the one the mod was built "
                                  "against ({} bytes, {:016X}); a game update changed the main menu, the mod needs "
                                  "an update",
                                  s_Path.filename().string(), s_Read.data.size(), np::Fnv1a64(s_Read.data),
                                  np::kVanillaDashboardSize, np::kVanillaDashboardFnv));

    std::optional<std::string> s_Patched = np::PatchDashboardJson(s_Read.data);

    if (!s_Patched)
        return s_Skip("dashboard.json does not hold the two Freelancer tiles the change expects");

    LogTo(kTopic, "quick start: dashboard.json from {} matches ({} bytes); tiles point at contract {}",
          s_Path.filename().string(), s_Read.data.size(), np::kSafehouseContractId);
    SetQuickStartStatus({}); // working: no line under the setting
    return np::MenuFile {np::kDashboardJsonHash, std::move(*s_Patched)};
}

// HTTP thread, from ScanHttpResponse. Logs a server response that lists
// dashboard.json: if it is the blob list, the change has no effect online.
void NoPenalty::NoteQuickStartResponse(uint64_t p_Response, std::string_view p_Text) {
    if (m_QuickStart && np::LogTopicOn(kTopic) && np::MentionsDashboardJson(p_Text))
        LogTo(kTopic, "quick start: server response #{} lists menusystem/pages/hub/dashboard/dashboard.json",
              p_Response);
}
