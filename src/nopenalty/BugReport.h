#pragma once

// The bug report's parts that need no Windows: reading NoPenalty's log lines, its session header and its mission
// loads, the three ranges the player picks from (and why one can't be picked), the log slice for a range, the
// redaction the report goes through, the outcomes line, the report file's text and name, the prefilled GitHub form
// link, and the Create button's state. BugReportGlue.cpp reads the files and the clock and calls these;
// BugReportUi.cpp draws them.
//
// Log lines are "[YYYY-MM-DD HH:MM:SS.mmm] text" (ModLog.cpp), stamped in local time with no UTC offset, so every
// time here is a local one: the caller passes "now" in local time, and the report records the offset.

#include "ExitGuard.h"
#include "PendingExit.h"
#include "Territory.h"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace np {

// A local wall-clock time, to the millisecond.
using LocalTime = std::chrono::local_time<std::chrono::milliseconds>;

// --- Log lines ---

// The time a log line is stamped with, or empty when it doesn't start with a valid "[YYYY-MM-DD HH:MM:SS.mmm] ".
std::optional<LocalTime> LogLineTime(std::string_view p_Line);

// p_Text up to and including its last '\n', so a line the logger is part-way through writing is left out. Empty
// when it has no '\n'.
std::string CompleteLines(std::string p_Text);

// --- Ranges ---

// The "When it happened" choices, in the order the fold lists them.
enum class ReportRange : uint8_t { LastMission, ThisLaunch, PreviousLaunch };

inline constexpr ReportRange kReportRanges[] = {ReportRange::LastMission, ReportRange::ThisLaunch,
                                                ReportRange::PreviousLaunch};

// "The last mission", "This game launch", "Previous game launch".
std::string_view Label(ReportRange p_Range);

// The text of NoPenalty.log (this launch's) and NoPenalty.prev.log (the launch before's). An empty previous log
// counts as none.
struct ReportLogs {
    std::string_view current;
    std::optional<std::string_view> previous;
};

// A log read once. The views point into the log's text, which must outlive it.
struct ParsedLog {
    std::vector<std::string_view> lines;
    std::vector<std::optional<LocalTime>> stamps; // each line's own stamp, or empty when it has none
    // One past the session header's last line: the first line whose text starts with "detours:" or
    // "error: detours:", or the first 400 lines (all of a shorter log) when none of them is one.
    size_t headerEnd = 0;
    // The lines from headerEnd on whose text starts with "settings: ", in order: settings changed in the overlay.
    std::vector<size_t> settingLines;
    // The last mission load ("load scene <scene> (type ...): Freelancer mission"), moved back over the mission
    // loads of the same scene right before it (a death, prestige or pause-menu restart reloads it with no other
    // load between). Empty when the log has no mission load.
    std::optional<size_t> lastMissionStart;
    // A line's text starts with "log truncated at ": the log hit its topic cap.
    bool truncated = false;
};

struct ParsedLogs {
    ParsedLog current;
    std::optional<ParsedLog> previous; // empty when there is no previous log, or it is empty
};

ParsedLogs Parse(const ReportLogs& p_Logs);

struct RangeAvailability {
    bool available = true;
    // When unavailable: the line the fold shows under the choice.
    std::string_view reason;
};

// The last mission needs a mission load in either log ("Unavailable: play a mission first"). This game launch is
// always available. Previous game launch needs a previous log ("Unavailable: there's no log from an earlier
// launch").
RangeAvailability Availability(ReportRange p_Range, const ParsedLogs& p_Logs);

// The last mission when it is available, otherwise This game launch.
ReportRange DefaultRange(const ParsedLogs& p_Logs);

// The longest slice: with the report's other text, the file stays under GitHub's 25 MB attachment limit.
inline constexpr size_t kMaxSliceBytes = size_t {20} << 20;

// The log lines for the range, each ending in '\n':
// - The last mission: the current log from its lastMissionStart to its end; when only the previous log has a
//   mission, the previous log from its lastMissionStart to its end, then the whole current log.
// - This game launch: the whole current log. Previous game launch: the whole previous log.
// A log's part that starts after its header is preceded by the header, then the settings lines between the two,
// with each run of other lines there written as one "[… N lines left out …]" line. A slice over kMaxSliceBytes
// keeps its first part's header, then the newest whole lines that fit, with one "[… N lines left out to keep the
// file small …]" line between. Empty when the range is unavailable.
std::string SliceLog(ReportRange p_Range, const ParsedLogs& p_Logs);

// What the fold needs from the logs, without their text: each range's availability and the stamps its span is
// made from, and the default range. The fold keeps this between reads; Create reads the logs again.
struct ReportRangeSummary {
    RangeAvailability availability;
    std::optional<LocalTime> start; // the slice's first stamp (not counting a header put before a part)
    std::optional<LocalTime> end;   // its last stamp; empty while the range runs to now
    bool showsMinutes = false;      // a mission still running in this launch: the span adds its length
};

struct ReportLogSummary {
    std::array<ReportRangeSummary, std::size(kReportRanges)> ranges {}; // in kReportRanges' order
    ReportRange defaultRange = ReportRange::ThisLaunch;
};

ReportLogSummary Summarize(const ParsedLogs& p_Logs);

// The same as Availability(ReportRange, const ParsedLogs&) on the logs the summary was made from.
RangeAvailability Availability(ReportRange p_Range, const ReportLogSummary& p_Summary);

// The times the range covers, as the fold shows them: "9:31 PM – now", "9:31 PM – now (14 min)" (a mission still
// running in this launch, the minutes left out under one), "Dec 17, 1:00 PM – 4:12 PM" (a start on another day
// than p_Now carries its date; an end on another day than its start carries its own), or "no log lines yet" when
// the slice has no stamped line. Empty when the range is unavailable.
std::string Span(ReportRange p_Range, const ReportLogSummary& p_Summary, LocalTime p_Now);
std::string Span(ReportRange p_Range, const ParsedLogs& p_Logs, LocalTime p_Now);
// The span the filed report gives (its Range line and the form's when): as Span, but a range that runs to now ends
// at the report's own time, p_ReportTime ("9:31 PM – 9:58 PM (27 min)"), since "now" means nothing once it's read.
std::string ReportSpan(ReportRange p_Range, const ParsedLogs& p_Logs, LocalTime p_ReportTime);

// The fold's range once the logs are read again.
struct RangeChoice {
    ReportRange range = ReportRange::ThisLaunch;
    bool picked = false; // the player picked it (until then the selection follows the default)
};

// p_Selected while the player picked it and the logs can build it; otherwise the logs' default range, not picked.
RangeChoice ReconcileRange(ReportRange p_Selected, bool p_Picked, const ReportLogSummary& p_Summary);

// --- Redaction ---

// p_Text with personal data replaced, the rest of each line kept:
// - the user name in a home folder path, ignoring case, with either slash (or a run of them, as JSON escapes
//   them), after any drive letter or a \\?\ prefix: <drive>:\Users\<name>, and \home\<name>, \var\home\<name>,
//   \media\<name> and \run\media\<name> at a path's root or after a drive letter (Proton's Z:), become ...\<user>.
//   The name runs to a slash, a control character, a double quote, one of <>|?*: (none of which a folder name can
//   hold) or " (" (a note after the path, as in "C:\Users\erin (error 5)"), so "Dan O'Neil" and "John Smith" are
//   each one name;
// - p_UsernameLeaf (the Windows user name) wherever it is a whole word, ignoring ASCII case, when it has at least
//   4 characters. A letter right after a backslash starts a word, for JSON escapes such as "\nbobby";
// - the string value of every JSON member whose key ends in UserId, ProfileId, PlayerId or AccountId (ignoring
//   case, any spacing around the colon, quotes escaped or not) becomes "<redacted>", as does a number value. A
//   string value not closed on its line is redacted to the line's end, and on through each continuation line
//   ("… part i/n: ") until it closes.
std::string Redact(std::string_view p_Text, std::string_view p_UsernameLeaf);

// --- Outcomes ---

// The latest restart or kept-items decision this launch, with the text its log line has. Empty text: none.
struct OutcomeEvent {
    std::string text;
    LocalTime at {};
};

// What became of the latest penalty-free exit, restart and kept-items decision this launch.
struct OutcomeSummary {
    DisarmReason disarm = DisarmReason::None;
    KeepPlayableOutcome keepPlayable = KeepPlayableOutcome::None;
    UnalertOutcome unalert = UnalertOutcome::None;
    FailedRecord failedRecord = FailedRecord::None;
    OutcomeEvent restart;
    OutcomeEvent keptItems;
};

// The enumerator's name in lower case with spaces: "none", "pending", "set in memory", "not yet saved", ...
std::string_view KeepPlayableOutcomeText(KeepPlayableOutcome p_Outcome);
std::string_view UnalertOutcomeText(UnalertOutcome p_Outcome);
std::string_view FailedRecordText(FailedRecord p_Record);

// "outcomes: exit <disarm>; keep playable <...>; un-alert <...>; failed record <...>; restart <text>; kept items
// <text>", with "none" for a None disarm and an empty event.
std::string OutcomeLine(const OutcomeSummary& p_Summary);

// Every enum None and both event texts empty.
bool AllNone(const OutcomeSummary& p_Summary);

// Whether a scene clear writes the outcomes line: not AllNone, and OutcomeLine differs from p_Last (the last one
// written).
bool ShouldLogOutcomes(const OutcomeSummary& p_Summary, std::string_view p_Last);

// --- The report file ---

// What the report says about the game and the mod, gathered by the caller.
struct ReportContext {
    std::string modVersion; // "1.6.2"
    std::string sdkVersion; // ZHMModSDK's
    std::string gameVersion;
    std::string platform;     // "Windows", or "Linux (Proton, Wine 9.0)"
    std::string where;        // WhereText
    LocalTime localTime {};   // when the report was made
    int utcOffsetMinutes = 0; // local time minus UTC
    std::vector<std::pair<std::string, std::string>>
        settings; // key, value; kNpSettings order, then test_current_version when set, then go_back_to_stable
                  // while the request to go back to Stable stands
    std::string pauseRestart, safehouseExit, quickStart; // the overlay's status strings; empty: off
    OutcomeSummary outcomes;
    std::optional<std::vector<std::string>> otherMods; // EnabledMods(mods.ini); empty optional: unreadable
};

// Where the player is: "unknown" with no scene, "Safehouse", "Main menu" (a front-end scene), "<scene> (Freelancer
// mission)", or the scene's path.
std::string WhereText(std::string_view p_Scene, bool p_Safehouse, bool p_Frontend, bool p_Mission);

// "UTC-05:00", "UTC+05:30".
std::string UtcOffsetText(int p_Minutes);

// The whole report file: the description (trimmed; "(no description given)" when empty) as the player wrote it,
// then the details (versions, platform, time and offset, range and span, where, the pause-menu Restart,
// Exit to Safehouse and Freelancer shortcut status, whether each log the slice uses hit its cap, this launch's
// outcomes, the settings, the other mods), then the range's SliceLog. Everything after the description goes
// through Redact with p_UsernameLeaf.
std::string ReportText(const ReportContext& p_Context, std::string_view p_Description, ReportRange p_Range,
                       std::string_view p_Span, const ParsedLogs& p_Logs, std::string_view p_UsernameLeaf);

// The other mods ZHMModSDK loads: the section names of its mods.ini (one section per enabled mod), in file order,
// without "sdk" and NoPenalty (ignoring case).
std::vector<std::string> EnabledMods(std::string_view p_ModsIniText);

// --- The GitHub bug form ---

// Values for the bug form's fields, by their ids in .github/ISSUE_TEMPLATE/bug_report.yml.
struct GitHubFormFields {
    std::string whatHappened; // what-happened
    std::string when;
    std::string where;
    std::string version;
    std::string otherMods; // other-mods
};

// The form's fields from a report: the description as written, the range with its span and when the report was
// made, where (redacted; "unknown" when empty), the versions, and the other mods (redacted; "none" for an empty
// list, left empty when mods.ini couldn't be read).
GitHubFormFields FormFieldsFor(const ReportContext& p_Context, std::string_view p_Description, ReportRange p_Range,
                               std::string_view p_Span, std::string_view p_UsernameLeaf);

// The longest form link made: the handlers ShellExecute opens a link with can cut one near 2,083 characters.
inline constexpr size_t kMaxFormUrlChars = 2000;

struct GitHubFormLink {
    std::string url;
    bool descriptionLeftOut = false; // a what-happened with text didn't fit
};

// The bug form's link with the fields prefilled (empty ones left out), each value's UTF-8 bytes percent-encoded
// (unreserved characters kept), so the link is ASCII. Over kMaxFormUrlChars, what-happened is left out (the file
// still has it); still over, other-mods is cut short.
GitHubFormLink GitHubFormUrl(const GitHubFormFields& p_Fields);

// The bug form's link with no field prefilled, for when no report could be made.
std::string BlankGitHubFormUrl();

// "NoPenalty-bug-20261218-214512.txt", or with "-2", "-3", ... added before ".txt" while p_Exists says the name is
// taken. Empty when 9999 names are all taken: a file is never overwritten.
std::optional<std::string> ReportFileName(LocalTime p_LocalTime,
                                          const std::function<bool(const std::string&)>& p_Exists);

// A report's temp file ("NoPenalty-bug-20261218-214512.txt.tmp"), left behind when the game closed while it was
// written. Start-up deletes these.
bool IsReportTempFileName(std::string_view p_Name);

// --- The Create button ---

// Why making the report failed.
enum class ReportError : uint8_t { DiskFull, LogRead, Write, Rename, NoName, Unknown };

struct FailureMessage {
    std::string reason; // "The disk is full."
    std::string helper; // what to do next
};

// What the failed box says. p_Drive: the letter of the mod folder's drive, for DiskFull; 0 (or any non-letter)
// names no drive.
FailureMessage FailureText(ReportError p_Error, char p_Drive);

// Proton on Steam Deck or another Linux: p_Platform, from PlatformText, starts with "Steam Deck" or "Linux".
bool IsProton(std::string_view p_Platform);

// The drive FailureText names: p_Drive on Windows, 0 under Proton, where Windows' drive letter isn't the disk the
// player has to free up.
char FailureDrive(std::string_view p_Platform, char p_Drive);

// Where the Create button is: never pressed (or stopped), making the report, done, or failed.
enum class ReportKind : uint8_t { Idle, Creating, Created, Failed };

// What a report being made is doing.
enum class ReportStage : uint8_t { Reading, Writing };

// The Create button's state. Only the fields of the current kind are set; the others keep their defaults.
struct ReportState {
    ReportKind kind = ReportKind::Idle;
    // Creating:
    double startedAt = 0.0;
    ReportStage stage = ReportStage::Reading;
    // Created: the file's path and the prefilled form link, and whether the link left out the description.
    std::string path;
    std::string formUrl;
    bool descriptionLeftOut = false;
    // Failed:
    ReportError error = ReportError::Unknown;
    char drive = 'C';
    // Idle, Creating, Failed: a report was made earlier this session. Created: one was made before this one (it is
    // still in the folder).
    bool createdBefore = false;
};

// A report is being made: Create does nothing.
bool ReportBusy(const ReportState& p_State);

// Starts a report at p_Now (a monotonic time in seconds): false, changing nothing, while one is being made.
bool BeginReport(ReportState& p_State, double p_Now);
// The report being made was written to p_Path / failed. Nothing changes unless one is being made.
void FinishReport(ReportState& p_State, std::string p_Path, std::string p_FormUrl, bool p_DescriptionLeftOut);
void FailReport(ReportState& p_State, ReportError p_Error, char p_Drive);
// Back to Idle (a stop request), keeping whether a report was made earlier this session.
void ResetReport(ReportState& p_State);

// How long making the report runs before the fold shows its progress.
inline constexpr double kProgressDelaySeconds = 1.0;

// Once a report has been in the making for kProgressDelaySeconds: "Reading the logs…" or "Writing the report…",
// by stage. Empty otherwise.
std::string ProgressText(const ReportState& p_State, double p_Now);

} // namespace np
