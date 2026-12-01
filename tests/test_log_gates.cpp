#include "doctest.h"

#include <array>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

// Two rules for the log (src/common/ModLog.h):
// 1. Only src/common/ModLog.{h,cpp} write to the sinks (ModLog(), Logger::).
// 2. The hook files write only LogTo (behind a topic's switch) or LogError.
//    A bare Log( there ends its first line with "// always: <reason>".

namespace {

// The hooks (PinHookGlue.cpp, ProbeLog.cpp, NoPenalty.cpp's scene and event
// detours), the glue they call into, and the overlay. Moving a hook to
// another file means changing this list.
constexpr std::array<std::string_view, 14> kHookFiles {
    "src/nopenalty/PinHookGlue.cpp",      "src/nopenalty/ProbeLog.cpp",    "src/nopenalty/NoPenalty.cpp",
    "src/nopenalty/NoPenaltyUi.cpp",      "src/nopenalty/ToggleGlue.cpp",  "src/nopenalty/RestartGlue.cpp",
    "src/nopenalty/DeathRestartGlue.cpp", "src/nopenalty/ArrivalGlue.cpp", "src/nopenalty/ExitGlue.cpp",
    "src/nopenalty/UnalertGlue.cpp",      "src/nopenalty/ToolsGlue.cpp",   "src/nopenalty/PendingExitGlue.cpp",
    "src/nopenalty/CpdWrite.cpp",         "src/nopenalty/UpdateGlue.cpp",
};

constexpr std::string_view kAlwaysMarker = "// always:";

std::string Trim(std::string_view p_Text) {
    size_t s_Begin = 0;
    size_t s_End = p_Text.size();

    while (s_Begin < s_End && std::isspace(static_cast<unsigned char>(p_Text[s_Begin])))
        ++s_Begin;

    while (s_End > s_Begin && std::isspace(static_cast<unsigned char>(p_Text[s_End - 1])))
        --s_End;

    return std::string(p_Text.substr(s_Begin, s_End - s_Begin));
}

// Calls of Log itself: "Log(" or "np::Log(" not preceded by a name character
// (LogTo(, LogError(, ModLog(, x::Log(, s_X.Log(, p->Log( are something else).
size_t RawLogCalls(std::string_view p_Line) {
    size_t s_Count = 0;

    for (size_t s_At = p_Line.find("Log("); s_At != std::string_view::npos; s_At = p_Line.find("Log(", s_At + 1)) {
        size_t s_Start = s_At;

        // np::Log( is Log( itself.
        if (s_Start >= 4 && p_Line.substr(s_Start - 4, 4) == "np::")
            s_Start -= 4;

        const char s_Before = s_Start ? p_Line[s_Start - 1] : ' ';

        if (!std::isalnum(static_cast<unsigned char>(s_Before)) && s_Before != '_' && s_Before != ':' &&
            s_Before != '.' && s_Before != '>')
            ++s_Count;
    }

    return s_Count;
}

// Whether the line ends with "// always: <reason>" (a non-empty reason).
bool HasAlwaysMarker(std::string_view p_Line) {
    const size_t s_At = p_Line.rfind(kAlwaysMarker);
    return s_At != std::string_view::npos && !Trim(p_Line.substr(s_At + kAlwaysMarker.size())).empty();
}

// Whether the line writes to a sink directly.
bool WritesSink(std::string_view p_Line) {
    return p_Line.find("ModLog()") != std::string_view::npos || p_Line.find("Logger::") != std::string_view::npos;
}

struct SourceLine {
    std::string path; // relative to the repository, with forward slashes
    int number;
    std::string text; // trimmed
};

// Every non-comment line of src/'s .cpp and .h files.
std::vector<SourceLine> SourceLines() {
    const std::filesystem::path s_Root = NP_REPO_ROOT;
    std::vector<SourceLine> s_Out;

    for (const auto& s_Entry : std::filesystem::recursive_directory_iterator(s_Root / "src")) {
        const std::filesystem::path& s_Path = s_Entry.path();

        if (!s_Entry.is_regular_file() || (s_Path.extension() != ".cpp" && s_Path.extension() != ".h"))
            continue;

        const std::string s_Rel = std::filesystem::relative(s_Path, s_Root).generic_string();
        std::ifstream s_In(s_Path, std::ios::binary);
        std::string s_Line;
        int s_Number = 0;

        while (std::getline(s_In, s_Line)) {
            ++s_Number;
            std::string s_Trimmed = Trim(s_Line);

            if (s_Trimmed.rfind("//", 0) != 0)
                s_Out.push_back({s_Rel, s_Number, std::move(s_Trimmed)});
        }
    }

    return s_Out;
}

bool IsHookFile(std::string_view p_Path) {
    for (const std::string_view s_File : kHookFiles) {
        if (p_Path == s_File)
            return true;
    }

    return false;
}

} // namespace

TEST_CASE("log gates: RawLogCalls finds Log( calls only") {
    CHECK(RawLogCalls("Log(\"x\");") == 1);
    CHECK(RawLogCalls("if (a) Log(\"x\"); else Log(\"y\");") == 2);
    CHECK(RawLogCalls("LogTo(np::LogTopic::Missions, \"x\");") == 0);
    CHECK(RawLogCalls("LogError(\"x\"); LogFaultOnce(s_F, \"x\", 0);") == 0);
    CHECK(RawLogCalls("ModLog().info(\"x\"); s_X.Log(1); p->Log(1); other::Log(1);") == 0);
    CHECK(RawLogCalls("np::Log(1);") == 1);
    CHECK(RawLogCalls("xnp::Log(1);") == 0);
}

TEST_CASE("log gates: HasAlwaysMarker needs a reason") {
    CHECK(HasAlwaysMarker("Log(\"settings: {} = {}\", k, v); // always: startup"));
    CHECK_FALSE(HasAlwaysMarker("Log(\"x\"); // always:"));
    CHECK_FALSE(HasAlwaysMarker("Log(\"x\"); // always"));
    CHECK_FALSE(HasAlwaysMarker("Log(\"x\");"));
}

TEST_CASE("log gates: only ModLog.{h,cpp} write to the log sinks") {
    std::ostringstream s_Found;

    for (const SourceLine& s_Line : SourceLines()) {
        if (s_Line.path == "src/common/ModLog.h" || s_Line.path == "src/common/ModLog.cpp")
            continue;

        if (WritesSink(s_Line.text))
            s_Found << "\n  " << s_Line.path << ":" << s_Line.number << ": " << s_Line.text;
    }

    CHECK_MESSAGE(s_Found.str().empty(), "write through Log, LogError or LogTo instead:" << s_Found.str());
}

TEST_CASE("log gates: the hook files write only LogTo or LogError, or mark the line // always: <reason>") {
    const std::vector<SourceLine> s_Lines = SourceLines();

    for (const std::string_view s_File : kHookFiles) {
        CAPTURE(s_File);
        CHECK_MESSAGE(std::filesystem::is_regular_file(std::filesystem::path(NP_REPO_ROOT) / s_File),
                      "a hook file is gone: update kHookFiles");
    }

    std::ostringstream s_Unmarked;
    size_t s_Gated = 0;

    for (const SourceLine& s_Line : s_Lines) {
        if (!IsHookFile(s_Line.path))
            continue;

        if (s_Line.text.find("LogTo(") != std::string::npos || s_Line.text.find("LogError(") != std::string::npos)
            ++s_Gated;

        if (RawLogCalls(s_Line.text) > 0 && !HasAlwaysMarker(s_Line.text))
            s_Unmarked << "\n  " << s_Line.path << ":" << s_Line.number << ": " << s_Line.text;
    }

    CHECK(s_Gated > 0);
    // A hook-path line belongs behind a switch (LogTo) or is a failure (LogError).
    CHECK_MESSAGE(s_Unmarked.str().empty(), "bare Log( without \"// always: <reason>\":" << s_Unmarked.str());
}
