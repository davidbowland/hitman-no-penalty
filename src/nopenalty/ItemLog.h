#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Log only: the Freelancer item lists (TransientItems, InventoryItems, PersistentItems) as the
// server hands them to the game at start, as each save (CpdSet) changes them, and as the safehouse's
// "Transient items" list iterates them, with item names where a game event named them this session. Lines
// go to the log_tools topic (np::LogTopic::Tools). Not thread-safe; the caller holds a mutex.
namespace np {

// The most items a line names; the rest are counted.
inline constexpr size_t kMaxLoggedItems = 200;

struct ItemList {
    std::string key;
    std::vector<std::string> ids;
};

// The save's item lists in p_Json (TransientItems, InventoryItems, PersistentItems), in order (repeats kept);
// other keys and arrays of anything but strings are skipped.
std::vector<ItemList> ItemLists(std::string_view p_Json);

// (repository id, name) pairs an event names as "ItemName":"<name>","RepositoryId":"<id>".
std::vector<std::pair<std::string, std::string>> ItemNamesIn(std::string_view p_Json);

// Whether an event of this name may name items (so its JSON is read for ItemNamesIn).
bool ItemNameEvent(std::string_view p_EventName);

class ItemLog {
public:
    void LearnNames(std::string_view p_Json);
    // A server response: each list in full; they become the lists the next save is compared with.
    std::vector<std::string> OnLoaded(std::string_view p_Source, std::string_view p_Json);
    // A save: each list's change since the last known one (in full when there is none).
    std::vector<std::string> OnSaved(std::string_view p_Source, std::string_view p_Json);
    // A complete iteration of the safehouse's "Transient items": in full the first time in a scene, then
    // only when it changed.
    std::optional<std::string> OnSafehouseListed(const std::vector<std::string>& p_Ids);
    void OnSceneLoad();

private:
    struct Known {
        std::vector<std::string> ids;
        std::string source;
    };

    std::string Named(const std::vector<std::string>& p_Ids) const;
    std::string Change(const std::vector<std::string>& p_Before, const std::vector<std::string>& p_After) const;

    std::map<std::string, std::string, std::less<>> m_Names;
    std::map<std::string, Known, std::less<>> m_Known;
    std::optional<std::vector<std::string>> m_SafehouseListed;
};

} // namespace np
