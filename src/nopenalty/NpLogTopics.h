#pragma once

// NoPenalty's log switches. Each feature line belongs to one topic, written with LogTo(np::LogTopic::..., ...)
// (ModLog.h), and the topic's setting turns its lines on or off at once: a "Log: ..." switch in the overlay's
// Logs section (on by default), or GameEvents and Tools under Testing tools (off by default: they can fill the
// log). Essential lines are always written: Log for the mod loading, the settings it read, scene loads and
// clears, and the updater, LogError for failures. Every topic is on until the settings are read.

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace np {

enum class LogTopic : uint8_t {
    Exit,       // log_exit: the penalty-free exit, its safehouse protection, the un-alert, the tools it keeps;
                // how the pause menu's Exit to Safehouse was set up
    KeptItems,  // log_kept_items: the hardcore switch and Abort Campaign keeping tools and merces
    Restart,    // log_restart: the pause menu's Restart, the prestige and death restarts
    GameEvents, // log_game_events: watched game signals, events, saves and menus
    Tools,      // log_tools: the Freelancer tool lists the server loads, each save changes and the safehouse holds
    QuickStart, // log_quick_start: how the main menu's Freelancer shortcut was set up
    Count,
};

inline constexpr size_t kLogTopicCount = static_cast<size_t>(LogTopic::Count);

// The [settings] key of a topic's switch.
constexpr std::string_view LogTopicKey(LogTopic p_Topic) {
    switch (p_Topic) {
        case LogTopic::Exit: return "log_exit";
        case LogTopic::KeptItems: return "log_kept_items";
        case LogTopic::Restart: return "log_restart";
        case LogTopic::GameEvents: return "log_game_events";
        case LogTopic::Tools: return "log_tools";
        case LogTopic::QuickStart: return "log_quick_start";
        case LogTopic::Count: break;
    }

    return {};
}

inline constexpr std::array<LogTopic, kLogTopicCount> kLogTopics = {LogTopic::Exit,    LogTopic::KeptItems,
                                                                    LogTopic::Restart, LogTopic::GameEvents,
                                                                    LogTopic::Tools,   LogTopic::QuickStart};

// Off flags, so every topic starts on. Thread-safe (the hooks run on several threads).
inline std::array<std::atomic<bool>, kLogTopicCount>& LogTopicOffFlags() {
    static std::array<std::atomic<bool>, kLogTopicCount> s_Off {};
    return s_Off;
}

inline bool LogTopicOn(LogTopic p_Topic) {
    return p_Topic >= LogTopic::Count ||
           !LogTopicOffFlags()[static_cast<size_t>(p_Topic)].load(std::memory_order_relaxed);
}

inline void SetLogTopicOn(LogTopic p_Topic, bool p_On) {
    if (p_Topic < LogTopic::Count)
        LogTopicOffFlags()[static_cast<size_t>(p_Topic)].store(!p_On, std::memory_order_relaxed);
}

} // namespace np
