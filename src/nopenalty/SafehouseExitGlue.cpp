// The pause menu's Exit to Safehouse (setting exit_to_safehouse): writing (or
// removing) its package with the patched replan.json, its overlay status, and
// which package replan.json resolves to. The patch-level detour that makes the
// game mount the package is in MenuPackageGlue.cpp; the pure logic is in
// SafehouseExit.h. Lines go to the log_exit topic, failures to LogError.
#include "NoPenalty.h"
#include "NoPenaltyInternal.h"

#include "ModLog.h"
#include "NpLogTopics.h"
#include "PatchPackageGlue.h"
#include "PauseRestart.h"
#include "QuickStart.h"
#include "SafehouseExit.h"

#include <algorithm>
#include <exception>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

using np::LogError;
using npglue::OwnFileName;

namespace {

namespace fs = std::filesystem;

constexpr np::LogTopic kTopic = np::LogTopic::Exit;

// replan.json is about 1 KB; anything much larger is not it. Also the most
// NoPenalty's package can be (np::IsOwnSafehouseExitRpkg).
constexpr size_t kMaxReplanSize = 1u << 20;

struct ReplanChange {
    std::vector<np::PatchScan> scans;   // every chunk0 patch on disk but the mod's own 291
    std::optional<std::string> patched; // the new replan.json
    std::string why;                    // why not, when there is none
};

// The game's current replan.json from the chunk0 patches in p_Runtime, patched.
ReplanChange PrepareReplan(const fs::path& p_Runtime) {
    ReplanChange s_Out;
    const auto s_Skip = [&](std::string p_Why) {
        s_Out.why = std::move(p_Why);
        return std::move(s_Out);
    };

    std::vector<fs::path> s_Paths; // s_Out.scans' files
    std::error_code s_Error;

    // increment() reports an error where a range-for would throw.
    for (fs::directory_iterator s_It(p_Runtime, s_Error); !s_Error && s_It != fs::directory_iterator();
         s_It.increment(s_Error)) {
        const std::string s_Name = s_It->path().filename().string();
        const std::optional<int> s_Number = np::Chunk0PatchNumber(s_Name);

        if (!s_Number || *s_Number == np::kSafehouseExitPatch)
            continue;

        np::PatchScan s_Scan;
        s_Scan.number = *s_Number;
        std::ifstream s_In(s_It->path(), std::ios::binary);

        if (s_In)
            s_Scan.scan = pkg::ScanRpkg(s_In, true, np::kReplanJsonHash);
        else
            s_Scan.scan.error = "could not open it";

        if (!s_Scan.scan.ok)
            LogError("safehouse exit: {}: could not be read: {}", s_Name, s_Scan.scan.error);
        else if (s_Scan.scan.contains || s_Scan.scan.deletes)
            LogTo(kTopic, "safehouse exit: {}: replan.json {}{}", s_Name, s_Scan.scan.contains ? "held" : "not held",
                  s_Scan.scan.deletes ? ", deleted" : "");

        s_Out.scans.push_back(std::move(s_Scan));
        s_Paths.push_back(s_It->path());
    }

    if (s_Error)
        return s_Skip("listing " + p_Runtime.string() + " failed: " + s_Error.message());

    const np::MenuSource s_Source = np::DecideMenuSource(s_Out.scans, np::kSafehouseExitPatch, "replan.json");

    if (!s_Source.ok)
        return s_Skip(s_Source.reason);

    const auto s_Holder = std::ranges::find(s_Out.scans, s_Source.patch, &np::PatchScan::number);
    const fs::path& s_Path = s_Paths[static_cast<size_t>(s_Holder - s_Out.scans.begin())];
    const std::string s_Name = s_Path.filename().string();
    std::ifstream s_In(s_Path, std::ios::binary);

    if (!s_In)
        return s_Skip("could not open " + s_Path.string());

    const pkg::ResourceRead s_Read = pkg::ReadRpkgResource(s_In, true, np::kReplanJsonHash, kMaxReplanSize);

    if (!s_Read.ok)
        return s_Skip("reading replan.json from " + s_Name + " failed: " + s_Read.error);

    if (s_Read.type != "JSON")
        return s_Skip("replan.json in " + s_Name + " is of type " + s_Read.type + ", not JSON");

    if (!np::IsVanillaReplan(s_Read.data))
        return s_Skip(fmt::format("replan.json in {} ({} bytes, FNV-1a {:016X}) is not the one the mod was built "
                                  "against ({} bytes, {:016X}); a game update or another mod changed the pause menu",
                                  s_Name, s_Read.data.size(), np::Fnv1a64(s_Read.data), np::kVanillaReplanSize,
                                  np::kVanillaReplanFnv));

    s_Out.patched = np::PatchReplanJson(s_Read.data);

    if (!s_Out.patched)
        return s_Skip("replan.json does not have the shape the change expects");

    LogTo(kTopic, "safehouse exit: replan.json from {} matches ({} bytes)", s_Name, s_Read.data.size());
    return s_Out;
}

} // namespace

void NoPenalty::SetSafehouseExitStatus(std::string p_Status) {
    if (!m_SafehouseExit)
        return;

    UpdateSnapshot([&](OverlaySnapshot& p_Snapshot) { p_Snapshot.safehouseExit = std::move(p_Status); });
}

// Init, right after InstallPauseRestart. A failure in
// InstallSafehouseExitUnguarded turns off only this item: the patch level
// target and the installed list are the last things it changes.
void NoPenalty::InstallSafehouseExit() {
    try {
        InstallSafehouseExitUnguarded();
        return;
    }
    catch (const std::exception& e) {
        LogError("safehouse exit: install failed: {}; the feature is off", e.what());
    }
    catch (...) {
        LogError("safehouse exit: install failed: unknown exception; the feature is off");
    }

    SetSafehouseExitStatus("Not working: it could not be set up (details in the log file).");
}

// Init, before the game mounts its packages: writes (or removes) the item's
// package in Runtime and raises the partition detour's target to it.
void NoPenalty::InstallSafehouseExitUnguarded() {
    // Only a failure while the setting is on; otherwise a plain line.
    const auto s_Off = [&](const std::string& p_Why, std::string p_Status) {
        if (m_SafehouseExit)
            LogError("safehouse exit: not installed: {}", p_Why);
        else
            LogTo(kTopic, "safehouse exit: off; {}", p_Why);

        SetSafehouseExitStatus(std::move(p_Status));
    };

    const fs::path s_Runtime = pkg::RuntimeFolder();

    // An empty path would resolve against the working directory.
    if (s_Runtime.empty())
        return s_Off("the game's executable path could not be read (no Runtime folder)",
                     "Not working: the game's files were not found (details in the log file).");

    std::error_code s_Error;

    if (!fs::exists(s_Runtime / "chunk0.rpkg", s_Error))
        return s_Off("no chunk0.rpkg in " + s_Runtime.string(),
                     "Not working: the game's files were not found (details in the log file).");

    const fs::path s_Own = s_Runtime / OwnFileName(np::kSafehouseExitPatch);
    // A file whose state cannot be told (an error) counts as there, and then as
    // not NoPenalty's.
    const bool s_Exists = fs::exists(s_Own, s_Error) || s_Error;
    bool s_Read = false;
    const std::vector<uint8_t> s_Current =
        s_Exists ? pkg::ReadFileBytes(s_Own, &s_Read, kMaxReplanSize) : std::vector<uint8_t>();

    if (s_Exists && (!s_Read || !np::IsOwnSafehouseExitRpkg(s_Current)))
        return s_Off(s_Own.string() + " exists and is not NoPenalty's package; left alone",
                     "Not working: another mod already uses the file it needs (details in the log file).");

    // Removes the mod's package, so it never masks the game's file while off.
    const auto s_RemoveOwn = [&](std::string_view p_Why) {
        if (!s_Exists)
            return;

        std::error_code s_RemoveError;

        if (fs::remove(s_Own, s_RemoveError))
            LogTo(kTopic, "safehouse exit: removed {} ({})", s_Own.string(), p_Why);
        else
            LogError("safehouse exit: could not remove {} ({}): {}", s_Own.string(), p_Why, s_RemoveError.message());
    };

    if (!m_SafehouseExit) {
        s_RemoveOwn("exit_to_safehouse is false");
        LogTo(kTopic, "safehouse exit: off");
        return;
    }

    ReplanChange s_Change;

    // An exception here must remove the package too, like any other failure to
    // read the game's file.
    try {
        s_Change = PrepareReplan(s_Runtime);
    }
    catch (const std::exception& e) {
        s_Change.why = std::string("reading the game's replan.json failed: ") + e.what();
    }

    if (!s_Change.patched) {
        s_RemoveOwn("the game's replan.json is not as expected");
        return s_Off(s_Change.why, "Not working: the pause menu could not be safely changed; a game update or another "
                                   "mod may have changed it (details in the log file).");
    }

    const std::vector<np::MenuFile> s_Files {{np::kReplanJsonHash, std::move(*s_Change.patched)}};
    const std::vector<uint8_t> s_Package = np::MenuPackage(s_Files);

    // Never a 0-byte .rpkg.
    if (s_Package.empty())
        return s_Off("building the package failed; " + s_Own.string() + " not written",
                     "Not working: its file could not be built (details in the log file).");

    if (s_Exists && s_Current == s_Package) {
        LogTo(kTopic, "safehouse exit: {} is up to date ({} bytes)", s_Own.string(), s_Package.size());
    }
    else {
        std::string s_WriteError;

        if (!pkg::WriteFileAtomically(s_Own, s_Package, &s_WriteError))
            return s_Off(s_WriteError,
                         "Not working: its file could not be written to the game folder (details in the log file).");

        LogTo(kTopic, "safehouse exit: wrote {} ({} bytes)", s_Own.string(), s_Package.size());
    }

    // Whether the game mounts one of these is known only at the first scene
    // load (LogReplanJsonResource).
    const std::vector<int> s_Overriders = np::ReplanOverriders(s_Change.scans);

    for (const int s_Number : s_Overriders)
        LogTo(kTopic, "safehouse exit: {} also changes replan.json and loads after NoPenalty's", OwnFileName(s_Number));

    SetSafehouseExitStatus(
        s_Overriders.empty() ? ""
                             : "Another mod may replace this part of the pause menu and hide Exit to Safehouse.");

    const bool s_MenuPackageInstalled = m_PatchLevelTarget.load() == np::kPauseRestartPatch;
    std::vector<int> s_Others = np::OtherPatchesForSafehouseExit(s_Change.scans, s_MenuPackageInstalled);
    const bool s_MaxPatchLevel = npglue::MaxPatchLevelEnabled(s_Runtime);
    LogTo(kTopic, "safehouse exit: chunk0 patch level target {}{}", np::kSafehouseExitPatch,
          s_MaxPatchLevel ? "; MaxPatchLevel is enabled in mods.ini" : "");

    // Last, and nothing after the first line can throw: a failure above leaves
    // InstallPauseRestart's target working.
    m_InstalledMenuFiles.push_back(np::kReplanJsonHash);
    m_OtherChunk0Patches = std::move(s_Others);
    m_MaxPatchLevelEnabled = s_MaxPatchLevel;
    m_PatchLevelTarget.store(np::kSafehouseExitPatch);
}

// Game thread, at the first scene load and each Freelancer mission's: which
// package replan.json resolves to, which settles the setting's status.
void NoPenalty::LogReplanJsonResource(std::string_view p_Where) {
    m_SafehouseExitChecked = true;

    // Not installed: the status already says why.
    if (!InstalledMenuFile(np::kReplanJsonHash))
        return;

    pkg::ResourceChainOut s_Out {};

    if (const DWORD s_Code = pkg::SafeResourceChain(np::kReplanJsonHash, &s_Out)) {
        npglue::LogFaultOnce(m_LoggedResourceFault, "safehouse exit: reading replan.json's resource entry", s_Code);
        return;
    }

    if (!s_Out.container || !s_Out.found) {
        LogTo(kTopic, "safehouse exit ({}): replan.json {:016X} {}", p_Where, np::kReplanJsonHash,
              !s_Out.container ? "not checked: resource container not available" : "not in the resource container");
        return;
    }

    std::vector<std::string_view> s_Packages;

    for (int i = 0; i < s_Out.hops; ++i)
        s_Packages.emplace_back(s_Out.hop[i].package);

    const np::MountedMenuFile s_Mounted = np::MountedAs(s_Packages, np::kSafehouseExitPatch);
    bool s_Changed = false;
    std::string s_Status;

    UpdateSnapshot([&](OverlaySnapshot& p_Snapshot) {
        s_Status = np::SafehouseExitStatus(p_Snapshot.safehouseExit, s_Mounted);
        s_Changed = s_Status != p_Snapshot.safehouseExit;
        p_Snapshot.safehouseExit = s_Status;
    });

    bool s_Ours = false;
    const std::string s_Chain = npglue::ResourceChainText("replan.json", np::kReplanJsonHash, s_Out,
                                                          np::kSafehouseExitPatch, &s_Ours);

    // An error only when this check found the failure; it stays for the session.
    if (s_Changed && !s_Status.empty())
        LogError("safehouse exit ({}): {}: {}", p_Where,
                 s_Mounted == np::MountedMenuFile::Overridden ? "another mod's package wins" : "not mounted", s_Chain);
    else
        LogTo(kTopic, "safehouse exit ({}): {}", p_Where, s_Chain);
}
