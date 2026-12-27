#include "Update.h"

#include "Text.h"

#include <cctype>
#include <cwctype>
#include <chrono>
#include <fstream>
#include <map>
#include <system_error>
#include <thread>

namespace np {

namespace {

constexpr uint32_t kMaxVersionPart = 999'999;

bool IsDigit(char p_Char) {
    return p_Char >= '0' && p_Char <= '9';
}

bool IsSpace(char p_Char) {
    return p_Char == ' ' || p_Char == '\t' || p_Char == '\r' || p_Char == '\n';
}

// A value of a flat JSON object: a string without escapes, or a whole number kept as its digits.
struct FlatValue {
    std::string text;
    bool isString = false;
};

std::optional<std::map<std::string, FlatValue, std::less<>>> ParseFlatObject(std::string_view p_Json,
                                                                             std::string* p_Error) {
    const auto s_Fail = [&](const char* p_Why) {
        if (p_Error)
            *p_Error = p_Why;
        return std::nullopt;
    };

    size_t s_At = 0;
    const auto s_Skip = [&] {
        while (s_At < p_Json.size() && IsSpace(p_Json[s_At]))
            ++s_At;
    };
    // A string without escapes or control characters; s_At is on its opening quote.
    const auto s_String = [&]() -> std::optional<std::string> {
        const size_t s_Start = s_At + 1;
        const size_t s_End = p_Json.find('"', s_Start);

        if (s_End == std::string_view::npos)
            return std::nullopt;

        const std::string_view s_Text = p_Json.substr(s_Start, s_End - s_Start);

        if (s_Text.find('\\') != std::string_view::npos)
            return std::nullopt;

        for (const char s_Char : s_Text)
            if (static_cast<unsigned char>(s_Char) < 0x20)
                return std::nullopt;

        s_At = s_End + 1;
        return std::string(s_Text);
    };

    std::map<std::string, FlatValue, std::less<>> s_Values;

    s_Skip();

    if (s_At >= p_Json.size() || p_Json[s_At] != '{')
        return s_Fail("not a JSON object");

    ++s_At;
    s_Skip();

    if (s_At < p_Json.size() && p_Json[s_At] == '}') {
        ++s_At;
    }
    else {
        while (true) {
            s_Skip();

            if (s_At >= p_Json.size() || p_Json[s_At] != '"')
                return s_Fail("expected a key");

            const std::optional<std::string> s_Key = s_String();

            if (!s_Key)
                return s_Fail("unreadable key");

            s_Skip();

            if (s_At >= p_Json.size() || p_Json[s_At] != ':')
                return s_Fail("expected ':'");

            ++s_At;
            s_Skip();

            if (s_At >= p_Json.size())
                return s_Fail("missing value");

            FlatValue s_Value;

            if (p_Json[s_At] == '"') {
                const std::optional<std::string> s_Text = s_String();

                if (!s_Text)
                    return s_Fail("unreadable string value");

                s_Value = {*s_Text, true};
            }
            else if (IsDigit(p_Json[s_At])) {
                const size_t s_Start = s_At;

                while (s_At < p_Json.size() && IsDigit(p_Json[s_At]))
                    ++s_At;

                s_Value = {std::string(p_Json.substr(s_Start, s_At - s_Start)), false};
            }
            else {
                return s_Fail("values must be strings or whole numbers");
            }

            if (!s_Values.emplace(*s_Key, std::move(s_Value)).second)
                return s_Fail("duplicate key");

            s_Skip();

            if (s_At < p_Json.size() && p_Json[s_At] == ',') {
                ++s_At;
                continue;
            }

            if (s_At < p_Json.size() && p_Json[s_At] == '}') {
                ++s_At;
                break;
            }

            return s_Fail("expected ',' or '}'");
        }
    }

    s_Skip();

    if (s_At != p_Json.size())
        return s_Fail("text after the object");

    return s_Values;
}

// A rename, tried a few times: antivirus often holds a freshly written file open for a moment.
void RenameWithRetry(const std::filesystem::path& p_From, const std::filesystem::path& p_To, std::error_code& p_Error) {
    constexpr int kTries = 5;
    constexpr auto kPause = std::chrono::milliseconds(200);

    for (int s_Try = 1;; ++s_Try) {
        std::filesystem::rename(p_From, p_To, p_Error);

        if (!p_Error || s_Try == kTries)
            return;

        std::this_thread::sleep_for(kPause);
    }
}

bool IsLowerHex(std::string_view p_Text) {
    for (const char s_Char : p_Text) {
        if (!IsDigit(s_Char) && (s_Char < 'a' || s_Char > 'f'))
            return false;
    }

    return true;
}

} // namespace

std::optional<Version> ParseVersion(std::string_view p_Text) {
    if (!p_Text.empty() && (p_Text.front() == 'v' || p_Text.front() == 'V'))
        p_Text.remove_prefix(1);

    uint32_t s_Parts[3] = {};
    size_t s_At = 0;

    for (int s_Part = 0; s_Part < 3; ++s_Part) {
        if (s_Part > 0) {
            if (s_At >= p_Text.size() || p_Text[s_At] != '.')
                return std::nullopt;

            ++s_At;
        }

        const size_t s_Start = s_At;
        uint64_t s_Value = 0;

        while (s_At < p_Text.size() && IsDigit(p_Text[s_At])) {
            s_Value = s_Value * 10 + static_cast<uint64_t>(p_Text[s_At] - '0');

            if (s_Value > kMaxVersionPart)
                return std::nullopt;

            ++s_At;
        }

        if (s_At == s_Start)
            return std::nullopt;

        s_Parts[s_Part] = static_cast<uint32_t>(s_Value);
    }

    // A fourth number ("1.6.0.1") or a trailing '.' is not a version this reads.
    if (s_At < p_Text.size() && (p_Text[s_At] == '.' || IsDigit(p_Text[s_At])))
        return std::nullopt;

    return Version {s_Parts[0], s_Parts[1], s_Parts[2]};
}

std::string VersionText(const Version& p_Version) {
    return std::to_string(p_Version.major) + "." + std::to_string(p_Version.minor) + "." +
           std::to_string(p_Version.patch);
}

std::optional<size_t> ChoiceIndex(std::span<const SettingChoice> p_Choices, std::string_view p_Text) {
    const std::string s_Text = ToLower(Trim(p_Text));

    for (size_t i = 0; i < p_Choices.size(); ++i) {
        if (ToLower(p_Choices[i].value) == s_Text)
            return i;
    }

    return std::nullopt;
}

std::string_view ManifestPath(UpdateChannel p_Channel) {
    // GitHub's "latest" skips drafts and pre-releases; beta-channel holds the newest release's manifest.
    if (p_Channel == UpdateChannel::Beta)
        return "/download/beta-channel/manifest.json";

    return "/latest/download/manifest.json";
}

std::optional<UpdateManifest> ParseUpdateManifest(std::string_view p_Json, std::string* p_Error) {
    const auto s_Fail = [&](std::string p_Why) {
        if (p_Error)
            *p_Error = std::move(p_Why);
        return std::nullopt;
    };

    if (p_Json.size() > kMaxManifestBytes)
        return s_Fail("too large");

    std::string s_ObjectError;
    const auto s_Values = ParseFlatObject(p_Json, &s_ObjectError);

    if (!s_Values)
        return s_Fail(s_ObjectError);

    // The value of p_Key when it is a string (p_String) or a number (!p_String); null otherwise.
    const auto s_Get = [&](std::string_view p_Key, bool p_String) -> const std::string* {
        const auto s_It = s_Values->find(p_Key);
        return s_It == s_Values->end() || s_It->second.isString != p_String ? nullptr : &s_It->second.text;
    };

    UpdateManifest s_Manifest;
    const std::string* s_Version = s_Get("version", true);
    const std::string* s_MinSdk = s_Get("min_sdk", true);
    const std::string* s_Sha = s_Get("sha256", true);
    const std::string* s_Size = s_Get("size", false);

    if (!s_Version || !s_MinSdk || !s_Sha || !s_Size)
        return s_Fail("needs the strings version, min_sdk and sha256 and the number size");

    const std::optional<Version> s_ParsedVersion = ParseVersion(*s_Version);
    const std::optional<Version> s_ParsedSdk = ParseVersion(*s_MinSdk);

    if (!s_ParsedVersion)
        return s_Fail("unreadable version \"" + *s_Version + "\"");

    if (!s_ParsedSdk)
        return s_Fail("unreadable min_sdk \"" + *s_MinSdk + "\"");

    std::string s_Digest = *s_Sha;

    for (char& s_Char : s_Digest)
        s_Char = static_cast<char>(std::tolower(static_cast<unsigned char>(s_Char)));

    if (s_Digest.size() != 64 || !IsLowerHex(s_Digest))
        return s_Fail("sha256 is not 64 hex digits");

    uint64_t s_Bytes = 0;

    for (const char s_Char : *s_Size) {
        if (s_Bytes > kMaxDllBytes)
            break;

        s_Bytes = s_Bytes * 10 + static_cast<uint64_t>(s_Char - '0');
    }

    if (s_Bytes == 0 || s_Bytes > kMaxDllBytes)
        return s_Fail("size out of range");

    s_Manifest.version = *s_ParsedVersion;
    s_Manifest.minSdk = *s_ParsedSdk;
    s_Manifest.sha256 = std::move(s_Digest);
    s_Manifest.size = s_Bytes;
    return s_Manifest;
}

UpdateOffer DecideUpdate(const Version& p_Current, const UpdateManifest& p_Release, const std::optional<Version>& p_Sdk,
                         bool p_GoBack) {
    const bool s_Older = p_Release.version < p_Current;

    if (p_Release.version == p_Current || (s_Older && !p_GoBack))
        return UpdateOffer::UpToDate;

    if (p_Sdk && *p_Sdk < p_Release.minSdk)
        return UpdateOffer::NeedsSdk;

    return s_Older ? UpdateOffer::GoBack : UpdateOffer::Available;
}

bool CheckSettlesGoBack(const Version& p_Current, const Version& p_Release) {
    return p_Release >= p_Current;
}

bool GoBackAfterChannelPick(bool p_Requested, UpdateChannel p_From, UpdateChannel p_To) {
    if (p_To == UpdateChannel::Beta)
        return false;

    return p_From == UpdateChannel::Beta || p_Requested;
}

std::string HexDigest(std::span<const uint8_t> p_Digest) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string s_Text;
    s_Text.reserve(p_Digest.size() * 2);

    for (const uint8_t s_Byte : p_Digest) {
        s_Text.push_back(kHex[s_Byte >> 4]);
        s_Text.push_back(kHex[s_Byte & 0x0F]);
    }

    return s_Text;
}

Version PreviousVersion(const std::optional<std::string_view>& p_Stored, bool p_ExistingInstall,
                        const Version& p_Current) {
    if (!p_Stored)
        return p_ExistingInstall ? Version {} : p_Current;

    return ParseVersion(*p_Stored).value_or(p_Current);
}

std::optional<UpdateNotice> PickUpdateNotice(UpdateStatus p_Status, bool p_StartsItself, bool p_JustUpdated) {
    switch (p_Status) {
        case UpdateStatus::Checking:
        case UpdateStatus::Downloading: return std::nullopt;
        case UpdateStatus::Installed: return UpdateNotice::Installed;
        case UpdateStatus::NeedsSdk: return UpdateNotice::Attention;
        case UpdateStatus::InstallFailed: return p_StartsItself ? UpdateNotice::Attention : UpdateNotice::Available;
        case UpdateStatus::Available: return UpdateNotice::Available;
        case UpdateStatus::Off:
        case UpdateStatus::CheckFailed:
        case UpdateStatus::UpToDate: break;
    }

    return p_JustUpdated ? UpdateNotice::Updated : UpdateNotice::None;
}

UpdateSection PickUpdateSection(UpdateStatus p_Status, bool p_JustUpdated, bool p_GoBack) {
    switch (p_Status) {
        case UpdateStatus::Available: return UpdateSection::Available;
        case UpdateStatus::NeedsSdk: return UpdateSection::NeedsSdk;
        case UpdateStatus::Downloading: return UpdateSection::Downloading;
        case UpdateStatus::Installed: return UpdateSection::Installed;
        case UpdateStatus::InstallFailed: return UpdateSection::Failed;
        case UpdateStatus::Checking:
            if (p_GoBack)
                return UpdateSection::GoBackChecking;

            break;
        case UpdateStatus::CheckFailed:
            if (p_GoBack)
                return UpdateSection::GoBackWaiting;

            break;
        case UpdateStatus::Off:
        case UpdateStatus::UpToDate: break;
    }

    return p_JustUpdated ? UpdateSection::JustUpdated : UpdateSection::Hidden;
}

bool ChannelChangeChecksNow(UpdateStatus p_Status, bool p_DllMissing) {
    switch (p_Status) {
        case UpdateStatus::UpToDate:
        case UpdateStatus::Available:
        case UpdateStatus::NeedsSdk:
        case UpdateStatus::CheckFailed: return true;
        case UpdateStatus::InstallFailed: return !p_DllMissing;
        case UpdateStatus::Off:
        case UpdateStatus::Checking:
        case UpdateStatus::Downloading:
        case UpdateStatus::Installed: break;
    }

    return false;
}

bool RecheckAfterUpdateWork(bool p_WasInstall, UpdateStatus p_Status, bool p_DllMissing, UpdateChannel p_Checked,
                            UpdateChannel p_ReleaseChannel, UpdateChannel p_Now, bool p_GoBack) {
    if (p_Status == UpdateStatus::InstallFailed)
        return !p_DllMissing && p_ReleaseChannel != p_Now;

    if (p_WasInstall)
        return false;

    if (p_GoBack && p_Now == UpdateChannel::Stable &&
        (p_Status == UpdateStatus::UpToDate || p_Status == UpdateStatus::Off))
        return true;

    return ChannelChangeChecksNow(p_Status, p_DllMissing) && p_Checked != p_Now;
}

std::filesystem::path UpdateOldPath(const std::filesystem::path& p_Dll) {
    std::filesystem::path s_Path = p_Dll;
    s_Path += ".old";
    return s_Path;
}

std::filesystem::path UpdateNewPath(const std::filesystem::path& p_Dll) {
    std::filesystem::path s_Path = p_Dll;
    s_Path += ".new";
    return s_Path;
}

InstallResult InstallUpdate(const std::filesystem::path& p_Dll, std::span<const uint8_t> p_Bytes) {
    const std::filesystem::path s_New = UpdateNewPath(p_Dll);
    const std::filesystem::path s_Old = UpdateOldPath(p_Dll);
    std::error_code s_Error;
    InstallResult s_Result;

    const auto s_Fail = [&](std::string p_Why) {
        std::error_code s_Ignored;
        std::filesystem::remove(s_New, s_Ignored);
        s_Result.ok = false;
        s_Result.error = std::move(p_Why);
        return s_Result;
    };

    if (!std::filesystem::is_regular_file(p_Dll, s_Error))
        return s_Fail("couldn't find " + p_Dll.filename().string());

    {
        std::ofstream s_Out(s_New, std::ios::binary | std::ios::trunc);

        if (s_Out)
            s_Out.write(reinterpret_cast<const char*>(p_Bytes.data()), static_cast<std::streamsize>(p_Bytes.size()));

        s_Out.close();

        if (!s_Out)
            return s_Fail("couldn't write " + s_New.filename().string());
    }

    if (std::filesystem::exists(s_Old, s_Error) && !std::filesystem::remove(s_Old, s_Error))
        return s_Fail("couldn't delete " + s_Old.filename().string() + " (" + s_Error.message() + ")");

    RenameWithRetry(p_Dll, s_Old, s_Error);

    if (s_Error)
        return s_Fail("couldn't rename " + p_Dll.filename().string() + " (" + s_Error.message() + ")");

    RenameWithRetry(s_New, p_Dll, s_Error);

    if (s_Error) {
        const std::string s_Why = "couldn't rename " + s_New.filename().string() + " (" + s_Error.message() + ")";
        std::error_code s_Back;
        RenameWithRetry(s_Old, p_Dll, s_Back);
        s_Fail(s_Why);
        s_Result.dllMissing = static_cast<bool>(s_Back);
        return s_Result;
    }

    s_Result.ok = true;
    return s_Result;
}

int RemoveUpdateLeftovers(const std::filesystem::path& p_Dll) {
    int s_Removed = 0;

    for (const std::filesystem::path& s_Path : {UpdateOldPath(p_Dll), UpdateNewPath(p_Dll)}) {
        std::error_code s_Error;

        if (std::filesystem::remove(s_Path, s_Error))
            ++s_Removed;
    }

    return s_Removed;
}

std::filesystem::path OnDiskName(const std::filesystem::path& p_Path) {
    const auto s_Lower = [](std::wstring p_Name) {
        for (wchar_t& s_Char : p_Name)
            s_Char = static_cast<wchar_t>(std::towlower(static_cast<std::wint_t>(s_Char)));

        return p_Name;
    };

    const std::wstring s_Wanted = s_Lower(p_Path.filename().wstring());
    std::optional<std::filesystem::path> s_Found;
    std::error_code s_Error;

    for (std::filesystem::directory_iterator s_It(p_Path.parent_path(), s_Error), s_End; !s_Error && s_It != s_End;
         s_It.increment(s_Error)) {
        if (s_Lower(s_It->path().filename().wstring()) != s_Wanted)
            continue;

        if (s_Found)
            return p_Path; // two spellings (a case-sensitive folder): keep the one given

        s_Found = s_It->path();
    }

    return s_Error || !s_Found ? p_Path : *s_Found;
}

} // namespace np
