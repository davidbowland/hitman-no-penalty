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

std::vector<std::string> ToolsToRestore(const std::vector<std::string>& p_Departure,
                                        const std::vector<std::string>& p_Saved,
                                        const std::vector<std::string>& p_Taken) {
    std::map<std::string, int> s_Gone;

    for (const std::string& s_Id : p_Saved)
        ++s_Gone[s_Id];

    for (const std::string& s_Id : p_Taken)
        ++s_Gone[s_Id];

    std::vector<std::string> s_Restore;

    for (const std::string& s_Id : p_Departure) {
        int& s_Count = s_Gone[s_Id];

        if (s_Count > 0)
            --s_Count;
        else
            s_Restore.push_back(s_Id);
    }

    return s_Restore;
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
