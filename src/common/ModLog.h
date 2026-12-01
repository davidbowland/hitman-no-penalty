#pragma once

#include <Logging.h>

#include <spdlog/logger.h>

#include <filesystem>
#include <string>
#include <string_view>
#include <utility>

namespace np {

// Opens <p_BaseName>.log next to the mod's DLL, keeping the previous session's
// log as <p_BaseName>.prev.log. Every line is flushed at once, so a crash
// keeps the evidence. Only the first call counts. Call it before installing
// any hook, since the hooks log from other threads.
void InitModLog(std::string_view p_BaseName);

// The folder of the mod's DLL, where its log is written (Retail/mods/); empty
// when it cannot be found.
std::filesystem::path ModDirectory();

// The mod's DLL itself (Retail/mods/NoPenalty.dll); empty when it cannot be found.
std::filesystem::path ModFile();

// The mod's file logger. Before InitModLog (or if the file could not be
// opened) it has no sinks and drops messages. Write through Log, LogError and
// LogTo, never directly (tests/test_log_gates.cpp checks).
spdlog::logger& ModLog();

// "[<base name>]", the SDK-log prefix set by InitModLog.
const std::string& ModLogPrefix();

// Whether the session's 8 MiB cap was reached (LogTo lines are dropped from
// then on). Any thread.
bool LogTruncated() noexcept;

namespace detail {

void WriteLog(std::string_view p_Line);
void WriteLogError(std::string_view p_Line);
void WriteLogTo(std::string_view p_Line);

} // namespace detail

// A line that is always written (the mod loading, the settings it read): the
// mod's log file and the SDK log, at info level.
template <class... A>
void Log(fmt::format_string<A...> p_Format, A&&... p_Args) {
    detail::WriteLog(fmt::format(p_Format, std::forward<A>(p_Args)...));
}

// A failure, always written: the mod's log file (as "error: <line>") and the
// SDK log, at error level.
template <class... A>
void LogError(fmt::format_string<A...> p_Format, A&&... p_Args) {
    detail::WriteLogError(fmt::format(p_Format, std::forward<A>(p_Args)...));
}

// A line of one log topic, written to the mod's log file only, while the
// topic's switch is on (LogTopicOn, found by argument-dependent lookup).
// Dropped once the session's log reaches 8 MiB. The arguments are evaluated
// either way; check LogTopicOn first where building them is costly.
template <class T, class... A>
void LogTo(T p_Topic, fmt::format_string<A...> p_Format, A&&... p_Args) {
    if (LogTopicOn(p_Topic) && !LogTruncated())
        detail::WriteLogTo(fmt::format(p_Format, std::forward<A>(p_Args)...));
}

} // namespace np
