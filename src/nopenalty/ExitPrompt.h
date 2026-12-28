#pragma once

#include "Territory.h"

#include <cstdint>
#include <optional>
#include <string_view>

namespace np {

// The pause menu's Exit to Main Menu and Quit Game confirmations in a Freelancer mission, reworded to say what leaving
// costs with the penalty-free exit on.

// The game's UI text IDs of the two messages. Exit to Safehouse's confirmation (SafehouseExit.h) uses the first too.
inline constexpr uint32_t kExitToMenuPromptId = 0x35692AC5;
inline constexpr uint32_t kQuitGamePromptId = 0xD7DFF9CA;

constexpr bool IsExitPrompt(uint32_t p_TextId) {
    return p_TextId == kExitToMenuPromptId || p_TextId == kQuitGamePromptId;
}

// The message to show in place of p_Original, the game's own text for p_TextId; empty to keep the game's. Only the
// English texts are replaced, so other languages (and a message the game has since reworded) stay as they are.
constexpr std::optional<std::string_view> ExitPromptText(uint32_t p_TextId, std::string_view p_Original,
                                                         bool p_Showdown, AlertedAtStart p_Alerted) {
    const bool s_Alerted = p_Alerted == AlertedAtStart::Yes;

    if (p_TextId == kExitToMenuPromptId && p_Original.starts_with("Are you sure you want to abort the mission?")) {
        if (p_Showdown)
            return "This is a showdown. If you exit the mission now, your campaign will fail. Are you sure you want "
                   "to exit?";

        if (s_Alerted)
            return "Are you sure you want to exit the mission? You will keep your merces and gear, but exiting an "
                   "alerted mission comes with a small risk of losing the campaign.";

        return "Are you sure you want to exit the mission? You will keep your merces and gear.";
    }

    if (p_TextId == kQuitGamePromptId &&
        p_Original.starts_with("WARNING: If you quit now, you will fail the mission.")) {
        if (p_Showdown)
            return "This is a showdown. If you quit the game now, your campaign will fail. Are you sure you want to "
                   "quit?";

        if (s_Alerted)
            return "Are you sure you want to quit the game? You will keep your merces and gear, but quitting an "
                   "alerted mission comes with a small risk of losing the campaign.";

        return "Are you sure you want to quit the game? You will keep your merces and gear.";
    }

    return std::nullopt;
}

} // namespace np
