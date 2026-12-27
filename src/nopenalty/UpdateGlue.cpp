// The updater's Windows side: the start-up check, the download and the install (Update.h has the rest). The
// work runs on m_UpdateThread; the overlay reads m_Update.
#include <Common.h> // Windows.h with NOMINMAX, as the SDK headers need

#include "NoPenalty.h"

#include "NoPenaltyInternal.h"
#include "ModLog.h"

#include <IModSDK.h>

#include <bcrypt.h>
#include <shellapi.h>
#include <winhttp.h>

#include <array>
#include <exception>
#include <string>
#include <string_view>
#include <utility>

using np::Log;
using np::LogError;
using namespace npglue;

namespace {

constexpr std::string_view kReleases = "https://github.com/davidbowland/hitman-no-penalty/releases";
constexpr const wchar_t* kUserAgent = L"NoPenalty-updater";
// WinHttpSetTimeouts: name resolution, connect, send, and each receive.
constexpr int kResolveMs = 10'000;
constexpr int kConnectMs = 10'000;
constexpr int kSendMs = 15'000;
constexpr int kReceiveMs = 30'000;

class InternetHandle {
public:
    explicit InternetHandle(HINTERNET p_Handle) : m_Handle(p_Handle) {}
    ~InternetHandle() {
        if (m_Handle)
            WinHttpCloseHandle(m_Handle);
    }
    InternetHandle(const InternetHandle&) = delete;
    InternetHandle& operator=(const InternetHandle&) = delete;

    HINTERNET get() const { return m_Handle; }
    explicit operator bool() const { return m_Handle != nullptr; }

private:
    HINTERNET m_Handle;
};

struct HttpResult {
    bool ok = false;
    std::string body;
    std::string error; // for the log
};

// The channel's ini value ("stable", "beta"), for the log.
std::string_view ChannelName(np::UpdateChannel p_Channel) {
    const size_t s_Index = static_cast<size_t>(p_Channel);
    return np::kUpdateChannels[s_Index < np::kUpdateChannels.size() ? s_Index : 0].value;
}

std::string LastErrorText(std::string_view p_Step) {
    return fmt::format("{} failed (error {})", p_Step, GetLastError());
}

// GETs an https URL (following redirects) into memory, at most p_MaxBytes. p_Received and p_Total, when given,
// follow the download for a progress bar. Gives up when p_Stop is requested.
HttpResult HttpGet(std::string_view p_Url, uint64_t p_MaxBytes, std::atomic<uint64_t>* p_Received,
                   std::atomic<uint64_t>* p_Total, const std::stop_token& p_Stop) {
    HttpResult s_Result;
    const std::wstring s_Url(p_Url.begin(), p_Url.end()); // the URLs are ASCII
    URL_COMPONENTS s_Parts {};
    s_Parts.dwStructSize = sizeof(s_Parts);
    s_Parts.dwHostNameLength = static_cast<DWORD>(-1);
    s_Parts.dwUrlPathLength = static_cast<DWORD>(-1);
    s_Parts.dwExtraInfoLength = static_cast<DWORD>(-1);

    if (!WinHttpCrackUrl(s_Url.c_str(), 0, 0, &s_Parts) || s_Parts.nScheme != INTERNET_SCHEME_HTTPS) {
        s_Result.error = "not an https URL";
        return s_Result;
    }

    const std::wstring s_Host(s_Parts.lpszHostName, s_Parts.dwHostNameLength);
    const std::wstring s_Path(s_Parts.lpszUrlPath, s_Parts.dwUrlPathLength + s_Parts.dwExtraInfoLength);

    // Windows 8.1 and later find the proxy themselves; older ones (and Wine without it) use the default.
    HINTERNET s_Opened =
        WinHttpOpen(kUserAgent, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);

    if (!s_Opened)
        s_Opened = WinHttpOpen(kUserAgent, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                               WINHTTP_NO_PROXY_BYPASS, 0);

    const InternetHandle s_Session(s_Opened);

    if (!s_Session) {
        s_Result.error = LastErrorText("WinHttpOpen");
        return s_Result;
    }

    WinHttpSetTimeouts(s_Session.get(), kResolveMs, kConnectMs, kSendMs, kReceiveMs);

    DWORD s_Protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
#ifdef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
    s_Protocols |= WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
#endif

    if (!WinHttpSetOption(s_Session.get(), WINHTTP_OPTION_SECURE_PROTOCOLS, &s_Protocols, sizeof(s_Protocols))) {
        s_Protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
        WinHttpSetOption(s_Session.get(), WINHTTP_OPTION_SECURE_PROTOCOLS, &s_Protocols, sizeof(s_Protocols));
    }

    const InternetHandle s_Connection(WinHttpConnect(s_Session.get(), s_Host.c_str(), s_Parts.nPort, 0));

    if (!s_Connection) {
        s_Result.error = LastErrorText("WinHttpConnect");
        return s_Result;
    }

    const InternetHandle s_Request(WinHttpOpenRequest(s_Connection.get(), L"GET", s_Path.c_str(), nullptr,
                                                      WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                      WINHTTP_FLAG_SECURE));

    if (!s_Request) {
        s_Result.error = LastErrorText("WinHttpOpenRequest");
        return s_Result;
    }

    if (!WinHttpSendRequest(s_Request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(s_Request.get(), nullptr)) {
        s_Result.error = LastErrorText("the request");
        return s_Result;
    }

    DWORD s_Status = 0;
    DWORD s_Size = sizeof(s_Status);

    if (!WinHttpQueryHeaders(s_Request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &s_Status, &s_Size, WINHTTP_NO_HEADER_INDEX)) {
        s_Result.error = LastErrorText("reading the status");
        return s_Result;
    }

    if (s_Status != 200) {
        s_Result.error = fmt::format("HTTP {}", s_Status);
        return s_Result;
    }

    DWORD s_Length = 0;
    s_Size = sizeof(s_Length);

    if (WinHttpQueryHeaders(s_Request.get(), WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &s_Length, &s_Size, WINHTTP_NO_HEADER_INDEX)) {
        if (s_Length > p_MaxBytes) {
            s_Result.error = fmt::format("{} bytes is more than the {} expected", s_Length, p_MaxBytes);
            return s_Result;
        }

        if (p_Total)
            p_Total->store(s_Length);
    }

    while (true) {
        if (p_Stop.stop_requested()) {
            s_Result.error = "stopped";
            return s_Result;
        }

        DWORD s_Available = 0;

        if (!WinHttpQueryDataAvailable(s_Request.get(), &s_Available)) {
            s_Result.error = LastErrorText("receiving");
            return s_Result;
        }

        if (s_Available == 0)
            break;

        if (s_Result.body.size() + s_Available > p_MaxBytes) {
            s_Result.error = fmt::format("more than the {} bytes expected", p_MaxBytes);
            return s_Result;
        }

        const size_t s_At = s_Result.body.size();
        s_Result.body.resize(s_At + s_Available);
        DWORD s_Read = 0;

        if (!WinHttpReadData(s_Request.get(), s_Result.body.data() + s_At, s_Available, &s_Read)) {
            s_Result.error = LastErrorText("reading");
            return s_Result;
        }

        s_Result.body.resize(s_At + s_Read);

        if (p_Received)
            p_Received->store(s_Result.body.size());
    }

    s_Result.ok = true;
    return s_Result;
}

// The SHA-256 of p_Bytes in hex, or empty when Windows can't compute it.
std::string Sha256Hex(std::string_view p_Bytes) {
    BCRYPT_ALG_HANDLE s_Algorithm = nullptr;

    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&s_Algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0)))
        return {};

    std::array<uint8_t, 32> s_Digest {};
    const NTSTATUS s_Status =
        BCryptHash(s_Algorithm, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<char*>(p_Bytes.data())),
                   static_cast<ULONG>(p_Bytes.size()), s_Digest.data(), static_cast<ULONG>(s_Digest.size()));
    BCryptCloseAlgorithmProvider(s_Algorithm, 0);

    return BCRYPT_SUCCESS(s_Status) ? np::HexDigest(s_Digest) : std::string();
}

} // namespace

std::string NoPenalty::ReleaseUrl(const np::Version& p_Version) {
    return fmt::format("{}/tag/v{}", kReleases, np::VersionText(p_Version));
}

bool NoPenalty::OpenUrl(std::string_view p_Tag, std::string_view p_What, const std::string& p_Url) {
    const std::wstring s_Url(p_Url.begin(), p_Url.end()); // the URLs are ASCII
    const auto s_Code =
        reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", s_Url.c_str(), nullptr, nullptr, SW_SHOWNORMAL));

    if (s_Code <= 32) {
        LogError("{}: couldn't open {} (error {})", p_Tag, p_What, s_Code);
        return false;
    }

    return true;
}

// Init: the versions, a saved request to go back to Stable, last session's leftovers, and the start-up check.
void NoPenalty::InitUpdates(bool p_ExistingInstall) {
    m_Version = np::ParseVersion(NP_VERSION).value_or(np::Version {});
    m_SdkVersion = np::ParseVersion(SDKVersion());
    m_CheckVersion = m_Version;

    if (HasSetting(kSettings, kTestVersionKey)) {
        const std::string s_Test(GetSetting(kSettings, kTestVersionKey, "").ToStringView());

        if (const std::optional<np::Version> s_Parsed = np::ParseVersion(s_Test)) {
            m_CheckVersion = *s_Parsed;
            Log("updates: {} is set: checking as if this were NoPenalty {}", kTestVersionKey, // always: updates
                np::VersionText(m_CheckVersion));
        }
        else if (!s_Test.empty()) {
            LogError("updates: ignoring {} = '{}': not a version", kTestVersionKey, s_Test);
        }
    }

    if (HasSetting(kSettings, kGoBackKey))
        m_SavedGoBack = GetSettingBool(kSettings, kGoBackKey, false);

    // On Beta there is no request: the ini was edited, or a cancellation wasn't saved. SaveGoBack then writes false.
    m_GoBackToStable.store(m_SavedGoBack &&
                           static_cast<np::UpdateChannel>(m_UpdateChannel.load()) == np::UpdateChannel::Stable);

    std::optional<std::string> s_Stored;

    if (HasSetting(kSettings, kLastVersionKey))
        s_Stored = std::string(GetSetting(kSettings, kLastVersionKey, "").ToStringView());

    const np::Version s_Previous = np::PreviousVersion(s_Stored, p_ExistingInstall, m_Version);
    m_JustUpdated = s_Previous < m_Version;

    // Nothing to announce (a new install, a downgrade or an unreadable value): this version is the one seen.
    // A failed save is only logged, so the rest of Init() still runs.
    if (!m_JustUpdated && s_Stored != np::VersionText(m_Version)) {
        try {
            SetSetting(kSettings, kLastVersionKey, np::VersionText(m_Version));
        }
        catch (const std::exception& e) {
            LogError("updates: couldn't save {}: {}", kLastVersionKey, e.what());
        }
        catch (...) {
            LogError("updates: couldn't save {}: unknown exception", kLastVersionKey);
        }
    }

    const std::filesystem::path s_Dll = np::ModFile();
    const int s_Removed = s_Dll.empty() ? 0 : np::RemoveUpdateLeftovers(s_Dll);

    Log("updates: NoPenalty {}, ZHMModSDK {}, last version seen {}, channel {}{}{}{}", // always: updates
        np::VersionText(m_Version), m_SdkVersion ? np::VersionText(*m_SdkVersion) : "unknown",
        s_Stored ? *s_Stored : (p_ExistingInstall ? "none (an older install)" : "none (a new install)"),
        ChannelName(static_cast<np::UpdateChannel>(m_UpdateChannel.load())),
        m_GoBackToStable.load() ? "; going back to Stable is pending" : "",
        m_JustUpdated ? "; announcing the update" : "",
        s_Removed ? fmt::format("; deleted {} file(s) left by the last update", s_Removed) : "");

    if (m_CheckForUpdates.load())
        StartUpdateWork(false);
    else
        Log("updates: not checking (check_for_updates is off)"); // always: updates
}

void NoPenalty::StopUpdates() {
    m_UpdateThread.request_stop();

    if (m_UpdateThread.joinable())
        m_UpdateThread.join();
}

// Init or render thread.
bool NoPenalty::StartUpdateWork(bool p_Install) {
    if (m_UpdateBusy.exchange(true))
        return false;

    // The thread before this one has finished (m_UpdateBusy was clear), so replacing it joins at once.
    m_UpdateThread = std::jthread([this, p_Install](std::stop_token p_Stop) {
        bool s_Install = p_Install;

        while (true) {
            // The channel the check used (the current one, should it throw before returning).
            uint8_t s_Checked = m_UpdateChannel.load();

            GuardedHook(s_Install ? "update install" : "update check", [&] {
                if (s_Install)
                    RunUpdateInstall(p_Stop);
                else
                    s_Checked = RunUpdateCheck(p_Stop);
            });

            uint8_t s_Now;
            bool s_AfterFailedInstall;
            bool s_SameChannel;
            {
                std::lock_guard s_Lock(m_UpdateMutex);

                // An exception above may have left the status mid-way.
                if (m_Update.status == np::UpdateStatus::Checking)
                    m_Update.status = np::UpdateStatus::CheckFailed;
                else if (m_Update.status == np::UpdateStatus::Downloading) {
                    m_Update.status = np::UpdateStatus::InstallFailed;
                    m_Update.error = "Something went wrong during the install. Nothing was changed.";
                    m_Update.dllMissing = false;
                }

                // A channel change after the work's last look at it isn't lost: the overlay stores the channel and
                // reads the status under this lock, so either it saw this worker done (busy clear) and starts its
                // own check, or this sees the new channel here and checks it. The same goes for turning
                // check_for_updates on, and a request to go back to Stable is stored before its channel.
                s_Now = m_UpdateChannel.load();
                s_AfterFailedInstall = m_Update.status == np::UpdateStatus::InstallFailed;
                const bool s_Again = np::RecheckAfterUpdateWork(
                    s_Install, m_Update.status, m_Update.dllMissing, static_cast<np::UpdateChannel>(s_Checked),
                    static_cast<np::UpdateChannel>(m_Update.releaseChannel), static_cast<np::UpdateChannel>(s_Now),
                    m_GoBackToStable.load() && m_CheckForUpdates.load());
                s_SameChannel = s_Checked == s_Now;

                if (p_Stop.stop_requested() || !s_Again) {
                    m_UpdateBusy.store(false);
                    return;
                }
            }

            if (s_AfterFailedInstall)
                Log("updates: the old channel's release failed to install; checking the {} channel", // always: updates
                    ChannelName(static_cast<np::UpdateChannel>(s_Now)));
            else if (s_SameChannel) // checked again only for a pending request to go back
                Log("updates: going back to Stable is still pending after the check; checking again"); // always: updates
            else
                Log("updates: the channel changed as the check finished; checking the {} channel", // always: updates
                    ChannelName(static_cast<np::UpdateChannel>(s_Now)));

            s_Install = false;
        }
    });
    return true;
}

void NoPenalty::SetUpdateStatus(np::UpdateStatus p_Status, std::string p_Error, bool p_DllMissing) {
    std::lock_guard s_Lock(m_UpdateMutex);
    m_Update.status = p_Status;
    m_Update.error = std::move(p_Error);
    m_Update.dllMissing = p_DllMissing;
}

NoPenalty::UpdateShared NoPenalty::UpdateSnapshot() {
    std::lock_guard s_Lock(m_UpdateMutex);
    return m_Update;
}

uint8_t NoPenalty::RunUpdateCheck(const std::stop_token& p_Stop) {
    SetUpdateStatus(np::UpdateStatus::Checking);

    // A channel changed while the manifest downloads is checked instead, so the result always matches the
    // dropdown.
    uint8_t s_Asked = m_UpdateChannel.load();
    HttpResult s_Response;

    while (true) {
        const std::string s_Url =
            fmt::format("{}{}", kReleases, np::ManifestPath(static_cast<np::UpdateChannel>(s_Asked)));
        s_Response = HttpGet(s_Url, np::kMaxManifestBytes, nullptr, nullptr, p_Stop);
        const uint8_t s_Now = m_UpdateChannel.load();

        if (s_Now == s_Asked || p_Stop.stop_requested())
            break;

        s_Asked = s_Now;
        Log("updates: the channel changed during the check; checking the {} channel", // always: updates
            ChannelName(static_cast<np::UpdateChannel>(s_Asked)));
    }

    const std::string_view s_ChannelName = ChannelName(static_cast<np::UpdateChannel>(s_Asked));

    if (!s_Response.ok) {
        Log("updates: couldn't check the {} channel for updates: {}", s_ChannelName, // always: updates
            s_Response.error);
        SetUpdateStatus(np::UpdateStatus::CheckFailed);
        return s_Asked;
    }

    std::string s_Why;
    const std::optional<np::UpdateManifest> s_Release = np::ParseUpdateManifest(s_Response.body, &s_Why);

    if (!s_Release) {
        LogError("updates: the {} channel's manifest is unreadable: {}", s_ChannelName, s_Why);
        SetUpdateStatus(np::UpdateStatus::CheckFailed);
        return s_Asked;
    }

    // A channel changed since the download: start over on it rather than offer or install the old one's release.
    if (m_UpdateChannel.load() != s_Asked && !p_Stop.stop_requested()) {
        Log("updates: the channel changed during the check; checking again"); // always: updates
        return RunUpdateCheck(p_Stop);
    }

    {
        std::lock_guard s_Lock(m_UpdateMutex);
        m_Update.release = s_Release;
        m_Update.releaseChannel = s_Asked;
    }

    const std::string s_Newest = np::VersionText(s_Release->version);

    const bool s_GoBack =
        static_cast<np::UpdateChannel>(s_Asked) == np::UpdateChannel::Stable && m_GoBackToStable.load();

    // Nothing older to go back to: the request is settled, and a newer release follows the ordinary update rules.
    if (s_GoBack && np::CheckSettlesGoBack(m_CheckVersion, s_Release->version))
        m_GoBackToStable.store(false);

    switch (np::DecideUpdate(m_CheckVersion, *s_Release, m_SdkVersion, s_GoBack)) {
        case np::UpdateOffer::UpToDate:
            Log("updates: up to date on the {} channel (the newest release is {})", s_ChannelName, // always: updates
                s_Newest);
            SetUpdateStatus(np::UpdateStatus::UpToDate);
            return s_Asked;

        case np::UpdateOffer::NeedsSdk:
            Log("updates: {} is out on the {} channel but needs ZHMModSDK {} or newer", // always: updates
                s_Newest, s_ChannelName, np::VersionText(s_Release->minSdk));
            SetUpdateStatus(np::UpdateStatus::NeedsSdk);
            return s_Asked;

        case np::UpdateOffer::GoBack:
            // The request stands, so turning check_for_updates on again starts a check that goes back.
            if (!m_CheckForUpdates.load()) {
                Log("updates: not going back to {}: check_for_updates is off", s_Newest); // always: updates
                SetUpdateStatus(np::UpdateStatus::Off);
                return s_Asked;
            }

            // Whatever auto_update says: picking Stable asked for it.
            Log("updates: going back to {} on the {} channel; installing it", s_Newest, // always: updates
                s_ChannelName);
            RunUpdateInstall(p_Stop);
            return s_Asked;

        case np::UpdateOffer::Available: break;
    }

    if (!m_AutoUpdate.load()) {
        Log("updates: {} is out on the {} channel", s_Newest, s_ChannelName); // always: updates
        SetUpdateStatus(np::UpdateStatus::Available);
        return s_Asked;
    }

    Log("updates: {} is out on the {} channel; installing it (auto_update is on)", // always: updates
        s_Newest, s_ChannelName);
    RunUpdateInstall(p_Stop);
    return s_Asked;
}

void NoPenalty::RunUpdateInstall(const std::stop_token& p_Stop) {
    std::optional<np::UpdateManifest> s_Release;
    np::UpdateChannel s_ReleaseChannel;
    {
        std::lock_guard s_Lock(m_UpdateMutex);
        s_Release = m_Update.release;
        s_ReleaseChannel = static_cast<np::UpdateChannel>(m_Update.releaseChannel);
    }

    if (!s_Release)
        return;

    const std::string s_Version = np::VersionText(s_Release->version);
    const auto s_Fail = [&](std::string p_Log, std::string p_Shown, bool p_DllMissing = false) {
        SetUpdateStatus(np::UpdateStatus::InstallFailed, std::move(p_Shown), p_DllMissing);
        LogError("updates: {} not installed: {}", s_Version, p_Log);
    };

    m_UpdateReceived.store(0);
    m_UpdateTotal.store(s_Release->size);
    SetUpdateStatus(np::UpdateStatus::Downloading);

    const std::string s_Url = fmt::format("{}/download/v{}/NoPenalty.dll", kReleases, s_Version);
    const HttpResult s_Response = HttpGet(s_Url, s_Release->size, &m_UpdateReceived, &m_UpdateTotal, p_Stop);

    if (!s_Response.ok)
        return s_Fail(fmt::format("download failed: {}", s_Response.error),
                      fmt::format("Couldn't download NoPenalty {}. Check your connection and try again. Nothing "
                                  "was changed.",
                                  s_Version));

    const std::string s_Digest = Sha256Hex(s_Response.body);

    if (s_Response.body.size() != s_Release->size || s_Digest != s_Release->sha256)
        return s_Fail(fmt::format("the download ({} bytes, SHA-256 {}) doesn't match the manifest ({} bytes, {})",
                                  s_Response.body.size(), s_Digest.empty() ? "unavailable" : s_Digest, s_Release->size,
                                  s_Release->sha256),
                      "The download didn't match the release, so it wasn't installed. Try again. Nothing was "
                      "changed.");

    const std::filesystem::path s_Dll = np::OnDiskName(np::ModFile());

    if (s_Dll.empty())
        return s_Fail("the mod's DLL wasn't found", "Couldn't find NoPenalty.dll. Nothing was changed.");

    const np::InstallResult s_Result = np::InstallUpdate(
        s_Dll, std::span(reinterpret_cast<const uint8_t*>(s_Response.body.data()), s_Response.body.size()));

    if (!s_Result.ok && s_Result.dllMissing)
        return s_Fail(
            fmt::format("{}; and {} couldn't be renamed back", s_Result.error,
                        np::UpdateOldPath(s_Dll).filename().string()),
            fmt::format("Couldn't finish installing NoPenalty {}. Before you start the game again, rename {} in "
                        "the Retail\\mods folder to {}.",
                        s_Version, np::UpdateOldPath(s_Dll).filename().string(), s_Dll.filename().string()),
            true);

    if (!s_Result.ok)
        return s_Fail(s_Result.error, fmt::format("Couldn't install NoPenalty {}: {}. Nothing was changed.", s_Version,
                                                  s_Result.error));

    // Before the log line: the swap is done whatever the log does.
    SetUpdateStatus(np::UpdateStatus::Installed);

    // A beta that finishes installing after the player picked Stable leaves the request for the next game start.
    if (s_ReleaseChannel == np::UpdateChannel::Stable)
        m_GoBackToStable.store(false);

    Log("updates: installed {} as {}; it runs from the next game start", s_Version, // always: updates
        s_Dll.filename().string());
}
