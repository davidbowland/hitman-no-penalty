#include "doctest.h"

#include "BugReport.h"
#include "Watch.h"

#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

using np::ReportRange;

// A log line as the mod writes it: "[2026-12-18 21:00:00.000] text".
std::string L(std::string_view p_Stamp, std::string_view p_Text) {
    return "[" + std::string(p_Stamp) + "] " + std::string(p_Text) + "\n";
}

np::LocalTime T(std::string_view p_Stamp) {
    return np::LogLineTime("[" + std::string(p_Stamp) + "] x").value();
}

constexpr std::string_view kMumbai = "assembly:/_pro/scenes/missions/mumbai/scene_mongoose.entity";
constexpr std::string_view kMiami = "assembly:/_pro/scenes/missions/miami/scene_flamingo.entity";
constexpr std::string_view kSapienza = "assembly:/_pro/scenes/missions/coastaltown/scene_ostrich.entity";
constexpr std::string_view kSnug = "assembly:/_pro/scenes/missions/snug/scene_vanilla.entity";
constexpr std::string_view kMenu = "assembly:/_pro/scenes/frontend/mainmenu.entity";

// A "load scene" line as NoPenalty.cpp writes it.
std::string Load(std::string_view p_Stamp, std::string_view p_Scene, bool p_Mission) {
    return L(p_Stamp, "load scene " + std::string(p_Scene) + " (type \"x\", 2 additional bricks): " +
                          (p_Mission ? "Freelancer mission" : "not a Freelancer mission"));
}

bool Has(std::string_view p_Text, std::string_view p_Part) {
    return p_Text.find(p_Part) != std::string_view::npos;
}

std::vector<std::string> Lines(std::string_view p_Text) {
    std::vector<std::string> s_Lines;
    size_t s_At = 0;

    while (s_At < p_Text.size()) {
        const size_t s_End = p_Text.find('\n', s_At);
        s_Lines.emplace_back(p_Text.substr(s_At, s_End - s_At));

        if (s_End == std::string_view::npos)
            break;

        s_At = s_End + 1;
    }

    return s_Lines;
}

constexpr std::string_view kVersionLine = "NoPenalty 1.6.2 loaded (SDK 4.2.1)";

// The session header: the version line, the settings as read, and the detours line, at p_Day p_Clock ("19:02").
std::string Header(std::string_view p_Day, std::string_view p_Clock = "19:02") {
    const std::string s_At = std::string(p_Day) + " " + std::string(p_Clock);
    return L(s_At + ":00.000", kVersionLine) + L(s_At + ":00.010", "settings: auto_arm_exit = true") +
           L(s_At + ":00.020", "detours: installed 12");
}

// This launch: the header, the menu, a settings change, the safehouse, Mumbai, the safehouse again with another
// settings change, then Miami with a death restart's reload of the same scene.
std::string CurrentLog() {
    return Header("2026-12-18") +                                                            // 0-2
           Load("2026-12-18 19:10:00.000", kMenu, false) +                                   // 3
           L("2026-12-18 19:20:00.000", "settings: hardcore = off (set in the overlay)") +   // 4
           Load("2026-12-18 19:30:00.000", kSnug, false) +                                   // 5
           Load("2026-12-18 20:52:30.000", kMumbai, true) +                                  // 6
           L("2026-12-18 21:00:00.000", "mumbai event") +                                    // 7
           L("2026-12-18 21:24:00.000", "clear scene") +                                     // 8
           Load("2026-12-18 21:25:00.000", kSnug, false) +                                   // 9
           L("2026-12-18 21:26:00.000", "settings: log_tools = true (set in the overlay)") + // 10
           L("2026-12-18 21:27:00.000", "safehouse event") +                                 // 11
           Load("2026-12-18 21:31:00.000", kMiami, true) +                                   // 12
           L("2026-12-18 21:35:00.000", "miami event") +                                     // 13
           L("2026-12-18 21:36:00.000", "clear scene") +                                     // 14
           Load("2026-12-18 21:36:30.000", kMiami, true) +                                   // 15
           "  continuation of the line above\n" +                                            // 16
           L("2026-12-18 21:44:00.000", "miami event after the restart");                    // 17
}

// The day before: one Sapienza mission, then the safehouse.
std::string PreviousLog() {
    return Header("2026-12-17", "13:00") + L("2026-12-17 13:30:00.000", "menu") +
           Load("2026-12-17 15:00:00.000", kSapienza, true) + L("2026-12-17 15:30:00.000", "sapienza event") +
           Load("2026-12-17 16:00:00.000", kSnug, false) + L("2026-12-17 16:12:00.000", "quit");
}

const np::LocalTime kNow = T("2026-12-18 21:45:00.000");

np::ReportContext Context() {
    np::ReportContext s_Context;
    s_Context.modVersion = "1.6.2";
    s_Context.sdkVersion = "4.2.1";
    s_Context.gameVersion = "3.230.1.0";
    s_Context.platform = "Linux (Proton, Wine 9.0)";
    s_Context.where = np::WhereText(kMiami, false, false, true);
    s_Context.localTime = T("2026-12-18 21:45:12.000");
    s_Context.utcOffsetMinutes = -5 * 60;
    s_Context.settings = {{"enabled", "true"}, {"auto_arm_exit", "false"}};
    s_Context.pauseRestart = "on";
    s_Context.safehouseExit = "Not working: no package";
    s_Context.quickStart = "";
    s_Context.otherMods = std::vector<std::string> {"Editor", "FreeCam"};
    return s_Context;
}

} // namespace

// --- Log lines ---

TEST_CASE("bug report: a log line's stamp is read as its local time") {
    const auto s_Time = np::LogLineTime("[2026-12-18 21:35:07.250] text");
    REQUIRE(s_Time);
    CHECK(*s_Time - T("2026-12-18 21:35:07.000") == std::chrono::milliseconds {250});
}

TEST_CASE("bug report: a line without a valid stamp has no time") {
    CHECK_FALSE(np::LogLineTime("  continuation"));
    CHECK_FALSE(np::LogLineTime("[2026-13-18 21:35:07.250] bad month"));
    CHECK_FALSE(np::LogLineTime("[2026-02-30 21:35:07.250] no such day"));
    CHECK_FALSE(np::LogLineTime("[2026-12-18 24:00:00.000] bad hour"));
    CHECK_FALSE(np::LogLineTime("[2026-12-18 21:35:07] no millis"));
    CHECK_FALSE(np::LogLineTime(""));
}

TEST_CASE("bug report: only complete log lines are kept") {
    CHECK(np::CompleteLines("one\ntwo\nthre") == "one\ntwo\n");
    CHECK(np::CompleteLines("one\ntwo\n") == "one\ntwo\n");
    CHECK(np::CompleteLines("one\r\npart") == "one\r\n");
    CHECK(np::CompleteLines("no line end yet").empty());
    CHECK(np::CompleteLines("").empty());
}

// --- Parsing ---

TEST_CASE("bug report: the header ends at the detours line") {
    const std::string s_Log = CurrentLog();
    const np::ParsedLogs s_Logs = np::Parse({s_Log, std::nullopt});
    CHECK(s_Logs.current.headerEnd == 3);
    CHECK(s_Logs.current.lines.size() == 18);
    // Only settings lines after the header: the overlay's changes.
    CHECK(s_Logs.current.settingLines == std::vector<size_t> {4, 10});
}

TEST_CASE("bug report: the header ends at an error detours line, inactive or partial") {
    const std::string s_Inactive =
        L("2026-12-18 19:02:00.000", kVersionLine) + L("2026-12-18 19:02:00.010", "updater: up to date") +
        L("2026-12-18 19:02:00.020", "error: detours: installed [a]; failed: b; mod inactive this session");
    const std::string s_Partial = L("2026-12-18 19:02:00.000", kVersionLine) +
                                  L("2026-12-18 19:02:00.020", "error: detours: installed [a]; failed: b") +
                                  L("2026-12-18 19:03:00.000", "settings: x = y (set in the overlay)");

    CHECK(np::Parse({s_Inactive, std::nullopt}).current.headerEnd == 3);
    const np::ParsedLog s_Log = np::Parse({s_Partial, std::nullopt}).current;
    CHECK(s_Log.headerEnd == 2);
    CHECK(s_Log.settingLines == std::vector<size_t> {2});
}

TEST_CASE("bug report: with no detours line, the header is the first 400 lines") {
    std::string s_Long;

    for (int i = 0; i < 450; ++i)
        s_Long += L("2026-12-18 19:02:00.000", "line " + std::to_string(i));

    CHECK(np::Parse({s_Long, std::nullopt}).current.headerEnd == 400);

    // A detours line past the first 400 lines doesn't count.
    CHECK(np::Parse({s_Long + L("2026-12-18 19:03:00.000", "detours: installed 1"), std::nullopt}).current.headerEnd ==
          400);

    const std::string s_Short = L("2026-12-18 19:02:00.000", kVersionLine) + L("2026-12-18 19:02:01.000", "x");
    CHECK(np::Parse({s_Short, std::nullopt}).current.headerEnd == 2);
    CHECK(np::Parse({"", std::nullopt}).current.headerEnd == 0);
}

TEST_CASE("bug report: the last mission starts at the first of its same-scene loads") {
    SUBCASE("a restart's reload, with a clear scene line between") {
        const std::string s_Log = CurrentLog();
        CHECK(np::Parse({s_Log, std::nullopt}).current.lastMissionStart == std::optional<size_t> {12});
    }

    SUBCASE("three loads of one scene in a row") {
        const std::string s_Log = Header("2026-12-18") + Load("2026-12-18 20:00:00.000", kMiami, true) +
                                  L("2026-12-18 20:01:00.000", "clear scene") + L("2026-12-18 20:01:01.000", "x") +
                                  Load("2026-12-18 20:02:00.000", kMiami, true) +
                                  Load("2026-12-18 20:03:00.000", kMiami, true);
        CHECK(np::Parse({s_Log, std::nullopt}).current.lastMissionStart == std::optional<size_t> {3});
    }

    SUBCASE("stops at an other load") {
        const std::string s_Log = Header("2026-12-18") + Load("2026-12-18 20:00:00.000", kMiami, true) +
                                  Load("2026-12-18 20:01:00.000", kSnug, false) +
                                  Load("2026-12-18 20:02:00.000", kMiami, true);
        CHECK(np::Parse({s_Log, std::nullopt}).current.lastMissionStart == std::optional<size_t> {5});
    }

    SUBCASE("stops at a mission load of another scene") {
        const std::string s_Log = Header("2026-12-18") + Load("2026-12-18 20:00:00.000", kMumbai, true) +
                                  Load("2026-12-18 20:02:00.000", kMiami, true) +
                                  Load("2026-12-18 20:03:00.000", kMiami, true);
        CHECK(np::Parse({s_Log, std::nullopt}).current.lastMissionStart == std::optional<size_t> {4});
    }

    SUBCASE("a load after the mission leaves it the last mission") {
        const std::string s_Log = Header("2026-12-18") + Load("2026-12-18 20:00:00.000", kMiami, true) +
                                  Load("2026-12-18 20:30:00.000", kSnug, false);
        CHECK(np::Parse({s_Log, std::nullopt}).current.lastMissionStart == std::optional<size_t> {3});
    }

    SUBCASE("no mission load") {
        const std::string s_Log = Header("2026-12-18") + Load("2026-12-18 20:00:00.000", kSnug, false) +
                                  Load("2026-12-18 20:01:00.000", kMenu, false);
        CHECK_FALSE(np::Parse({s_Log, std::nullopt}).current.lastMissionStart);
    }
}

TEST_CASE("bug report: a log truncated line marks the log as having hit its cap") {
    const std::string s_Full =
        Header("2026-12-18") +
        L("2026-12-18 20:00:00.000", "log truncated at 8 MiB: topic lines dropped from here; errors still written");
    const std::string s_Plain = Header("2026-12-18");
    CHECK(np::Parse({s_Full, std::nullopt}).current.truncated);
    CHECK_FALSE(np::Parse({s_Plain, std::nullopt}).current.truncated);
}

// --- Availability ---

TEST_CASE("bug report: with no mission and no previous log, two ranges say why and the default is this launch") {
    const std::string s_Current = Header("2026-12-18") + Load("2026-12-18 19:10:00.000", kSnug, false);
    const np::ParsedLogs s_Logs = np::Parse({s_Current, std::nullopt});

    const auto s_Mission = np::Availability(ReportRange::LastMission, s_Logs);
    CHECK_FALSE(s_Mission.available);
    CHECK(s_Mission.reason == "Unavailable: play a mission first");
    CHECK(np::Availability(ReportRange::ThisLaunch, s_Logs).available);
    const auto s_Previous = np::Availability(ReportRange::PreviousLaunch, s_Logs);
    CHECK_FALSE(s_Previous.available);
    CHECK(s_Previous.reason == "Unavailable: there's no log from an earlier launch");

    CHECK(np::DefaultRange(s_Logs) == ReportRange::ThisLaunch);
    CHECK(np::SliceLog(ReportRange::LastMission, s_Logs).empty());
    CHECK(np::SliceLog(ReportRange::PreviousLaunch, s_Logs).empty());
    CHECK(np::Span(ReportRange::LastMission, s_Logs, kNow).empty());
}

TEST_CASE("bug report: an empty previous log counts as none") {
    const std::string s_Current = Header("2026-12-18");
    const np::ParsedLogs s_Logs = np::Parse({s_Current, std::string_view()});
    CHECK_FALSE(s_Logs.previous);
    CHECK_FALSE(np::Availability(ReportRange::PreviousLaunch, s_Logs).available);
}

TEST_CASE("bug report: a mission in only the previous log makes the last mission available") {
    const std::string s_Current = Header("2026-12-18");
    const std::string s_Previous = PreviousLog();
    const np::ParsedLogs s_Logs = np::Parse({s_Current, s_Previous});
    CHECK(np::Availability(ReportRange::LastMission, s_Logs).available);
    CHECK(np::DefaultRange(s_Logs) == ReportRange::LastMission);
}

// --- Slices ---

TEST_CASE("bug report: the last mission's slice is the header, the settings changes and the mission") {
    const std::string s_Current = CurrentLog();
    const std::string s_Previous = PreviousLog();
    const np::ParsedLogs s_Logs = np::Parse({s_Current, s_Previous});

    CHECK(Lines(np::SliceLog(ReportRange::LastMission, s_Logs)) ==
          std::vector<std::string> {
              "[2026-12-18 19:02:00.000] NoPenalty 1.6.2 loaded (SDK 4.2.1)",
              "[2026-12-18 19:02:00.010] settings: auto_arm_exit = true",
              "[2026-12-18 19:02:00.020] detours: installed 12",
              "[\xE2\x80\xA6 1 line left out \xE2\x80\xA6]",
              "[2026-12-18 19:20:00.000] settings: hardcore = off (set in the overlay)",
              "[\xE2\x80\xA6 5 lines left out \xE2\x80\xA6]",
              "[2026-12-18 21:26:00.000] settings: log_tools = true (set in the overlay)",
              "[\xE2\x80\xA6 1 line left out \xE2\x80\xA6]",
              "[2026-12-18 21:31:00.000] load scene " + std::string(kMiami) +
                  " (type \"x\", 2 additional bricks): Freelancer mission",
              "[2026-12-18 21:35:00.000] miami event",
              "[2026-12-18 21:36:00.000] clear scene",
              "[2026-12-18 21:36:30.000] load scene " + std::string(kMiami) +
                  " (type \"x\", 2 additional bricks): Freelancer mission",
              "  continuation of the line above",
              "[2026-12-18 21:44:00.000] miami event after the restart",
          });
}

TEST_CASE("bug report: a stretch with no settings lines is one marker, and none when it is empty") {
    // No settings lines between the header and the mission.
    const std::string s_Gap = Header("2026-12-18") + L("2026-12-18 19:05:00.000", "a") +
                              L("2026-12-18 19:06:00.000", "b") + Load("2026-12-18 20:00:00.000", kMiami, true);
    CHECK(Lines(np::SliceLog(ReportRange::LastMission, np::Parse({s_Gap, std::nullopt}))) ==
          std::vector<std::string> {
              "[2026-12-18 19:02:00.000] NoPenalty 1.6.2 loaded (SDK 4.2.1)",
              "[2026-12-18 19:02:00.010] settings: auto_arm_exit = true",
              "[2026-12-18 19:02:00.020] detours: installed 12",
              "[\xE2\x80\xA6 2 lines left out \xE2\x80\xA6]",
              "[2026-12-18 20:00:00.000] load scene " + std::string(kMiami) +
                  " (type \"x\", 2 additional bricks): Freelancer mission",
          });

    // The mission right after the header, and a settings line right before the mission: no markers at all.
    const std::string s_Tight = Header("2026-12-18") + L("2026-12-18 19:05:00.000", "settings: a = b") +
                                Load("2026-12-18 20:00:00.000", kMiami, true);
    const std::string s_Slice = np::SliceLog(ReportRange::LastMission, np::Parse({s_Tight, std::nullopt}));
    CHECK(s_Slice == s_Tight);
}

TEST_CASE("bug report: with a mission only in the previous log, the slice runs through the whole current log") {
    const std::string s_Current = Header("2026-12-18") + Load("2026-12-18 19:10:00.000", kSnug, false) +
                                  L("2026-12-18 19:11:00.000", "pending exit restored");
    const std::string s_Previous = PreviousLog();
    const np::ParsedLogs s_Logs = np::Parse({s_Current, s_Previous});

    CHECK(Lines(np::SliceLog(ReportRange::LastMission, s_Logs)) ==
          std::vector<std::string> {
              "[2026-12-17 13:00:00.000] NoPenalty 1.6.2 loaded (SDK 4.2.1)",
              "[2026-12-17 13:00:00.010] settings: auto_arm_exit = true",
              "[2026-12-17 13:00:00.020] detours: installed 12",
              "[\xE2\x80\xA6 1 line left out \xE2\x80\xA6]",
              "[2026-12-17 15:00:00.000] load scene " + std::string(kSapienza) +
                  " (type \"x\", 2 additional bricks): Freelancer mission",
              "[2026-12-17 15:30:00.000] sapienza event",
              "[2026-12-17 16:00:00.000] load scene " + std::string(kSnug) +
                  " (type \"x\", 2 additional bricks): not a Freelancer mission",
              "[2026-12-17 16:12:00.000] quit",
              "[2026-12-18 19:02:00.000] NoPenalty 1.6.2 loaded (SDK 4.2.1)",
              "[2026-12-18 19:02:00.010] settings: auto_arm_exit = true",
              "[2026-12-18 19:02:00.020] detours: installed 12",
              "[2026-12-18 19:10:00.000] load scene " + std::string(kSnug) +
                  " (type \"x\", 2 additional bricks): not a Freelancer mission",
              "[2026-12-18 19:11:00.000] pending exit restored",
          });
}

TEST_CASE("bug report: a current log mission wins over the previous log's") {
    const std::string s_Current = CurrentLog();
    const std::string s_Previous = PreviousLog();
    const std::string s_Slice = np::SliceLog(ReportRange::LastMission, np::Parse({s_Current, s_Previous}));
    CHECK_FALSE(Has(s_Slice, "sapienza"));
    CHECK_FALSE(Has(s_Slice, "mumbai event"));
    CHECK(Has(s_Slice, "miami event"));
}

TEST_CASE("bug report: the launch ranges use the whole log") {
    const std::string s_Current = CurrentLog();
    const std::string s_Previous = PreviousLog();
    const np::ParsedLogs s_Logs = np::Parse({s_Current, s_Previous});
    CHECK(np::SliceLog(ReportRange::ThisLaunch, s_Logs) == s_Current);
    CHECK(np::SliceLog(ReportRange::PreviousLaunch, s_Logs) == s_Previous);
}

TEST_CASE("bug report: a log with Windows line ends is sliced into lines") {
    const std::string s_Current = "[2026-12-18 21:00:00.000] v\r\n[2026-12-18 21:44:00.000] late\r\n";
    CHECK(np::SliceLog(ReportRange::ThisLaunch, np::Parse({s_Current, std::nullopt})) ==
          "[2026-12-18 21:00:00.000] v\n[2026-12-18 21:44:00.000] late\n");
}

TEST_CASE("bug report: a slice over 20 MiB keeps the header and the newest lines, with one marker") {
    const std::string s_Filler(100, 'x');
    std::string s_Current = Header("2026-12-18");
    size_t s_Count = 3;

    while (s_Current.size() <= np::kMaxSliceBytes + (1 << 20)) {
        s_Current += L("2026-12-18 20:00:00.000", std::to_string(s_Count) + " " + s_Filler);
        ++s_Count;
    }

    s_Current += L("2026-12-18 21:00:00.000", "the newest line");
    ++s_Count;

    const np::ParsedLogs s_Logs = np::Parse({s_Current, std::nullopt});
    const std::string s_Slice = np::SliceLog(ReportRange::ThisLaunch, s_Logs);
    const std::vector<std::string> s_Lines = Lines(s_Slice);

    CHECK(s_Slice.size() <= np::kMaxSliceBytes);
    CHECK(s_Slice.size() > np::kMaxSliceBytes - 200);
    CHECK(s_Slice.ends_with("the newest line\n"));
    REQUIRE(s_Lines.size() > 4);
    CHECK(s_Lines[0] == "[2026-12-18 19:02:00.000] NoPenalty 1.6.2 loaded (SDK 4.2.1)");
    CHECK(s_Lines[2] == "[2026-12-18 19:02:00.020] detours: installed 12");

    // The marker names exactly the lines between the header and the first line kept.
    const size_t s_Kept = s_Lines.size() - 4;
    const std::string s_Marker = "[\xE2\x80\xA6 " + std::to_string(s_Count - 3 - s_Kept) +
                                 " lines left out to keep the file small \xE2\x80\xA6]";
    CHECK(s_Lines[3] == s_Marker);
    CHECK(s_Lines[4].ends_with(std::to_string(s_Count - s_Kept) + " " + s_Filler));

    size_t s_Markers = 0;

    for (const std::string& s_Line : s_Lines)
        s_Markers += Has(s_Line, "to keep the file small") ? 1 : 0;

    CHECK(s_Markers == 1);
}

// --- Spans and the summary ---

TEST_CASE("bug report: spans show each range's times") {
    const std::string s_Current = CurrentLog();
    const std::string s_Previous = PreviousLog();
    const np::ParsedLogs s_Logs = np::Parse({s_Current, s_Previous});

    CHECK(np::Span(ReportRange::LastMission, s_Logs, kNow) == "9:31 PM \xE2\x80\x93 now (14 min)");
    CHECK(np::Span(ReportRange::ThisLaunch, s_Logs, kNow) == "7:02 PM \xE2\x80\x93 now");
    CHECK(np::Span(ReportRange::PreviousLaunch, s_Logs, kNow) == "Dec 17, 1:00 PM \xE2\x80\x93 4:12 PM");
}

TEST_CASE("bug report: a mission from the previous log runs to now without its minutes") {
    const std::string s_Current = Header("2026-12-18");
    const std::string s_Previous = PreviousLog();
    const np::ParsedLogs s_Logs = np::Parse({s_Current, s_Previous});
    CHECK(np::Span(ReportRange::LastMission, s_Logs, kNow) == "Dec 17, 3:00 PM \xE2\x80\x93 now");
}

TEST_CASE("bug report: the filed report's spans end at the report's time, not now") {
    const std::string s_Current = CurrentLog();
    const std::string s_Previous = PreviousLog();
    const np::ParsedLogs s_Logs = np::Parse({s_Current, s_Previous});

    CHECK(np::ReportSpan(ReportRange::LastMission, s_Logs, kNow) == "9:31 PM \xE2\x80\x93 9:45 PM (14 min)");
    CHECK(np::ReportSpan(ReportRange::ThisLaunch, s_Logs, kNow) == "7:02 PM \xE2\x80\x93 9:45 PM");
    CHECK(np::ReportSpan(ReportRange::PreviousLaunch, s_Logs, kNow) == "Dec 17, 1:00 PM \xE2\x80\x93 4:12 PM");

    // A mission from the previous log ends on another day, so the end carries its date.
    const np::ParsedLogs s_Earlier = np::Parse({Header("2026-12-18"), s_Previous});
    CHECK(np::ReportSpan(ReportRange::LastMission, s_Earlier, kNow) == "Dec 17, 3:00 PM \xE2\x80\x93 Dec 18, 9:45 PM");
}

TEST_CASE("bug report: a fresh launch's span starts at its header") {
    const np::ParsedLogs s_Logs = np::Parse({Header("2026-12-18"), std::nullopt});
    CHECK(np::Span(ReportRange::ThisLaunch, s_Logs, kNow) == "7:02 PM \xE2\x80\x93 now");
}

TEST_CASE("bug report: a mission running for under a minute shows no minutes") {
    const std::string s_Current = Header("2026-12-18") + Load("2026-12-18 21:44:30.000", kMiami, true);
    const np::ParsedLogs s_Logs = np::Parse({s_Current, std::nullopt});
    CHECK(np::Span(ReportRange::LastMission, s_Logs, kNow) == "9:44 PM \xE2\x80\x93 now");
    CHECK(np::Span(ReportRange::LastMission, s_Logs, T("2026-12-18 21:45:30.000")) ==
          "9:44 PM \xE2\x80\x93 now (1 min)");
}

TEST_CASE("bug report: a span reads midnight and noon as 12") {
    const std::string s_Current = L("2026-12-18 00:05:00.000", kVersionLine);
    const np::ParsedLogs s_Logs = np::Parse({s_Current, std::nullopt});
    CHECK(np::Span(ReportRange::ThisLaunch, s_Logs, T("2026-12-18 12:30:00.000")) == "12:05 AM \xE2\x80\x93 now");
    const std::string s_Noon = L("2026-12-18 12:05:00.000", kVersionLine);
    CHECK(np::Span(ReportRange::ThisLaunch, np::Parse({s_Noon, std::nullopt}), T("2026-12-18 12:30:00.000")) ==
          "12:05 PM \xE2\x80\x93 now");
}

TEST_CASE("bug report: a range with no stamped lines reads no log lines yet") {
    CHECK(np::Span(ReportRange::ThisLaunch, np::Parse({"", std::nullopt}), kNow) == "no log lines yet");
    CHECK(np::Span(ReportRange::ThisLaunch, np::Parse({"no stamp here\n", std::nullopt}), kNow) == "no log lines yet");
}

TEST_CASE("bug report: a summary of the logs gives the same ranges as the logs") {
    const std::string s_Current = CurrentLog();
    const std::string s_Previous = PreviousLog();
    const std::string s_Bare = Header("2026-12-18");
    const std::string s_Unstamped = "no stamp here\n";
    const np::ReportLogs s_Cases[] = {
        {s_Current, s_Previous}, {s_Current, std::nullopt},   {s_Bare, s_Previous},
        {s_Bare, std::nullopt},  {s_Unstamped, std::nullopt}, {"", std::nullopt},
    };

    for (const np::ReportLogs& s_Raw : s_Cases) {
        const np::ParsedLogs s_Logs = np::Parse(s_Raw);
        const np::ReportLogSummary s_Summary = np::Summarize(s_Logs);
        CHECK(s_Summary.defaultRange == np::DefaultRange(s_Logs));

        for (const ReportRange s_Range : np::kReportRanges) {
            CAPTURE(np::Label(s_Range));
            CHECK(np::Availability(s_Range, s_Summary).available == np::Availability(s_Range, s_Logs).available);
            CHECK(np::Availability(s_Range, s_Summary).reason == np::Availability(s_Range, s_Logs).reason);
        }
    }

    // The summary's spans follow "now" with no log text.
    const np::ReportLogSummary s_Summary = np::Summarize(np::Parse({s_Current, s_Previous}));
    CHECK(np::Span(ReportRange::LastMission, s_Summary, T("2026-12-18 21:51:00.000")) ==
          "9:31 PM \xE2\x80\x93 now (20 min)");
    CHECK(np::Span(ReportRange::PreviousLaunch, s_Summary, kNow) == "Dec 17, 1:00 PM \xE2\x80\x93 4:12 PM");
}

TEST_CASE("bug report: the player's pick stays while the logs can build it, else the default takes over") {
    const std::string s_Current = CurrentLog();
    const std::string s_Previous = PreviousLog();
    const std::string s_NoMission = Header("2026-12-18");
    const np::ReportLogSummary s_All = np::Summarize(np::Parse({s_Current, s_Previous}));
    const np::ReportLogSummary s_Bare = np::Summarize(np::Parse({s_NoMission, std::nullopt}));

    np::RangeChoice s_Choice = np::ReconcileRange(ReportRange::ThisLaunch, false, s_All);
    CHECK(s_Choice.range == ReportRange::LastMission);
    CHECK_FALSE(s_Choice.picked);
    s_Choice = np::ReconcileRange(ReportRange::LastMission, false, s_Bare);
    CHECK(s_Choice.range == ReportRange::ThisLaunch);
    CHECK_FALSE(s_Choice.picked);

    s_Choice = np::ReconcileRange(ReportRange::PreviousLaunch, true, s_All);
    CHECK(s_Choice.range == ReportRange::PreviousLaunch);
    CHECK(s_Choice.picked);

    // The previous log went away: the pick gives way to the default and is forgotten.
    s_Choice = np::ReconcileRange(ReportRange::PreviousLaunch, true, s_Bare);
    CHECK(s_Choice.range == ReportRange::ThisLaunch);
    CHECK_FALSE(s_Choice.picked);
}

// --- Redaction ---

TEST_CASE("bug report: user names in home folder paths become <user>") {
    CHECK(np::Redact("loaded C:\\Users\\Alice\\AppData\\x.dll ok", "") ==
          "loaded C:\\Users\\<user>\\AppData\\x.dll ok");
    CHECK(np::Redact("d:/users/Bob Smith/Games", "") == "d:/users/<user>/Games");
    CHECK(np::Redact("path \\\\?\\E:\\USERS\\carol\\file", "") == "path \\\\?\\E:\\USERS\\<user>\\file");
    CHECK(np::Redact("Z:\\home\\deck\\.steam\\steamapps", "") == "Z:\\home\\<user>\\.steam\\steamapps");
    CHECK(np::Redact("at /home/deck/.local/share", "") == "at /home/<user>/.local/share");
    CHECK(np::Redact("{\"path\":\"C:\\\\Users\\\\dave\\\\Saved\"}", "") ==
          "{\"path\":\"C:\\\\Users\\\\<user>\\\\Saved\"}");
    CHECK(np::Redact("in C:\\Users\\erin", "") == "in C:\\Users\\<user>");
    CHECK(np::Redact("C:\\Users\\erin (error 5)", "") == "C:\\Users\\<user> (error 5)");
    CHECK(np::Redact("C:\\Users\\John Smith\\x", "") == "C:\\Users\\<user>\\x");
    CHECK(np::Redact("at /var/home/kim/.local/share", "") == "at /var/home/<user>/.local/share");
    CHECK(np::Redact("Z:\\var/home\\\\ned\\x", "") == "Z:\\var/home\\\\<user>\\x");
    CHECK(np::Redact("at /run/media/deck/SD/steamapps", "") == "at /run/media/<user>/SD/steamapps");
    CHECK(np::Redact("at /media/Frank Lee/Games", "") == "at /media/<user>/Games");
    CHECK(np::Redact("Z:\\run\\media\\deck\\x", "") == "Z:\\run\\media\\<user>\\x");
}

TEST_CASE("bug report: an apostrophe in a home folder's name is part of the name") {
    CHECK(np::Redact("read C:\\Users\\Dan O'Neil\\x.ini", "") == "read C:\\Users\\<user>\\x.ini");
    CHECK_FALSE(Has(np::Redact("at /home/o'brien/x", ""), "brien"));
}

TEST_CASE("bug report: paths that are not home folders are kept") {
    const std::string s_Text = "Retail\\home\\x, C:\\Games\\Users\\y, /opt/home/z, C:\\UsersX\\w, ab:\\Users\\v, "
                               "/opt/media/u, /srv/run/media/t, /run/mediax/s, /run/x/media";
    CHECK(np::Redact(s_Text, "") == s_Text);
}

TEST_CASE("bug report: the Windows user name is redacted as a whole word") {
    CHECK(np::Redact("hello Alice, alice's ALICE", "alice") == "hello <user>, <user>'s <user>");
    CHECK(np::Redact("Malice and alicex stay", "alice") == "Malice and alicex stay");
    CHECK(np::Redact("the bob and Bob", "bob") == "the bob and Bob");
    CHECK(np::Redact("F:\\Users\\steamuser\\x and steamuser", "steamuser") == "F:\\Users\\<user>\\x and <user>");
    CHECK(np::Redact("\"x \\nbobby y\\tBobby\"", "bobby") == "\"x \\n<user> y\\t<user>\"");
    CHECK(np::Redact("anbobby", "bobby") == "anbobby");
}

TEST_CASE("bug report: a user name that is a common word is redacted only in home folder paths") {
    CHECK(np::Redact("Player died; loaded C:\\Users\\Player\\x.ini", "Player") ==
          "Player died; loaded C:\\Users\\<user>\\x.ini");
    CHECK(np::Redact("steam overlay at /home/Steam/x", "STEAM") == "steam overlay at /home/<user>/x");
    CHECK(np::Redact("Playerone died; loaded C:\\Users\\Playerone\\x.ini", "Playerone") ==
          "<user> died; loaded C:\\Users\\<user>\\x.ini");
}

TEST_CASE("bug report: account id values in JSON become <redacted>") {
    CHECK(np::Redact("{\"UserId\":\"0b3e-guid\",\"x\":1}", "") == "{\"UserId\":\"<redacted>\",\"x\":1}");
    CHECK(np::Redact("{\"userid\" :  \"abc\"}", "") == "{\"userid\" :  \"<redacted>\"}");
    CHECK(np::Redact("{\"OwnerProfileId\":\"p1\",\"PlayerId\": \"p2\",\"steamAccountID\":\"p3\"}", "") ==
          "{\"OwnerProfileId\":\"<redacted>\",\"PlayerId\": \"<redacted>\",\"steamAccountID\":\"<redacted>\"}");
    CHECK(np::Redact("\"{\\\"UserId\\\":\\\"guid\\\"}\"", "") == "\"{\\\"UserId\\\":\\\"<redacted>\\\"}\"");
    CHECK(np::Redact("{\"UserIdx\":\"keep\"}", "") == "{\"UserIdx\":\"keep\"}");
}

TEST_CASE("bug report: an account id in an event logged in parts is redacted") {
    // A cut at 64 characters would land inside the UserId's value.
    const std::string s_Json =
        "{\"Padding\":\"" + std::string(40, 'x') + "\",\"UserId\":\"abc-secret-123\",\"Done\":true}";
    const auto s_Parts = np::SplitChunks(s_Json, 64);
    REQUIRE(s_Parts.size() > 1);
    std::string s_Log;

    for (size_t i = 0; i < s_Parts.size(); ++i) {
        s_Log += L("2026-12-18 21:40:00.000", "event sent #7 CpdSet part " + std::to_string(i + 1) + "/" +
                                                  std::to_string(s_Parts.size()) + ": " + s_Parts[i]);
    }

    const std::string s_Redacted = np::Redact(s_Log, "");
    CHECK_FALSE(Has(s_Redacted, "abc-secret-123"));
    CHECK(Has(s_Redacted, "\"UserId\":\"<redacted>\""));
}

TEST_CASE("bug report: a number account id value becomes <redacted>") {
    CHECK(np::Redact("{\"ProfileId\":76561198012345678,\"Score\":42}", "") ==
          "{\"ProfileId\":<redacted>,\"Score\":42}");
    CHECK(np::Redact("{\"PlayerId\": -12}", "") == "{\"PlayerId\": <redacted>}");
    CHECK(np::Redact("{\\\"UserId\\\":123}", "") == "{\\\"UserId\\\":<redacted>}");
    CHECK(np::Redact("{\"UserId\":null,\"AccountId\":true}", "") == "{\"UserId\":null,\"AccountId\":true}");
}

TEST_CASE("bug report: an account id value ends at its own closing quote, or at the end of its line") {
    CHECK(np::Redact("{\"UserId\":\"a\\\\\",\"x\":\"keep\"}", "") == "{\"UserId\":\"<redacted>\",\"x\":\"keep\"}");
    CHECK(np::Redact("{\"UserId\":\"a\\\"b\",\"x\":1}", "") == "{\"UserId\":\"<redacted>\",\"x\":1}");
    const std::string s_Log = "first \"UserId\":\"open\nsecond \"quoted\" line\r\nthird \"PlayerId\":\"p\"\n";
    CHECK(np::Redact(s_Log, "") ==
          "first \"UserId\":\"<redacted>\nsecond \"quoted\" line\r\nthird \"PlayerId\":\"<redacted>\"\n");
    CHECK(np::Redact("\"UserId\":\"a\\\n\"b\"", "") == "\"UserId\":\"<redacted>\n\"b\"");
    CHECK(np::Redact("x \"UserId\":\"open", "") == "x \"UserId\":\"<redacted>");
}

namespace {

// p_Json logged the way NoPenalty 1.6.2 and earlier did: cut every p_Chars characters wherever that falls.
std::string OldParts(std::string_view p_Json, size_t p_Chars) {
    const size_t s_Count = (p_Json.size() + p_Chars - 1) / p_Chars;
    std::string s_Log;

    for (size_t i = 0; i < s_Count; ++i) {
        s_Log += L("2026-12-18 21:40:00.000", "event sent #7 CpdSet part " + std::to_string(i + 1) + "/" +
                                                  std::to_string(s_Count) + ": " +
                                                  std::string(p_Json.substr(i * p_Chars, p_Chars)));
    }

    return s_Log;
}

// Redacts p_Json logged in old parts with one cut at each place from the start of the id p_Id through its end, and
// checks the id is gone while every other character is kept.
void CheckOldCuts(const std::string& p_Json, std::string_view p_Id) {
    const size_t s_Value = p_Json.find(p_Id);
    REQUIRE(s_Value != std::string::npos);
    const size_t s_ValueEnd = s_Value + p_Id.size();

    for (size_t s_Cut = s_Value; s_Cut <= s_ValueEnd; ++s_Cut) {
        CAPTURE(s_Cut);
        REQUIRE(p_Json.size() <= 2 * s_Cut);
        const std::string s_Rest = (s_Cut < s_ValueEnd ? "<redacted>" : "") + p_Json.substr(s_ValueEnd);
        const std::string s_Expected =
            L("2026-12-18 21:40:00.000", "event sent #7 CpdSet part 1/2: " + p_Json.substr(0, s_Value) + "<redacted>") +
            L("2026-12-18 21:40:00.000", "event sent #7 CpdSet part 2/2: " + s_Rest);
        CHECK(np::Redact(OldParts(p_Json, s_Cut), "") == s_Expected);
    }
}

} // namespace

TEST_CASE("bug report: an account id cut across old log parts is redacted on both lines") {
    // No '~' anywhere else, so any piece of the id left behind would show one.
    const std::string s_Id(24, '~');
    CheckOldCuts("{\"Padding\":\"" + std::string(40, 'x') + "\",\"UserId\":\"" + s_Id + "\",\"Done\":true}", s_Id);
    CheckOldCuts("{\"Text\":\"{\\\"Padding\\\":\\\"" + std::string(40, 'x') + "\\\",\\\"UserId\\\":\\\"" + s_Id +
                     "\\\",\\\"Done\\\":true}\",\"x\":1}",
                 s_Id);
}

TEST_CASE("bug report: an account id runs on through every continuation line until it closes") {
    const std::string s_Stamp = "2026-12-18 21:40:00.000";
    const std::string s_Log = L(s_Stamp, "menu expand #3 part 1/4: {\"UserId\":\"~~~") +
                              L(s_Stamp, "menu expand #3 part 2/4: ~~~~~~") +
                              L(s_Stamp, "menu expand #3 part 3/4: ~~\",\"PlayerId\":\"~") +
                              L(s_Stamp, "menu expand #3 part 4/4: ~\",\"Done\":true}");
    CHECK(np::Redact(s_Log, "") == L(s_Stamp, "menu expand #3 part 1/4: {\"UserId\":\"<redacted>") +
                                       L(s_Stamp, "menu expand #3 part 2/4: <redacted>") +
                                       L(s_Stamp, "menu expand #3 part 3/4: <redacted>\",\"PlayerId\":\"<redacted>") +
                                       L(s_Stamp, "menu expand #3 part 4/4: <redacted>\",\"Done\":true}"));

    // A line that starts a new text, or has no stamp, is not a continuation.
    const std::string s_Other = L(s_Stamp, "event sent #8 CpdSet part 1/2: \"UserId\":\"~~") +
                                L(s_Stamp, "event sent #9 CpdSet part 1/2: keep\"") + "part 2/2: keep\"\n";
    CHECK(np::Redact(s_Other, "") == L(s_Stamp, "event sent #8 CpdSet part 1/2: \"UserId\":\"<redacted>") +
                                         L(s_Stamp, "event sent #9 CpdSet part 1/2: keep\"") + "part 2/2: keep\"\n");
}

TEST_CASE("bug report: an account id key's colon and quotes may be on a continuation line") {
    const std::string s_Stamp = "2026-12-18 21:40:00.000";
    const std::string s_Log = L(s_Stamp, "event sent #7 CpdSet part 1/2: {\"UserId\"") +
                              L(s_Stamp, "event sent #7 CpdSet part 2/2: :\"~~\",\"x\":1}");
    CHECK(np::Redact(s_Log, "") == L(s_Stamp, "event sent #7 CpdSet part 1/2: {\"UserId\"") +
                                       L(s_Stamp, "event sent #7 CpdSet part 2/2: :\"<redacted>\",\"x\":1}"));
}

// --- Outcomes ---

TEST_CASE("bug report: the outcomes line lists every field, with none for empty events") {
    np::OutcomeSummary s_Summary;
    s_Summary.disarm = np::DisarmReason::MissionLeft;
    s_Summary.keepPlayable = np::KeepPlayableOutcome::SetInMemory;
    s_Summary.unalert = np::UnalertOutcome::NotAlerted;
    s_Summary.failedRecord = np::FailedRecord::NotYetSaved;
    s_Summary.restart = {"death restart: restarting", T("2026-12-18 21:36:00.000")};

    CHECK(np::OutcomeLine(s_Summary) ==
          "outcomes: exit mission left after blocking the penalty; keep playable set in memory; un-alert not "
          "alerted; failed record not yet saved; restart death restart: restarting; kept items none");

    CHECK(np::OutcomeLine({}) == "outcomes: exit none; keep playable none; un-alert none; failed record none; "
                                 "restart none; kept items none");
}

TEST_CASE("bug report: the outcome texts are the names in lower case") {
    CHECK(np::KeepPlayableOutcomeText(np::KeepPlayableOutcome::UnknownTerritory) == "unknown territory");
    CHECK(np::KeepPlayableOutcomeText(np::KeepPlayableOutcome::NoEffect) == "no effect");
    CHECK(np::UnalertOutcomeText(np::UnalertOutcome::Confirmed) == "confirmed");
    CHECK(np::UnalertOutcomeText(np::UnalertOutcome::Dropped) == "dropped");
    CHECK(np::FailedRecordText(np::FailedRecord::NotRecorded) == "not recorded");

    // Each value reads differently, so the line tells them apart.
    std::set<std::string_view> s_Keep;

    for (int i = 0; i <= static_cast<int>(np::KeepPlayableOutcome::Dropped); ++i)
        s_Keep.insert(np::KeepPlayableOutcomeText(static_cast<np::KeepPlayableOutcome>(i)));

    CHECK(s_Keep.size() == static_cast<size_t>(np::KeepPlayableOutcome::Dropped) + 1);

    std::set<std::string_view> s_Unalert;

    for (int i = 0; i <= static_cast<int>(np::UnalertOutcome::Dropped); ++i)
        s_Unalert.insert(np::UnalertOutcomeText(static_cast<np::UnalertOutcome>(i)));

    CHECK(s_Unalert.size() == static_cast<size_t>(np::UnalertOutcome::Dropped) + 1);
}

TEST_CASE("bug report: the outcomes line is written only when something happened and it changed") {
    np::OutcomeSummary s_Summary;
    CHECK(np::AllNone(s_Summary));
    CHECK_FALSE(np::ShouldLogOutcomes(s_Summary, ""));

    s_Summary.keptItems = {"hardcore switch: blocked", T("2026-12-18 21:00:00.000")};
    CHECK_FALSE(np::AllNone(s_Summary));
    CHECK(np::ShouldLogOutcomes(s_Summary, ""));

    const std::string s_Written = np::OutcomeLine(s_Summary);
    CHECK_FALSE(np::ShouldLogOutcomes(s_Summary, s_Written));

    s_Summary.disarm = np::DisarmReason::TimedOut;
    CHECK(np::ShouldLogOutcomes(s_Summary, s_Written));

    // Each field on its own counts as something.
    np::OutcomeSummary s_Unalert;
    s_Unalert.unalert = np::UnalertOutcome::Pending;
    CHECK_FALSE(np::AllNone(s_Unalert));
    np::OutcomeSummary s_Record;
    s_Record.failedRecord = np::FailedRecord::Recorded;
    CHECK_FALSE(np::AllNone(s_Record));
}

// --- The report file ---

TEST_CASE("bug report: where the player is reads unknown, the safehouse, the main menu or the scene") {
    CHECK(np::WhereText("", false, false, false) == "unknown");
    CHECK(np::WhereText(kSnug, true, false, false) == "Safehouse");
    CHECK(np::WhereText(kMenu, false, true, false) == "Main menu");
    CHECK(np::WhereText(kMiami, false, false, true) == std::string(kMiami) + " (Freelancer mission)");
    CHECK(np::WhereText(kMiami, false, false, false) == kMiami);
}

TEST_CASE("bug report: UTC offsets are written with their sign") {
    CHECK(np::UtcOffsetText(-300) == "UTC-05:00");
    CHECK(np::UtcOffsetText(330) == "UTC+05:30");
    CHECK(np::UtcOffsetText(0) == "UTC+00:00");
}

TEST_CASE("bug report: report text carries the details and the slice") {
    const std::string s_Current = CurrentLog();
    const std::string s_Previous = PreviousLog();
    const np::ParsedLogs s_Logs = np::Parse({s_Current, s_Previous});
    np::ReportContext s_Context = Context();
    s_Context.outcomes.disarm = np::DisarmReason::Restarted;
    s_Context.outcomes.restart = {"death restart: restarting", T("2026-12-18 21:36:00.000")};
    const std::string s_Span = np::ReportSpan(ReportRange::LastMission, s_Logs, s_Context.localTime);
    const std::string s_Text =
        np::ReportText(s_Context, "  The exit cost me.\n", ReportRange::LastMission, s_Span, s_Logs, "");

    CHECK(s_Text.starts_with("NoPenalty bug report\n\n=== What happened ===\nThe exit cost me.\n\n=== Details ===\n"));
    CHECK(Has(s_Text, "NoPenalty: 1.6.2    SDK: 4.2.1    Game: 3.230.1.0    Platform: Linux (Proton, Wine 9.0)\n"));
    CHECK(Has(s_Text, "Made: 2026-12-18 21:45:12 (UTC-05:00)\n"));
    CHECK(Has(s_Text, "Range: The last mission, 9:31 PM \xE2\x80\x93 9:45 PM (14 min)\n"));
    CHECK(Has(s_Text, "Where: " + std::string(kMiami) + " (Freelancer mission)\n"));
    CHECK(Has(s_Text, "Show Restart: on\nExit to Safehouse: Not working: no package\n"));
    CHECK(Has(s_Text, "Freelancer shortcut: off\n"));
    CHECK(Has(s_Text, "Log hit its size cap: this launch no\n"));
    CHECK(Has(s_Text, "This launch's last outcomes: exit the mission restarted after blocking the penalty; "));
    CHECK(Has(s_Text, "  restart at 2026-12-18 21:36:00: death restart: restarting\n"));
    CHECK_FALSE(Has(s_Text, "kept items at"));
    CHECK(Has(s_Text, "Settings:\n  enabled = true\n  auto_arm_exit = false\n"));
    CHECK(Has(s_Text, "Other mods: Editor, FreeCam\n"));
    CHECK(s_Text.ends_with("\n\n=== Log: The last mission, 9:31 PM \xE2\x80\x93 9:45 PM (14 min) ===\n" +
                           np::SliceLog(ReportRange::LastMission, s_Logs)));
}

TEST_CASE("bug report: report text says no description was given when it is empty") {
    const np::ParsedLogs s_Logs = np::Parse({"", std::nullopt});
    const std::string s_Text = np::ReportText(Context(), "  \n\t ", ReportRange::ThisLaunch, "x", s_Logs, "");
    CHECK(Has(s_Text, "=== What happened ===\n(no description given)\n"));
    // No logs at all: the header and an empty log section.
    CHECK(s_Text.ends_with("=== Log: This game launch, x ===\n"));
}

TEST_CASE("bug report: other mods read none for an empty list and unknown when unreadable") {
    const np::ParsedLogs s_Logs = np::Parse({"", std::nullopt});
    np::ReportContext s_Context = Context();
    s_Context.otherMods = std::vector<std::string> {};
    CHECK(Has(np::ReportText(s_Context, "", ReportRange::ThisLaunch, "", s_Logs, ""), "Other mods: none\n"));
    s_Context.otherMods.reset();
    CHECK(Has(np::ReportText(s_Context, "", ReportRange::ThisLaunch, "", s_Logs, ""), "Other mods: unknown\n"));
}

TEST_CASE("bug report: the cap line covers each log the slice uses") {
    const std::string s_Truncated = " log truncated at 8 MiB: topic lines dropped from here; errors still written";
    const std::string s_Current = Header("2026-12-18") + L("2026-12-18 19:05:00.000", "x");
    const std::string s_Previous = PreviousLog() + L("2026-12-17 16:13:00.000", s_Truncated.substr(1));
    const np::ParsedLogs s_Logs = np::Parse({s_Current, s_Previous});
    const np::ReportContext s_Context = Context();

    // The mission is in the previous log: both logs are used.
    CHECK(Has(np::ReportText(s_Context, "", ReportRange::LastMission, "", s_Logs, ""),
              "Log hit its size cap: previous launch yes, this launch no\n"));
    CHECK(Has(np::ReportText(s_Context, "", ReportRange::ThisLaunch, "", s_Logs, ""),
              "Log hit its size cap: this launch no\n"));
    CHECK(Has(np::ReportText(s_Context, "", ReportRange::PreviousLaunch, "", s_Logs, ""),
              "Log hit its size cap: previous launch yes\n"));
}

TEST_CASE("bug report: the user name is redacted everywhere in the report but the description") {
    const std::string s_Current =
        CurrentLog() + L("2026-12-18 21:44:30.000", "save C:\\Users\\Alice\\x {\"UserId\":\"g\"} by alice");
    const np::ParsedLogs s_Logs = np::Parse({s_Current, std::nullopt});
    np::ReportContext s_Context = Context();
    s_Context.settings.emplace_back("note", "alice");
    s_Context.pauseRestart = "on (Alice)";
    s_Context.safehouseExit = "";
    s_Context.outcomes.keptItems = {"Abort Campaign: passed for alice", T("2026-12-18 21:40:00.000")};
    s_Context.otherMods = std::vector<std::string> {"Editor", "Alice"};
    s_Context.where = "C:\\Users\\Alice\\scene";
    const std::string s_Description = "Alice saw it in C:\\Users\\Alice";
    const std::string s_Text = np::ReportText(s_Context, s_Description, ReportRange::LastMission, "", s_Logs, "Alice");

    CHECK(Has(s_Text, "=== What happened ===\nAlice saw it in C:\\Users\\Alice\n"));

    const std::string_view s_Details = std::string_view(s_Text).substr(s_Text.find("=== Details ==="));
    CHECK_FALSE(Has(s_Details, "Alice"));
    CHECK_FALSE(Has(s_Details, "alice"));
    CHECK_FALSE(Has(s_Details, "\"g\""));
    CHECK(Has(s_Details, "  note = <user>\n"));
    CHECK(Has(s_Details, "Show Restart: on (<user>)\n"));
    CHECK(Has(s_Details, "Exit to Safehouse: off\n"));
    CHECK(Has(s_Details, "kept items at 2026-12-18 21:40:00: Abort Campaign: passed for <user>\n"));
    CHECK(Has(s_Details, "Other mods: Editor, <user>\n"));
    CHECK(Has(s_Details, "save C:\\Users\\<user>\\x {\"UserId\":\"<redacted>\"} by <user>\n"));
}

TEST_CASE("bug report: enabled mods are mods.ini's sections without the SDK and NoPenalty") {
    const std::string s_Ini = "[sdk]\nnoui = false\n\n[ FreeCam ]\n[nopenalty]\r\n; [Commented]\n"
                              "[Editor]\nkey = [not a section\n[SDK]\n[NoPenalty]\n[DebugMod]";
    CHECK(np::EnabledMods(s_Ini) == std::vector<std::string> {"FreeCam", "Editor", "DebugMod"});
    CHECK(np::EnabledMods("").empty());
}

// --- The GitHub bug form ---

TEST_CASE("bug report: the form link prefills the fields on NoPenalty's form, percent-encoded") {
    np::GitHubFormFields s_Fields;
    s_Fields.whatHappened = "Target & guard: 100% stuck?";
    s_Fields.when = "This game launch";
    s_Fields.where = "Isle of Sg\xC3\xA0il";
    s_Fields.version = "NoPenalty 1.6.2";
    const std::string s_Url = np::GitHubFormUrl(s_Fields).url;

    CHECK(s_Url == "https://github.com/davidbowland/hitman-no-penalty/issues/new?template=bug_report.yml"
                   "&what-happened=Target%20%26%20guard%3A%20100%25%20stuck%3F&when=This%20game%20launch"
                   "&where=Isle%20of%20Sg%C3%A0il&version=NoPenalty%201.6.2");
}

TEST_CASE("bug report: form fields come from the report, redacted but for the description") {
    np::ReportContext s_Context = Context();
    s_Context.where = "C:\\Users\\Alice\\scene";
    s_Context.otherMods = std::vector<std::string> {"Editor", "Alice"};
    const std::string s_Current = CurrentLog();
    const np::ParsedLogs s_Logs = np::Parse({s_Current, std::nullopt});
    const std::string s_Span = np::ReportSpan(ReportRange::LastMission, s_Logs, s_Context.localTime);
    const np::GitHubFormFields s_Fields =
        np::FormFieldsFor(s_Context, "  Alice: it crashed.  ", ReportRange::LastMission, s_Span, "Alice");
    CHECK(s_Fields.whatHappened == "Alice: it crashed.");
    CHECK(s_Fields.when == "The last mission, 9:31 PM \xE2\x80\x93 9:45 PM (14 min); report made Dec 18, 2026, "
                           "9:45 PM (UTC-05:00)");
    CHECK(s_Fields.where == "C:\\Users\\<user>\\scene");
    CHECK(s_Fields.version == "NoPenalty 1.6.2, SDK 4.2.1, game 3.230.1.0");
    CHECK(s_Fields.otherMods == "Editor, <user>");
}

TEST_CASE("bug report: the form's where reads unknown with no scene, and other mods follow mods.ini") {
    np::ReportContext s_Context = Context();
    s_Context.where = np::WhereText("", false, false, false);
    CHECK(np::FormFieldsFor(s_Context, "", ReportRange::ThisLaunch, "", "").where == "unknown");
    s_Context.where.clear();
    CHECK(np::FormFieldsFor(s_Context, "", ReportRange::ThisLaunch, "", "").where == "unknown");

    s_Context.otherMods = std::vector<std::string> {};
    CHECK(np::FormFieldsFor(s_Context, "", ReportRange::ThisLaunch, "", "").otherMods == "none");
    s_Context.otherMods.reset();
    const np::GitHubFormFields s_Fields = np::FormFieldsFor(s_Context, "", ReportRange::ThisLaunch, "", "");
    CHECK(s_Fields.otherMods.empty());
    CHECK_FALSE(Has(np::GitHubFormUrl(s_Fields).url, "other-mods"));
}

TEST_CASE("bug report: a description too long for the link is left out of it") {
    np::GitHubFormFields s_Fields;
    s_Fields.whatHappened = std::string(3000, ' ');
    s_Fields.when = "This game launch";
    s_Fields.version = "NoPenalty 1.6.2";
    s_Fields.otherMods = "FreeCam";
    const std::string s_Url = np::GitHubFormUrl(s_Fields).url;

    CHECK(s_Url.size() <= np::kMaxFormUrlChars);
    CHECK_FALSE(Has(s_Url, "what-happened"));
    CHECK(Has(s_Url, "&when=This%20game%20launch"));
    CHECK(Has(s_Url, "&other-mods=FreeCam"));

    s_Fields.whatHappened = std::string(1000, 'a');
    CHECK(Has(np::GitHubFormUrl(s_Fields).url, "what-happened=aaaa"));
}

TEST_CASE("bug report: other mods are cut short when the link is still too long") {
    np::GitHubFormFields s_Fields;
    s_Fields.whatHappened = "short";
    s_Fields.version = "NoPenalty 1.6.2";

    for (int i = 0; i < 2000; ++i)
        s_Fields.otherMods += "\xC3\xA9"; // é, 6 characters encoded

    const std::string s_Url = np::GitHubFormUrl(s_Fields).url;
    CHECK(s_Url.size() <= np::kMaxFormUrlChars);
    CHECK(s_Url.size() > np::kMaxFormUrlChars - 6);
    CHECK_FALSE(Has(s_Url, "what-happened"));
    // Cut between characters, never inside one.
    CHECK(s_Url.ends_with("%C3%A9"));

    for (const char s_Char : s_Url)
        CHECK(static_cast<unsigned char>(s_Char) < 0x80);
}

TEST_CASE("bug report: whether the link left out the description matches the link") {
    np::GitHubFormFields s_Fields;
    s_Fields.when = "This game launch";
    s_Fields.version = "NoPenalty 1.6.2";

    // No description: nothing was left out.
    CHECK_FALSE(np::GitHubFormUrl(s_Fields).descriptionLeftOut);

    s_Fields.whatHappened = std::string(1000, 'a');
    np::GitHubFormLink s_Link = np::GitHubFormUrl(s_Fields);
    CHECK(Has(s_Link.url, "what-happened="));
    CHECK_FALSE(s_Link.descriptionLeftOut);

    s_Fields.whatHappened = std::string(3000, 'a');
    s_Link = np::GitHubFormUrl(s_Fields);
    CHECK_FALSE(Has(s_Link.url, "what-happened="));
    CHECK(s_Link.descriptionLeftOut);

    // A short description is left out too when the other fields fill the link.
    s_Fields.whatHappened = "short";
    s_Fields.otherMods = std::string(3000, 'm');
    s_Link = np::GitHubFormUrl(s_Fields);
    CHECK_FALSE(Has(s_Link.url, "what-happened="));
    CHECK(s_Link.descriptionLeftOut);

    // Empty, it was never there to leave out, even when the link is too long.
    s_Fields.whatHappened.clear();
    CHECK_FALSE(np::GitHubFormUrl(s_Fields).descriptionLeftOut);
}

TEST_CASE("bug report: the blank form link opens the same form with nothing prefilled") {
    const std::string s_Blank = np::BlankGitHubFormUrl();
    CHECK(s_Blank == np::GitHubFormUrl(np::GitHubFormFields {}).url);
    CHECK_FALSE(Has(s_Blank, "&"));

    np::GitHubFormFields s_Fields;
    s_Fields.version = "NoPenalty 1.6.2";
    CHECK(np::GitHubFormUrl(s_Fields).url == s_Blank + "&version=NoPenalty%201.6.2");
}

// --- The file name ---

TEST_CASE("bug report: the file is named for its local time, with a number when the name is taken") {
    const np::LocalTime s_Time = T("2026-12-08 09:05:07.900");
    CHECK(np::ReportFileName(s_Time, [](const std::string&) { return false; }) ==
          std::optional<std::string>("NoPenalty-bug-20261208-090507.txt"));

    const std::set<std::string> s_Taken = {"NoPenalty-bug-20261208-090507.txt"};
    CHECK(np::ReportFileName(s_Time, [&](const std::string& p_Name) { return s_Taken.contains(p_Name); }) ==
          std::optional<std::string>("NoPenalty-bug-20261208-090507-2.txt"));

    // The 9999th name is the last one tried.
    CHECK(np::ReportFileName(s_Time, [](const std::string& p_Name) {
              return p_Name != "NoPenalty-bug-20261208-090507-9999.txt";
          }) == std::optional<std::string>("NoPenalty-bug-20261208-090507-9999.txt"));
    CHECK_FALSE(np::ReportFileName(s_Time, [](const std::string&) { return true; }));
}

TEST_CASE("bug report: start-up deletes a report's temp file and nothing else") {
    const np::LocalTime s_Time = T("2026-12-08 09:05:07.900");
    const std::string s_Name = np::ReportFileName(s_Time, [](const std::string&) { return false; }).value();
    CHECK(np::IsReportTempFileName(s_Name + ".tmp"));
    CHECK(np::IsReportTempFileName("NoPenalty-bug-20261208-090507-2.txt.tmp"));

    CHECK_FALSE(np::IsReportTempFileName(s_Name));
    CHECK_FALSE(np::IsReportTempFileName("NoPenalty-bug-.txt.tmp"));
    CHECK_FALSE(np::IsReportTempFileName("NoPenalty.dll.tmp"));
    CHECK_FALSE(np::IsReportTempFileName("Other-bug-20261208-090507.txt.tmp"));
    CHECK_FALSE(np::IsReportTempFileName("NoPenalty-bug-20261208-090507.tmp"));
}

// --- The Create button ---

TEST_CASE("bug report: a second create while one is running does nothing") {
    np::ReportState s_State;
    CHECK_FALSE(np::ReportBusy(s_State));
    CHECK(np::BeginReport(s_State, 10.0));
    CHECK(np::ReportBusy(s_State));
    CHECK_FALSE(np::BeginReport(s_State, 10.01));
    CHECK(s_State.kind == np::ReportKind::Creating);
    CHECK(s_State.startedAt == 10.0);

    np::FinishReport(s_State, "C:\\mods\\a.txt", "https://example/form", false);
    CHECK_FALSE(np::ReportBusy(s_State));
    CHECK(s_State.kind == np::ReportKind::Created);
    CHECK(s_State.path == "C:\\mods\\a.txt");
    CHECK(s_State.formUrl == "https://example/form");
    CHECK_FALSE(s_State.descriptionLeftOut);
}

TEST_CASE("bug report: a report whose link left out the description says so until the next create") {
    np::ReportState s_State;
    REQUIRE(np::BeginReport(s_State, 1.0));
    np::FinishReport(s_State, "a.txt", "u", true);
    CHECK(s_State.kind == np::ReportKind::Created);
    CHECK(s_State.descriptionLeftOut);

    REQUIRE(np::BeginReport(s_State, 2.0));
    CHECK_FALSE(s_State.descriptionLeftOut);
    np::FinishReport(s_State, "b.txt", "u", false);
    CHECK_FALSE(s_State.descriptionLeftOut);
}

TEST_CASE("bug report: finishing or failing does nothing unless a report is being made") {
    np::ReportState s_State;
    np::FinishReport(s_State, "x.txt", "u", false);
    CHECK(s_State.kind == np::ReportKind::Idle);
    CHECK(s_State.path.empty());
    np::FailReport(s_State, np::ReportError::Write, 'C');
    CHECK(s_State.kind == np::ReportKind::Idle);

    REQUIRE(np::BeginReport(s_State, 1.0));
    np::FinishReport(s_State, "a.txt", "u", false);
    np::FailReport(s_State, np::ReportError::Write, 'C');
    CHECK(s_State.kind == np::ReportKind::Created);
    CHECK(s_State.path == "a.txt");
}

TEST_CASE("bug report: a failure keeps its error and drive, and a new create clears them") {
    np::ReportState s_State;
    REQUIRE(np::BeginReport(s_State, 1.0));
    s_State.stage = np::ReportStage::Writing;
    np::FailReport(s_State, np::ReportError::DiskFull, 'D');
    CHECK(s_State.kind == np::ReportKind::Failed);
    CHECK(s_State.error == np::ReportError::DiskFull);
    CHECK(s_State.drive == 'D');
    CHECK_FALSE(s_State.createdBefore);

    REQUIRE(np::BeginReport(s_State, 2.0));
    CHECK(s_State.kind == np::ReportKind::Creating);
    CHECK(s_State.error == np::ReportError::Unknown);
    CHECK(s_State.stage == np::ReportStage::Reading);
    CHECK(s_State.startedAt == 2.0);
}

TEST_CASE("bug report: creating again says the earlier file is kept") {
    np::ReportState s_State;
    REQUIRE(np::BeginReport(s_State, 1.0));
    np::FinishReport(s_State, "a.txt", "u", false);
    CHECK_FALSE(s_State.createdBefore);

    REQUIRE(np::BeginReport(s_State, 2.0));
    CHECK(s_State.path.empty());
    CHECK(s_State.formUrl.empty());
    np::FinishReport(s_State, "b.txt", "u", false);
    CHECK(s_State.createdBefore);

    // A failure in between still remembers the earlier file.
    REQUIRE(np::BeginReport(s_State, 3.0));
    np::FailReport(s_State, np::ReportError::DiskFull, 'D');
    CHECK(s_State.createdBefore);
    REQUIRE(np::BeginReport(s_State, 4.0));
    np::FinishReport(s_State, "c.txt", "u", false);
    CHECK(s_State.createdBefore);
}

TEST_CASE("bug report: a reset goes back to idle and keeps whether a report was made") {
    np::ReportState s_State;
    REQUIRE(np::BeginReport(s_State, 1.0));
    np::ResetReport(s_State);
    CHECK(s_State.kind == np::ReportKind::Idle);
    CHECK_FALSE(s_State.createdBefore);
    CHECK_FALSE(np::ReportBusy(s_State));

    REQUIRE(np::BeginReport(s_State, 2.0));
    np::FinishReport(s_State, "a.txt", "u", false);
    REQUIRE(np::BeginReport(s_State, 3.0));
    np::ResetReport(s_State);
    CHECK(s_State.kind == np::ReportKind::Idle);
    CHECK(s_State.createdBefore);

    // The next report still knows about the earlier one.
    REQUIRE(np::BeginReport(s_State, 4.0));
    np::FinishReport(s_State, "b.txt", "u", false);
    CHECK(s_State.createdBefore);
}

TEST_CASE("bug report: progress shows only after a second, by stage") {
    np::ReportState s_State;
    CHECK(np::ProgressText(s_State, 9.0).empty());
    REQUIRE(np::BeginReport(s_State, 5.0));

    CHECK(np::ProgressText(s_State, 5.99).empty());
    CHECK(np::ProgressText(s_State, 6.0) == "Reading the logs\xE2\x80\xA6");
    s_State.stage = np::ReportStage::Writing;
    CHECK(np::ProgressText(s_State, 7.0) == "Writing the report\xE2\x80\xA6");

    np::FinishReport(s_State, "a.txt", "u", false);
    CHECK(np::ProgressText(s_State, 9.0).empty());
}

TEST_CASE("bug report: each failure says what went wrong and what to do next") {
    const auto s_Full = np::FailureText(np::ReportError::DiskFull, 'd');
    CHECK(s_Full.reason == "The disk is full.");
    CHECK(s_Full.helper == "Free up space on drive D:, then try again. No partial file was left behind.");
    CHECK(np::FailureText(np::ReportError::DiskFull, '\0').helper ==
          "Free up space on the disk, then try again. No partial file was left behind.");

    const auto s_Write = np::FailureText(np::ReportError::Write, 'C');
    const auto s_Rename = np::FailureText(np::ReportError::Rename, 'C');
    CHECK(s_Write.reason == s_Rename.reason);
    // Under Proton too: it names no platform.
    CHECK_FALSE(Has(s_Write.reason, "Windows"));
    CHECK(s_Write.helper == s_Rename.helper);

    CHECK(np::FailureText(np::ReportError::LogRead, 'C').reason == "The log can't be read.");
    const auto s_NoName = np::FailureText(np::ReportError::NoName, 'C');
    CHECK(Has(s_NoName.reason + " " + s_NoName.helper, "Retail/mods"));
}

TEST_CASE("bug report: a full disk under Proton names no drive letter") {
    const auto s_Helper = [](std::string_view p_Platform) {
        return np::FailureText(np::ReportError::DiskFull, np::FailureDrive(p_Platform, 'Z')).helper;
    };
    CHECK(s_Helper("Windows") == "Free up space on drive Z:, then try again. No partial file was left behind.");
    CHECK(s_Helper("Linux (Proton, Wine 9.0)") ==
          "Free up space on the disk, then try again. No partial file was left behind.");
    CHECK(s_Helper("Steam Deck (Proton)") ==
          "Free up space on the disk, then try again. No partial file was left behind.");
}
