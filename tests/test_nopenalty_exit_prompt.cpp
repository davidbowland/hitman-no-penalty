#include "doctest.h"

#include "ExitPrompt.h"

#include <string>

namespace {

constexpr uint32_t kOtherTextId = 0xBB33E557;
constexpr std::string_view kExitOriginal =
    "Are you sure you want to abort the mission? This will fail the mission. <br>You lose any collected items and half "
    "of your merces. If the mission is in alerted state, you also lose the campaign!";
constexpr std::string_view kQuitOriginal = "WARNING: If you quit now, you will fail the mission.<br>You lose all your "
                                           "collected items and half of your merces. "
                                           "If the mission is in alerted state, you also lose the campaign.";

std::string Prompt(uint32_t p_Id, bool p_Showdown, np::AlertedAtStart p_Alerted) {
    const auto s_Text = np::ExitPromptText(p_Id, p_Id == np::kExitToMenuPromptId ? kExitOriginal : kQuitOriginal,
                                           p_Showdown, p_Alerted);
    REQUIRE(s_Text.has_value());
    return std::string(*s_Text);
}

bool Has(const std::string& p_Text, std::string_view p_Part) {
    return p_Text.find(p_Part) != std::string::npos;
}

} // namespace

TEST_CASE("exit prompt: only an alerted mission mentions the campaign risk") {
    for (const uint32_t s_Id : {np::kExitToMenuPromptId, np::kQuitGamePromptId}) {
        for (const auto s_Alerted : {np::AlertedAtStart::No, np::AlertedAtStart::Unknown}) {
            const std::string s_Text = Prompt(s_Id, false, s_Alerted);
            CHECK(Has(s_Text, "keep your merces and gear"));
            CHECK_FALSE(Has(s_Text, "campaign"));
        }

        const std::string s_Text = Prompt(s_Id, false, np::AlertedAtStart::Yes);
        CHECK(Has(s_Text, "keep your merces and gear"));
        CHECK(Has(s_Text, "risk of losing the campaign"));
    }
}

TEST_CASE("exit prompt: a showdown leads with the warning and never promises that anything is kept") {
    for (const uint32_t s_Id : {np::kExitToMenuPromptId, np::kQuitGamePromptId}) {
        for (const auto s_Alerted : {np::AlertedAtStart::No, np::AlertedAtStart::Yes, np::AlertedAtStart::Unknown}) {
            const std::string s_Text = Prompt(s_Id, true, s_Alerted);
            CHECK(s_Text.starts_with("This is a showdown."));
            CHECK(Has(s_Text, "your campaign will fail"));
            CHECK_FALSE(Has(s_Text, "keep"));
        }
    }
}

TEST_CASE("exit prompt: other texts and other languages keep the game's own") {
    const auto s_No = np::AlertedAtStart::No;
    CHECK_FALSE(np::ExitPromptText(np::kExitToMenuPromptId, "Mission wirklich abbrechen?", false, s_No).has_value());
    CHECK_FALSE(np::ExitPromptText(np::kQuitGamePromptId, "", false, s_No).has_value());
    CHECK_FALSE(np::ExitPromptText(kOtherTextId, kExitOriginal, false, s_No).has_value());
    CHECK_FALSE(np::IsExitPrompt(kOtherTextId));
}
