#pragma once

// NoPenalty's updater, the parts that need no Windows: version numbers, the release manifest, what to tell the
// player, and swapping the DLL file. UpdateGlue.cpp downloads and runs them.
//
// Each release publishes manifest.json beside NoPenalty.dll (scripts/package.sh). At start-up the mod reads the
// manifest of its update channel: on Stable the newest stable release's, on Beta the newest release's of either
// kind (the beta-channel release holds a copy of it). When its version is newer, the player is told, and the DLL
// is downloaded, checked against the manifest's size and SHA-256, and swapped in. An older version is installed the
// same way only when the player asked for it by picking Stable while on Beta (going back). Windows keeps a loaded
// DLL's file from being overwritten but not from being renamed, so the running DLL is renamed to NoPenalty.dll.old
// and the new one takes its name; the next start loads it and deletes the .old file.

#include "SettingChoice.h"

#include <array>
#include <cstdint>
#include <compare>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace np {

struct Version {
    uint32_t major = 0;
    uint32_t minor = 0;
    uint32_t patch = 0;

    auto operator<=>(const Version&) const = default;
};

// "1.6.0", with an optional leading "v" and anything after the third number that doesn't start with a digit or
// '.' ignored ("4.2.1-dev"). Empty unless it has three numbers below a million.
std::optional<Version> ParseVersion(std::string_view p_Text);

// "1.6.0".
std::string VersionText(const Version& p_Version);

// The update_channel setting: which releases the update check offers.
enum class UpdateChannel : uint8_t { Stable, Beta };

// The ini values and labels; UpdateChannel's value is the index.
inline constexpr std::array<SettingChoice, 2> kUpdateChannels {{{"stable", "Stable"}, {"beta", "Beta"}}};

// The release path (under .../releases) whose manifest.json a channel checks:
// Stable "/latest/download/manifest.json", Beta "/download/beta-channel/manifest.json". Any other value: Stable's.
std::string_view ManifestPath(UpdateChannel p_Channel);

// The largest DLL and manifest the updater downloads.
inline constexpr uint64_t kMaxDllBytes = 64ull * 1024 * 1024;
inline constexpr uint64_t kMaxManifestBytes = 64ull * 1024;

// A release's manifest.json: {"version": "1.6.0", "min_sdk": "4.2.1", "sha256": "<64 hex digits>", "size": N},
// where sha256 and size are NoPenalty.dll's. Other keys are ignored.
struct UpdateManifest {
    Version version;
    Version minSdk;     // the oldest ZHMModSDK the DLL runs on
    std::string sha256; // lower case
    uint64_t size = 0;
};

// The manifest, or empty with the reason in p_Error. Takes a flat JSON object of strings and whole numbers.
std::optional<UpdateManifest> ParseUpdateManifest(std::string_view p_Json, std::string* p_Error = nullptr);

// What the newest release means for this install. p_Sdk is the running ZHMModSDK's version, empty when unknown
// (then not checked).
enum class UpdateOffer : uint8_t {
    UpToDate, // the same version, or an older one the player didn't ask to go back to
    Available,
    NeedsSdk, // newer, or older and asked for, but it needs a newer ZHMModSDK
    GoBack,   // older, and the player asked to go back to it
};

// p_GoBack: the player asked to go back to the channel's release, even when it's older than p_Current.
UpdateOffer DecideUpdate(const Version& p_Current, const UpdateManifest& p_Release, const std::optional<Version>& p_Sdk,
                         bool p_GoBack);

// Whether a check that found p_Release on Stable settles the request to go back: it isn't older than p_Current, so
// there's nothing to go back to. Every UpToDate settles it, or RecheckAfterUpdateWork would check again without end.
bool CheckSettlesGoBack(const Version& p_Current, const Version& p_Release);

// Whether the request to go back to Stable stands after the player picks p_To with p_From in use. p_Requested: it
// stood before. Picking Beta cancels it, picking Stable while on Beta makes it, and picking Stable again keeps it.
bool GoBackAfterChannelPick(bool p_Requested, UpdateChannel p_From, UpdateChannel p_To);

// The digest as 64 lower-case hex digits.
std::string HexDigest(std::span<const uint8_t> p_Digest);

// The version the player last saw a notice for, from the last_version setting: p_Stored as read (empty when
// the key is missing). A missing key means a new install, which has nothing to announce (p_Current), unless
// the ini already had NoPenalty's settings (p_ExistingInstall): that is an install from before the updater, so
// any version counts as newer. An unreadable value announces nothing.
Version PreviousVersion(const std::optional<std::string_view>& p_Stored, bool p_ExistingInstall,
                        const Version& p_Current);

// Where the updater is. Off: Check for updates is off.
enum class UpdateStatus : uint8_t {
    Off,
    Checking,
    CheckFailed,
    UpToDate,
    Available,
    NeedsSdk,
    Downloading,
    Installed, // the new DLL is in place; it runs from the next game start
    InstallFailed,
};

// The one notice shown at the first safehouse visit of a game session.
enum class UpdateNotice : uint8_t {
    None,
    Available, // a newer version is out
    Installed, // installed this session: restart to use it
    Updated,   // this is the first session on a newer version
    Attention, // a newer ZHMModSDK is needed, or an install started without the Update button failed: the settings
               // window says why
};

// The notice for the first safehouse visit, or empty while the updater is still checking or downloading (asked
// again later). p_StartsItself: the install started without the Update button (auto_update, or going back to
// Stable). p_JustUpdated: this session runs a newer version than the player last saw a notice for.
std::optional<UpdateNotice> PickUpdateNotice(UpdateStatus p_Status, bool p_StartsItself, bool p_JustUpdated);

// What the settings window's update section shows; Hidden: nothing.
enum class UpdateSection : uint8_t {
    Hidden,
    Available,
    Downloading,
    Installed,
    NeedsSdk,
    Failed,
    JustUpdated,
    GoBackChecking, // going back to Stable, and still checking for its release
    GoBackWaiting,  // the check failed, so going back to Stable waits for the next one
};

// p_GoBack: the player asked to go back to Stable, that isn't settled yet, and check_for_updates is on.
UpdateSection PickUpdateSection(UpdateStatus p_Status, bool p_JustUpdated, bool p_GoBack);

// Whether a channel change is checked at once: the updater shows a finished check, or a failed install that left
// the DLL in place. Not while it checks or downloads, after an install, or while it says how to put the DLL back.
bool ChannelChangeChecksNow(UpdateStatus p_Status, bool p_DllMissing);

// Whether the update worker checks again as its check (p_WasInstall false) or install ends:
// - The channel moved on: a finished check of p_Checked, or a failed install (DLL in place) of p_ReleaseChannel's
//   release, when p_Now differs. A check leaves the channels matching.
// - A check ended with p_Now Stable and p_GoBack true (the request to go back to Stable stands, and
//   check_for_updates is on). UpToDate: the request came as the check finished, so the check never saw it. Off:
//   check_for_updates was off when the check found an older release, and is on again. The repeated check sees the
//   request, and settles it, installs, or ends in another status.
// So this repeats only if the player changes a setting again.
bool RecheckAfterUpdateWork(bool p_WasInstall, UpdateStatus p_Status, bool p_DllMissing, UpdateChannel p_Checked,
                            UpdateChannel p_ReleaseChannel, UpdateChannel p_Now, bool p_GoBack);

// p_Dll with ".old" or ".new" added ("NoPenalty.dll.old").
std::filesystem::path UpdateOldPath(const std::filesystem::path& p_Dll);
std::filesystem::path UpdateNewPath(const std::filesystem::path& p_Dll);

struct InstallResult {
    bool ok = false;
    // When !ok: what failed, for the log and the settings window.
    std::string error;
    // When !ok: the original DLL was moved to its .old name and couldn't be moved back.
    bool dllMissing = false;
};

// Puts p_Bytes in place of p_Dll: writes them to the .new file, renames p_Dll to the .old name (replacing an
// older .old) and the .new file to p_Dll. Each rename is tried a few times. On failure the original is moved back
// and the .new file deleted.
InstallResult InstallUpdate(const std::filesystem::path& p_Dll, std::span<const uint8_t> p_Bytes);

// Deletes the .old and .new files an earlier install left; returns how many were deleted. Errors are ignored:
// the next start tries again.
int RemoveUpdateLeftovers(const std::filesystem::path& p_Dll);

// p_Path with its file name spelled as in its folder, when exactly one entry matches it ignoring case; otherwise
// p_Path. Proton reports a loaded DLL's name in lower case ("nopenalty.dll"), and renaming to that name would
// change the file's.
std::filesystem::path OnDiskName(const std::filesystem::path& p_Path);

} // namespace np
