#pragma once

// NoPenalty's retired [settings] keys, which an ini written by an older version may still have. Each one found
// is logged once at load and otherwise never read; the SDK cannot remove a key, so it stays in nopenalty.ini.

#include <array>
#include <string_view>

namespace np {

struct RetiredSetting {
    std::string_view key;
    std::string_view why; // for the log line, plain
};

inline constexpr std::array<RetiredSetting, 5> kRetiredSettings {{
    {"probe_perfect_run", "the Perfect Run probe was removed"},
    {"keep_rank_on_abort_campaign", "Abort Campaign does not touch the player rank"},
    {"keep_exited_mission_playable",
     "a regular mission left with the penalty-free exit, or restarted after 47's death, always stays playable now"},
    {"dump_graphs", "the research dump of the game's penalty logic graphs was removed"},
    {"probe_hardcore_prestige",
     "the hardcore prestige research log was removed; the prestige restart's own lines are under log_restart"},
}};

constexpr bool IsRetiredSetting(std::string_view p_Key) {
    for (const RetiredSetting& s_Retired : kRetiredSettings) {
        if (s_Retired.key == p_Key)
            return true;
    }

    return false;
}

} // namespace np
