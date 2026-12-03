#include "doctest.h"

#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

// On-screen text is wrapped by np::WrapWords (WordWrap.h, drawn by WrappedText.h), never by ImGui, whose wrapping
// can move the last letters of a word to the next line. These tests keep ImGui's wrapping out of src/.

namespace {

// p_Source with its comments removed and its string and character literals emptied, so a paren or a name inside
// one is not taken for code.
std::string Code(std::string_view p_Source) {
    std::string s_Out;
    size_t i = 0;

    while (i < p_Source.size()) {
        const char c = p_Source[i];

        if (c == '/' && i + 1 < p_Source.size() && p_Source[i + 1] == '/') {
            while (i < p_Source.size() && p_Source[i] != '\n')
                ++i;
        }
        else if (c == '/' && i + 1 < p_Source.size() && p_Source[i + 1] == '*') {
            const size_t s_End = p_Source.find("*/", i + 2);
            i = s_End == std::string_view::npos ? p_Source.size() : s_End + 2;
            s_Out += ' ';
        }
        else if (c == '"' || c == '\'') {
            s_Out += c;
            ++i;

            while (i < p_Source.size() && p_Source[i] != c) {
                if (p_Source[i] == '\\')
                    ++i;

                ++i;
            }

            s_Out += c;
            ++i;
        }
        else {
            s_Out += c;
            ++i;
        }
    }

    return s_Out;
}

// The arguments of each call to p_Name in p_Code, split at top-level commas and trimmed.
std::vector<std::vector<std::string>> Calls(const std::string& p_Code, std::string_view p_Name) {
    std::vector<std::vector<std::string>> s_Calls;
    const std::string s_Open = std::string(p_Name) + "(";

    for (size_t s_At = p_Code.find(s_Open); s_At != std::string::npos; s_At = p_Code.find(s_Open, s_At + 1)) {
        // Whole names only: AddText, not AddTextLines.
        if (s_At > 0) {
            const char s_Before = p_Code[s_At - 1];

            if (std::isalnum(static_cast<unsigned char>(s_Before)) || s_Before == '_')
                continue;
        }

        std::vector<std::string> s_Args(1);
        int s_Depth = 0;

        for (size_t i = s_At + s_Open.size(); i < p_Code.size(); ++i) {
            const char c = p_Code[i];

            if (c == '(' || c == '{' || c == '[') {
                ++s_Depth;
            }
            else if (c == ')' || c == '}' || c == ']') {
                if (s_Depth == 0)
                    break;

                --s_Depth;
            }
            else if (c == ',' && s_Depth == 0) {
                s_Args.emplace_back();
                continue;
            }

            s_Args.back() += c;
        }

        for (std::string& s_Arg : s_Args) {
            const size_t s_First = s_Arg.find_first_not_of(" \t\r\n");
            const size_t s_Last = s_Arg.find_last_not_of(" \t\r\n");
            s_Arg = s_First == std::string::npos ? std::string() : s_Arg.substr(s_First, s_Last - s_First + 1);
        }

        if (s_Args.size() == 1 && s_Args[0].empty())
            s_Args.clear();

        s_Calls.push_back(s_Args);
    }

    return s_Calls;
}

struct Source {
    std::string path;
    std::string code;
};

std::vector<Source> Sources() {
    std::vector<Source> s_Sources;

    for (const auto& s_Entry :
         std::filesystem::recursive_directory_iterator(std::filesystem::path(NP_REPO_ROOT) / "src")) {
        const std::string s_Ext = s_Entry.path().extension().string();

        if (!s_Entry.is_regular_file() || (s_Ext != ".cpp" && s_Ext != ".h"))
            continue;

        std::ifstream s_In(s_Entry.path(), std::ios::binary);
        REQUIRE(s_In.good());
        std::stringstream s_Buffer;
        s_Buffer << s_In.rdbuf();
        s_Sources.push_back({s_Entry.path().lexically_relative(NP_REPO_ROOT).generic_string(), Code(s_Buffer.str())});
    }

    return s_Sources;
}

bool IsZero(std::string_view p_Arg) {
    return p_Arg == "0" || p_Arg == "0.0f" || p_Arg == "0.0" || p_Arg == "0.f";
}

} // namespace

TEST_CASE("word wrap sources: the scanner reads calls past comments and literals") {
    const std::string s_Code = Code("x.AddText(a, \"b, (c\", d); // AddText(e, f, g, h, i, j, k)\n"
                                    "/* TextWrapped(\"x\") */ np::AddTextLines(p, q);");
    CHECK(s_Code.find("TextWrapped") == std::string::npos);
    const auto s_Calls = Calls(s_Code, "AddText");
    REQUIRE(s_Calls.size() == 1);
    CHECK(s_Calls[0] == std::vector<std::string> {"a", "\"\"", "d"});
    CHECK(Calls("f(g(1, 2), {3, 4}, h[5])", "f")[0].size() == 3);
}

TEST_CASE("word wrap sources: src/ never wraps text with ImGui") {
    const std::vector<Source> s_Sources = Sources();
    CHECK(s_Sources.size() > 10);

    for (const Source& s_Source : s_Sources) {
        CAPTURE(s_Source.path);

        // np::WrappedText / WrappedTextAvail instead.
        CHECK(s_Source.code.find("TextWrapped(") == std::string::npos);

        // Only -1 (no wrapping), which WrappedText pushes around its lines.
        for (const auto& s_Args : Calls(s_Source.code, "PushTextWrapPos")) {
            REQUIRE(s_Args.size() == 1);
            CHECK(s_Args[0] == "-1.0f");
        }

        // The font form's 7th argument is a wrap width: np::WrapLinesForFont and np::AddTextLines instead.
        for (const auto& s_Args : Calls(s_Source.code, "AddText"))
            CHECK(s_Args.size() < 7);

        // A wrap width (the 3rd argument) of 0: measuring a line, not wrapping it.
        for (const auto& s_Args : Calls(s_Source.code, "CalcTextSizeA")) {
            REQUIRE(s_Args.size() >= 3);
            CHECK(IsZero(s_Args[2]));
        }

        // ImGui::CalcTextSize's 4th argument is a wrap width.
        for (const auto& s_Args : Calls(s_Source.code, "CalcTextSize"))
            CHECK(s_Args.size() < 4);
    }
}
