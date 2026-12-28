#include "BugReport.h"

#include <algorithm>
#include <deque>
#include <iterator>
#include <span>

namespace np {

namespace {

// "[YYYY-MM-DD HH:MM:SS.mmm]", without the space after it.
constexpr size_t kStampChars = 25;

// The longest session header: a log with no detours line in its first this many lines (or in all of a shorter log)
// has those lines as its header.
constexpr size_t kMaxHeaderLines = 400;

constexpr std::string_view kDetoursPrefix = "detours:";
constexpr std::string_view kErrorDetoursPrefix = "error: detours:";
constexpr std::string_view kSettingsPrefix = "settings: ";
constexpr std::string_view kTruncatedPrefix = "log truncated at ";
constexpr std::string_view kLoadScenePrefix = "load scene ";
constexpr std::string_view kSceneTypeMark = " (type \"";
constexpr std::string_view kMissionLoadSuffix = ": Freelancer mission";

constexpr std::string_view kNoMission = "Unavailable: play a mission first";
constexpr std::string_view kNoPrevious = "Unavailable: there's no log from an earlier launch";
constexpr std::string_view kNoLines = "no log lines yet";

// U+2013, between a span's two ends; U+2026, in the left-out markers and the progress text.
constexpr std::string_view kEnDash = "\xE2\x80\x93";
constexpr std::string_view kEllipsis = "\xE2\x80\xA6";

constexpr std::string_view kFormBase =
    "https://github.com/davidbowland/hitman-no-penalty/issues/new?template=bug_report.yml";

constexpr std::string_view kReportPrefix = "NoPenalty-bug-";
constexpr int kMaxReportNames = 9999;

// User names that are also common words in log text ("player", "steam", "deck"), never redacted as a word.
constexpr std::string_view kCommonUserNames[] = {"user",   "owner", "admin",   "administrator", "gamer",
                                                 "player", "guest", "default", "steam",         "deck",
                                                 "home",   "test",  "pc"};

constexpr std::string_view kOtherHelper = "Try again. No partial file was left behind.";

bool IsDigit(char p_Char) {
    return p_Char >= '0' && p_Char <= '9';
}

bool IsAlpha(char p_Char) {
    return (p_Char >= 'a' && p_Char <= 'z') || (p_Char >= 'A' && p_Char <= 'Z');
}

bool IsAlnum(char p_Char) {
    return IsDigit(p_Char) || IsAlpha(p_Char);
}

bool IsSpace(char p_Char) {
    return p_Char == ' ' || p_Char == '\t' || p_Char == '\r' || p_Char == '\n';
}

bool IsSlash(char p_Char) {
    return p_Char == '\\' || p_Char == '/';
}

// A letter, digit, '_' or any byte of a UTF-8 sequence: part of a word for the user name match.
bool IsWordByte(char p_Char) {
    return IsAlnum(p_Char) || p_Char == '_' || static_cast<unsigned char>(p_Char) >= 0x80;
}

char LowerAscii(char p_Char) {
    return p_Char >= 'A' && p_Char <= 'Z' ? static_cast<char>(p_Char - 'A' + 'a') : p_Char;
}

bool EqualsNoCase(std::string_view p_A, std::string_view p_B) {
    return p_A.size() == p_B.size() && std::equal(p_A.begin(), p_A.end(), p_B.begin(),
                                                  [](char a, char b) { return LowerAscii(a) == LowerAscii(b); });
}

// p_Text has p_Word at p_At, ignoring ASCII case.
bool HasNoCaseAt(std::string_view p_Text, size_t p_At, std::string_view p_Word) {
    return p_At <= p_Text.size() && p_Text.size() - p_At >= p_Word.size() &&
           EqualsNoCase(p_Text.substr(p_At, p_Word.size()), p_Word);
}

// Without leading and trailing spaces, tabs and line breaks.
std::string_view TrimSpace(std::string_view p_Text) {
    while (!p_Text.empty() && IsSpace(p_Text.front()))
        p_Text.remove_prefix(1);

    while (!p_Text.empty() && IsSpace(p_Text.back()))
        p_Text.remove_suffix(1);

    return p_Text;
}

std::string Pad(int p_Value, size_t p_Width) {
    std::string s_Text = std::to_string(p_Value);

    if (s_Text.size() < p_Width)
        s_Text.insert(0, p_Width - s_Text.size(), '0');

    return s_Text;
}

// p_Count digits at p_At, or -1.
int Digits(std::string_view p_Text, size_t p_At, size_t p_Count) {
    int s_Value = 0;

    for (size_t s_Index = p_At; s_Index < p_At + p_Count; ++s_Index) {
        if (s_Index >= p_Text.size() || !IsDigit(p_Text[s_Index]))
            return -1;

        s_Value = s_Value * 10 + (p_Text[s_Index] - '0');
    }

    return s_Value;
}

// The text's lines, without their '\n' (or "\r\n"); no empty last line for a text ending in a newline.
std::vector<std::string_view> SplitLines(std::string_view p_Text) {
    std::vector<std::string_view> s_Lines;
    size_t s_At = 0;

    while (s_At < p_Text.size()) {
        size_t s_End = p_Text.find('\n', s_At);

        if (s_End == std::string_view::npos)
            s_End = p_Text.size();

        std::string_view s_Line = p_Text.substr(s_At, s_End - s_At);

        if (!s_Line.empty() && s_Line.back() == '\r')
            s_Line.remove_suffix(1);

        s_Lines.push_back(s_Line);
        s_At = s_End + 1;
    }

    return s_Lines;
}

std::string Joined(const std::vector<std::string>& p_Items, std::string_view p_Separator) {
    std::string s_Out;

    for (const std::string& s_Item : p_Items) {
        if (!s_Out.empty())
            s_Out += p_Separator;

        s_Out += s_Item;
    }

    return s_Out;
}

// --- Times ---

struct DateTimeParts {
    int year = 0;
    unsigned month = 0;
    unsigned day = 0;
    int hour = 0;
    int minute = 0;
    int second = 0;
};

DateTimeParts Parts(LocalTime p_Time) {
    const auto s_Day = std::chrono::floor<std::chrono::days>(p_Time);
    const std::chrono::year_month_day s_Date {s_Day};
    const std::chrono::hh_mm_ss<std::chrono::milliseconds> s_Clock {p_Time - s_Day};
    return {static_cast<int>(s_Date.year()),
            static_cast<unsigned>(s_Date.month()),
            static_cast<unsigned>(s_Date.day()),
            static_cast<int>(s_Clock.hours().count()),
            static_cast<int>(s_Clock.minutes().count()),
            static_cast<int>(s_Clock.seconds().count())};
}

bool SameDay(LocalTime p_A, LocalTime p_B) {
    return std::chrono::floor<std::chrono::days>(p_A) == std::chrono::floor<std::chrono::days>(p_B);
}

// "9:31 PM", "12:05 AM".
std::string ClockText(LocalTime p_Time) {
    const DateTimeParts s_Parts = Parts(p_Time);
    const int s_Hour = s_Parts.hour % 12 == 0 ? 12 : s_Parts.hour % 12;
    return std::to_string(s_Hour) + ":" + Pad(s_Parts.minute, 2) + (s_Parts.hour < 12 ? " AM" : " PM");
}

// "Dec 17".
std::string DateText(LocalTime p_Time) {
    static constexpr std::string_view s_Months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                                    "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    const DateTimeParts s_Parts = Parts(p_Time);
    return std::string(s_Months[(s_Parts.month - 1) % 12]) + " " + std::to_string(s_Parts.day);
}

// "Dec 17, 2026, 9:45 PM".
std::string DateClockText(LocalTime p_Time) {
    return DateText(p_Time) + ", " + std::to_string(Parts(p_Time).year) + ", " + ClockText(p_Time);
}

// "2026-12-18 21:45:12", the log's own form.
std::string StampText(LocalTime p_Time) {
    const DateTimeParts s_Parts = Parts(p_Time);
    return Pad(s_Parts.year, 4) + "-" + Pad(static_cast<int>(s_Parts.month), 2) + "-" +
           Pad(static_cast<int>(s_Parts.day), 2) + " " + Pad(s_Parts.hour, 2) + ":" + Pad(s_Parts.minute, 2) + ":" +
           Pad(s_Parts.second, 2);
}

// "9:31 PM – 9:58 PM", with dates as Span (BugReport.h) adds them; an empty p_End is "now".
std::string SpanText(LocalTime p_Start, std::optional<LocalTime> p_End, LocalTime p_Now) {
    std::string s_Text = SameDay(p_Start, p_Now) ? ClockText(p_Start) : DateText(p_Start) + ", " + ClockText(p_Start);
    s_Text += " ";
    s_Text += kEnDash;
    s_Text += " ";

    if (!p_End)
        return s_Text + "now";

    return s_Text + (SameDay(*p_End, p_Start) ? ClockText(*p_End) : DateText(*p_End) + ", " + ClockText(*p_End));
}

// --- A parsed log ---

// The line's text after its stamp, given whether it has one.
std::string_view TextAfterStamp(std::string_view p_Line, bool p_Stamped) {
    if (!p_Stamped)
        return p_Line;

    p_Line.remove_prefix(kStampChars);

    if (!p_Line.empty() && p_Line.front() == ' ')
        p_Line.remove_prefix(1);

    return p_Line;
}

// A "load scene" line: its scene and whether it loads a Freelancer mission.
struct SceneLoad {
    std::string_view scene;
    bool mission = false;
};

std::optional<SceneLoad> ParseSceneLoad(std::string_view p_Text) {
    if (!p_Text.starts_with(kLoadScenePrefix))
        return std::nullopt;

    const std::string_view s_Rest = p_Text.substr(kLoadScenePrefix.size());
    const size_t s_Type = s_Rest.find(kSceneTypeMark);
    return SceneLoad {s_Rest.substr(0, s_Type), p_Text.ends_with(kMissionLoadSuffix)};
}

ParsedLog ParseLog(std::string_view p_Text) {
    ParsedLog s_Log;
    s_Log.lines = SplitLines(p_Text);
    s_Log.stamps.reserve(s_Log.lines.size());

    std::optional<size_t> s_HeaderEnd;
    std::vector<std::pair<size_t, SceneLoad>> s_Loads;

    for (size_t s_Index = 0; s_Index < s_Log.lines.size(); ++s_Index) {
        const std::string_view s_Line = s_Log.lines[s_Index];
        const std::optional<LocalTime> s_Stamp = LogLineTime(s_Line);
        const std::string_view s_Text = TextAfterStamp(s_Line, s_Stamp.has_value());
        s_Log.stamps.push_back(s_Stamp);

        if (!s_HeaderEnd && s_Index < kMaxHeaderLines &&
            (s_Text.starts_with(kDetoursPrefix) || s_Text.starts_with(kErrorDetoursPrefix)))
            s_HeaderEnd = s_Index + 1;

        if (s_Text.starts_with(kTruncatedPrefix))
            s_Log.truncated = true;

        if (const std::optional<SceneLoad> s_Load = ParseSceneLoad(s_Text))
            s_Loads.emplace_back(s_Index, *s_Load);
    }

    s_Log.headerEnd = s_HeaderEnd.value_or(std::min(s_Log.lines.size(), kMaxHeaderLines));

    for (size_t s_Index = s_Log.headerEnd; s_Index < s_Log.lines.size(); ++s_Index) {
        if (TextAfterStamp(s_Log.lines[s_Index], s_Log.stamps[s_Index].has_value()).starts_with(kSettingsPrefix))
            s_Log.settingLines.push_back(s_Index);
    }

    const auto s_Last =
        std::find_if(s_Loads.rbegin(), s_Loads.rend(), [](const auto& p_Load) { return p_Load.second.mission; });

    if (s_Last != s_Loads.rend()) {
        s_Log.lastMissionStart = s_Last->first;

        for (auto s_At = std::next(s_Last); s_At != s_Loads.rend(); ++s_At) {
            if (!s_At->second.mission || s_At->second.scene != s_Last->second.scene)
                break;

            s_Log.lastMissionStart = s_At->first;
        }
    }

    return s_Log;
}

// A log from p_Begin to its end, as one part of a slice.
struct SlicePart {
    const ParsedLog* log = nullptr;
    size_t begin = 0;
};

// The parts a range's slice is made of, in order; none when the range is unavailable.
std::vector<SlicePart> PartsFor(ReportRange p_Range, const ParsedLogs& p_Logs) {
    switch (p_Range) {
        case ReportRange::LastMission:
            if (p_Logs.current.lastMissionStart)
                return {{&p_Logs.current, *p_Logs.current.lastMissionStart}};

            if (p_Logs.previous && p_Logs.previous->lastMissionStart)
                return {{&*p_Logs.previous, *p_Logs.previous->lastMissionStart}, {&p_Logs.current, 0}};

            return {};
        case ReportRange::ThisLaunch: return {{&p_Logs.current, 0}};
        case ReportRange::PreviousLaunch:
            if (p_Logs.previous)
                return {{&*p_Logs.previous, 0}};

            return {};
    }

    return {};
}

// The first and last stamps of p_Log's lines from p_Begin on.
std::optional<std::pair<LocalTime, LocalTime>> StampRange(const ParsedLog& p_Log, size_t p_Begin) {
    std::optional<LocalTime> s_First;
    std::optional<LocalTime> s_Last;

    for (size_t s_Index = p_Begin; s_Index < p_Log.stamps.size(); ++s_Index) {
        if (!p_Log.stamps[s_Index])
            continue;

        if (!s_First)
            s_First = p_Log.stamps[s_Index];

        s_Last = p_Log.stamps[s_Index];
    }

    if (!s_First)
        return std::nullopt;

    return std::pair {*s_First, *s_Last};
}

std::string LeftOutLine(size_t p_Count, std::string_view p_Why) {
    std::string s_Line = "[";
    s_Line += kEllipsis;
    s_Line += " " + std::to_string(p_Count) + (p_Count == 1 ? " line left out" : " lines left out");
    s_Line += p_Why;
    s_Line += " ";
    s_Line += kEllipsis;
    s_Line += "]";
    return s_Line;
}

// A slice's lines before they are joined. The markers it adds live in m_Owned, which never moves them.
class SliceLines {
public:
    void Add(std::string_view p_Line) { m_Lines.push_back(p_Line); }

    void AddOwned(std::string p_Line) { m_Lines.push_back(m_Owned.emplace_back(std::move(p_Line))); }

    void AddLeftOut(size_t p_Count) {
        if (p_Count > 0)
            AddOwned(LeftOutLine(p_Count, ""));
    }

    // Each line with its '\n', the first p_Keep lines and then the newest lines that fit in kMaxSliceBytes, with one
    // marker between them when any are left out.
    std::string Join(size_t p_Keep) const {
        size_t s_Total = 0;

        for (const std::string_view s_Line : m_Lines)
            s_Total += s_Line.size() + 1;

        if (s_Total <= kMaxSliceBytes)
            return JoinRange(0, m_Lines.size());

        constexpr std::string_view s_Why = " to keep the file small";
        // Room for the marker at its longest: the most lines it can name.
        const size_t s_MarkerRoom = LeftOutLine(m_Lines.size(), s_Why).size() + 1;
        size_t s_HeadBytes = 0;

        for (size_t s_Index = 0; s_Index < p_Keep && s_Index < m_Lines.size(); ++s_Index)
            s_HeadBytes += m_Lines[s_Index].size() + 1;

        // A header too big to keep is left out with the rest.
        if (s_HeadBytes + s_MarkerRoom > kMaxSliceBytes) {
            p_Keep = 0;
            s_HeadBytes = 0;
        }

        p_Keep = std::min(p_Keep, m_Lines.size());
        size_t s_Budget = kMaxSliceBytes - s_HeadBytes - s_MarkerRoom;
        size_t s_Tail = m_Lines.size();

        while (s_Tail > p_Keep && m_Lines[s_Tail - 1].size() + 1 <= s_Budget) {
            s_Budget -= m_Lines[s_Tail - 1].size() + 1;
            --s_Tail;
        }

        std::string s_Out = JoinRange(0, p_Keep);
        s_Out += LeftOutLine(s_Tail - p_Keep, s_Why);
        s_Out += '\n';
        s_Out += JoinRange(s_Tail, m_Lines.size());
        return s_Out;
    }

private:
    std::string JoinRange(size_t p_Begin, size_t p_End) const {
        std::string s_Out;

        for (size_t s_Index = p_Begin; s_Index < p_End; ++s_Index) {
            s_Out.append(m_Lines[s_Index]);
            s_Out += '\n';
        }

        return s_Out;
    }

    std::vector<std::string_view> m_Lines;
    std::deque<std::string> m_Owned;
};

// The range's place in kReportRanges.
size_t RangeIndex(ReportRange p_Range) {
    const auto s_At = std::find(std::begin(kReportRanges), std::end(kReportRanges), p_Range);
    return s_At == std::end(kReportRanges) ? 0 : static_cast<size_t>(s_At - std::begin(kReportRanges));
}

std::string RangeLine(ReportRange p_Range, std::string_view p_Span) {
    std::string s_Line(Label(p_Range));

    if (!p_Span.empty()) {
        s_Line += ", ";
        s_Line += p_Span;
    }

    return s_Line;
}

// --- Redaction ---

// Replaces whole-word occurrences of p_Name (ignoring ASCII case) with <user>.
std::string RedactName(std::string_view p_Text, std::string_view p_Name) {
    std::string s_Out;
    s_Out.reserve(p_Text.size());
    size_t s_At = 0;

    while (s_At < p_Text.size()) {
        // A letter right after a backslash is a JSON escape ("\\nbobby"), not part of the word.
        const bool s_Boundary = s_At == 0 || !IsWordByte(p_Text[s_At - 1]) ||
                                (s_At >= 2 && p_Text[s_At - 2] == '\\' && IsAlpha(p_Text[s_At - 1]));
        const bool s_Starts = s_Boundary && HasNoCaseAt(p_Text, s_At, p_Name);
        const size_t s_After = s_At + p_Name.size();

        if (s_Starts && (s_After == p_Text.size() || !IsWordByte(p_Text[s_After]))) {
            s_Out += "<user>";
            s_At = s_After;
        }
        else {
            s_Out += p_Text[s_At++];
        }
    }

    return s_Out;
}

// A character that ends a user name in a path: a slash, a control character, or one a Windows folder name can't
// hold. An apostrophe can be in a name ("Dan O'Neil"); a double quote can't, and ends the JSON string a path is in.
bool EndsName(char p_Char) {
    return IsSlash(p_Char) || p_Char == '"' || p_Char == '<' || p_Char == '>' || p_Char == '|' || p_Char == '?' ||
           p_Char == '*' || p_Char == ':' || static_cast<unsigned char>(p_Char) < 0x20;
}

// A character a folder name can end in, so a slash after it is not a path's root.
bool InName(char p_Char) {
    return IsAlnum(p_Char) || p_Char == '.' || p_Char == '_' || p_Char == '-' || p_Char == '~' ||
           static_cast<unsigned char>(p_Char) >= 0x80;
}

size_t SkipSlashes(std::string_view p_Text, size_t p_At) {
    while (p_At < p_Text.size() && IsSlash(p_Text[p_At]))
        ++p_At;

    return p_At;
}

// The folders a user name follows: Users only after a drive letter; the rest after a drive letter (Proton's Z:) or
// at a path's root. A '/' stands for a run of either slash.
struct HomeFolder {
    std::string_view path;
    bool driveOnly;
};

// var/home is the home root on Fedora Atomic and Bazzite.
constexpr HomeFolder kHomeFolders[] = {
    {"users", true}, {"home", false}, {"var/home", false}, {"media", false}, {"run/media", false}};

// The position after p_Folder at p_At and the slashes after it (ignoring case, a run of either slash for each '/'),
// or npos when it isn't there.
size_t AfterFolder(std::string_view p_Text, size_t p_At, std::string_view p_Folder) {
    for (const char s_Char : p_Folder) {
        if (p_At >= p_Text.size())
            return std::string_view::npos;

        if (s_Char == '/') {
            if (!IsSlash(p_Text[p_At]))
                return std::string_view::npos;

            p_At = SkipSlashes(p_Text, p_At);
        }
        else if (LowerAscii(p_Text[p_At++]) != s_Char) {
            return std::string_view::npos;
        }
    }

    if (p_At >= p_Text.size() || !IsSlash(p_Text[p_At]))
        return std::string_view::npos;

    return SkipSlashes(p_Text, p_At);
}

// <drive>:\Users\<name>, and \home\<name>, \var\home\<name>, \media\<name> and \run\media\<name> at a root or
// after a drive letter (any slashes, any case), with <user> for the name.
std::string RedactHomePaths(std::string_view p_Text) {
    std::string s_Out;
    s_Out.reserve(p_Text.size());
    size_t s_Copied = 0;
    size_t s_At = 0;

    while (s_At < p_Text.size()) {
        if (!IsSlash(p_Text[s_At]) || (s_At > 0 && IsSlash(p_Text[s_At - 1]))) {
            ++s_At;
            continue;
        }

        // A drive letter before the slash, itself not the end of a word ("C:", "\\?\C:").
        const bool s_Drive = s_At >= 2 && p_Text[s_At - 1] == ':' && IsAlpha(p_Text[s_At - 2]) &&
                             (s_At == 2 || !IsAlnum(p_Text[s_At - 3]));
        const bool s_Root = s_Drive || s_At == 0 || !InName(p_Text[s_At - 1]);
        const size_t s_Folder = SkipSlashes(p_Text, s_At);
        size_t s_Name = std::string_view::npos;

        for (const HomeFolder& s_Home : kHomeFolders) {
            if (s_Home.driveOnly ? s_Drive : s_Root) {
                s_Name = AfterFolder(p_Text, s_Folder, s_Home.path);

                if (s_Name != std::string_view::npos)
                    break;
            }
        }

        if (s_Name == std::string_view::npos) {
            s_At = s_Folder;
            continue;
        }

        size_t s_End = s_Name;

        // " (" ends the name too, so a note after a path ("C:\Users\erin (error 5)") survives.
        while (s_End < p_Text.size() && !EndsName(p_Text[s_End]) && p_Text.substr(s_End, 2) != " (")
            ++s_End;

        if (s_End > s_Name) {
            s_Out.append(p_Text.substr(s_Copied, s_Name - s_Copied));
            s_Out += "<user>";
            s_Copied = s_End;
        }

        s_At = s_End;
    }

    s_Out.append(p_Text.substr(s_Copied));
    return s_Out;
}

bool IsLineBreak(char p_Char) {
    return p_Char == '\n' || p_Char == '\r';
}

// The digits at p_At as a number (capped well above any part count), with p_At moved past them; nullopt for none.
std::optional<size_t> ReadCount(std::string_view p_Text, size_t& p_At) {
    const size_t s_Start = p_At;
    size_t s_Value = 0;

    while (p_At < p_Text.size() && IsDigit(p_Text[p_At])) {
        s_Value = std::min<size_t>(s_Value * 10 + static_cast<size_t>(p_Text[p_At] - '0'), 1'000'000);
        ++p_At;
    }

    return p_At > s_Start ? std::optional<size_t>(s_Value) : std::nullopt;
}

// When the line starting at p_LineStart continues a text logged in parts ("[stamp] … part <i>/<n>: <payload>" with
// i of 2 or more), where its payload starts; npos otherwise.
size_t ContinuationPayload(std::string_view p_Text, size_t p_LineStart) {
    static constexpr std::string_view s_Mark = " part ";
    size_t s_LineEnd = p_LineStart;

    while (s_LineEnd < p_Text.size() && !IsLineBreak(p_Text[s_LineEnd]))
        ++s_LineEnd;

    const std::string_view s_Line = p_Text.substr(p_LineStart, s_LineEnd - p_LineStart);

    if (!LogLineTime(s_Line))
        return std::string_view::npos;

    for (size_t s_Found = s_Line.find(s_Mark, kStampChars); s_Found != std::string_view::npos;
         s_Found = s_Line.find(s_Mark, s_Found + 1)) {
        size_t s_At = s_Found + s_Mark.size();
        const std::optional<size_t> s_Part = ReadCount(s_Line, s_At);

        if (!s_Part || s_At >= s_Line.size() || s_Line[s_At] != '/')
            continue;

        ++s_At;

        if (!ReadCount(s_Line, s_At) || s_Line.substr(s_At, 2) != ": ")
            continue;

        return *s_Part >= 2 ? p_LineStart + s_At + 2 : std::string_view::npos;
    }

    return std::string_view::npos;
}

// Where the next line's payload starts when the line break at p_At ("\n", "\r\n" or "\r") is followed by a
// continuation line; npos otherwise.
size_t PayloadAfterBreak(std::string_view p_Text, size_t p_At) {
    if (p_At >= p_Text.size() || !IsLineBreak(p_Text[p_At]))
        return std::string_view::npos;

    const size_t s_Next = p_Text.substr(p_At, 2) == "\r\n" ? p_At + 2 : p_At + 1;
    return ContinuationPayload(p_Text, s_Next);
}

// The string or number value of every JSON member whose key ends in an account id key becomes "<redacted>". A
// string value still open at the end of its line is redacted through that end, and on into each continuation line
// after it ("… part 2/3: ") up to its closing quote: logs cut long texts into parts anywhere inside a string.
std::string RedactAccountIds(std::string_view p_Text) {
    static constexpr std::string_view s_Suffixes[] = {"userid", "profileid", "playerid", "accountid"};
    std::string s_Out;
    s_Out.reserve(p_Text.size());
    size_t s_Copied = 0;
    size_t s_At = 0;

    while (s_At < p_Text.size()) {
        size_t s_KeyEnd = std::string_view::npos;

        for (const std::string_view s_Suffix : s_Suffixes) {
            if (HasNoCaseAt(p_Text, s_At, s_Suffix)) {
                s_KeyEnd = s_At + s_Suffix.size();
                break;
            }
        }

        if (s_KeyEnd == std::string_view::npos) {
            ++s_At;
            continue;
        }

        // The key's closing quote (escaped inside a JSON string, or not), spacing, the colon, spacing, and the
        // value's opening quote, any of them on a continuation line.
        size_t s_Cursor = s_KeyEnd;
        const auto s_Hop = [&] {
            const size_t s_Next = PayloadAfterBreak(p_Text, s_Cursor);

            if (s_Next == std::string_view::npos)
                return false;

            s_Cursor = s_Next;
            return true;
        };
        const auto s_Quote = [&]() -> std::optional<bool> {
            s_Hop();

            if (s_Cursor < p_Text.size() && p_Text[s_Cursor] == '"') {
                ++s_Cursor;
                return false;
            }

            if (s_Cursor + 1 < p_Text.size() && p_Text[s_Cursor] == '\\' && p_Text[s_Cursor + 1] == '"') {
                s_Cursor += 2;
                return true;
            }

            return std::nullopt;
        };
        const auto s_Spaces = [&] {
            do {
                while (s_Cursor < p_Text.size() && (p_Text[s_Cursor] == ' ' || p_Text[s_Cursor] == '\t'))
                    ++s_Cursor;
            } while (s_Hop());
        };

        bool s_Matched = false;

        if (s_Quote()) {
            s_Spaces();

            if (s_Cursor < p_Text.size() && p_Text[s_Cursor] == ':') {
                ++s_Cursor;
                s_Spaces();

                if (const std::optional<bool> s_Escaped = s_Quote()) {
                    const size_t s_Value = s_Cursor;
                    s_Out.append(p_Text.substr(s_Copied, s_Value - s_Copied));
                    s_Out += "<redacted>";

                    // The value's part on the line being read.
                    size_t s_Start = s_Value;
                    size_t s_End = s_Value;
                    bool s_Continued = false;
                    // A backslash whose next character is still to come, perhaps on a continuation line.
                    size_t s_Backslash = std::string_view::npos;

                    // A plain value ends at a quote; a backslash escapes the character after it. An escaped value
                    // (inside a JSON string) ends at \"; its own escapes are doubled, so a backslash takes the
                    // character after it along.
                    while (true) {
                        if (s_End >= p_Text.size() || IsLineBreak(p_Text[s_End])) {
                            if (s_Continued && s_End > s_Start)
                                s_Out += "<redacted>";

                            const size_t s_Next = PayloadAfterBreak(p_Text, s_End);

                            if (s_Next == std::string_view::npos)
                                break;

                            // The line break and the continuation line's stamp and part label stay.
                            s_Out.append(p_Text.substr(s_End, s_Next - s_End));
                            s_Start = s_Next;
                            s_End = s_Next;
                            s_Continued = true;
                            continue;
                        }

                        const char s_Char = p_Text[s_End];

                        if (s_Backslash != std::string_view::npos) {
                            if (*s_Escaped && s_Char == '"') {
                                // The \" stays, unless its backslash ended an earlier line.
                                s_End = s_Backslash >= s_Start ? s_Backslash : s_End;

                                if (s_Continued && s_End > s_Start)
                                    s_Out += "<redacted>";

                                break;
                            }

                            s_Backslash = std::string_view::npos;
                        }
                        else if (s_Char == '\\') {
                            s_Backslash = s_End;
                        }
                        else if (!*s_Escaped && s_Char == '"') {
                            if (s_Continued && s_End > s_Start)
                                s_Out += "<redacted>";

                            break;
                        }

                        ++s_End;
                    }

                    s_Copied = s_End;
                    s_At = s_End;
                    s_Matched = true;
                }
                else if (s_Cursor < p_Text.size() && (IsDigit(p_Text[s_Cursor]) || p_Text[s_Cursor] == '-')) {
                    // A number (a Steam id, say): its digits go.
                    size_t s_End = s_Cursor + 1;

                    while (s_End < p_Text.size() && IsDigit(p_Text[s_End]))
                        ++s_End;

                    s_Out.append(p_Text.substr(s_Copied, s_Cursor - s_Copied));
                    s_Out += "<redacted>";
                    s_Copied = s_End;
                    s_At = s_End;
                    s_Matched = true;
                }
            }
        }

        if (!s_Matched)
            s_At = s_KeyEnd;
    }

    s_Out.append(p_Text.substr(s_Copied));
    return s_Out;
}

// --- The form link ---

void PercentEncode(std::string& p_Out, std::string_view p_Text) {
    static constexpr char s_Hex[] = "0123456789ABCDEF";

    for (const char s_Char : p_Text) {
        if (IsAlnum(s_Char) || s_Char == '-' || s_Char == '.' || s_Char == '_' || s_Char == '~') {
            p_Out += s_Char;
        }
        else {
            const auto s_Byte = static_cast<unsigned char>(s_Char);
            p_Out += '%';
            p_Out += s_Hex[s_Byte >> 4];
            p_Out += s_Hex[s_Byte & 0xF];
        }
    }
}

size_t EncodedSize(std::string_view p_Text) {
    std::string s_Out;
    PercentEncode(s_Out, p_Text);
    return s_Out.size();
}

struct FormParam {
    std::string_view id;
    std::string_view value;
};

std::string FormUrl(std::span<const FormParam> p_Params) {
    std::string s_Url(kFormBase);

    for (const FormParam& s_Param : p_Params) {
        if (s_Param.value.empty())
            continue;

        s_Url += '&';
        s_Url += s_Param.id;
        s_Url += '=';
        PercentEncode(s_Url, s_Param.value);
    }

    return s_Url;
}

// p_Text's longest prefix, cut between UTF-8 characters, whose encoding fits p_Budget characters.
std::string_view FitEncoded(std::string_view p_Text, size_t p_Budget) {
    size_t s_Used = 0;
    size_t s_At = 0;

    while (s_At < p_Text.size()) {
        size_t s_Next = s_At + 1;

        while (s_Next < p_Text.size() && (static_cast<unsigned char>(p_Text[s_Next]) & 0xC0) == 0x80)
            ++s_Next;

        const size_t s_Size = EncodedSize(p_Text.substr(s_At, s_Next - s_At));

        if (s_Used + s_Size > p_Budget)
            break;

        s_Used += s_Size;
        s_At = s_Next;
    }

    return p_Text.substr(0, s_At);
}

std::string_view OrNone(std::string_view p_Text) {
    return p_Text.empty() ? std::string_view("none") : p_Text;
}

} // namespace

// --- Log lines ---

std::optional<LocalTime> LogLineTime(std::string_view p_Line) {
    if (p_Line.size() < kStampChars || p_Line[0] != '[' || p_Line[5] != '-' || p_Line[8] != '-' || p_Line[11] != ' ' ||
        p_Line[14] != ':' || p_Line[17] != ':' || p_Line[20] != '.' || p_Line[24] != ']')
        return std::nullopt;

    const int s_Year = Digits(p_Line, 1, 4);
    const int s_Month = Digits(p_Line, 6, 2);
    const int s_Day = Digits(p_Line, 9, 2);
    const int s_Hour = Digits(p_Line, 12, 2);
    const int s_Minute = Digits(p_Line, 15, 2);
    const int s_Second = Digits(p_Line, 18, 2);
    const int s_Millis = Digits(p_Line, 21, 3);

    if (s_Year < 0 || s_Month < 1 || s_Day < 1 || s_Hour < 0 || s_Hour > 23 || s_Minute < 0 || s_Minute > 59 ||
        s_Second < 0 || s_Second > 59 || s_Millis < 0)
        return std::nullopt;

    const std::chrono::year_month_day s_Date {std::chrono::year {s_Year},
                                              std::chrono::month {static_cast<unsigned>(s_Month)},
                                              std::chrono::day {static_cast<unsigned>(s_Day)}};

    if (!s_Date.ok())
        return std::nullopt;

    return LocalTime {std::chrono::local_days {s_Date}} + std::chrono::hours {s_Hour} +
           std::chrono::minutes {s_Minute} + std::chrono::seconds {s_Second} + std::chrono::milliseconds {s_Millis};
}

std::string CompleteLines(std::string p_Text) {
    const size_t s_End = p_Text.rfind('\n');
    p_Text.resize(s_End == std::string::npos ? 0 : s_End + 1);
    return p_Text;
}

// --- Ranges ---

std::string_view Label(ReportRange p_Range) {
    switch (p_Range) {
        case ReportRange::LastMission: return "The last mission";
        case ReportRange::ThisLaunch: return "This game launch";
        case ReportRange::PreviousLaunch: return "Previous game launch";
    }

    return "";
}

ParsedLogs Parse(const ReportLogs& p_Logs) {
    ParsedLogs s_Parsed {ParseLog(p_Logs.current), std::nullopt};

    if (p_Logs.previous && !p_Logs.previous->empty())
        s_Parsed.previous = ParseLog(*p_Logs.previous);

    return s_Parsed;
}

RangeAvailability Availability(ReportRange p_Range, const ParsedLogs& p_Logs) {
    switch (p_Range) {
        case ReportRange::LastMission:
            return !PartsFor(p_Range, p_Logs).empty() ? RangeAvailability {} : RangeAvailability {false, kNoMission};
        case ReportRange::ThisLaunch: return {};
        case ReportRange::PreviousLaunch:
            return p_Logs.previous ? RangeAvailability {} : RangeAvailability {false, kNoPrevious};
    }

    return {};
}

ReportRange DefaultRange(const ParsedLogs& p_Logs) {
    return Availability(ReportRange::LastMission, p_Logs).available ? ReportRange::LastMission
                                                                    : ReportRange::ThisLaunch;
}

std::string SliceLog(ReportRange p_Range, const ParsedLogs& p_Logs) {
    const std::vector<SlicePart> s_Parts = PartsFor(p_Range, p_Logs);
    SliceLines s_Lines;
    size_t s_FirstHeader = 0;

    for (const SlicePart& s_Part : s_Parts) {
        const ParsedLog& s_Log = *s_Part.log;
        // A part that starts inside the header writes the rest of it below.
        const size_t s_HeaderEnd = std::min(s_Part.begin, s_Log.headerEnd);

        if (&s_Part == &s_Parts.front())
            s_FirstHeader = std::min(s_Log.headerEnd, s_Log.lines.size());

        for (size_t s_Index = 0; s_Index < s_HeaderEnd; ++s_Index)
            s_Lines.Add(s_Log.lines[s_Index]);

        // Between the header and the part: its settings lines, and a marker for each run of other lines.
        size_t s_RunStart = s_HeaderEnd;

        for (const size_t s_Setting : s_Log.settingLines) {
            if (s_Setting >= s_Part.begin)
                break;

            s_Lines.AddLeftOut(s_Setting - s_RunStart);
            s_Lines.Add(s_Log.lines[s_Setting]);
            s_RunStart = s_Setting + 1;
        }

        if (s_Part.begin > s_RunStart)
            s_Lines.AddLeftOut(s_Part.begin - s_RunStart);

        for (size_t s_Index = std::max(s_Part.begin, s_HeaderEnd); s_Index < s_Log.lines.size(); ++s_Index)
            s_Lines.Add(s_Log.lines[s_Index]);
    }

    return s_Lines.Join(s_FirstHeader);
}

ReportLogSummary Summarize(const ParsedLogs& p_Logs) {
    ReportLogSummary s_Summary;
    s_Summary.defaultRange = DefaultRange(p_Logs);

    for (size_t i = 0; i < std::size(kReportRanges); ++i) {
        const ReportRange s_Range = kReportRanges[i];
        ReportRangeSummary& s_Out = s_Summary.ranges[i];
        s_Out.availability = Availability(s_Range, p_Logs);

        for (const SlicePart& s_Part : PartsFor(s_Range, p_Logs)) {
            if (const auto s_Stamps = StampRange(*s_Part.log, s_Part.begin)) {
                if (!s_Out.start)
                    s_Out.start = s_Stamps->first;

                // The other ranges end in this launch's log, so they run to now.
                if (s_Range == ReportRange::PreviousLaunch)
                    s_Out.end = s_Stamps->second;
            }
        }

        s_Out.showsMinutes = s_Range == ReportRange::LastMission && p_Logs.current.lastMissionStart.has_value();
    }

    return s_Summary;
}

RangeAvailability Availability(ReportRange p_Range, const ReportLogSummary& p_Summary) {
    return p_Summary.ranges[RangeIndex(p_Range)].availability;
}

namespace {

// Span, with a range that runs to now ending at "now" or, when p_EndAtClock, at p_Now's clock.
std::string SpanTo(ReportRange p_Range, const ReportLogSummary& p_Summary, LocalTime p_Now, bool p_EndAtClock) {
    const ReportRangeSummary& s_Range = p_Summary.ranges[RangeIndex(p_Range)];

    if (!s_Range.availability.available)
        return {};

    if (!s_Range.start)
        return std::string(kNoLines);

    if (s_Range.end)
        return SpanText(*s_Range.start, s_Range.end, p_Now);

    std::string s_Text = SpanText(*s_Range.start, p_EndAtClock ? std::optional<LocalTime>(p_Now) : std::nullopt, p_Now);

    if (!s_Range.showsMinutes)
        return s_Text;

    // The start stamp and p_Now are both local wall-clock times with no UTC offset, so a mission running across a
    // daylight saving change reads an hour long or short. The log records no offset to correct it with.
    const auto s_Minutes = std::chrono::floor<std::chrono::minutes>(p_Now - *s_Range.start).count();

    if (s_Minutes >= 1)
        s_Text += " (" + std::to_string(s_Minutes) + " min)";

    return s_Text;
}

} // namespace

std::string Span(ReportRange p_Range, const ReportLogSummary& p_Summary, LocalTime p_Now) {
    return SpanTo(p_Range, p_Summary, p_Now, false);
}

std::string Span(ReportRange p_Range, const ParsedLogs& p_Logs, LocalTime p_Now) {
    return Span(p_Range, Summarize(p_Logs), p_Now);
}

std::string ReportSpan(ReportRange p_Range, const ParsedLogs& p_Logs, LocalTime p_ReportTime) {
    return SpanTo(p_Range, Summarize(p_Logs), p_ReportTime, true);
}

RangeChoice ReconcileRange(ReportRange p_Selected, bool p_Picked, const ReportLogSummary& p_Summary) {
    if (p_Picked && Availability(p_Selected, p_Summary).available)
        return {p_Selected, true};

    return {p_Summary.defaultRange, false};
}

// --- Redaction ---

std::string Redact(std::string_view p_Text, std::string_view p_UsernameLeaf) {
    // The name first: a home folder named for it is then already <user>. A common word is left as a word, since log
    // text uses it for other things; the home folder pass still catches it in a path.
    const bool s_Common = std::any_of(std::begin(kCommonUserNames), std::end(kCommonUserNames),
                                      [&](std::string_view p_Word) { return EqualsNoCase(p_Word, p_UsernameLeaf); });
    std::string s_Text =
        p_UsernameLeaf.size() >= 4 && !s_Common ? RedactName(p_Text, p_UsernameLeaf) : std::string(p_Text);
    s_Text = RedactHomePaths(s_Text);
    return RedactAccountIds(s_Text);
}

// --- Outcomes ---

std::string_view KeepPlayableOutcomeText(KeepPlayableOutcome p_Outcome) {
    switch (p_Outcome) {
        case KeepPlayableOutcome::None: return "none";
        case KeepPlayableOutcome::Pending: return "pending";
        case KeepPlayableOutcome::SetInMemory: return "set in memory";
        case KeepPlayableOutcome::Confirmed: return "confirmed";
        case KeepPlayableOutcome::NotFailed: return "not failed";
        case KeepPlayableOutcome::UnknownTerritory: return "unknown territory";
        case KeepPlayableOutcome::Showdown: return "showdown";
        case KeepPlayableOutcome::NotFound: return "not found";
        case KeepPlayableOutcome::NoEffect: return "no effect";
        case KeepPlayableOutcome::Dropped: return "dropped";
    }

    return "unknown";
}

std::string_view UnalertOutcomeText(UnalertOutcome p_Outcome) {
    switch (p_Outcome) {
        case UnalertOutcome::None: return "none";
        case UnalertOutcome::Pending: return "pending";
        case UnalertOutcome::SetInMemory: return "set in memory";
        case UnalertOutcome::Confirmed: return "confirmed";
        case UnalertOutcome::NotAlerted: return "not alerted";
        case UnalertOutcome::UnknownTerritory: return "unknown territory";
        case UnalertOutcome::Showdown: return "showdown";
        case UnalertOutcome::NotFound: return "not found";
        case UnalertOutcome::NoEffect: return "no effect";
        case UnalertOutcome::Dropped: return "dropped";
    }

    return "unknown";
}

std::string_view FailedRecordText(FailedRecord p_Record) {
    switch (p_Record) {
        case FailedRecord::None: return "none";
        case FailedRecord::NotYetSaved: return "not yet saved";
        case FailedRecord::Recorded: return "recorded";
        case FailedRecord::NotRecorded: return "not recorded";
    }

    return "unknown";
}

std::string OutcomeLine(const OutcomeSummary& p_Summary) {
    std::string s_Line = "outcomes: exit ";
    s_Line += OrNone(DisarmReasonText(p_Summary.disarm));
    s_Line += "; keep playable ";
    s_Line += KeepPlayableOutcomeText(p_Summary.keepPlayable);
    s_Line += "; un-alert ";
    s_Line += UnalertOutcomeText(p_Summary.unalert);
    s_Line += "; failed record ";
    s_Line += FailedRecordText(p_Summary.failedRecord);
    s_Line += "; restart ";
    s_Line += OrNone(p_Summary.restart.text);
    s_Line += "; kept items ";
    s_Line += OrNone(p_Summary.keptItems.text);
    return s_Line;
}

bool AllNone(const OutcomeSummary& p_Summary) {
    return p_Summary.disarm == DisarmReason::None && p_Summary.keepPlayable == KeepPlayableOutcome::None &&
           p_Summary.unalert == UnalertOutcome::None && p_Summary.failedRecord == FailedRecord::None &&
           p_Summary.restart.text.empty() && p_Summary.keptItems.text.empty();
}

bool ShouldLogOutcomes(const OutcomeSummary& p_Summary, std::string_view p_Last) {
    return !AllNone(p_Summary) && OutcomeLine(p_Summary) != p_Last;
}

// --- The report file ---

std::string WhereText(std::string_view p_Scene, bool p_Safehouse, bool p_Frontend, bool p_Mission) {
    if (p_Scene.empty())
        return "unknown";

    if (p_Safehouse)
        return "Safehouse";

    if (p_Frontend)
        return "Main menu";

    return std::string(p_Scene) + (p_Mission ? " (Freelancer mission)" : "");
}

std::string UtcOffsetText(int p_Minutes) {
    const int s_Abs = p_Minutes < 0 ? -p_Minutes : p_Minutes;
    return std::string("UTC") + (p_Minutes < 0 ? "-" : "+") + Pad(s_Abs / 60, 2) + ":" + Pad(s_Abs % 60, 2);
}

std::string ReportText(const ReportContext& p_Context, std::string_view p_Description, ReportRange p_Range,
                       std::string_view p_Span, const ParsedLogs& p_Logs, std::string_view p_UsernameLeaf) {
    const std::string s_Range = RangeLine(p_Range, p_Span);
    std::string s_Out = "=== Details ===\n";
    s_Out += "NoPenalty: " + p_Context.modVersion + "    SDK: " + p_Context.sdkVersion +
             "    Game: " + p_Context.gameVersion + "    Platform: " + p_Context.platform + "\n";
    s_Out += "Made: " + StampText(p_Context.localTime) + " (" + UtcOffsetText(p_Context.utcOffsetMinutes) + ")\n";
    s_Out += "Range: " + s_Range + "\n";
    s_Out += "Where: " + p_Context.where + "\n";
    s_Out += "Show Restart: " + std::string(p_Context.pauseRestart.empty() ? "off" : p_Context.pauseRestart) + "\n";
    s_Out +=
        "Exit to Safehouse: " + std::string(p_Context.safehouseExit.empty() ? "off" : p_Context.safehouseExit) + "\n";
    s_Out += "Freelancer shortcut: " + std::string(p_Context.quickStart.empty() ? "off" : p_Context.quickStart) + "\n";

    std::vector<std::string> s_Caps;

    for (const SlicePart& s_Part : PartsFor(p_Range, p_Logs)) {
        s_Caps.push_back(std::string(s_Part.log == &p_Logs.current ? "this launch " : "previous launch ") +
                         (s_Part.log->truncated ? "yes" : "no"));
    }

    s_Out += "Log hit its size cap: " + (s_Caps.empty() ? std::string("no log used") : Joined(s_Caps, ", ")) + "\n";

    const std::string s_Outcomes = OutcomeLine(p_Context.outcomes);
    s_Out += "This launch's last outcomes: " + s_Outcomes.substr(std::string_view("outcomes: ").size()) + "\n";

    const auto s_Event = [&](std::string_view p_Name, const OutcomeEvent& p_Event) {
        if (!p_Event.text.empty())
            s_Out += "  " + std::string(p_Name) + " at " + StampText(p_Event.at) + ": " + p_Event.text + "\n";
    };
    s_Event("restart", p_Context.outcomes.restart);
    s_Event("kept items", p_Context.outcomes.keptItems);

    s_Out += "Settings:\n";

    for (const auto& [s_Key, s_Value] : p_Context.settings)
        s_Out += "  " + s_Key + " = " + s_Value + "\n";

    if (p_Context.settings.empty())
        s_Out += "  (none read)\n";

    s_Out += "Other mods: ";

    if (!p_Context.otherMods)
        s_Out += "unknown";
    else if (p_Context.otherMods->empty())
        s_Out += "none";
    else
        s_Out += Joined(*p_Context.otherMods, ", ");

    s_Out += "\n\n=== Log: " + s_Range + " ===\n";
    s_Out += SliceLog(p_Range, p_Logs);

    // The description as the player wrote it, as the form link has it; everything else redacted.
    const std::string_view s_Description = TrimSpace(p_Description);
    std::string s_Head = "NoPenalty bug report\n\n=== What happened ===\n";
    s_Head += s_Description.empty() ? std::string_view("(no description given)") : s_Description;
    s_Head += "\n\n";
    return s_Head + Redact(s_Out, p_UsernameLeaf);
}

std::vector<std::string> EnabledMods(std::string_view p_ModsIniText) {
    std::vector<std::string> s_Mods;

    for (const std::string_view s_Raw : SplitLines(p_ModsIniText)) {
        const std::string_view s_Line = TrimSpace(s_Raw);

        if (s_Line.size() < 2 || s_Line.front() != '[' || s_Line.back() != ']')
            continue;

        const std::string_view s_Name = TrimSpace(s_Line.substr(1, s_Line.size() - 2));

        if (s_Name.empty() || EqualsNoCase(s_Name, "sdk") || EqualsNoCase(s_Name, "NoPenalty"))
            continue;

        s_Mods.emplace_back(s_Name);
    }

    return s_Mods;
}

// --- The GitHub bug form ---

GitHubFormFields FormFieldsFor(const ReportContext& p_Context, std::string_view p_Description, ReportRange p_Range,
                               std::string_view p_Span, std::string_view p_UsernameLeaf) {
    GitHubFormFields s_Fields;
    s_Fields.whatHappened = std::string(TrimSpace(p_Description));
    s_Fields.when = RangeLine(p_Range, p_Span) + "; report made " + DateClockText(p_Context.localTime) + " (" +
                    UtcOffsetText(p_Context.utcOffsetMinutes) + ")";
    s_Fields.where = Redact(p_Context.where.empty() ? std::string_view("unknown") : p_Context.where, p_UsernameLeaf);
    s_Fields.version =
        "NoPenalty " + p_Context.modVersion + ", SDK " + p_Context.sdkVersion + ", game " + p_Context.gameVersion;

    if (p_Context.otherMods) {
        s_Fields.otherMods =
            p_Context.otherMods->empty() ? "none" : Redact(Joined(*p_Context.otherMods, ", "), p_UsernameLeaf);
    }

    return s_Fields;
}

GitHubFormLink GitHubFormUrl(const GitHubFormFields& p_Fields) {
    FormParam s_Params[] = {
        {"what-happened", p_Fields.whatHappened},
        {"when", p_Fields.when},
        {"where", p_Fields.where},
        {"version", p_Fields.version},
        {"other-mods", p_Fields.otherMods},
    };
    GitHubFormLink s_Link {FormUrl(s_Params)};

    if (s_Link.url.size() <= kMaxFormUrlChars)
        return s_Link;

    // The description is always in the file.
    s_Link.descriptionLeftOut = !p_Fields.whatHappened.empty();
    s_Params[0].value = {};
    s_Link.url = FormUrl(s_Params);

    if (s_Link.url.size() <= kMaxFormUrlChars)
        return s_Link;

    s_Params[4].value = {};
    const std::string s_Rest = FormUrl(s_Params);
    const size_t s_Overhead = s_Rest.size() + std::string_view("&other-mods=").size();

    if (s_Overhead < kMaxFormUrlChars)
        s_Params[4].value = FitEncoded(p_Fields.otherMods, kMaxFormUrlChars - s_Overhead);

    s_Link.url = FormUrl(s_Params);
    return s_Link;
}

std::string BlankGitHubFormUrl() {
    return FormUrl({});
}

std::optional<std::string> ReportFileName(LocalTime p_LocalTime,
                                          const std::function<bool(const std::string&)>& p_Exists) {
    const DateTimeParts s_Parts = Parts(p_LocalTime);
    const std::string s_Stem = std::string(kReportPrefix) + Pad(s_Parts.year, 4) +
                               Pad(static_cast<int>(s_Parts.month), 2) + Pad(static_cast<int>(s_Parts.day), 2) + "-" +
                               Pad(s_Parts.hour, 2) + Pad(s_Parts.minute, 2) + Pad(s_Parts.second, 2);

    for (int s_Number = 1; s_Number <= kMaxReportNames; ++s_Number) {
        const std::string s_Name = s_Stem + (s_Number == 1 ? "" : "-" + std::to_string(s_Number)) + ".txt";

        if (!p_Exists || !p_Exists(s_Name))
            return s_Name;
    }

    return std::nullopt;
}

bool IsReportTempFileName(std::string_view p_Name) {
    static constexpr std::string_view s_Suffix = ".txt.tmp";
    return p_Name.size() > kReportPrefix.size() + s_Suffix.size() && p_Name.starts_with(kReportPrefix) &&
           p_Name.ends_with(s_Suffix);
}

// --- The Create button ---

FailureMessage FailureText(ReportError p_Error, char p_Drive) {
    switch (p_Error) {
        case ReportError::DiskFull: {
            const char s_Drive = static_cast<char>(p_Drive >= 'a' && p_Drive <= 'z' ? p_Drive - 'a' + 'A' : p_Drive);

            if (!IsAlpha(s_Drive))
                return {"The disk is full.",
                        "Free up space on the disk, then try again. No partial file was left behind."};

            return {"The disk is full.", std::string("Free up space on drive ") + s_Drive +
                                             ":, then try again. No partial file was left behind."};
        }
        case ReportError::LogRead: return {"The log can't be read.", std::string(kOtherHelper)};
        case ReportError::Write:
        case ReportError::Rename: return {"The file couldn't be saved.", std::string(kOtherHelper)};
        case ReportError::NoName: return {"Too many report files.", "Delete some from Retail/mods, then try again."};
        case ReportError::Unknown: break;
    }

    return {"Something went wrong while saving.", std::string(kOtherHelper)};
}

bool IsProton(std::string_view p_Platform) {
    return p_Platform.starts_with("Steam Deck") || p_Platform.starts_with("Linux");
}

char FailureDrive(std::string_view p_Platform, char p_Drive) {
    return IsProton(p_Platform) ? '\0' : p_Drive;
}

bool ReportBusy(const ReportState& p_State) {
    return p_State.kind == ReportKind::Creating;
}

bool BeginReport(ReportState& p_State, double p_Now) {
    if (ReportBusy(p_State))
        return false;

    ReportState s_Creating;
    s_Creating.kind = ReportKind::Creating;
    s_Creating.startedAt = p_Now;
    s_Creating.createdBefore = p_State.kind == ReportKind::Created || p_State.createdBefore;
    p_State = std::move(s_Creating);
    return true;
}

void FinishReport(ReportState& p_State, std::string p_Path, std::string p_FormUrl, bool p_DescriptionLeftOut) {
    if (!ReportBusy(p_State))
        return;

    ReportState s_Created;
    s_Created.kind = ReportKind::Created;
    s_Created.path = std::move(p_Path);
    s_Created.formUrl = std::move(p_FormUrl);
    s_Created.descriptionLeftOut = p_DescriptionLeftOut;
    s_Created.createdBefore = p_State.createdBefore;
    p_State = std::move(s_Created);
}

void FailReport(ReportState& p_State, ReportError p_Error, char p_Drive) {
    if (!ReportBusy(p_State))
        return;

    ReportState s_Failed;
    s_Failed.kind = ReportKind::Failed;
    s_Failed.error = p_Error;
    s_Failed.drive = p_Drive;
    s_Failed.createdBefore = p_State.createdBefore;
    p_State = std::move(s_Failed);
}

void ResetReport(ReportState& p_State) {
    ReportState s_Idle;
    s_Idle.createdBefore = p_State.kind == ReportKind::Created || p_State.createdBefore;
    p_State = std::move(s_Idle);
}

std::string ProgressText(const ReportState& p_State, double p_Now) {
    if (!ReportBusy(p_State) || p_Now - p_State.startedAt < kProgressDelaySeconds)
        return {};

    std::string s_Text = p_State.stage == ReportStage::Reading ? "Reading the logs" : "Writing the report";
    s_Text += kEllipsis;
    return s_Text;
}

} // namespace np
