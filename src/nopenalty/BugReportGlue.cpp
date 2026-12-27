// The bug report's Windows side: the game's version and the platform, the latest outcomes, reading the logs while
// the mod writes them, the report file made on m_ReportThread, and Explorer for its folder (BugReport.h has the
// rest; BugReportUi.cpp draws the fold). Nothing here uses the network: the GitHub form opens in the player's
// browser.
#include <Common.h> // Windows.h with NOMINMAX, as the SDK headers need

#include "NoPenalty.h"

#include "NoPenaltyInternal.h"
#include "ModLog.h"

#include <imgui.h>

#include <shellapi.h>
#include <winver.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

using np::Log;
using np::LogError;
using namespace npglue;

namespace {

// A log is capped at 8 MiB of topic lines as it is written (ModLog.cpp); 32 MiB is headroom for the always-on
// lines past that cap. Of a bigger file, only the last 32 MiB is read.
constexpr uint64_t kMaxLogBytes = 32ull << 20;
// ReadFile's and WriteFile's chunk.
constexpr DWORD kIoChunk = 1u << 20;
// The room the disk must have past the report's size.
constexpr uint64_t kSpaceMargin = 1ull << 20;
// Names tried when another process takes one between the check and the rename.
constexpr int kNameTries = 3;
// Tries at the rename, kMoveRetry apart, for an antivirus that holds the new file for a moment.
constexpr int kMoveTries = 5;
constexpr auto kMoveRetry = std::chrono::milliseconds(200);

class FileHandle {
public:
    explicit FileHandle(HANDLE p_Handle) : m_Handle(p_Handle) {}
    ~FileHandle() { Close(); }
    FileHandle(const FileHandle&) = delete;
    FileHandle& operator=(const FileHandle&) = delete;

    HANDLE get() const { return m_Handle; }
    explicit operator bool() const { return m_Handle != INVALID_HANDLE_VALUE; }

    // False when closing failed (a write the system held back may have failed).
    bool Close() {
        if (m_Handle == INVALID_HANDLE_VALUE)
            return true;

        const bool s_Closed = CloseHandle(m_Handle) != 0;
        m_Handle = INVALID_HANDLE_VALUE;
        return s_Closed;
    }

private:
    HANDLE m_Handle;
};

struct FileRead {
    bool ok = false;  // read, or missing (bytes empty)
    bool cut = false; // over kMaxLogBytes: bytes hold its last complete lines up to that size
    std::string bytes;
};

// A file's bytes, opened for shared reads, writes and deletes: the logger keeps its log open for writing, and a
// read must not stop it. A missing file reads as empty; one that can't be opened or read is not ok. Of one over
// kMaxLogBytes, only the end is read, from the first line start in its last kMaxLogBytes.
FileRead ReadSharedFile(const std::filesystem::path& p_Path) {
    FileRead s_Read;
    const FileHandle s_File(CreateFileW(p_Path.c_str(), GENERIC_READ,
                                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                        FILE_ATTRIBUTE_NORMAL, nullptr));

    if (!s_File) {
        const DWORD s_Error = GetLastError();
        s_Read.ok = s_Error == ERROR_FILE_NOT_FOUND || s_Error == ERROR_PATH_NOT_FOUND;
        return s_Read;
    }

    LARGE_INTEGER s_Size {};

    if (!GetFileSizeEx(s_File.get(), &s_Size) || s_Size.QuadPart < 0)
        return s_Read;

    // The size when opened: lines written after it wait for the next read.
    uint64_t s_Length = static_cast<uint64_t>(s_Size.QuadPart);

    if (s_Length > kMaxLogBytes) {
        LARGE_INTEGER s_Skip {};
        s_Skip.QuadPart = static_cast<LONGLONG>(s_Length - kMaxLogBytes);

        if (!SetFilePointerEx(s_File.get(), s_Skip, nullptr, FILE_BEGIN))
            return s_Read;

        s_Length = kMaxLogBytes;
        s_Read.cut = true;
    }

    s_Read.bytes.resize(static_cast<size_t>(s_Length));
    size_t s_At = 0;

    while (s_At < s_Read.bytes.size()) {
        const DWORD s_Want = static_cast<DWORD>(std::min<size_t>(s_Read.bytes.size() - s_At, kIoChunk));
        DWORD s_Got = 0;

        if (!ReadFile(s_File.get(), s_Read.bytes.data() + s_At, s_Want, &s_Got, nullptr))
            return s_Read;

        if (s_Got == 0)
            break;

        s_At += s_Got;
    }

    s_Read.bytes.resize(s_At);

    // The read starts mid-line: the partial first line goes.
    if (s_Read.cut) {
        const size_t s_LineEnd = s_Read.bytes.find('\n');
        s_Read.bytes.erase(0, s_LineEnd == std::string::npos ? s_Read.bytes.size() : s_LineEnd + 1);
    }

    s_Read.ok = true;
    return s_Read;
}

// Both logs' text. np::Parse's views point into it, so it is not moved once parsed.
struct ReportLogText {
    bool ok = false; // both logs were read (a missing one reads as empty)
    // A log was over kMaxLogBytes and only its end was read; it went past the topic cap too.
    bool currentCut = false;
    bool previousCut = false;
    std::string current;
    std::optional<std::string> previous; // empty when missing or empty
};

// NoPenalty.log, to its last complete line while the logger still writes it, and NoPenalty.prev.log, whole. p_Logs
// is filled in place, so its text never moves.
void ReadReportLogs(ReportLogText& p_Logs) {
    const std::filesystem::path s_Folder = np::ModDirectory();

    // No folder: the logger couldn't open a log either, so there is none to read.
    if (s_Folder.empty()) {
        p_Logs.ok = true;
        return;
    }

    FileRead s_Current = ReadSharedFile(s_Folder / "NoPenalty.log");
    FileRead s_Previous = ReadSharedFile(s_Folder / "NoPenalty.prev.log");
    p_Logs.ok = s_Current.ok && s_Previous.ok;

    if (!p_Logs.ok)
        return;

    p_Logs.currentCut = s_Current.cut;
    p_Logs.previousCut = s_Previous.cut;
    p_Logs.current = np::CompleteLines(std::move(s_Current.bytes));

    if (!s_Previous.bytes.empty())
        p_Logs.previous = std::move(s_Previous.bytes);
}

np::ParsedLogs ParseReportLogs(const ReportLogText& p_Logs) {
    np::ReportLogs s_View {p_Logs.current, std::nullopt};

    if (p_Logs.previous)
        s_View.previous = *p_Logs.previous;

    np::ParsedLogs s_Parsed = np::Parse(s_View);

    // A log that big went past the topic cap, though its "log truncated at" line was in the part left unread.
    s_Parsed.current.truncated = s_Parsed.current.truncated || p_Logs.currentCut;

    if (s_Parsed.previous)
        s_Parsed.previous->truncated = s_Parsed.previous->truncated || p_Logs.previousCut;

    return s_Parsed;
}

std::string Utf8(const std::filesystem::path& p_Path) {
    const std::u8string s_Text = p_Path.u8string();
    return std::string(s_Text.begin(), s_Text.end());
}

std::filesystem::path PathOfUtf8(std::string_view p_Text) {
    return std::filesystem::path(std::u8string(p_Text.begin(), p_Text.end()));
}

// The process's executable (HITMAN3.exe); empty when it can't be found.
std::filesystem::path ProcessExecutable() {
    // A long path (\\?\ or a long-path-aware install) can pass MAX_PATH: the buffer doubles until it fits, up to
    // the longest path Windows has (32,767 characters).
    std::vector<wchar_t> s_Path(MAX_PATH);

    while (true) {
        SetLastError(ERROR_SUCCESS);
        const DWORD s_Length = GetModuleFileNameW(nullptr, s_Path.data(), static_cast<DWORD>(s_Path.size()));

        if (s_Length == 0)
            return {};

        // Cut short, the length is the whole buffer and the error ERROR_INSUFFICIENT_BUFFER: try a bigger one.
        if (s_Length < s_Path.size() && GetLastError() != ERROR_INSUFFICIENT_BUFFER)
            return std::filesystem::path(std::wstring(s_Path.data(), s_Length));

        if (s_Path.size() >= 32768)
            return {};

        s_Path.resize(s_Path.size() * 2);
    }
}

// An environment variable's value, or empty when unset (or longer than any this reads).
std::wstring EnvironmentText(const wchar_t* p_Name) {
    wchar_t s_Value[256] = {};
    const DWORD s_Length = GetEnvironmentVariableW(p_Name, s_Value, static_cast<DWORD>(std::size(s_Value)));

    if (s_Length == 0 || s_Length >= std::size(s_Value))
        return {};

    return std::wstring(s_Value, s_Length);
}

// %USERNAME%, which Redact takes out of the report; empty when unset.
std::string UsernameLeaf() {
    return Utf8(std::filesystem::path(EnvironmentText(L"USERNAME")));
}

np::LocalTime LocalTimeOf(const SYSTEMTIME& p_Time) {
    const std::chrono::local_days s_Day {std::chrono::year {p_Time.wYear} / std::chrono::month {p_Time.wMonth} /
                                         std::chrono::day {p_Time.wDay}};
    return np::LocalTime {s_Day} + std::chrono::hours {p_Time.wHour} + std::chrono::minutes {p_Time.wMinute} +
           std::chrono::seconds {p_Time.wSecond} + std::chrono::milliseconds {p_Time.wMilliseconds};
}

// The letter of p_Path's drive ('C'), or 0 when it has none.
char DriveOf(const std::filesystem::path& p_Path) {
    const std::wstring s_Root = p_Path.root_name().wstring();

    if (s_Root.size() != 2 || s_Root[1] != L':')
        return 0;

    const wchar_t s_Letter = s_Root[0];

    if (s_Letter >= L'a' && s_Letter <= L'z')
        return static_cast<char>(s_Letter - L'a' + 'A');

    return s_Letter >= L'A' && s_Letter <= L'Z' ? static_cast<char>(s_Letter) : 0;
}

// p_Text written whole to p_Path, replacing any file there (only the report's own temp file is ever written here).
bool WriteWholeFile(const std::filesystem::path& p_Path, std::string_view p_Text) {
    FileHandle s_File(
        CreateFileW(p_Path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));

    if (!s_File)
        return false;

    size_t s_At = 0;

    while (s_At < p_Text.size()) {
        const DWORD s_Want = static_cast<DWORD>(std::min<size_t>(p_Text.size() - s_At, kIoChunk));
        DWORD s_Wrote = 0;

        if (!WriteFile(s_File.get(), p_Text.data() + s_At, s_Want, &s_Wrote, nullptr) || s_Wrote == 0)
            return false;

        s_At += s_Wrote;
    }

    return FlushFileBuffers(s_File.get()) && s_File.Close();
}

// Deletes the temp file when the write gives up before it is renamed.
class TempFile {
public:
    explicit TempFile(std::filesystem::path p_Path) : m_Path(std::move(p_Path)) {}
    ~TempFile() {
        if (!m_Kept)
            DeleteFileW(m_Path.c_str());
    }
    TempFile(const TempFile&) = delete;
    TempFile& operator=(const TempFile&) = delete;

    const std::filesystem::path& path() const { return m_Path; }
    void Keep() { m_Kept = true; }

private:
    std::filesystem::path m_Path;
    bool m_Kept = false;
};

std::string SizeText(uintmax_t p_Bytes) {
    if (p_Bytes < (1u << 20))
        return fmt::format("{} KB", (p_Bytes + 1023) / 1024);

    return fmt::format("{:.1f} MB", static_cast<double>(p_Bytes) / (1024.0 * 1024.0));
}

} // namespace

std::string NoPenalty::GameVersionText() {
    const std::filesystem::path s_Exe = ProcessExecutable();

    if (s_Exe.empty())
        return "unknown";

    DWORD s_Handle = 0;
    const DWORD s_Size = GetFileVersionInfoSizeW(s_Exe.c_str(), &s_Handle);

    if (s_Size == 0)
        return "unknown";

    std::vector<std::byte> s_Info(s_Size);

    if (!GetFileVersionInfoW(s_Exe.c_str(), 0, s_Size, s_Info.data()))
        return "unknown";

    void* s_Value = nullptr;
    UINT s_Length = 0;

    if (!VerQueryValueW(s_Info.data(), L"\\", &s_Value, &s_Length) || !s_Value || s_Length < sizeof(VS_FIXEDFILEINFO))
        return "unknown";

    const auto* s_Fixed = static_cast<const VS_FIXEDFILEINFO*>(s_Value);

    if (s_Fixed->dwSignature != VS_FFI_SIGNATURE)
        return "unknown";

    return fmt::format("{}.{}.{}.{}", HIWORD(s_Fixed->dwFileVersionMS), LOWORD(s_Fixed->dwFileVersionMS),
                       HIWORD(s_Fixed->dwFileVersionLS), LOWORD(s_Fixed->dwFileVersionLS));
}

// Wine's ntdll has wine_get_version, Windows' doesn't. Steam sets SteamDeck=1 on the Deck.
std::string NoPenalty::PlatformText() {
    using WineVersion = const char* (*)();
    const HMODULE s_Ntdll = GetModuleHandleW(L"ntdll.dll");
    const FARPROC s_Proc = s_Ntdll ? GetProcAddress(s_Ntdll, "wine_get_version") : nullptr;

    if (!s_Proc)
        return "Windows";

    // Through void (*)(): the cast between unrelated function types that compilers accept without a warning.
    const auto s_WineVersion = reinterpret_cast<WineVersion>(reinterpret_cast<void (*)()>(s_Proc));
    const char* s_Version = s_WineVersion();
    const char* s_Device = EnvironmentText(L"SteamDeck") == L"1" ? "Steam Deck" : "Linux";
    return s_Version && *s_Version ? fmt::format("{} (Proton, Wine {})", s_Device, s_Version)
                                   : fmt::format("{} (Proton)", s_Device);
}

void NoPenalty::NoteDisarm(np::DisarmReason p_Reason) noexcept {
    if (p_Reason != np::DisarmReason::None)
        m_LastDisarm.store(p_Reason);
}

void NoPenalty::NoteRestart(std::string p_Text) noexcept {
    try {
        const np::LocalTime s_At = ReportNow().time;
        std::lock_guard s_Lock(m_OutcomeMutex);
        m_LastRestart = {std::move(p_Text), s_At};
    }
    catch (...) {
        // Only the report's summary misses it; the log line was written.
    }
}

void NoPenalty::NoteKeptItems(std::string p_Text) noexcept {
    try {
        const np::LocalTime s_At = ReportNow().time;
        std::lock_guard s_Lock(m_OutcomeMutex);
        m_LastKeptItems = {std::move(p_Text), s_At};
    }
    catch (...) {
        // Only the report's summary misses it; the log line was written.
    }
}

np::OutcomeSummary NoPenalty::Outcomes() {
    np::OutcomeSummary s_Summary;
    s_Summary.disarm = m_LastDisarm.load();
    s_Summary.keepPlayable = m_KeepPlayable.outcome.load();
    s_Summary.unalert = m_Unalert.outcome.load();
    s_Summary.failedRecord = m_Exit.failedRecord.load();
    std::lock_guard s_Lock(m_OutcomeMutex);
    s_Summary.restart = m_LastRestart;
    s_Summary.keptItems = m_LastKeptItems;
    return s_Summary;
}

NoPenalty::ReportClock NoPenalty::ReportNow() {
    SYSTEMTIME s_Utc {};
    GetSystemTime(&s_Utc);
    SYSTEMTIME s_Local {};

    // The time zone the log's stamps use (spdlog's localtime_s).
    if (!SystemTimeToTzSpecificLocalTime(nullptr, &s_Utc, &s_Local))
        s_Local = s_Utc;

    ReportClock s_Clock;
    s_Clock.time = LocalTimeOf(s_Local);
    s_Clock.utcOffsetMinutes =
        static_cast<int>(std::chrono::duration_cast<std::chrono::minutes>(s_Clock.time - LocalTimeOf(s_Utc)).count());
    return s_Clock;
}

NoPenalty::ReportInputs NoPenalty::SnapshotReportInputs() {
    ReportInputs s_Inputs;
    np::ReportContext& s_Context = s_Inputs.context;
    const ReportClock s_Now = ReportNow();
    s_Context.modVersion = np::VersionText(m_Version);
    s_Context.sdkVersion = m_SdkVersion ? np::VersionText(*m_SdkVersion) : std::string("unknown");
    s_Context.gameVersion = m_GameVersion;
    s_Context.platform = m_Platform;
    s_Context.localTime = s_Now.time;
    s_Context.utcOffsetMinutes = s_Now.utcOffsetMinutes;

    OverlaySnapshot s_Snapshot;
    {
        std::lock_guard s_Lock(m_SnapshotMutex);
        s_Snapshot = m_Snapshot;
    }

    s_Context.where = np::WhereText(s_Snapshot.scene, m_IsSafehouse.load(), m_IsFrontend.load(), s_Snapshot.isMission);
    // The statuses are empty both while off and while working: "on" tells working apart from off. All are
    // start-up settings, so the running value is what the status describes.
    const auto s_Status = [](bool p_On, const std::string& p_Status) {
        return !p_On ? std::string() : p_Status.empty() ? std::string("on") : p_Status;
    };
    s_Context.pauseRestart = s_Status(m_PauseRestart.load(), s_Snapshot.pauseRestart);
    s_Context.safehouseExit = s_Status(m_SafehouseExit.load(), s_Snapshot.safehouseExit);
    s_Context.quickStart = s_Status(m_QuickStart.load(), s_Snapshot.quickStart);

    // In the Settings, Logs and Testing tools sections' order, as the player sees them.
    for (const NpSetting& s_Setting : kNpSettings) {
        std::string s_Value;

        if (!s_Setting.choices.empty()) {
            const size_t s_Index = s_Setting.choice ? (this->*s_Setting.choice).load() : 0;
            s_Value = s_Setting.choices[s_Index < s_Setting.choices.size() ? s_Index : 0].value;
        }
        else {
            const auto s_It = m_SettingValues.find(s_Setting.key);
            s_Value = (s_It != m_SettingValues.end() ? s_It->second : s_Setting.def) ? "true" : "false";
        }

        s_Context.settings.emplace_back(std::string(s_Setting.key), std::move(s_Value));
    }

    if (m_CheckVersion != m_Version)
        s_Context.settings.emplace_back(std::string(kTestVersionKey), np::VersionText(m_CheckVersion));

    if (m_GoBackToStable.load())
        s_Context.settings.emplace_back(std::string(kGoBackKey), "true");

    s_Context.outcomes = Outcomes();

    const char* s_Text = m_ReportDescription.data();
    s_Inputs.description.assign(s_Text, std::find(s_Text, s_Text + m_ReportDescription.size(), '\0'));
    s_Inputs.range = m_ReportRange;
    s_Inputs.usernameLeaf = UsernameLeaf();
    return s_Inputs;
}

void NoPenalty::StartReport() {
    if (m_ReportBusy.exchange(true))
        return;

    m_ReportOpenFailed = false;

    // The failed box, also when the inputs couldn't be copied (before BeginReport). Busy clears with it, so the
    // box's Try again is never swallowed.
    const auto s_Fail = [this] {
        std::lock_guard s_Lock(m_ReportMutex);
        np::BeginReport(m_ReportState, ImGui::GetTime());
        np::FailReport(m_ReportState, np::ReportError::Unknown, DriveOf(np::ModDirectory()));
        m_ReportBusy.store(false);
    };

    try {
        ReportInputs s_Inputs = SnapshotReportInputs();
        {
            std::lock_guard s_Lock(m_ReportMutex);

            if (!np::BeginReport(m_ReportState, ImGui::GetTime())) {
                m_ReportBusy.store(false);
                return;
            }
        }

        // The thread before this one has made its last change (m_ReportBusy was clear), so replacing it joins as
        // soon as it returns.
        m_ReportThread = std::jthread([this, s_Inputs = std::move(s_Inputs)](std::stop_token p_Stop) {
            // No exception leaves the thread: the box says something went wrong. RunReport clears m_ReportBusy with
            // its last change to the state; these clear it with theirs.
            try {
                RunReport(s_Inputs, p_Stop);
            }
            catch (const std::exception& e) {
                LogError("bug report: failed: {}", e.what());
                std::lock_guard s_Lock(m_ReportMutex);
                np::FailReport(m_ReportState, np::ReportError::Unknown, 0);
                m_ReportBusy.store(false);
            }
            catch (...) {
                LogError("bug report: failed: unknown exception");
                std::lock_guard s_Lock(m_ReportMutex);
                np::FailReport(m_ReportState, np::ReportError::Unknown, 0);
                m_ReportBusy.store(false);
            }
        });
    }
    catch (const std::exception& e) {
        LogError("bug report: failed: the thread couldn't start: {}", e.what());
        s_Fail();
    }
    catch (...) {
        LogError("bug report: failed: the thread couldn't start: unknown exception");
        s_Fail();
    }
}

// m_ReportThread. Reads only p_Inputs and the files. Every return sets Created, Failed or Idle, and clears
// m_ReportBusy in the same lock, so a Create the moment the box shows is not swallowed.
void NoPenalty::RunReport(const ReportInputs& p_Inputs, const std::stop_token& p_Stop) {
    const std::filesystem::path s_Folder = np::ModDirectory();
    const char s_Drive = np::FailureDrive(p_Inputs.context.platform, DriveOf(s_Folder));
    const auto s_Fail = [&](np::ReportError p_Error, std::string_view p_Why) {
        LogError("bug report: failed: {}", p_Why);
        std::lock_guard s_Lock(m_ReportMutex);
        np::FailReport(m_ReportState, p_Error, s_Drive);
        m_ReportBusy.store(false);
    };
    // The mod is unloading: back to Idle, with nothing to show.
    const auto s_Stopped = [&] {
        if (!p_Stop.stop_requested())
            return false;

        std::lock_guard s_Lock(m_ReportMutex);
        np::ResetReport(m_ReportState);
        m_ReportBusy.store(false);
        return true;
    };

    if (s_Folder.empty()) {
        s_Fail(np::ReportError::Write, "the mod's folder can't be found");
        return;
    }

    np::ReportContext s_Context = p_Inputs.context;

    // ZHMModSDK keeps mods.ini in the game's Retail folder, the mod folder's parent. Missing or unreadable: unknown.
    if (const FileRead s_ModsIni = ReadSharedFile(s_Folder.parent_path() / "mods.ini");
        s_ModsIni.ok && !s_ModsIni.bytes.empty())
        s_Context.otherMods = np::EnabledMods(s_ModsIni.bytes);

    std::string s_Text;
    std::string s_FormUrl;
    bool s_DescriptionLeftOut = false;
    {
        // A fresh read, held only until the text is made.
        ReportLogText s_Logs;
        ReadReportLogs(s_Logs);

        if (!s_Logs.ok) {
            s_Fail(np::ReportError::LogRead, "a log can't be read");
            return;
        }

        if (s_Stopped())
            return;

        const np::ParsedLogs s_Parsed = ParseReportLogs(s_Logs);
        {
            // The fold's choices follow this read too.
            np::ReportLogSummary s_Summary = np::Summarize(s_Parsed);
            std::lock_guard s_Lock(m_ReportMutex);
            m_ReportSummary = std::move(s_Summary);
            m_ReportScanFailed = false;
        }

        const std::string s_Span = np::ReportSpan(p_Inputs.range, s_Parsed, s_Context.localTime);
        s_Text =
            np::ReportText(s_Context, p_Inputs.description, p_Inputs.range, s_Span, s_Parsed, p_Inputs.usernameLeaf);
        const np::GitHubFormFields s_Fields =
            np::FormFieldsFor(s_Context, p_Inputs.description, p_Inputs.range, s_Span, p_Inputs.usernameLeaf);
        np::GitHubFormLink s_Link = np::GitHubFormUrl(s_Fields);
        s_FormUrl = std::move(s_Link.url);
        s_DescriptionLeftOut = s_Link.descriptionLeftOut;
    }

    {
        std::lock_guard s_Lock(m_ReportMutex);

        if (np::ReportBusy(m_ReportState))
            m_ReportState.stage = np::ReportStage::Writing;
    }

    if (s_Stopped())
        return;

    // A failed check leaves it to the write to fail.
    std::error_code s_SpaceError;
    const std::filesystem::space_info s_Space = std::filesystem::space(s_Folder, s_SpaceError);

    if (!s_SpaceError && s_Space.available < s_Text.size() + kSpaceMargin) {
        s_Fail(np::ReportError::DiskFull, "the disk is full");
        return;
    }

    const auto s_Exists = [&](const std::string& p_Name) {
        std::error_code s_Error;
        return std::filesystem::exists(s_Folder / PathOfUtf8(p_Name), s_Error);
    };
    std::optional<std::string> s_Name = np::ReportFileName(s_Context.localTime, s_Exists);

    if (!s_Name) {
        s_Fail(np::ReportError::NoName, "every file name for this time is taken");
        return;
    }

    // Written under a temp name and renamed without replacing, so a file that is there is never overwritten and no
    // half-written report is left under a report's name.
    TempFile s_Temp(s_Folder / PathOfUtf8(*s_Name + ".tmp"));

    if (!WriteWholeFile(s_Temp.path(), s_Text)) {
        s_Fail(np::ReportError::Write, fmt::format("the file couldn't be written (error {})", GetLastError()));
        return;
    }

    const uintmax_t s_Size = s_Text.size();
    s_Text = {};

    for (int s_NameTry = 0; s_NameTry < kNameTries; ++s_NameTry) {
        if (s_NameTry > 0) {
            s_Name = np::ReportFileName(s_Context.localTime, s_Exists);

            if (!s_Name) {
                s_Fail(np::ReportError::NoName, "every file name for this time is taken");
                return;
            }
        }

        const std::filesystem::path s_Path = s_Folder / PathOfUtf8(*s_Name);
        DWORD s_Error = ERROR_SUCCESS;

        for (int s_MoveTry = 0; s_MoveTry < kMoveTries; ++s_MoveTry) {
            if (s_MoveTry > 0) {
                std::this_thread::sleep_for(kMoveRetry);

                if (s_Stopped())
                    return;
            }

            if (MoveFileExW(s_Temp.path().c_str(), s_Path.c_str(), 0)) {
                s_Temp.Keep();
                Log("bug report: created {} ({})", *s_Name, SizeText(s_Size)); // always: bug report
                std::lock_guard s_Lock(m_ReportMutex);
                np::FinishReport(m_ReportState, Utf8(s_Path), std::move(s_FormUrl), s_DescriptionLeftOut);
                m_ReportBusy.store(false);
                return;
            }

            s_Error = GetLastError();

            // Taken since the check: the next name.
            if (s_Error == ERROR_ALREADY_EXISTS || s_Error == ERROR_FILE_EXISTS)
                break;
        }

        if (s_Error != ERROR_ALREADY_EXISTS && s_Error != ERROR_FILE_EXISTS) {
            s_Fail(np::ReportError::Rename,
                   fmt::format("the file couldn't be renamed from its temp name (error {})", s_Error));
            return;
        }
    }

    s_Fail(np::ReportError::Rename, fmt::format("{} names in a row were taken", kNameTries));
}

void NoPenalty::StartReportScan() {
    if (m_ReportScanBusy.exchange(true))
        return;

    // Read before the worker starts, so a load while it reads starts another read.
    m_ReportScannedLoads = m_SceneLoads.load();

    try {
        // The thread before this one has made its last change (m_ReportScanBusy was clear), so replacing it joins as
        // soon as it returns.
        m_ReportScanThread = std::jthread([this](std::stop_token p_Stop) {
            // No exception leaves the thread: the fold offers Try again. m_ReportScanBusy clears in the same lock as
            // the result, so a Try again the moment the failure shows is not swallowed.
            try {
                // Only the summary is kept: the text and its parse go when this block ends.
                std::optional<np::ReportLogSummary> s_Summary;
                {
                    ReportLogText s_Logs;
                    ReadReportLogs(s_Logs);

                    if (s_Logs.ok && !p_Stop.stop_requested())
                        s_Summary = np::Summarize(ParseReportLogs(s_Logs));
                }

                const bool s_Stopped = p_Stop.stop_requested();

                if (!s_Stopped && !s_Summary)
                    LogError("bug report: a log can't be read");

                std::lock_guard s_Lock(m_ReportMutex);

                if (!s_Stopped) {
                    m_ReportScanFailed = !s_Summary;
                    m_ReportSummary = std::move(s_Summary);
                }

                m_ReportScanBusy.store(false);
            }
            catch (const std::exception& e) {
                LogError("bug report: reading the logs failed: {}", e.what());
                std::lock_guard s_Lock(m_ReportMutex);
                m_ReportScanFailed = true;
                m_ReportSummary.reset();
                m_ReportScanBusy.store(false);
            }
            catch (...) {
                LogError("bug report: reading the logs failed: unknown exception");
                std::lock_guard s_Lock(m_ReportMutex);
                m_ReportScanFailed = true;
                m_ReportSummary.reset();
                m_ReportScanBusy.store(false);
            }
        });
    }
    catch (const std::exception& e) {
        // The fold offers Try again, rather than trying every frame.
        LogError("bug report: reading the logs couldn't start: {}", e.what());
        std::lock_guard s_Lock(m_ReportMutex);
        m_ReportScanFailed = true;
        m_ReportSummary.reset();
        m_ReportScanBusy.store(false);
    }
}

void NoPenalty::StopReport() {
    m_ReportThread.request_stop();
    m_ReportScanThread.request_stop();

    if (m_ReportThread.joinable())
        m_ReportThread.join();

    if (m_ReportScanThread.joinable())
        m_ReportScanThread.join();
}

void NoPenalty::RemoveReportTempFiles() {
    const std::filesystem::path s_Folder = np::ModDirectory();

    if (s_Folder.empty())
        return;

    std::error_code s_Error;

    for (std::filesystem::directory_iterator s_It(s_Folder, s_Error), s_End; !s_Error && s_It != s_End;
         s_It.increment(s_Error)) {
        const std::string s_Name = Utf8(s_It->path().filename());

        if (!np::IsReportTempFileName(s_Name))
            continue;

        std::error_code s_RemoveError;

        if (!std::filesystem::remove(s_It->path(), s_RemoveError) && s_RemoveError)
            LogError("bug report: couldn't delete {}: {}", s_Name, s_RemoveError.message());
    }
}

bool NoPenalty::OpenReportFolder(const std::string& p_Path) {
    // Explorer opens the folder with the file selected; the path is quoted for its spaces.
    const std::filesystem::path s_Path = PathOfUtf8(p_Path);
    const std::wstring s_Arguments = L"/select,\"" + s_Path.wstring() + L"\"";
    const auto s_Code = reinterpret_cast<INT_PTR>(
        ShellExecuteW(nullptr, L"open", L"explorer.exe", s_Arguments.c_str(), nullptr, SW_SHOWNORMAL));

    if (s_Code <= 32) {
        LogError("bug report: couldn't open the folder of {} (error {})", Utf8(s_Path.filename()), s_Code);
        return false;
    }

    return true;
}
