#include "ModLog.h"

#include <spdlog/sinks/basic_file_sink.h>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <system_error>

namespace np {

namespace {

// The file's size cap per session. Past it, LogTo lines are dropped; Log and
// LogError lines (few, and the evidence that matters) are still written.
constexpr uint64_t kMaxFileBytes = 8ull << 20;
// Each line's "[YYYY-MM-DD HH:MM:SS.mmm] " prefix and newline.
constexpr uint64_t kLineOverhead = 27;
// An error line's marker in the file, after the time.
constexpr std::string_view kErrorMarker = "error: ";

// Bytes written this session (about: the prefix is counted as fixed), and
// whether the cap was reached. Any thread.
std::atomic<uint64_t> g_FileBytes = 0;
std::atomic<bool> g_Truncated = false;

void CountLine(std::string_view p_Line) {
    g_FileBytes.fetch_add(p_Line.size() + kLineOverhead, std::memory_order_relaxed);
}

std::shared_ptr<spdlog::logger>& LoggerSlot() {
    static std::shared_ptr<spdlog::logger> s_Logger = std::make_shared<spdlog::logger>("ModLog");
    return s_Logger;
}

std::string& PrefixSlot() {
    static std::string s_Prefix;
    return s_Prefix;
}

// The module (DLL) that contains this function.
std::filesystem::path ModuleFile() {
    HMODULE s_Module = nullptr;

    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&ModuleFile), &s_Module)) {
        return {};
    }

    wchar_t s_Path[MAX_PATH * 4] = {};
    const DWORD s_Length = GetModuleFileNameW(s_Module, s_Path, static_cast<DWORD>(std::size(s_Path)));

    if (s_Length == 0 || s_Length >= std::size(s_Path))
        return {};

    return std::filesystem::path(s_Path);
}

std::filesystem::path ModuleDirectory() {
    return ModuleFile().parent_path();
}

// Renames an existing log to p_Previous, replacing an older one there.
void KeepPreviousLog(const std::filesystem::path& p_Path, const std::filesystem::path& p_Previous) {
    std::error_code s_Error;

    if (!std::filesystem::exists(p_Path, s_Error))
        return;

    std::filesystem::remove(p_Previous, s_Error);
    std::filesystem::rename(p_Path, p_Previous, s_Error);

    if (s_Error)
        Logger::Error("{} could not keep the previous log: {}", ModLogPrefix(), s_Error.message());
}

void OpenModLog(std::string_view p_BaseName) {
    try {
        const std::string s_BaseName(p_BaseName);
        PrefixSlot() = "[" + s_BaseName + "]";

        const auto s_Directory = ModuleDirectory();

        if (s_Directory.empty()) {
            Logger::Error("{} could not locate the mod folder; file log disabled", ModLogPrefix());
            return;
        }

        const auto s_Path = s_Directory / (s_BaseName + ".log");
        KeepPreviousLog(s_Path, s_Directory / (s_BaseName + ".prev.log"));
        auto s_Sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(s_Path.string(), true);
        auto s_Logger = std::make_shared<spdlog::logger>(s_BaseName, std::move(s_Sink));
        s_Logger->set_pattern("[%Y-%m-%d %H:%M:%S.%e] %v");
        s_Logger->set_level(spdlog::level::trace);
        // Every line is flushed: the log's main use is the evidence before a crash.
        s_Logger->flush_on(spdlog::level::trace);
        LoggerSlot() = std::move(s_Logger);
    }
    catch (const std::exception& e) {
        Logger::Error("{} could not open the log file: {}", ModLogPrefix(), e.what());
    }
}

} // namespace

void InitModLog(std::string_view p_BaseName) {
    static std::once_flag s_Once;
    std::call_once(s_Once, OpenModLog, p_BaseName);
}

std::filesystem::path ModDirectory() {
    try {
        return ModuleDirectory();
    }
    catch (...) {
        return {};
    }
}

std::filesystem::path ModFile() {
    try {
        return ModuleFile();
    }
    catch (...) {
        return {};
    }
}

spdlog::logger& ModLog() {
    return *LoggerSlot();
}

const std::string& ModLogPrefix() {
    return PrefixSlot();
}

bool LogTruncated() noexcept {
    return g_Truncated.load(std::memory_order_relaxed);
}

namespace detail {

void WriteLog(std::string_view p_Line) {
    CountLine(p_Line);
    ModLog().info("{}", p_Line);
    Logger::Info("{} {}", ModLogPrefix(), p_Line);
}

void WriteLogError(std::string_view p_Line) {
    g_FileBytes.fetch_add(kErrorMarker.size(), std::memory_order_relaxed);
    CountLine(p_Line);
    ModLog().error("{}{}", kErrorMarker, p_Line);
    Logger::Error("{} {}", ModLogPrefix(), p_Line);
}

void WriteLogTo(std::string_view p_Line) {
    if (g_Truncated.load(std::memory_order_relaxed))
        return;

    const uint64_t s_Size = p_Line.size() + kLineOverhead;

    if (g_FileBytes.fetch_add(s_Size, std::memory_order_relaxed) + s_Size > kMaxFileBytes) {
        if (!g_Truncated.exchange(true))
            ModLog().info("log truncated at {} MiB: topic lines dropped from here; errors still written",
                          kMaxFileBytes >> 20);

        return;
    }

    ModLog().info("{}", p_Line);
}

} // namespace detail

} // namespace np
