#include "doctest.h"

#include "Update.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <vector>

namespace {

using np::UpdateNotice;
using np::UpdateSection;
using np::UpdateStatus;
using np::Version;

constexpr const char* kSha = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

std::string Manifest(const std::string& p_Version = "1.6.0", const std::string& p_MinSdk = "4.2.1",
                     const std::string& p_Sha = kSha, const std::string& p_Size = "8887808") {
    return "{\"version\":\"" + p_Version + "\",\"min_sdk\":\"" + p_MinSdk + "\",\"sha256\":\"" + p_Sha +
           "\",\"size\":" + p_Size + "}";
}

np::UpdateManifest Release(Version p_Version, Version p_MinSdk = {4, 2, 1}) {
    np::UpdateManifest s_Manifest;
    s_Manifest.version = p_Version;
    s_Manifest.minSdk = p_MinSdk;
    s_Manifest.sha256 = kSha;
    s_Manifest.size = 1;
    return s_Manifest;
}

// A fresh directory under the system temp folder, removed at scope exit.
struct TempDir {
    std::filesystem::path path;

    TempDir() {
        std::random_device s_Random;
        path = std::filesystem::temp_directory_path() / ("np-update-test-" + std::to_string(s_Random()));
        std::filesystem::create_directories(path);
    }

    ~TempDir() {
        std::error_code s_Error;
        std::filesystem::remove_all(path, s_Error);
    }
};

void WriteFile(const std::filesystem::path& p_Path, const std::string& p_Text) {
    std::ofstream s_Out(p_Path, std::ios::binary);
    s_Out << p_Text;
}

std::string ReadFile(const std::filesystem::path& p_Path) {
    std::ifstream s_In(p_Path, std::ios::binary);
    return {std::istreambuf_iterator<char>(s_In), std::istreambuf_iterator<char>()};
}

std::vector<uint8_t> Bytes(const std::string& p_Text) {
    return {p_Text.begin(), p_Text.end()};
}

} // namespace

TEST_CASE("update: ParseVersion reads three numbers, an optional v, and ignores a suffix") {
    CHECK(np::ParseVersion("1.6.0") == Version {1, 6, 0});
    CHECK(np::ParseVersion("v1.6.0") == Version {1, 6, 0});
    CHECK(np::ParseVersion("V10.20.30") == Version {10, 20, 30});
    CHECK(np::ParseVersion("4.2.1-dev") == Version {4, 2, 1});
    CHECK(np::ParseVersion("4.2.1 (abc)") == Version {4, 2, 1});

    for (const char* s_Bad : {"", "v", "1", "1.6", "1.6.", "a.b.c", "1.x.0", "1..0", "-1.0.0", "1.6.0.1", "1.6.0.",
                              "1000000.0.0", "99999999999999999999.0.0", " 1.6.0"}) {
        CAPTURE(s_Bad);
        CHECK_FALSE(np::ParseVersion(s_Bad).has_value());
    }
}

TEST_CASE("update: versions order by major, then minor, then patch") {
    CHECK(Version {1, 6, 0} > Version {1, 5, 9});
    CHECK(Version {1, 10, 0} > Version {1, 9, 0});
    CHECK(Version {2, 0, 0} > Version {1, 99, 99});
    CHECK(Version {1, 6, 1} > Version {1, 6, 0});
    CHECK(Version {1, 6, 0} == Version {1, 6, 0});
    CHECK(np::VersionText({1, 10, 3}) == "1.10.3");
}

TEST_CASE("update: ParseUpdateManifest reads the release's manifest") {
    const auto s_Manifest = np::ParseUpdateManifest(Manifest());
    REQUIRE(s_Manifest.has_value());
    CHECK(s_Manifest->version == Version {1, 6, 0});
    CHECK(s_Manifest->minSdk == Version {4, 2, 1});
    CHECK(s_Manifest->sha256 == kSha);
    CHECK(s_Manifest->size == 8887808);
}

TEST_CASE("update: ParseUpdateManifest takes whitespace, any key order, extra keys and an upper-case digest") {
    const std::string s_Json = "\n{\n  \"size\" : 12,\n  \"notes\": \"x\",\n  \"sha256\": \"" + std::string(64, 'A') +
                               "\",\n  \"min_sdk\": \"v4.3.0\",\n  \"version\": \"2.0.0\"\n}\n";
    const auto s_Manifest = np::ParseUpdateManifest(s_Json);
    REQUIRE(s_Manifest.has_value());
    CHECK(s_Manifest->version == Version {2, 0, 0});
    CHECK(s_Manifest->minSdk == Version {4, 3, 0});
    CHECK(s_Manifest->sha256 == std::string(64, 'a'));
    CHECK(s_Manifest->size == 12);
}

TEST_CASE("update: ParseUpdateManifest refuses a manifest it can't trust") {
    const std::array<std::string, 17> s_Bad {
        "",
        "[]",
        "{}",
        "not json",
        Manifest() + "x",
        Manifest("1.6"),
        Manifest("1.6.0", "four"),
        Manifest("1.6.0", "4.2.1", "abc"),
        Manifest("1.6.0", "4.2.1", std::string(63, 'a') + "g"),
        Manifest("1.6.0", "4.2.1", kSha, "0"),
        Manifest("1.6.0", "4.2.1", kSha, "\"12\""),
        Manifest("1.6.0", "4.2.1", kSha, "67108865"),
        Manifest("1.6.0", "4.2.1", kSha, "99999999999999999999999"),
        Manifest("1.6.0", "4.2.1", kSha, "-1"),
        "{\"version\":\"1.6.0\",\"min_sdk\":\"4.2.1\",\"sha256\":\"" + std::string(kSha) + "\"}",
        "{\"version\":\"1.6.0\",\"version\":\"1.7.0\",\"min_sdk\":\"4.2.1\",\"sha256\":\"" + std::string(kSha) +
            "\",\"size\":1}",
        "{\"version\":\"1.6\\u0030.0\",\"min_sdk\":\"4.2.1\",\"sha256\":\"" + std::string(kSha) + "\",\"size\":1}",
    };

    for (const std::string& s_Json : s_Bad) {
        CAPTURE(s_Json);
        std::string s_Error;
        CHECK_FALSE(np::ParseUpdateManifest(s_Json, &s_Error).has_value());
        CHECK_FALSE(s_Error.empty());
    }

    CHECK_FALSE(np::ParseUpdateManifest(std::string(np::kMaxManifestBytes + 1, ' ')).has_value());
}

TEST_CASE("update: ParseUpdateManifest refuses control characters as it does escapes") {
    std::string s_EscapeError;
    CHECK_FALSE(np::ParseUpdateManifest(Manifest("1.6\\u0030.0"), &s_EscapeError).has_value());
    REQUIRE_FALSE(s_EscapeError.empty());

    for (const std::string& s_Version : {std::string("1.6.0\n"), std::string("1.6.0\x01")}) {
        CAPTURE(s_Version);
        std::string s_Error;
        CHECK_FALSE(np::ParseUpdateManifest(Manifest(s_Version), &s_Error).has_value());
        CHECK(s_Error == s_EscapeError);
    }

    CHECK(np::ParseUpdateManifest(Manifest()).has_value());
}

TEST_CASE("update: without a request to go back, DecideUpdate offers only a newer release the SDK can run") {
    const Version s_Current {1, 5, 0};

    CHECK(np::DecideUpdate(s_Current, Release({1, 4, 0}), Version {4, 2, 1}, false) == np::UpdateOffer::UpToDate);
    CHECK(np::DecideUpdate(s_Current, Release({1, 5, 0}), Version {4, 2, 1}, false) == np::UpdateOffer::UpToDate);
    CHECK(np::DecideUpdate(s_Current, Release({1, 6, 0}), Version {4, 2, 1}, false) == np::UpdateOffer::Available);
    CHECK(np::DecideUpdate(s_Current, Release({1, 6, 0}, {4, 3, 0}), Version {4, 2, 1}, false) ==
          np::UpdateOffer::NeedsSdk);
    CHECK(np::DecideUpdate(s_Current, Release({1, 6, 0}, {4, 3, 0}), Version {4, 3, 0}, false) ==
          np::UpdateOffer::Available);
    // An SDK version that couldn't be read isn't held against the release.
    CHECK(np::DecideUpdate(s_Current, Release({1, 6, 0}, {4, 3, 0}), std::nullopt, false) ==
          np::UpdateOffer::Available);
    // An older release that needs a newer SDK is still just older.
    CHECK(np::DecideUpdate(s_Current, Release({1, 4, 0}, {9, 0, 0}), Version {4, 2, 1}, false) ==
          np::UpdateOffer::UpToDate);
}

TEST_CASE("update: DecideUpdate goes back to an older release when the player asked to") {
    const Version s_Current {1, 6, 4};

    CHECK(np::DecideUpdate(s_Current, Release({1, 6, 0}), Version {4, 2, 1}, true) == np::UpdateOffer::GoBack);
    CHECK(np::DecideUpdate(s_Current, Release({1, 6, 4}), Version {4, 2, 1}, true) == np::UpdateOffer::UpToDate);
    CHECK(np::DecideUpdate(s_Current, Release({1, 7, 0}), Version {4, 2, 1}, true) == np::UpdateOffer::Available);
    // The SDK is checked for an older release too, when its version is known.
    CHECK(np::DecideUpdate(s_Current, Release({1, 6, 0}, {4, 3, 0}), Version {4, 2, 1}, true) ==
          np::UpdateOffer::NeedsSdk);
    CHECK(np::DecideUpdate(s_Current, Release({1, 7, 0}, {4, 3, 0}), Version {4, 2, 1}, true) ==
          np::UpdateOffer::NeedsSdk);
    CHECK(np::DecideUpdate(s_Current, Release({1, 6, 0}, {4, 3, 0}), std::nullopt, true) == np::UpdateOffer::GoBack);
    CHECK(np::DecideUpdate(s_Current, Release({1, 7, 0}, {4, 3, 0}), std::nullopt, true) == np::UpdateOffer::Available);
    // The same version needs nothing installed, whatever SDK it names.
    CHECK(np::DecideUpdate(s_Current, Release({1, 6, 4}, {4, 3, 0}), Version {4, 2, 1}, true) ==
          np::UpdateOffer::UpToDate);
}

TEST_CASE("update: only picking Stable while on Beta asks to go back, and picking Beta cancels it") {
    using enum np::UpdateChannel;

    for (const bool s_Requested : {false, true}) {
        CAPTURE(s_Requested);
        CHECK(np::GoBackAfterChannelPick(s_Requested, Beta, Stable));
        CHECK_FALSE(np::GoBackAfterChannelPick(s_Requested, Stable, Beta));
        CHECK_FALSE(np::GoBackAfterChannelPick(s_Requested, Beta, Beta));
        CHECK(np::GoBackAfterChannelPick(s_Requested, Stable, Stable) == s_Requested);
    }
}

TEST_CASE("update: a check settles the request to go back unless the release is older") {
    const Version s_Current {1, 6, 4};

    CHECK_FALSE(np::CheckSettlesGoBack(s_Current, {1, 6, 3}));
    CHECK_FALSE(np::CheckSettlesGoBack(s_Current, {1, 5, 9}));
    CHECK(np::CheckSettlesGoBack(s_Current, {1, 6, 4}));
    CHECK(np::CheckSettlesGoBack(s_Current, {1, 6, 5}));
    CHECK(np::CheckSettlesGoBack(s_Current, {2, 0, 0}));
}

TEST_CASE("update: a check for going back that ends up to date doesn't check again") {
    using enum np::UpdateChannel;
    const Version s_Current {1, 6, 4};

    for (const Version& s_Release : {Version {1, 6, 0}, Version {1, 6, 4}, Version {1, 7, 0}}) {
        CAPTURE(np::VersionText(s_Release));
        const bool s_UpToDate =
            np::DecideUpdate(s_Current, Release(s_Release), std::nullopt, true) == np::UpdateOffer::UpToDate;
        const bool s_StillRequested = !np::CheckSettlesGoBack(s_Current, s_Release);
        CHECK(s_UpToDate == (s_Release == s_Current));

        if (s_UpToDate)
            CHECK_FALSE(np::RecheckAfterUpdateWork(false, UpdateStatus::UpToDate, false, Stable, Stable, Stable,
                                                   s_StillRequested));
    }
}

TEST_CASE("update: ManifestPath picks each channel's manifest") {
    CHECK(np::ManifestPath(np::UpdateChannel::Stable) == "/latest/download/manifest.json");
    CHECK(np::ManifestPath(np::UpdateChannel::Beta) == "/download/beta-channel/manifest.json");
    CHECK(np::ManifestPath(static_cast<np::UpdateChannel>(7)) == "/latest/download/manifest.json");
}

TEST_CASE("update: ChoiceIndex finds an update channel, ignoring case and surrounding spaces") {
    CHECK(np::ChoiceIndex(np::kUpdateChannels, "stable") == 0u);
    CHECK(np::ChoiceIndex(np::kUpdateChannels, "beta") == 1u);
    CHECK(np::ChoiceIndex(np::kUpdateChannels, " Beta\t") == 1u);
    CHECK(np::ChoiceIndex(np::kUpdateChannels, "STABLE\r") == 0u);
    CHECK(np::ChoiceIndex(np::kUpdateChannels, "") == std::nullopt);
    CHECK(np::ChoiceIndex(np::kUpdateChannels, "nightly") == std::nullopt);
    CHECK(np::ChoiceIndex(np::kUpdateChannels, "be ta") == std::nullopt);
    CHECK(np::ChoiceIndex({}, "stable") == std::nullopt);
}

TEST_CASE("update: HexDigest writes lower-case hex") {
    const std::array<uint8_t, 4> s_Digest {0x00, 0x0f, 0xa5, 0xff};
    CHECK(np::HexDigest(s_Digest) == "000fa5ff");
}

TEST_CASE("update: PreviousVersion reads the stored version; a missing key is new only on a fresh install") {
    const Version s_Current {1, 6, 0};

    CHECK(np::PreviousVersion(std::string_view("1.5.0"), true, s_Current) == Version {1, 5, 0});
    CHECK(np::PreviousVersion(std::string_view("1.6.0"), true, s_Current) == s_Current);
    // A new install has nothing to announce; an install from before the updater does.
    CHECK(np::PreviousVersion(std::nullopt, false, s_Current) == s_Current);
    CHECK(np::PreviousVersion(std::nullopt, true, s_Current) == Version {});
    // An unreadable value announces nothing.
    CHECK(np::PreviousVersion(std::string_view("junk"), true, s_Current) == s_Current);
}

TEST_CASE("update: PickUpdateNotice waits while checking or downloading") {
    for (const bool s_StartsItself : {false, true}) {
        for (const bool s_Just : {false, true}) {
            CHECK_FALSE(np::PickUpdateNotice(UpdateStatus::Checking, s_StartsItself, s_Just).has_value());
            CHECK_FALSE(np::PickUpdateNotice(UpdateStatus::Downloading, s_StartsItself, s_Just).has_value());
        }
    }
}

TEST_CASE("update: PickUpdateNotice follows the updater's status, else announces a just-updated version") {
    CHECK(np::PickUpdateNotice(UpdateStatus::Available, false, false) == UpdateNotice::Available);
    CHECK(np::PickUpdateNotice(UpdateStatus::Available, false, true) == UpdateNotice::Available);
    CHECK(np::PickUpdateNotice(UpdateStatus::Installed, true, false) == UpdateNotice::Installed);
    CHECK(np::PickUpdateNotice(UpdateStatus::Installed, false, true) == UpdateNotice::Installed);

    // A newer SDK is needed, or an install started without the Update button (auto_update, or going back to Stable)
    // failed: the settings window says why. When the player chose Update, an install that failed is still just an
    // update that's available.
    CHECK(np::PickUpdateNotice(UpdateStatus::NeedsSdk, true, false) == UpdateNotice::Attention);
    CHECK(np::PickUpdateNotice(UpdateStatus::NeedsSdk, false, false) == UpdateNotice::Attention);
    CHECK(np::PickUpdateNotice(UpdateStatus::InstallFailed, true, false) == UpdateNotice::Attention);
    CHECK(np::PickUpdateNotice(UpdateStatus::InstallFailed, false, false) == UpdateNotice::Available);

    for (const UpdateStatus s_Status : {UpdateStatus::Off, UpdateStatus::CheckFailed, UpdateStatus::UpToDate}) {
        CAPTURE(static_cast<int>(s_Status));
        CHECK(np::PickUpdateNotice(s_Status, false, true) == UpdateNotice::Updated);
        CHECK(np::PickUpdateNotice(s_Status, true, true) == UpdateNotice::Updated);
        CHECK(np::PickUpdateNotice(s_Status, false, false) == UpdateNotice::None);
    }
}

TEST_CASE("update: PickUpdateSection follows the updater's status, else shows a just-updated version") {
    CHECK(np::PickUpdateSection(UpdateStatus::Available, true, false) == UpdateSection::Available);
    CHECK(np::PickUpdateSection(UpdateStatus::NeedsSdk, false, false) == UpdateSection::NeedsSdk);
    CHECK(np::PickUpdateSection(UpdateStatus::Downloading, false, false) == UpdateSection::Downloading);
    CHECK(np::PickUpdateSection(UpdateStatus::Installed, true, false) == UpdateSection::Installed);
    CHECK(np::PickUpdateSection(UpdateStatus::InstallFailed, false, false) == UpdateSection::Failed);

    for (const UpdateStatus s_Status :
         {UpdateStatus::Off, UpdateStatus::Checking, UpdateStatus::CheckFailed, UpdateStatus::UpToDate}) {
        CAPTURE(static_cast<int>(s_Status));
        CHECK(np::PickUpdateSection(s_Status, true, false) == UpdateSection::JustUpdated);
        CHECK(np::PickUpdateSection(s_Status, false, false) == UpdateSection::Hidden);
    }
}

TEST_CASE("update: PickUpdateSection shows the check that going back waits for, and changes nothing else") {
    for (const bool s_Just : {false, true}) {
        CAPTURE(s_Just);
        CHECK(np::PickUpdateSection(UpdateStatus::Checking, s_Just, true) == UpdateSection::GoBackChecking);
        CHECK(np::PickUpdateSection(UpdateStatus::CheckFailed, s_Just, true) == UpdateSection::GoBackWaiting);

        for (const UpdateStatus s_Status :
             {UpdateStatus::Off, UpdateStatus::UpToDate, UpdateStatus::Available, UpdateStatus::NeedsSdk,
              UpdateStatus::Downloading, UpdateStatus::Installed, UpdateStatus::InstallFailed}) {
            CAPTURE(static_cast<int>(s_Status));
            CHECK(np::PickUpdateSection(s_Status, s_Just, true) == np::PickUpdateSection(s_Status, s_Just, false));
        }
    }
}

TEST_CASE("update: ChannelChangeChecksNow checks after a finished check or a failed install with the DLL in place") {
    for (const UpdateStatus s_Status :
         {UpdateStatus::UpToDate, UpdateStatus::Available, UpdateStatus::NeedsSdk, UpdateStatus::CheckFailed}) {
        CAPTURE(static_cast<int>(s_Status));
        CHECK(np::ChannelChangeChecksNow(s_Status, false));
    }

    CHECK(np::ChannelChangeChecksNow(UpdateStatus::InstallFailed, false));
    // The steps to put the DLL back stay shown.
    CHECK_FALSE(np::ChannelChangeChecksNow(UpdateStatus::InstallFailed, true));

    for (const UpdateStatus s_Status :
         {UpdateStatus::Off, UpdateStatus::Checking, UpdateStatus::Downloading, UpdateStatus::Installed}) {
        CAPTURE(static_cast<int>(s_Status));
        CHECK_FALSE(np::ChannelChangeChecksNow(s_Status, false));
    }
}

TEST_CASE("update: RecheckAfterUpdateWork checks again when the channel moved past the work's result") {
    using np::UpdateChannel;
    constexpr UpdateChannel s_Stable = UpdateChannel::Stable;
    constexpr UpdateChannel s_Beta = UpdateChannel::Beta;

    for (const bool s_GoBack : {false, true}) {
        CAPTURE(s_GoBack);

        // A finished check of the old channel checks again.
        for (const UpdateStatus s_Status :
             {UpdateStatus::UpToDate, UpdateStatus::Available, UpdateStatus::NeedsSdk, UpdateStatus::CheckFailed}) {
            CAPTURE(static_cast<int>(s_Status));
            CHECK(np::RecheckAfterUpdateWork(false, s_Status, false, s_Stable, s_Stable, s_Beta, s_GoBack));
            CHECK(np::RecheckAfterUpdateWork(false, s_Status, false, s_Beta, s_Beta, s_Stable, s_GoBack));
            CHECK_FALSE(np::RecheckAfterUpdateWork(false, s_Status, false, s_Beta, s_Stable, s_Beta, s_GoBack));
        }

        // A failed install of the old channel's release checks the new one, after a check or an install.
        for (const bool s_WasInstall : {false, true}) {
            CAPTURE(s_WasInstall);
            CHECK(np::RecheckAfterUpdateWork(s_WasInstall, UpdateStatus::InstallFailed, false, s_Stable, s_Stable,
                                             s_Beta, s_GoBack));
            CHECK(np::RecheckAfterUpdateWork(s_WasInstall, UpdateStatus::InstallFailed, false, s_Beta, s_Beta, s_Stable,
                                             s_GoBack));
            CHECK_FALSE(np::RecheckAfterUpdateWork(s_WasInstall, UpdateStatus::InstallFailed, false, s_Beta, s_Beta,
                                                   s_Beta, s_GoBack));
            CHECK_FALSE(np::RecheckAfterUpdateWork(s_WasInstall, UpdateStatus::InstallFailed, false, s_Stable, s_Stable,
                                                   s_Stable, s_GoBack));
            // The steps to put the DLL back stay shown.
            CHECK_FALSE(np::RecheckAfterUpdateWork(s_WasInstall, UpdateStatus::InstallFailed, true, s_Stable, s_Stable,
                                                   s_Beta, s_GoBack));
        }

        // An install that didn't fail doesn't check.
        CHECK_FALSE(
            np::RecheckAfterUpdateWork(true, UpdateStatus::Installed, false, s_Stable, s_Stable, s_Beta, s_GoBack));
        CHECK_FALSE(
            np::RecheckAfterUpdateWork(false, UpdateStatus::Installed, false, s_Stable, s_Stable, s_Beta, s_GoBack));
        // An install with nothing to install leaves the status as it was.
        CHECK_FALSE(
            np::RecheckAfterUpdateWork(true, UpdateStatus::Available, false, s_Stable, s_Stable, s_Beta, s_GoBack));

        // A status mid-way doesn't check.
        for (const UpdateStatus s_Status : {UpdateStatus::Off, UpdateStatus::Checking, UpdateStatus::Downloading}) {
            CAPTURE(static_cast<int>(s_Status));
            CHECK_FALSE(np::RecheckAfterUpdateWork(false, s_Status, false, s_Stable, s_Stable, s_Beta, s_GoBack));
        }
    }
}

TEST_CASE("update: RecheckAfterUpdateWork checks Stable again for a request to go back that the check missed") {
    using np::UpdateChannel;
    constexpr UpdateChannel s_Stable = UpdateChannel::Stable;

    for (const UpdateStatus s_Status : {UpdateStatus::UpToDate, UpdateStatus::Off}) {
        CAPTURE(static_cast<int>(s_Status));
        CHECK(np::RecheckAfterUpdateWork(false, s_Status, false, s_Stable, s_Stable, s_Stable, true));
        CHECK_FALSE(np::RecheckAfterUpdateWork(false, s_Status, false, s_Stable, s_Stable, s_Stable, false));
        // Only a check misses it.
        CHECK_FALSE(np::RecheckAfterUpdateWork(true, s_Status, false, s_Stable, s_Stable, s_Stable, true));
    }

    // Every other status on Stable has its own box or button; on Beta there is nothing to go back to.
    for (const bool s_WasInstall : {false, true}) {
        for (const bool s_DllMissing : {false, true}) {
            for (const UpdateStatus s_Status :
                 {UpdateStatus::Checking, UpdateStatus::CheckFailed, UpdateStatus::Available, UpdateStatus::NeedsSdk,
                  UpdateStatus::Downloading, UpdateStatus::Installed, UpdateStatus::InstallFailed}) {
                CAPTURE(s_WasInstall);
                CAPTURE(s_DllMissing);
                CAPTURE(static_cast<int>(s_Status));
                CHECK_FALSE(np::RecheckAfterUpdateWork(s_WasInstall, s_Status, s_DllMissing, s_Stable, s_Stable,
                                                       s_Stable, true));
            }
        }
    }

    for (const UpdateStatus s_Status : {UpdateStatus::UpToDate, UpdateStatus::Off}) {
        CAPTURE(static_cast<int>(s_Status));
        CHECK_FALSE(np::RecheckAfterUpdateWork(false, s_Status, false, UpdateChannel::Beta, UpdateChannel::Beta,
                                               UpdateChannel::Beta, true));
    }
}

TEST_CASE("update: InstallUpdate swaps the DLL and keeps the old one as .old") {
    TempDir s_Dir;
    const auto s_Dll = s_Dir.path / "NoPenalty.dll";
    WriteFile(s_Dll, "old build");
    // A .old from an earlier update is replaced.
    WriteFile(np::UpdateOldPath(s_Dll), "older build");

    const np::InstallResult s_Result = np::InstallUpdate(s_Dll, Bytes("new build"));

    CHECK(s_Result.ok);
    CHECK(s_Result.error.empty());
    CHECK(ReadFile(s_Dll) == "new build");
    CHECK(ReadFile(np::UpdateOldPath(s_Dll)) == "old build");
    CHECK_FALSE(std::filesystem::exists(np::UpdateNewPath(s_Dll)));
    CHECK(np::UpdateOldPath(s_Dll).filename() == "NoPenalty.dll.old");
    CHECK(np::UpdateNewPath(s_Dll).filename() == "NoPenalty.dll.new");
}

TEST_CASE("update: InstallUpdate changes nothing when the DLL isn't there") {
    TempDir s_Dir;
    const auto s_Dll = s_Dir.path / "NoPenalty.dll";

    const np::InstallResult s_Result = np::InstallUpdate(s_Dll, Bytes("new build"));

    CHECK_FALSE(s_Result.ok);
    CHECK_FALSE(s_Result.error.empty());
    CHECK_FALSE(s_Result.dllMissing);
    CHECK_FALSE(std::filesystem::exists(s_Dll));
    CHECK_FALSE(std::filesystem::exists(np::UpdateNewPath(s_Dll)));
}

TEST_CASE("update: InstallUpdate changes nothing when the .old file can't be replaced") {
    TempDir s_Dir;
    const auto s_Dll = s_Dir.path / "NoPenalty.dll";
    WriteFile(s_Dll, "old build");
    // A non-empty directory in the .old file's place can't be removed as a file.
    std::filesystem::create_directories(np::UpdateOldPath(s_Dll) / "inside");

    const np::InstallResult s_Result = np::InstallUpdate(s_Dll, Bytes("new build"));

    CHECK_FALSE(s_Result.ok);
    CHECK_FALSE(s_Result.dllMissing);
    CHECK(ReadFile(s_Dll) == "old build");
    CHECK_FALSE(std::filesystem::exists(np::UpdateNewPath(s_Dll)));
}

TEST_CASE("update: RemoveUpdateLeftovers deletes the .old and .new files only") {
    TempDir s_Dir;
    const auto s_Dll = s_Dir.path / "NoPenalty.dll";
    WriteFile(s_Dll, "build");
    WriteFile(np::UpdateOldPath(s_Dll), "old");
    WriteFile(np::UpdateNewPath(s_Dll), "new");

    CHECK(np::RemoveUpdateLeftovers(s_Dll) == 2);
    CHECK(std::filesystem::exists(s_Dll));
    CHECK_FALSE(std::filesystem::exists(np::UpdateOldPath(s_Dll)));
    CHECK_FALSE(std::filesystem::exists(np::UpdateNewPath(s_Dll)));
    CHECK(np::RemoveUpdateLeftovers(s_Dll) == 0);
}

TEST_CASE("update: OnDiskName keeps the file's own spelling") {
    TempDir s_Dir;
    const auto s_Dll = s_Dir.path / "NoPenalty.dll";
    WriteFile(s_Dll, "build");

    CHECK(np::OnDiskName(s_Dir.path / "nopenalty.dll") == s_Dll);
    CHECK(np::OnDiskName(s_Dll) == s_Dll);
    CHECK(np::OnDiskName(s_Dir.path / "Missing.dll") == s_Dir.path / "Missing.dll");
    CHECK(np::OnDiskName(s_Dir.path / "missing" / "nopenalty.dll") == s_Dir.path / "missing" / "nopenalty.dll");

    // A case-sensitive folder holding two spellings: the one given.
    WriteFile(s_Dir.path / "nopenalty.dll", "other build");
    CHECK(np::OnDiskName(s_Dir.path / "nopenalty.dll") == s_Dir.path / "nopenalty.dll");
    CHECK(np::OnDiskName(s_Dir.path / "NOPENALTY.dll") == s_Dir.path / "NOPENALTY.dll");
}
