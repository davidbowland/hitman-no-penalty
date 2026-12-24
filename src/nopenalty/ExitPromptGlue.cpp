// The pause menu's exit confirmations (ExitPrompt.h): the game's text lookup, answered with the mod's wording.
#include "NoPenalty.h"

#include "ExitPrompt.h"
#include "NoPenaltyInternal.h"

#include <Glacier/ZString.h>

#include <string>

using namespace npglue;

// Runs for every UI text the game looks up; the pause menu looks its messages up again each time it opens.
DEFINE_PLUGIN_DETOUR(NoPenalty, bool, ZUIText_TryGetTextFromNameHash, ZUIText* th, int32 nNameHash, ZString& sResult,
                     int32_t& outMarkupResult) {
    const auto s_Id = static_cast<uint32_t>(nNameHash);

    if (!np::IsExitPrompt(s_Id) || !m_AutoArmExit.load() || !m_MissionOrTeardown.load())
        return HookResult<bool>(HookAction::Continue());

    bool s_Replaced = false;

    GuardedHook("exit prompt hook", [&] {
        ZString s_Original;
        int32_t s_Markup = 0;

        if (!p_Hook->CallOriginal(th, nNameHash, s_Original, s_Markup))
            return;

        const auto s_Text = np::ExitPromptText(s_Id, s_Original.ToStringView(), m_Exit.missionHotTerritory.load() >= 0,
                                               m_ExitGuard.MissionAlertedAtStart());

        if (!s_Text)
            return;

        sResult = ZString(std::string(*s_Text));
        outMarkupResult = s_Markup;
        s_Replaced = true;
    });

    if (s_Replaced)
        return HookResult<bool>(HookAction::Return(), true);

    return HookResult<bool>(HookAction::Continue());
}
