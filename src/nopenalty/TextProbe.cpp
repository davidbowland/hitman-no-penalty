// Temporary test build only, not for release: finds the text IDs of the exit and abort confirmations. Logs each text
// ID the game looks up (once per session), logs every lookup of a confirmation, and puts a marker in front of the
// confirmation's text to show that a replacement reaches the screen.
#include "NoPenalty.h"

#include "NoPenaltyInternal.h"
#include "Text.h"

#include <Glacier/ZString.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_set>

using np::Log;
using namespace npglue;

namespace {

constexpr size_t kMaxTextChars = 600;
constexpr size_t kMaxTextIds = 20'000;     // per session
constexpr uint32_t kMaxConfirmLines = 500; // per session
// In lower case; both confirmations' messages start with it.
constexpr std::string_view kConfirmText = "are you sure you want to abort";
constexpr std::string_view kMarker = "[NoPenalty test] ";

std::mutex g_SeenMutex;
std::unordered_set<int32_t> g_Seen;
std::atomic<uint32_t> g_ConfirmLines = 0;

bool FirstLookup(int32_t p_Hash) {
    std::lock_guard s_Lock(g_SeenMutex);
    return g_Seen.size() < kMaxTextIds && g_Seen.insert(p_Hash).second;
}

} // namespace

DEFINE_PLUGIN_DETOUR(NoPenalty, bool, ZUIText_TryGetTextFromNameHash, ZUIText* th, int32 nNameHash, ZString& sResult,
                     int32_t& outMarkupResult) {
    bool s_Replaced = false;

    GuardedHook("text hook", [&] {
        ZString s_Original;
        int32_t s_Markup = 0;
        const bool s_Found = p_Hook->CallOriginal(th, nNameHash, s_Original, s_Markup);
        const std::string_view s_Text = s_Original.ToStringView();
        const auto s_Id = static_cast<uint32_t>(nNameHash);

        if (FirstLookup(nNameHash))
            LogTo(np::LogTopic::Exit, "text probe: {:08X} found {} markup {}: {}", s_Id, s_Found, s_Markup,
                  np::SingleLine(s_Text, kMaxTextChars));

        if (!s_Found || np::ToLower(s_Text).find(kConfirmText) == std::string::npos)
            return;

        if (g_ConfirmLines.fetch_add(1) < kMaxConfirmLines)
            Log("text probe: CONFIRMATION {:08X} markup {}: {}", s_Id, s_Markup,
                np::SingleLine(s_Text, kMaxTextChars));

        sResult = ZString(std::string(kMarker) + std::string(s_Text));
        outMarkupResult = s_Markup;
        s_Replaced = true;
    });

    if (s_Replaced)
        return HookResult<bool>(HookAction::Return(), true);

    return HookResult<bool>(HookAction::Continue());
}
