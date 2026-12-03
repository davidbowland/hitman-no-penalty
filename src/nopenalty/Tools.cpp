#include "Tools.h"

#include <map>
#include <utility>

namespace np {

std::optional<std::vector<std::string>> JsonStringArray(std::string_view p_Json, std::string_view p_Key) {
    const std::string s_Needle = "\"" + std::string(p_Key) + "\":[";
    const size_t s_At = p_Json.find(s_Needle);

    if (s_At == std::string_view::npos)
        return std::nullopt;

    std::vector<std::string> s_Items;
    size_t s_Pos = s_At + s_Needle.size();

    if (s_Pos < p_Json.size() && p_Json[s_Pos] == ']')
        return s_Items;

    while (s_Pos < p_Json.size()) {
        if (p_Json[s_Pos] != '"')
            return std::nullopt;

        const size_t s_End = p_Json.find('"', s_Pos + 1);

        if (s_End == std::string_view::npos)
            return std::nullopt;

        s_Items.emplace_back(p_Json.substr(s_Pos + 1, s_End - s_Pos - 1));
        s_Pos = s_End + 1;

        if (s_Pos >= p_Json.size())
            return std::nullopt;

        if (p_Json[s_Pos] == ']')
            return s_Items;

        if (p_Json[s_Pos] != ',')
            return std::nullopt;

        ++s_Pos;
    }

    return std::nullopt;
}

std::vector<std::string> IdsMinus(const std::vector<std::string>& p_From, const std::vector<std::string>& p_Remove) {
    std::map<std::string, int> s_Gone;

    for (const std::string& s_Id : p_Remove)
        ++s_Gone[s_Id];

    std::vector<std::string> s_Left;

    for (const std::string& s_Id : p_From) {
        int& s_Count = s_Gone[s_Id];

        if (s_Count > 0)
            --s_Count;
        else
            s_Left.push_back(s_Id);
    }

    return s_Left;
}

ExitToolsRestore ToolsToRestore(const std::vector<std::string>& p_Departure, const std::vector<std::string>& p_Saved,
                                const std::vector<std::string>& p_Taken, const std::vector<std::string>& p_Carried) {
    // The taken tools the exit's InventoryItems holds (both lists, counted
    // per id), and the rest, which nothing carried out.
    const std::vector<std::string> s_TakenLost = IdsMinus(p_Taken, p_Carried);
    const std::vector<std::string> s_TakenCarried = IdsMinus(p_Taken, s_TakenLost);

    std::vector<std::string> s_Kept = p_Saved;
    s_Kept.insert(s_Kept.end(), s_TakenCarried.begin(), s_TakenCarried.end());

    ExitToolsRestore s_Restore;
    s_Restore.tools = IdsMinus(p_Departure, s_Kept);
    s_Restore.takenCarried = s_TakenCarried.size();
    // The lost taken tools that are in the push back (as multisets).
    s_Restore.takenPushedBack = s_TakenLost.size() - IdsMinus(s_TakenLost, s_Restore.tools).size();
    return s_Restore;
}

namespace {

std::string_view TrimText(std::string_view p_Text) {
    while (!p_Text.empty() && (p_Text.back() == '\r' || p_Text.back() == ' ' || p_Text.back() == '\t'))
        p_Text.remove_suffix(1);

    while (!p_Text.empty() && (p_Text.front() == ' ' || p_Text.front() == '\t'))
        p_Text.remove_prefix(1);

    return p_Text;
}

// A decimal integer (optional leading '-'), the whole text.
std::optional<int64_t> ParseInt(std::string_view p_Text) {
    const bool s_Negative = !p_Text.empty() && p_Text.front() == '-';

    if (s_Negative)
        p_Text.remove_prefix(1);

    if (p_Text.empty() || p_Text.size() > 18)
        return std::nullopt;

    int64_t s_Value = 0;

    for (const char c : p_Text) {
        if (c < '0' || c > '9')
            return std::nullopt;

        s_Value = s_Value * 10 + (c - '0');
    }

    return s_Negative ? -s_Value : s_Value;
}

} // namespace

std::string FormatPendingTools(const PendingTools& p_Tools) {
    std::string s_List;

    for (const std::string& s_Id : p_Tools.tools) {
        std::string s_Clean = s_Id;
        std::erase_if(s_Clean, [](char c) { return c == '\r' || c == '\n' || c == ','; });

        if (s_Clean.empty())
            continue;

        if (!s_List.empty())
            s_List += ',';

        s_List += s_Clean;
    }

    return "# NoPenalty: Freelancer tools to put back after a penalty-free exit; deleted once the game saves them\n"
           "version=1\n"
           "written=" +
           std::to_string(p_Tools.writtenUnix) +
           "\n"
           "tools=" +
           s_List + "\n";
}

std::optional<PendingTools> ParsePendingTools(std::string_view p_Text) {
    PendingTools s_Tools;
    bool s_Version = false;
    bool s_Written = false;
    bool s_List = false;

    while (!p_Text.empty()) {
        const size_t s_End = p_Text.find('\n');
        const std::string_view s_Line = TrimText(p_Text.substr(0, s_End));
        p_Text.remove_prefix(s_End == std::string_view::npos ? p_Text.size() : s_End + 1);

        const size_t s_Equals = s_Line.find('=');

        if (s_Line.empty() || s_Line.front() == '#' || s_Equals == std::string_view::npos)
            continue;

        const std::string_view s_Key = TrimText(s_Line.substr(0, s_Equals));
        std::string_view s_Value = TrimText(s_Line.substr(s_Equals + 1));

        if (s_Key == "version") {
            s_Version = s_Value == "1";
        }
        else if (s_Key == "written") {
            const std::optional<int64_t> s_Time = ParseInt(s_Value);
            s_Written = s_Time.has_value();
            s_Tools.writtenUnix = s_Time.value_or(0);
        }
        else if (s_Key == "tools") {
            s_List = true;
            s_Tools.tools.clear();

            while (!s_Value.empty()) {
                const size_t s_Comma = s_Value.find(',');
                const std::string_view s_Id = TrimText(s_Value.substr(0, s_Comma));
                s_Value.remove_prefix(s_Comma == std::string_view::npos ? s_Value.size() : s_Comma + 1);

                if (!s_Id.empty())
                    s_Tools.tools.emplace_back(s_Id);
            }
        }
    }

    if (!s_Version || !s_Written || !s_List)
        return std::nullopt;

    return s_Tools;
}

void ToolSnapshot::OnMissionLoad() {
    m_Listed.clear();
    m_Taken.clear();
    m_Complete = false;
}

void ToolSnapshot::OnListed(std::string p_Id) {
    if (!m_Complete)
        m_Listed.push_back(std::move(p_Id));
}

void ToolSnapshot::OnListDone() {
    m_Complete = true;
}

void ToolSnapshot::OnTaken(std::string p_Id) {
    m_Taken.push_back(std::move(p_Id));
}

} // namespace np
