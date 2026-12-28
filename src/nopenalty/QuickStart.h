#pragma once

#include "EntityIds.h"
#include "PauseRestart.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The main menu's Freelancer tile goes straight to the safehouse (setting
// freelancer_straight_to_safehouse). The tile's action lives in dashboard.json.
// At start-up the mod copies the game's current dashboard.json, replaces the
// action (SafehouseStartAccept), and puts it in its menu patch package
// (PauseRestart.h). The change is skipped unless the file is byte for byte the
// one the mod was built against. Game Modes > Freelancer is left alone. Pure
// logic; QuickStartGlue.cpp and MenuPackageGlue.cpp do the file and engine parts.
namespace np {

// The Freelancer safehouse's contract id (type evergreen).
inline constexpr std::string_view kSafehouseContractId = "f8ec92c2-4fa2-471e-ae08-545480c746ee";

// The game's dashboard.json the patch is built against (from chunk0patch4.rpkg):
// its size and FNV-1a 64 hash.
inline constexpr size_t kVanillaDashboardSize = 5560;
inline constexpr uint64_t kVanillaDashboardFnv = 0xC4024F7F7794C5ADull;

// The Freelancer tiles in dashboard.json: the VR one (MenuTileTall) and the
// flat one (MenuTileLarge); both carry the same action.
inline constexpr int kFreelancerTiles = 2;

uint64_t Fnv1a64(std::string_view p_Data);

// p_Text is the game's dashboard.json the mod was built against.
bool IsVanillaDashboard(std::string_view p_Text);

// What the mod puts in its place: open the safehouse contract's planning page
// and press its Play as soon as it opens, as the game's own auto-start does.
// The planning page sets up the entrance and loadout; a bare start-contract
// keeps the previous contract's.
std::string_view SafehouseStartAccept();

// The action object inside SafehouseStartAccept()'s array, for other menu
// items that queue it (SafehouseExit.h).
std::string_view SafehouseStartAction();

// p_Text with each Freelancer tile action (open the Freelancer page) replaced by SafehouseStartAccept(),
// or empty unless it holds exactly kFreelancerTiles of them and none of the
// replacement. Pure text edit; the caller checks IsVanillaDashboard first.
std::optional<std::string> PatchDashboardJson(std::string_view p_Text);

// Which chunk0 patch package holds the game's current version of a menu file
// (dashboard.json, replan.json or the Freelancer text file).
struct MenuSource {
    bool ok = false;
    int patch = -1;     // the package to read it from, when ok
    std::string reason; // why not, when !ok
};

// The newest chunk0 patch package below p_OwnPatch that holds the scanned
// file. Not ok when that package deletes it, when none holds it, or when an
// unreadable package is newer than the holder. p_Name names the file in the
// reason.
MenuSource DecideMenuSource(std::span<const PatchScan> p_Scans, int p_OwnPatch, std::string_view p_Name);

// The menu files NoPenalty's menu package (kPauseRestartPatch) may hold.
inline constexpr std::array<uint64_t, 3> kOwnMenuHashes = {kRestartJsonHash, kDashboardJsonHash, kDialogTextHash};

// p_File is NoPenalty's menu package, any version: a version-1 patch package with no
// deletions holding only restart.json (with FreelancerRestartClause()), dashboard.json (with SafehouseStartAccept()
// or an earlier version's start-contract-by-id action), both of type JSON, and the Freelancer text file
// (IsPatchedDialogText, type LOCR), or some of them.
bool IsOwnMenuRpkg(std::span<const uint8_t> p_File);

// The package of the given menu files, in order.
struct MenuFile {
    uint64_t hash = 0;
    std::string data;
    std::string type = "JSON";
};

std::vector<uint8_t> MenuPackage(std::span<const MenuFile> p_Files);

// A server response lists dashboard.json. If that is the blob diff list, the
// game uses the server's copy, masking the change.
bool MentionsDashboardJson(std::string_view p_Text);

} // namespace np
