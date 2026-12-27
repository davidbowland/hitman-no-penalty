#pragma once

#include "EntityIds.h"
#include "PauseRestart.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The pause menu's Exit to Safehouse item in Freelancer missions (setting
// exit_to_safehouse). It leaves the mission with Exit Mission's own actions,
// after queuing the main menu's Freelancer shortcut (SafehouseStartAction) for
// the hub to run. The item lives in replan.json, which the pause menu includes
// between Restart and Exit Mission and which is empty in Freelancer. The mod
// writes its copy to a package of its own, Runtime/chunk0patch<kSafehouseExitPatch>.rpkg,
// and only when the game's file is byte for byte the one the mod was built
// against. Pure logic; SafehouseExitGlue.cpp does the file and engine parts.
namespace np {

// The package's patch number: above the other menu package
// (kPauseRestartPatch) and below SMF's usual chunk<n>patch300.
inline constexpr int kSafehouseExitPatch = 291;

// The game's replan.json the patch is built against (from chunk0patch2.rpkg):
// its size and FNV-1a 64 hash.
inline constexpr size_t kVanillaReplanSize = 1019;
inline constexpr uint64_t kVanillaReplanFnv = 0xCD615D0981AE4C4Dull;

// p_Text is the game's replan.json the mod was built against.
bool IsVanillaReplan(std::string_view p_Text);

// p_Text with an "$else" on its top-level "$if" that shows the item where
// FreelancerRestartClause() holds, or empty when the text does not start with
// {"$if":{"$condition": or end with }}, or already has the exit action. Pure
// text edit; the caller checks IsVanillaReplan first.
std::optional<std::string> PatchReplanJson(std::string_view p_Text);

// p_File is NoPenalty's Exit to Safehouse package, any version: at most 1 MiB,
// a version-1 patch package with no deletions holding only replan.json, of type
// JSON, whose text has the ExitEvergreen page pin and kSafehouseContractId.
// Every version of the item must keep both.
bool IsOwnSafehouseExitRpkg(std::span<const uint8_t> p_File);

// The scanned packages above kSafehouseExitPatch that hold or delete
// replan.json, ascending: if the game mounts one, it wins over the mod's.
std::vector<int> ReplanOverriders(std::span<const PatchScan> p_Scans);

// The packages a raise to kSafehouseExitPatch must not newly mount, from the
// scans of every chunk0 patch on disk: all but the mod's own, which are
// kSafehouseExitPatch and, when p_MenuPackageInstalled (NoPenalty installed it
// this session), kPauseRestartPatch. Without that, a kPauseRestartPatch
// package is another mod's or a leftover.
std::vector<int> OtherPatchesForSafehouseExit(std::span<const PatchScan> p_Scans, bool p_MenuPackageInstalled);

// Whose version of a menu file the game uses.
enum class MountedMenuFile : uint8_t {
    Own,        // the mod's package
    Overridden, // a chunk0 patch above the mod's
    NotMounted, // the mod's package is not among the mounted ones
};

// p_Packages are the mounted packages the file's resource chain names, in any
// order, with or without a folder ("../runtime//chunk0patch290.rpkg").
MountedMenuFile MountedAs(std::span<const std::string_view> p_Packages, int p_OwnPatch);

// The setting's status line while a package from ReplanOverriders is on disk and
// whether the game mounts it isn't known yet.
inline constexpr std::string_view kReplanMayBeReplacedStatus =
    "Another mod may replace this part of the pause menu and hide Exit to Safehouse.";

// The setting's status line once p_Mounted is known, from the one shown so far:
// empty when the item works. Any line but kReplanMayBeReplacedStatus is a
// failure and is kept: it has the more exact reason.
std::string SafehouseExitStatus(std::string_view p_Current, MountedMenuFile p_Mounted);

// A server response lists replan.json. If that is the blob diff list, the game
// uses the server's copy, masking the change.
bool MentionsReplanJson(std::string_view p_Text);

} // namespace np
