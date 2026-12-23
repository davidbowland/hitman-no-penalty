#pragma once

#include <cstdint>
#include <string_view>

namespace np {

// The notice shown when NoPenalty restarts the mission: what caused it, then that it is restarting.

enum class RestartCause : uint8_t {
    Death,    // 47 died (auto_restart_on_death)
    Prestige, // a hardcore prestige objective failed (auto_restart_on_hardcore_prestige_fail)
};

constexpr std::string_view RestartNoticeTitle(RestartCause p_Cause) {
    return p_Cause == RestartCause::Death ? "47 died" : "Prestige objective failed";
}

inline constexpr std::string_view kRestartNoticeBody = "Restarting the mission.";

} // namespace np
