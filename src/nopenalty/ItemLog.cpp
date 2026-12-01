#include "ItemLog.h"

#include "Guid.h"
#include "Tools.h"

#include <algorithm>
#include <array>
#include <format>

namespace np {

namespace {

// The most names kept, so a long session cannot grow the map without bound.
constexpr size_t kMaxNames = 4'096;

bool IsKeyChar(char p_Char) {
    return (p_Char >= 'A' && p_Char <= 'Z') || (p_Char >= 'a' && p_Char <= 'z') || (p_Char >= '0' && p_Char <= '9') ||
           p_Char == '_';
}

} // namespace

std::vector<ItemList> ItemLists(std::string_view p_Json) {
    constexpr std::string_view s_Tail = "Items\":[";
    // The save's lists; contracts carry others (KillItems, EligibleItems, AwardedItems) that are not the player's.
    constexpr std::array<std::string_view, 3> s_SaveKeys {"TransientItems", "InventoryItems", "PersistentItems"};
    std::vector<ItemList> s_Lists;

    for (size_t s_At = p_Json.find(s_Tail); s_At != std::string_view::npos; s_At = p_Json.find(s_Tail, s_At + 1)) {
        size_t s_Start = s_At;

        while (s_Start > 0 && IsKeyChar(p_Json[s_Start - 1]))
            --s_Start;

        if (s_Start == 0 || p_Json[s_Start - 1] != '"')
            continue;

        // Read from the key's opening quote, so JsonStringArray reads this array (its first occurrence from here on).
        const std::string_view s_Key = p_Json.substr(s_Start, s_At + 5 - s_Start);

        if (std::find(s_SaveKeys.begin(), s_SaveKeys.end(), s_Key) == s_SaveKeys.end())
            continue;
        std::optional<std::vector<std::string>> s_Ids = JsonStringArray(p_Json.substr(s_Start - 1), s_Key);

        if (s_Ids)
            s_Lists.push_back({std::string(s_Key), std::move(*s_Ids)});
    }

    return s_Lists;
}

std::vector<std::pair<std::string, std::string>> ItemNamesIn(std::string_view p_Json) {
    constexpr std::string_view s_NameKey = "\"ItemName\":\"";
    constexpr std::string_view s_IdKey = "\",\"RepositoryId\":\"";
    std::vector<std::pair<std::string, std::string>> s_Names;

    for (size_t s_At = p_Json.find(s_NameKey); s_At != std::string_view::npos;
         s_At = p_Json.find(s_NameKey, s_At + 1)) {
        // Up to the id key rather than the next quote: some names hold unescaped quotes.
        const size_t s_NameStart = s_At + s_NameKey.size();
        const size_t s_IdAt = p_Json.find(s_IdKey, s_NameStart);

        if (s_IdAt == std::string_view::npos)
            break;

        const std::string_view s_Name = p_Json.substr(s_NameStart, s_IdAt - s_NameStart);
        const size_t s_IdStart = s_IdAt + s_IdKey.size();
        const size_t s_IdEnd = p_Json.find('"', s_IdStart);

        if (s_Name.empty() || s_Name.find("\"ItemName\"") != std::string_view::npos ||
            s_IdEnd == std::string_view::npos)
            continue;

        const std::string_view s_Id = p_Json.substr(s_IdStart, s_IdEnd - s_IdStart);

        if (ParseGuid(s_Id))
            s_Names.emplace_back(std::string(s_Id), std::string(s_Name));
    }

    return s_Names;
}

bool ItemNameEvent(std::string_view p_EventName) {
    return p_EventName.find("Item") != std::string_view::npos ||
           p_EventName.find("Inventory") != std::string_view::npos;
}

void ItemLog::LearnNames(std::string_view p_Json) {
    for (auto& [s_Id, s_Name] : ItemNamesIn(p_Json)) {
        if (m_Names.size() < kMaxNames || m_Names.contains(s_Id))
            m_Names[std::move(s_Id)] = std::move(s_Name);
    }
}

std::vector<std::string> ItemLog::OnLoaded(std::string_view p_Source, std::string_view p_Json) {
    std::vector<std::string> s_Lines;

    for (ItemList& s_List : ItemLists(p_Json)) {
        s_Lines.push_back(
            std::format("tools: {} holds {} with {}: {}", p_Source, s_List.key, s_List.ids.size(), Named(s_List.ids)));
        m_Known[s_List.key] = {std::move(s_List.ids), std::string(p_Source)};
    }

    return s_Lines;
}

std::vector<std::string> ItemLog::OnSaved(std::string_view p_Source, std::string_view p_Json) {
    std::vector<std::string> s_Lines;

    for (ItemList& s_List : ItemLists(p_Json)) {
        const auto s_Known = m_Known.find(s_List.key);

        if (s_Known == m_Known.end())
            s_Lines.push_back(std::format("tools: {} saved {} with {}: {}", p_Source, s_List.key, s_List.ids.size(),
                                          Named(s_List.ids)));
        else
            s_Lines.push_back(std::format("tools: {} saved {} with {} ({} at {}): {}", p_Source, s_List.key,
                                          s_List.ids.size(), s_Known->second.ids.size(), s_Known->second.source,
                                          Change(s_Known->second.ids, s_List.ids)));

        m_Known[s_List.key] = {std::move(s_List.ids), std::string(p_Source)};
    }

    return s_Lines;
}

std::optional<std::string> ItemLog::OnSafehouseListed(const std::vector<std::string>& p_Ids) {
    std::optional<std::string> s_Line;

    if (!m_SafehouseListed)
        s_Line = std::format("tools: safehouse \"Transient items\" lists {}: {}", p_Ids.size(), Named(p_Ids));
    else if (*m_SafehouseListed != p_Ids)
        s_Line = std::format("tools: safehouse \"Transient items\" now lists {}: {}", p_Ids.size(),
                             Change(*m_SafehouseListed, p_Ids));

    m_SafehouseListed = p_Ids;
    return s_Line;
}

void ItemLog::OnSceneLoad() {
    m_SafehouseListed.reset();
}

std::string ItemLog::Named(const std::vector<std::string>& p_Ids) const {
    if (p_Ids.empty())
        return "none";

    std::string s_Text;

    for (size_t i = 0; i < p_Ids.size() && i < kMaxLoggedItems; ++i) {
        const auto s_Name = m_Names.find(p_Ids[i]);
        s_Text += i ? ", " : "";
        s_Text += s_Name == m_Names.end() ? p_Ids[i] : std::format("{} ({})", s_Name->second, p_Ids[i]);
    }

    if (p_Ids.size() > kMaxLoggedItems)
        s_Text += std::format(" (+{} more)", p_Ids.size() - kMaxLoggedItems);

    return s_Text;
}

std::string ItemLog::Change(const std::vector<std::string>& p_Before, const std::vector<std::string>& p_After) const {
    // As multisets: ToolsToRestore(a, b, {}) is what a has that b lacks.
    const std::vector<std::string> s_Removed = ToolsToRestore(p_Before, p_After, {});
    const std::vector<std::string> s_Added = ToolsToRestore(p_After, p_Before, {});

    if (s_Removed.empty() && s_Added.empty())
        return "unchanged";

    return std::format("removed {}; added {}", Named(s_Removed), Named(s_Added));
}

} // namespace np
