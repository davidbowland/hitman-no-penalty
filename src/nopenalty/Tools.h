#pragma once

#include "EntityIds.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The Freelancer tools safety net. The exit guard blocks the alerted
// failure's "Transient items" Clear (BlockPair::TransientClear); as a backstop,
// ToolSnapshot records the mission's tool list as its scene loaded it, the
// exit's CpdSet is compared with it, and whatever the save dropped is pushed
// back in the next safehouse visit with the list's PushRepositoryId.
// kTransientItemsList (EntityIds.h) is that list, present in missions and in
// the safehouse.
namespace np {

// The string items of the array value of p_Key (exactly that key) in compact
// single-line JSON such as a CpdSet's ("TransientItems":["id",...]; no
// unescaping); nullopt when the key is missing or its value is not a
// well-formed array of strings.
std::optional<std::vector<std::string>> JsonStringArray(std::string_view p_Json, std::string_view p_Key);

// The tools to push back: p_Departure minus p_Saved minus p_Taken, counted
// per id, in departure order.
std::vector<std::string> ToolsToRestore(const std::vector<std::string>& p_Departure,
                                        const std::vector<std::string>& p_Saved,
                                        const std::vector<std::string>& p_Taken);

// The mission's tool list as its scene loaded it (the first "Transient items"
// OnRepositoryId iteration after the load, up to OnDone), plus the ids a mod
// removed afterwards through the SDK (e.g. FreelancerRandomizer handing a tool
// to 47). Not thread-safe; the caller holds the tools mutex.
class ToolSnapshot {
public:
    void OnMissionLoad();
    void OnListed(std::string p_Id);
    void OnListDone();
    void OnTaken(std::string p_Id);

    bool Complete() const { return m_Complete; }
    const std::vector<std::string>& Listed() const { return m_Listed; }
    const std::vector<std::string>& Taken() const { return m_Taken; }

private:
    std::vector<std::string> m_Listed;
    std::vector<std::string> m_Taken;
    bool m_Complete = false;
};

} // namespace np
