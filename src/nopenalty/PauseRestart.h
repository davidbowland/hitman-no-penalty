#pragma once

#include "PatchPackage.h"

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The pause menu's Restart item in Freelancer missions (setting pause_restart).
// The game hides it through restart.json, whose condition excludes contract
// type "evergreen". The mod writes its menu package,
// Runtime/chunk0patch<kPauseRestartPatch>.rpkg, with a copy that also allows
// Freelancer missions (not the safehouse), and raises chunk0's patch level so
// the game mounts it. Exit to Safehouse has a package of its own
// (SafehouseExit.h). Pure logic; MenuPackageGlue.cpp does the file and engine
// parts.
namespace np {

// The game's patch package holding the vanilla restart.json (VanillaRestartJson),
// and the patch number of the mod's menu package. It sits above every IOI
// chunk0 patch and below SMF's usual chunk<n>patch300, so raising chunk0's
// patch level to it never mounts a stale SMF chunk0patch300.
inline constexpr int kVanillaRestartPatch = 2;
inline constexpr int kPauseRestartPatch = 290;

// The vanilla restart.json, byte for byte as in chunk0patch2.rpkg.
std::string_view VanillaRestartJson();

// The clause the mod adds to the condition's "$or": a Freelancer contract
// (type evergreen) outside the safehouse (LOCATION_SNUG). Both tests are forms
// the vanilla pause menu already uses.
std::string_view FreelancerRestartClause();

// The menu file with FreelancerRestartClause() appended to the top-level
// condition's "$or" array, or empty when the text does not start with
// {"$if":{"$condition":{"$or":[, the array is not closed, or the clause is
// already there.
std::optional<std::string> PatchRestartJson(std::string_view p_Vanilla);

// PatchRestartJson(VanillaRestartJson()); never empty (a test checks it).
std::string PatchedRestartJson();

// The patch number of a chunk0 patch package file name, any case
// ("chunk0patch4.rpkg" -> 4), or empty for any other name.
std::optional<int> Chunk0PatchNumber(std::string_view p_FileName);

// One chunk0 patch package the mod looked at before installing.
struct PatchScan {
    int number = 0;
    pkg::RpkgScan scan;
};

// What the scanned packages below p_OwnPatch say about the scanned file: the
// newest one that holds or deletes it, and the newest one that could not be
// read. DecideInstall and DecideMenuSource decide from it.
struct NewestHolder {
    int patch = -1;       // -1: no package holds or deletes it
    bool deletes = false; // that package deletes it and does not hold it
    int unreadable = -1;  // -1: every package could be read
    std::string unreadableError;
};

NewestHolder FindNewestHolder(std::span<const PatchScan> p_Scans, int p_OwnPatch);

// Whether to install the mod's menu package: only when the newest chunk0 patch below
// kPauseRestartPatch that holds or deletes restart.json is kVanillaRestartPatch
// and holds it, and every package from there up could be read, so the mod's copy
// matches the game's current file. Packages above the mod's that hold
// restart.json win at load; they are listed but do not stop the install.
struct InstallDecision {
    bool install = false;
    std::string reason;            // why not, or "" when installing
    std::vector<int> overriddenBy; // packages above the mod's that also hold restart.json
};

InstallDecision DecideInstall(std::span<const PatchScan> p_Scans);

// What a server response says about the menu files. Log only: shows whether
// the server replaces restart.json, which would mask the local patch.
struct MenuScan {
    size_t menuPaths = 0;                // occurrences of "menusystem/"
    bool restartListed = false;          // "pausemenu/restart.json" appears (e.g. in the blob diff list)
    bool restartBody = false;            // looks like restart.json's own content
    bool dynamicResources = false;       // mentions dynamic_resources (a server-sent package)
    std::vector<std::string> pausePaths; // distinct menusystem/...pause....json paths, at most 16
    // Distinct menusystem/ paths of any menu, at most 16: the menu files a blob
    // diff list makes the game take from the server.
    std::vector<std::string> menuFiles;
};

// A response worth logging in full as restart.json's content: restartBody,
// under 4 KiB and starting with {"$if".
bool IsLoggableRestartBody(const MenuScan& p_Scan, std::string_view p_Text);

MenuScan ScanMenuText(std::string_view p_Text);

// A game event that may carry a penalty when it comes between a restart's
// ContractFailed "OnRestartLevel" and the next ContractStart: CpdSet, any name
// containing Failed, Payout or Merces (except ContractFailed itself), and the
// mission-exit events ContractEnd and ExitInventory.
bool IsPenaltyLookingEvent(std::string_view p_Name);

// The ContractFailed event every restart sends ("Contract ended manually:
// OnRestartLevel"), the mod's and the pause menu's alike.
bool IsRestartEvent(std::string_view p_Name, std::string_view p_Json);

} // namespace np
