// The menu package NoPenalty writes for the pause menu's Restart
// (PauseRestartGlue.cpp), the main menu's Freelancer tile
// (QuickStartGlue.cpp) and the safehouse's confirmations (DialogText.h):
// writing the package with restart.json, dashboard.json and the Freelancer
// text file, and which package each of the two menu files resolves to. Also
// what it shares with the Exit to Safehouse package (SafehouseExitGlue.cpp):
// the patch-level detour that makes the game mount them and the log-only scan
// of server responses.
#include "NoPenalty.h"
#include "NoPenaltyInternal.h"

#include "DialogText.h"
#include "Guard.h"
#include "Inflate.h"
#include "ModLog.h"
#include "NpLogTopics.h"
#include "PatchPackageGlue.h"
#include "PauseRestart.h"
#include "QuickStart.h"
#include "SafehouseExit.h"
#include "Text.h"

#include <Hooks.h>

#include <Glacier/ZBuffer.h>
#include <Glacier/ZHttp.h>
#include <Glacier/ZResource.h>
#include <Glacier/ZResourceID.h>

#include <algorithm>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

using np::LogError;
using npglue::GuardedHook;
using npglue::LogFaultOnce;
using npglue::OwnFileName;
using npglue::ResourceChainText;

namespace {

namespace fs = std::filesystem;

constexpr uint32_t kMaxPartitionLines = 64;
// chunk0's partition index: the base partition every chunk0 patch package belongs to.
constexpr int32_t kChunk0Partition = 0;
constexpr uint64_t kMaxHttpScanBytes = 4ull << 20; // larger responses are not scanned
constexpr size_t kMaxHttpTextBytes = 16ull << 20;  // decompressed
constexpr uint64_t kHttpSummaryLines = 40;         // responses logged even without menu paths
constexpr uint64_t kMaxHttpLines = 500;            // per session, all http lines

using pkg::RuntimeFolder;
using pkg::WriteFileAtomically;

// The server response's buffer, read guarded (see Guard.h).
struct BufferOut {
    const void* data;
    uint32_t size;
};

struct BufferArgs {
    ZHttpResultDynamicObject* result;
    BufferOut* out;
};

__declspec(noinline) void BufferOf(BufferArgs* p_Args) {
    const ZBuffer& s_Buffer = p_Args->result->m_buffer;
    *p_Args->out = {s_Buffer.Get(), s_Buffer.Size()};
}

DWORD SafeGetBuffer(ZHttpResultDynamicObject* p_Result, BufferOut* p_Out) {
    BufferArgs s_Args {p_Result, p_Out};
    return np::Guarded<&BufferOf>(&s_Args);
}

struct CopyBytesArgs {
    void* to;
    const void* from;
    size_t size;
};

__declspec(noinline) void CopyBytes(CopyBytesArgs* p_Args) {
    std::memcpy(p_Args->to, p_Args->from, p_Args->size);
}

DWORD SafeCopyBytes(void* p_To, const void* p_From, size_t p_Size) {
    CopyBytesArgs s_Args {p_To, p_From, p_Size};
    return np::Guarded<&CopyBytes>(&s_Args);
}

// Quick start lines go to the QuickStart topic, as in QuickStartGlue.cpp.
constexpr np::LogTopic kQuickStartTopic = np::LogTopic::QuickStart;

} // namespace

std::string npglue::OwnFileName(int p_Patch) {
    return "chunk0patch" + std::to_string(p_Patch) + ".rpkg";
}

std::string npglue::ResourceChainText(std::string_view p_Name, uint64_t p_Hash, const pkg::ResourceChainOut& p_Out,
                                      int p_OwnPatch, bool* p_Ours) {
    std::string s_Hops;
    const std::string s_OwnName = OwnFileName(p_OwnPatch);
    *p_Ours = false;

    for (int i = 0; i < p_Out.hops; ++i) {
        const pkg::ResourceHop& s_Hop = p_Out.hop[i];
        const std::string_view s_Package = s_Hop.package;
        *p_Ours |= pkg::PackageNameEndsWith(s_Package, s_OwnName);
        s_Hops += fmt::format("{}#{} package {} \"{}\" status {} size {}", i == 0 ? "" : " -> newer ", s_Hop.index,
                              s_Hop.packageId, s_Package, pkg::ResourceStatusName(s_Hop.status), s_Hop.dataSize);
    }

    return fmt::format("{} {:016X}{}: {}; NoPenalty's package {}", p_Name, p_Hash,
                       p_Out.byScan ? " (found by scanning the resource table)" : "", s_Hops,
                       *p_Ours ? "is in the chain" : "is not in the chain");
}

bool npglue::MaxPatchLevelEnabled(const fs::path& p_Runtime) {
    bool s_IniRead = false;
    const std::vector<uint8_t> s_ModsIni =
        pkg::ReadFileBytes(p_Runtime.parent_path() / "Retail" / "mods.ini", &s_IniRead);
    return s_IniRead &&
           pkg::IniHasSection(std::string_view(reinterpret_cast<const char*>(s_ModsIni.data()), s_ModsIni.size()),
                              "maxpatchlevel");
}

bool NoPenalty::IsMenuFileInstalled(uint64_t p_Hash) const {
    return std::ranges::find(m_InstalledMenuFiles, p_Hash) != m_InstalledMenuFiles.end();
}

// Init. A failure in InstallPauseRestartUnguarded turns off only the menu
// package's changes, never the rest of NoPenalty.
void NoPenalty::InstallPauseRestart() {
    try {
        InstallPauseRestartUnguarded();
        return;
    }
    catch (const std::exception& e) {
        LogError("pause restart: install failed: {}; the feature is off", e.what());
    }
    catch (...) {
        LogError("pause restart: install failed: unknown exception; the feature is off");
    }

    m_PatchLevelTarget.store(0);
    m_InstalledMenuFiles.clear();
    SetPauseRestartStatus("Not working: it could not be set up (details in the log file).");
    SetQuickStartStatus("Not working: it could not be set up (details in the log file).");
}

// Init, before the game mounts its packages: writes (or removes) the mod's
// menu package in Runtime and sets the patch level the partition detour
// raises chunk0 to, which InstallSafehouseExit may then raise further. The
// package holds every menu file NoPenalty changes but replan.json
// (InstallSafehouseExit): restart.json (pause_restart), dashboard.json
// (freelancer_straight_to_safehouse, PrepareQuickStart) and the Freelancer
// text file (keep_on_abort_campaign, keep_tools_on_hardcore_toggle,
// PrepareDialogText). Every outcome is logged; the first two files' are also
// shown in the window.
void NoPenalty::InstallPauseRestartUnguarded() {
    m_DialogText = {m_KeepOnAbort.load(), m_KeepToolsOnToggle.load()};
    const fs::path s_Runtime = RuntimeFolder();

    // An empty path would resolve against the working directory.
    if (s_Runtime.empty()) {
        LogError("pause restart: not installed: the game's executable path could not be read (no Runtime folder)");
        SetPauseRestartStatus("Not working: the game's files were not found (details in the log file).");
        SetQuickStartStatus("Not working: the game's files were not found (details in the log file).");
        return;
    }

    const fs::path s_Own = s_Runtime / OwnFileName(np::kPauseRestartPatch);
    std::error_code s_Error;

    if (!fs::exists(s_Runtime / "chunk0.rpkg", s_Error)) {
        LogError("pause restart: not installed: no chunk0.rpkg in {}", s_Runtime.string());
        SetPauseRestartStatus("Not working: the game's files were not found (details in the log file).");
        SetQuickStartStatus("Not working: the game's files were not found (details in the log file).");
        return;
    }

    const bool s_Exists = fs::exists(s_Own, s_Error);
    bool s_Read = false;
    // At most 1 MiB: larger is never NoPenalty's package (then s_Read stays false).
    const std::vector<uint8_t> s_Current =
        s_Exists ? pkg::ReadFileBytes(s_Own, &s_Read, size_t(1) << 20) : std::vector<uint8_t>();

    if (s_Exists && (!s_Read || !np::IsOwnMenuRpkg(s_Current))) {
        // Another mod's file is left alone: every change in this package stays off.
        LogError("pause restart: not installed: {} exists and is not NoPenalty's package; left alone", s_Own.string());
        SetPauseRestartStatus("Not working: another mod already uses the file it needs (details in the log file).");
        SetQuickStartStatus("Not working: another mod already uses the file it needs (details in the log file).");
        return;
    }

    // Removes the mod's package, so it never masks the game's files while off.
    const auto s_RemoveOwn = [&](std::string_view p_Why) {
        if (!s_Exists)
            return;

        std::error_code s_RemoveError;

        if (fs::remove(s_Own, s_RemoveError))
            LogTo(np::LogTopic::Restart, "pause restart: removed {} ({})", s_Own.string(), p_Why);
        else
            LogError("pause restart: could not remove {} ({}): {}", s_Own.string(), p_Why, s_RemoveError.message());
    };

    if (!m_PauseRestart && !m_QuickStart && !m_DialogText.Any()) {
        s_RemoveOwn("every setting that needs it is false");
        LogTo(np::LogTopic::Restart, "pause restart: off");
        SetPauseRestartStatus("");
        PrepareQuickStart(s_Runtime, {}, {}, {}); // only sets its status
        return;
    }

    // One pass over the chunk0 patches: restart.json in every other one
    // (pause_restart), dashboard.json and the text file in those below
    // NoPenalty's (for PrepareQuickStart and PrepareDialogText).
    std::vector<np::PatchScan> s_Scans;
    std::vector<np::PatchScan> s_DashboardScans;
    std::vector<fs::path> s_DashboardPaths;
    std::vector<np::PatchScan> s_TextScans;
    std::vector<fs::path> s_TextPaths;

    for (const fs::directory_entry& s_Entry : fs::directory_iterator(s_Runtime, s_Error)) {
        const std::string s_Name = s_Entry.path().filename().string();
        const std::optional<int> s_Number = np::Chunk0PatchNumber(s_Name);

        if (!s_Number || *s_Number == np::kPauseRestartPatch)
            continue;

        m_OtherChunk0Patches.push_back(*s_Number);
        const bool s_ScanDashboard = m_QuickStart && *s_Number < np::kPauseRestartPatch;

        const bool s_ScanText = m_DialogText.Any() && *s_Number < np::kPauseRestartPatch;

        if (!m_PauseRestart && !s_ScanDashboard && !s_ScanText)
            continue;

        std::ifstream s_In(s_Entry.path(), std::ios::binary);
        const bool s_Open = s_In.is_open();

        if (m_PauseRestart) {
            np::PatchScan s_Scan;
            s_Scan.number = *s_Number;

            if (s_Open)
                s_Scan.scan = pkg::ScanRpkg(s_In, true, np::kRestartJsonHash);
            else
                s_Scan.scan.error = "could not open it";

            if (!s_Scan.scan.ok)
                LogError("pause restart: {}: could not be read: {}", s_Name, s_Scan.scan.error);
            else
                LogTo(np::LogTopic::Restart, "pause restart: {}: {} resources; restart.json {}{}", s_Name,
                      s_Scan.scan.count, s_Scan.scan.contains ? "held" : "not held",
                      s_Scan.scan.deletes ? ", deleted" : "");
            s_Scans.push_back(std::move(s_Scan));
        }

        const auto s_ScanFor = [&](uint64_t p_Hash) {
            np::PatchScan s_Scan;
            s_Scan.number = *s_Number;

            if (s_Open) {
                // The same file again, from the start.
                s_In.clear();
                s_In.seekg(0);
                s_Scan.scan = pkg::ScanRpkg(s_In, true, p_Hash);
            }
            else {
                s_Scan.scan.error = "could not open it";
            }

            return s_Scan;
        };

        if (s_ScanDashboard) {
            s_DashboardScans.push_back(s_ScanFor(np::kDashboardJsonHash));
            s_DashboardPaths.push_back(s_Entry.path());
        }

        if (s_ScanText) {
            s_TextScans.push_back(s_ScanFor(np::kDialogTextHash));
            s_TextPaths.push_back(s_Entry.path());
        }
    }

    if (s_Error)
        LogError("pause restart: listing {} failed: {}", s_Runtime.string(), s_Error.message());

    std::vector<np::MenuFile> s_Files;
    np::InstallDecision s_Decision;

    if (!m_PauseRestart) {
        LogTo(np::LogTopic::Restart, "pause restart: off");
        SetPauseRestartStatus("");
    }
    else {
        s_Decision = np::DecideInstall(s_Scans);

        if (s_Decision.install) {
            s_Files.push_back({np::kRestartJsonHash, np::PatchedRestartJson()});
        }
        else {
            LogError("pause restart: not installed: {}", s_Decision.reason);
            SetPauseRestartStatus(
                "Not working: the pause menu could not be safely changed; another mod or a game update may "
                "have changed it (details in the log file).");
        }
    }

    const bool s_Restart = !s_Files.empty();

    if (std::optional<np::MenuFile> s_Dashboard =
            PrepareQuickStart(s_Runtime, s_DashboardScans, s_DashboardPaths, s_Error))
        s_Files.push_back(std::move(*s_Dashboard));

    const bool s_QuickStart = s_Files.size() > (s_Restart ? 1u : 0u);

    if (std::optional<np::MenuFile> s_Text = PrepareDialogText(s_TextScans, s_TextPaths, s_Error))
        s_Files.push_back(std::move(*s_Text));

    if (s_Files.empty()) {
        s_RemoveOwn("no menu file to change");
        return;
    }

    const std::vector<uint8_t> s_Package = np::MenuPackage(s_Files);
    std::string s_Contents;

    for (const np::MenuFile& s_File : s_Files)
        s_Contents += fmt::format("{}{} {:016X}, {} bytes", s_Contents.empty() ? "" : "; ",
                                  s_File.hash == np::kRestartJsonHash     ? "restart.json"
                                  : s_File.hash == np::kDashboardJsonHash ? "dashboard.json"
                                                                          : "text file",
                                  s_File.hash, s_File.data.size());

    // Never a 0-byte .rpkg: BuildPatchPackage is empty only for a bad resource type.
    if (s_Package.empty()) {
        LogError("pause restart: not installed: building the menu package ({}) failed (a resource type is not 4 "
                 "characters); {} not written",
                 s_Contents, s_Own.string());

        if (s_Restart)
            SetPauseRestartStatus("Not working: its file could not be built (details in the log file).");

        if (s_QuickStart)
            SetQuickStartStatus("Not working: its file could not be built (details in the log file).");

        return;
    }

    if (s_Read && s_Current == s_Package) {
        LogTo(np::LogTopic::Restart, "pause restart: {} is up to date ({} bytes: {})", s_Own.string(), s_Package.size(),
              s_Contents);
    }
    else {
        std::string s_WriteError;

        if (!WriteFileAtomically(s_Own, s_Package, &s_WriteError)) {
            LogError("pause restart: not installed: {}", s_WriteError);

            if (s_Restart)
                SetPauseRestartStatus(
                    "Not working: its file could not be written to the game folder (details in the log file).");

            if (s_QuickStart)
                SetQuickStartStatus(
                    "Not working: its file could not be written to the game folder (details in the log file).");

            return;
        }

        LogTo(np::LogTopic::Restart, "pause restart: wrote {} ({} bytes: {})", s_Own.string(), s_Package.size(),
              s_Contents);
    }

    // With MaxPatchLevel enabled (it raises every partition to 1000), the
    // detour leaves the patch level to it.
    m_MaxPatchLevelEnabled = npglue::MaxPatchLevelEnabled(s_Runtime);

    if (m_MaxPatchLevelEnabled)
        LogTo(np::LogTopic::Restart, "pause restart: MaxPatchLevel is enabled in mods.ini");

    for (const np::MenuFile& s_File : s_Files)
        m_InstalledMenuFiles.push_back(s_File.hash);

    m_PatchLevelTarget.store(np::kPauseRestartPatch);
    LogTo(np::LogTopic::Restart, "pause restart: chunk0 patch level target {}", np::kPauseRestartPatch);

    if (!s_Restart)
        return;

    LogTo(np::LogTopic::Restart, "pause restart: menu file restart.json = {}", np::PatchedRestartJson());
    // No status line when working, only a warning when another mod may hide Restart.
    std::string s_Status;

    for (const int s_Number : s_Decision.overriddenBy) {
        // If the game mounts it, its version wins.
        LogTo(np::LogTopic::Restart,
              "pause restart: chunk0patch{}.rpkg also holds restart.json and loads after NoPenalty's", s_Number);
    }

    if (!s_Decision.overriddenBy.empty())
        s_Status = "Another mod may replace the pause menu and hide Restart.";

    SetPauseRestartStatus(std::move(s_Status));
}

// Init, from InstallPauseRestartUnguarded. The Freelancer text file with the
// safehouse's confirmations reworded, or empty when their settings are off or
// the game's file is not as expected (the game's own messages stay). p_Scans
// are the chunk0 patches' scans for it, read from p_Paths.
std::optional<np::MenuFile> NoPenalty::PrepareDialogText(const std::vector<np::PatchScan>& p_Scans,
                                                         const std::vector<fs::path>& p_Paths,
                                                         const std::error_code& p_ListError) {
    if (!m_DialogText.Any())
        return std::nullopt;

    const auto s_Skip = [](const std::string& p_Why) {
        LogError("confirmation text: not changed: {}", p_Why);
        return std::nullopt;
    };

    if (p_ListError)
        return s_Skip("listing the Runtime folder failed: " + p_ListError.message());

    const np::MenuSource s_Source = np::DecideMenuSource(p_Scans, np::kPauseRestartPatch, "the Freelancer text file");

    if (!s_Source.ok)
        return s_Skip(s_Source.reason);

    const auto s_It = std::ranges::find(p_Scans, s_Source.patch, &np::PatchScan::number);
    const fs::path& s_Path = p_Paths[static_cast<size_t>(s_It - p_Scans.begin())];
    const std::string s_Name = s_Path.filename().string();
    std::ifstream s_In(s_Path, std::ios::binary);

    if (!s_In)
        return s_Skip("could not open " + s_Name);

    const pkg::ResourceRead s_Read = pkg::ReadRpkgResource(s_In, true, np::kDialogTextHash, np::kMaxDialogTextSize);

    if (!s_Read.ok)
        return s_Skip("reading the text file from " + s_Name + " failed: " + s_Read.error);

    if (s_Read.type != "LOCR")
        return s_Skip("the text file in " + s_Name + " is of type " + s_Read.type + ", not LOCR");

    np::DialogTextPatch s_Patch = np::PatchDialogText(s_Read.data, m_DialogText);

    if (!s_Patch.ok)
        return s_Skip(s_Name + ": " + s_Patch.error);

    LogTo(np::LogTopic::KeptItems, "confirmation text: {} message(s) replaced in the text file from {} ({} bytes)",
          s_Patch.replaced, s_Name, s_Read.data.size());
    return np::MenuFile {np::kDialogTextHash, std::move(s_Patch.data), "LOCR"};
}

// Runs for every partition (chunk) the game creates, before its packages are
// mounted. Raises only chunk0's patch level, only when a package of the mod's was
// installed and the level is lower; each partition is logged.
DEFINE_PLUGIN_DETOUR(NoPenalty, void*, IPackageManager_SPartitionInfo_SPartitionInfo,
                     IPackageManager::SPartitionInfo* th, int32_t index, ZString partitionID,
                     IPackageManager::EPartitionType type, int32_t patchLevel) {
    // Off: inert (InstallPauseRestart and InstallSafehouseExit only removed the
    // mod's own packages).
    if (!m_PauseRestart && !m_QuickStart && !m_DialogText.Any() && !m_SafehouseExit)
        return HookResult<void*>(HookAction::Continue());

    int32_t s_Level = patchLevel;

    GuardedHook("partition hook", [&] {
        // Partition 0 is chunk0. Its id is logged but not compared, because its
        // naming in packagedefinition.txt is not verified.
        const std::string_view s_Id = partitionID.ToStringView();
        const bool s_Chunk0 = index == kChunk0Partition;
        const int s_Target = m_PatchLevelTarget.load();
        std::string s_Note;

        if (s_Chunk0)
            m_Chunk0PartitionSeen.store(true);

        const pkg::RaiseDecision s_Raise = pkg::DecideRaise(index, patchLevel, kChunk0Partition, s_Target,
                                                            m_OtherChunk0Patches, m_MaxPatchLevelEnabled);
        s_Level = s_Raise.level;

        switch (s_Raise.outcome) {
            case pkg::RaiseDecision::Outcome::NotOurs: break;
            case pkg::RaiseDecision::Outcome::AlreadyReaches: s_Note = " (already reaches NoPenalty's packages)"; break;
            case pkg::RaiseDecision::Outcome::MaxPatchLevel:
                s_Note = " (not raised: MaxPatchLevel is enabled and raises it)";
                break;
            case pkg::RaiseDecision::Outcome::WouldUnlock: {
                std::string s_Names;

                for (const int s_Number : s_Raise.unlocked)
                    s_Names += fmt::format("{}chunk0patch{}.rpkg", s_Names.empty() ? "" : ", ", s_Number);

                s_Note = fmt::format(" (not raised to {}: that would also mount {}, which the game's own level "
                                     "leaves out; none of NoPenalty's packages is mounted)",
                                     s_Target, s_Names);
                const std::string s_Status =
                    "Not working: turning it on would also load packages the game leaves out (" + s_Names +
                    "), so the pause menu was left as it is (details in the log file).";

                if (IsMenuFileInstalled(np::kRestartJsonHash))
                    SetPauseRestartStatus(s_Status);

                if (IsMenuFileInstalled(np::kReplanJsonHash)) {
                    LogError(
                        "safehouse exit: not mounted: raising chunk0 from patch level {} to {} would also mount {}",
                        patchLevel, s_Target, s_Names);
                    SetSafehouseExitStatus(s_Status);
                }

                break;
            }
            case pkg::RaiseDecision::Outcome::Raised:
                s_Note = fmt::format(" -> {} (to mount NoPenalty's {})", s_Level, OwnFileName(s_Target));
                break;
        }

        if (m_PartitionCalls.fetch_add(1) < kMaxPartitionLines || s_Chunk0)
            LogTo(np::LogTopic::Restart, "partition {} \"{}\" type {} patch level {}{}", index, s_Id,
                  static_cast<int>(type), patchLevel, s_Note);
    });

    if (s_Level == patchLevel)
        return HookResult<void*>(HookAction::Continue());

    // The engine takes the level by value, so a raise must call the original
    // here; this ends the detour chain for chunk0 only when raising.
    return HookResult<void*>(HookAction::Return(), p_Hook->CallOriginal(th, index, partitionID, type, s_Level));
}

// Game thread, at the first scene load and each Freelancer mission's: which
// package restart.json resolves to, and whether the partition detour ran.
void NoPenalty::LogRestartJsonResource(std::string_view p_Where) {
    if (!m_FirstSceneChecked) {
        m_FirstSceneChecked = true;

        if (m_PartitionCalls.load() == 0)
            // The game created its partitions before the mod loaded (enabled
            // from the in-game mod list): NoPenalty's package is mounted only if
            // the game's own level reaches it.
            LogTo(np::LogTopic::Restart, "pause restart: the partition hook never ran; {}",
                  m_PatchLevelTarget.load() > 0 ? "chunk0's patch level not raised" : "nothing to raise");
        else if (!m_Chunk0PartitionSeen.load())
            LogTo(np::LogTopic::Restart, "pause restart: {} partitions created, none of them chunk0",
                  m_PartitionCalls.load());
    }

    pkg::ResourceChainOut s_Out {};

    if (const DWORD s_Code = pkg::SafeResourceChain(np::kRestartJsonHash, &s_Out)) {
        LogFaultOnce(m_LoggedResourceFault, "pause restart: reading restart.json's resource entry", s_Code);
        return;
    }

    if (!s_Out.container) {
        LogTo(np::LogTopic::Restart, "pause restart ({}): resource container not available", p_Where);
        return;
    }

    if (!s_Out.found) {
        LogTo(np::LogTopic::Restart,
              "pause restart ({}): restart.json {:016X} not in the resource container ({} packages mounted)", p_Where,
              np::kRestartJsonHash, s_Out.packages);
        return;
    }

    bool s_Ours = false;
    LogTo(np::LogTopic::Restart, "pause restart ({}): {}", p_Where,
          ResourceChainText("restart.json", np::kRestartJsonHash, s_Out, np::kPauseRestartPatch, &s_Ours));

    if (!s_Ours && IsMenuFileInstalled(np::kRestartJsonHash))
        SetPauseRestartStatus("Not working: NoPenalty's package was not mounted (details in the log file).");
}

// Game thread, at the first scene load (the main menu's is first): which
// package dashboard.json resolves to.
void NoPenalty::LogDashboardJsonResource() {
    if (m_QuickStartChecked)
        return;

    m_QuickStartChecked = true;
    pkg::ResourceChainOut s_Out {};

    if (const DWORD s_Code = pkg::SafeResourceChain(np::kDashboardJsonHash, &s_Out)) {
        LogError("quick start: reading dashboard.json's resource entry: fault (exception 0x{:08X})",
                 static_cast<uint32_t>(s_Code));
        return;
    }

    if (!s_Out.container || !s_Out.found) {
        LogTo(kQuickStartTopic, "quick start: dashboard.json {:016X} {}", np::kDashboardJsonHash,
              !s_Out.container ? "not checked: resource container not available" : "not in the resource container");
        return;
    }

    bool s_Ours = false;
    LogTo(kQuickStartTopic, "quick start: {}",
          ResourceChainText("dashboard.json", np::kDashboardJsonHash, s_Out, np::kPauseRestartPatch, &s_Ours));

    if (!s_Ours && IsMenuFileInstalled(np::kDashboardJsonHash))
        SetQuickStartStatus("Not working: NoPenalty's package was not mounted (details in the log file).");
}

DEFINE_PLUGIN_DETOUR(NoPenalty, void, ZHttpResultDynamicObject_OnBufferReady, ZHttpResultDynamicObject* th) {
    (void)p_Hook; // declared by DEFINE_PLUGIN_DETOUR
    GuardedHook("http hook", [&] {
        if (th && (m_PauseRestart || m_QuickStart || m_SafehouseExit || np::LogTopicOn(np::LogTopic::Tools)))
            ScanHttpResponse(th);
    });

    return HookResult<void>(HookAction::Continue());
}

// Log only: whether a server response lists the menu files in its blob diff
// (the game then fetches them from the server instead of using the local
// ones), holds restart.json itself, or mentions a server-sent package
// (Show Restart, the Freelancer shortcut or Show Exit to Safehouse on, with the
// Restart, QuickStart or Exit topic), and the Freelancer item lists it holds
// (the Tools topic). Bodies are never logged, except restart.json's own content
// and those item lists.
void NoPenalty::ScanHttpResponse(ZHttpResultDynamicObject* p_Result) {
    const bool s_MenuScan = (m_PauseRestart || m_QuickStart || m_SafehouseExit) &&
                            (np::LogTopicOn(np::LogTopic::Restart) || np::LogTopicOn(np::LogTopic::QuickStart) ||
                             np::LogTopicOn(np::LogTopic::Exit));
    const bool s_ToolScan = np::LogTopicOn(np::LogTopic::Tools);

    if (!s_MenuScan && !s_ToolScan)
        return;

    const uint64_t s_Response = m_HttpResponses.fetch_add(1) + 1;
    // One http line within the session cap, on the Restart topic (the findings
    // about single menu files below are not capped; each needs its own topic on).
    const auto s_LogHttp = [&](const std::string& p_Line) {
        if (!s_MenuScan)
            return;

        const uint64_t s_Line = m_HttpLines.fetch_add(1) + 1;

        if (s_Line < kMaxHttpLines)
            LogTo(np::LogTopic::Restart, "{}", p_Line);
        else if (s_Line == kMaxHttpLines)
            LogTo(np::LogTopic::Restart, "http: line cap of {} reached; further responses are not logged",
                  kMaxHttpLines);
    };

    BufferOut s_Buffer {};

    if (const DWORD s_Code = SafeGetBuffer(p_Result, &s_Buffer)) {
        LogFaultOnce(m_LoggedHttpFault, "http: reading a response buffer", s_Code);
        return;
    }

    if (!s_Buffer.data || s_Buffer.size == 0) {
        if (s_Response <= kHttpSummaryLines)
            s_LogHttp(fmt::format("http: response #{}: empty", s_Response));

        return;
    }

    if (s_Buffer.size > kMaxHttpScanBytes) {
        s_LogHttp(fmt::format("http: response #{}: {} bytes, too large to scan", s_Response, s_Buffer.size));
        return;
    }

    std::vector<uint8_t> s_Bytes(s_Buffer.size);

    if (const DWORD s_Code = SafeCopyBytes(s_Bytes.data(), s_Buffer.data, s_Bytes.size())) {
        LogFaultOnce(m_LoggedHttpFault, "http: copying a response buffer", s_Code);
        return;
    }

    std::string s_Text;
    const char* s_Encoding = "plain";

    if (np::IsGzip(s_Bytes) || np::IsZlib(s_Bytes)) {
        s_Encoding = np::IsGzip(s_Bytes) ? "gzip" : "zlib";
        std::optional<std::string> s_Decoded = np::Decompress(s_Bytes, kMaxHttpTextBytes);

        if (!s_Decoded) {
            s_LogHttp(fmt::format("http: response #{}: {} bytes {} that could not be decompressed; not scanned",
                                  s_Response, s_Bytes.size(), s_Encoding));
            return;
        }

        s_Text = std::move(*s_Decoded);
    }
    else {
        s_Text.assign(s_Bytes.begin(), s_Bytes.end());
    }

    if (s_ToolScan)
        LogServerItemLists(s_Response, s_Text);

    if (!s_MenuScan)
        return;

    const np::MenuScan s_Scan = np::ScanMenuText(s_Text);
    const bool s_Relevant =
        s_Scan.menuPaths > 0 || s_Scan.restartListed || s_Scan.restartBody || s_Scan.dynamicResources;

    if (s_Relevant || s_Response <= kHttpSummaryLines) {
        std::string s_Files;

        for (const std::string& s_Path : s_Scan.menuFiles)
            s_Files += (s_Files.empty() ? "" : ", ") + s_Path;

        s_LogHttp(fmt::format("http: response #{}: {} bytes {} -> {} chars; menusystem paths: {}{}{}", s_Response,
                              s_Bytes.size(), s_Encoding, s_Text.size(), s_Scan.menuPaths,
                              s_Files.empty() ? std::string() : " (" + s_Files + ")",
                              s_Scan.dynamicResources ? "; mentions dynamic_resources (a server-sent package)" : ""));
    }

    if (s_Scan.restartListed)
        // If it is the blob list, the game uses the server's copy and the
        // patched one has no effect while online.
        LogTo(np::LogTopic::Restart,
              "pause restart: server response #{} lists menusystem/pages/pause/pausemenu/restart.json", s_Response);

    NoteQuickStartResponse(s_Response, s_Text);

    if (m_SafehouseExit && np::LogTopicOn(np::LogTopic::Exit) && np::MentionsReplanJson(s_Text))
        LogTo(np::LogTopic::Exit,
              "safehouse exit: server response #{} lists menusystem/pages/pause/pausemenu/replan.json", s_Response);

    if (np::IsLoggableRestartBody(s_Scan, s_Text))
        LogTo(np::LogTopic::Restart, "pause restart: server response #{} holds restart.json's own content: {}",
              s_Response, np::SingleLine(s_Text, 4'096));
    else if (s_Scan.restartBody)
        LogTo(np::LogTopic::Restart,
              "pause restart: server response #{} ({} chars) mentions "
              "restartnoconditions.json and $isallowedtorestart",
              s_Response, s_Text.size());
}
