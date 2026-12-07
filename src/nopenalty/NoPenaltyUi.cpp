// The mod's menu entry and window (update, settings, logs, testing tools and details) and its on-screen notices.
#include "NoPenalty.h"

#include "NoPenaltyInternal.h"
#include "ModLog.h"
#include "NpLogTopics.h"
#include "WrappedText.h"

#include <IconsMaterialDesign.h>

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <exception>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using np::Log;
using np::LogError;
using namespace npglue;

namespace {

// The on-screen notices (DrawNoticeCard): a dark card on the right of the screen with a colored bar down its
// left edge, a title in that color and a line of text.
constexpr ImU32 kCardBackground = IM_COL32(20, 22, 27, 230);
constexpr ImU32 kCardText = IM_COL32(236, 236, 236, 255);
constexpr ImU32 kAmber = IM_COL32(255, 191, 51, 255);
constexpr ImU32 kGreen = IM_COL32(92, 214, 122, 255);
// Sizes against the UI font, and the card's place as parts of the screen.
constexpr float kCardTitleScale = 1.4f;
constexpr float kCardBodyScale = 1.2f;
constexpr float kCardWidth = 0.22f;
constexpr float kCardRight = 0.0235f;
constexpr float kCardTop = 0.31f;

constexpr const char* kShowdownTitle = "Showdown";
constexpr const char* kShowdownBody =
    "Dying or exiting early results in a campaign loss. Restart from the pause menu still works.";

// The settings window's boxes (Callout): a colored bar on the left and a faint tint of the same color.
constexpr float kCalloutBar = 3.0f;
constexpr float kCalloutTint = 0.07f;
constexpr ImVec4 kAmberColor(1.00f, 0.75f, 0.20f, 1.00f);
constexpr ImVec4 kGreenColor(0.36f, 0.84f, 0.48f, 1.00f);

constexpr const char* kSdkReleases = "https://github.com/OrfeasZ/ZHMModSDK/releases";

// A setting row with no start-up status line.
const std::string kNoStatus;

// The mark beside a saved setting that takes effect at the next game start.
constexpr ImVec4 kPendingColor = kAmberColor;

// A notice card on the right of the screen, drawn over everything (no window, so nothing to click). The icon
// sits beside the title's first line; the title and text wrap to the card at spaces. An empty body draws a
// title-only card.
void DrawNoticeCard(ImU32 p_Tone, const char* p_Icon, std::string_view p_Title, std::string_view p_Body) {
    ImFont* s_Font = ImGui::GetFont();
    const float s_Base = ImGui::GetFontSize();
    const float s_TitleSize = std::round(s_Base * kCardTitleScale);
    const float s_BodySize = std::round(s_Base * kCardBodyScale);
    const ImGuiViewport* s_Viewport = ImGui::GetMainViewport();
    const float s_Margin = std::round(s_Viewport->Size.x * kCardRight);
    const float s_Width = std::round(
        std::min(std::max(s_Viewport->Size.x * kCardWidth, s_Base * 20.0f), s_Viewport->Size.x - 2.0f * s_Margin));
    const float s_PadX = std::round(s_TitleSize * 0.65f);
    const float s_PadY = std::round(s_TitleSize * 0.5f);
    const float s_Bar = std::max(3.0f, std::round(s_TitleSize * 0.2f));
    const float s_Gap = std::round(s_TitleSize * 0.3f);
    const float s_IconWidth = s_Font->CalcTextSizeA(s_TitleSize, FLT_MAX, 0.0f, p_Icon).x;
    const float s_TextWidth = std::max(s_Width - s_Bar - 2.0f * s_PadX, 1.0f);
    const float s_TitleWidth = std::max(s_TextWidth - s_IconWidth - s_Gap, 1.0f);
    // Broken at spaces only (np::WrapLinesForFont): AddText's own wrap width can split a word.
    const std::vector<std::string_view> s_TitleLines = np::WrapLinesForFont(s_Font, s_TitleSize, p_Title, s_TitleWidth);
    std::vector<std::string_view> s_BodyLines;

    if (!p_Body.empty())
        s_BodyLines = np::WrapLinesForFont(s_Font, s_BodySize, p_Body, s_TextWidth);

    const float s_TitleHeight = s_TitleSize * static_cast<float>(s_TitleLines.size());
    const float s_BodyHeight = s_BodySize * static_cast<float>(s_BodyLines.size());
    const float s_Between = s_BodyLines.empty() ? 0.0f : std::round(s_BodySize * 0.3f);

    const ImVec2 s_Min(std::round(s_Viewport->Pos.x + s_Viewport->Size.x - s_Margin - s_Width),
                       std::round(s_Viewport->Pos.y + s_Viewport->Size.y * kCardTop));
    const ImVec2 s_Max(s_Min.x + s_Width,
                       std::round(s_Min.y + 2.0f * s_PadY + s_TitleHeight + s_Between + s_BodyHeight));
    const float s_Rounding = std::round(s_Base * 0.2f);
    ImDrawList* s_DrawList = ImGui::GetForegroundDrawList();

    s_DrawList->AddRectFilled(s_Min, s_Max, kCardBackground, s_Rounding);
    s_DrawList->AddRectFilled(s_Min, ImVec2(s_Min.x + s_Bar, s_Max.y), p_Tone, s_Rounding,
                              ImDrawFlags_RoundCornersLeft);

    const float s_TextX = s_Min.x + s_Bar + s_PadX;
    const float s_TitleY = s_Min.y + s_PadY;
    s_DrawList->AddText(s_Font, s_TitleSize, ImVec2(s_TextX, s_TitleY), p_Tone, p_Icon);
    np::AddTextLines(s_DrawList, s_Font, s_TitleSize, ImVec2(s_TextX + s_IconWidth + s_Gap, s_TitleY), p_Tone,
                     s_TitleLines);
    np::AddTextLines(s_DrawList, s_Font, s_BodySize, ImVec2(s_TextX, s_TitleY + s_TitleHeight + s_Between), kCardText,
                     s_BodyLines);
}

// A box with a p_Color bar down its left edge and a faint tint of it, around what p_Draw draws. p_Draw gets the
// width its text wraps to.
template <class F>
void Callout(const ImVec4& p_Color, F&& p_Draw) {
    const ImGuiStyle& s_Style = ImGui::GetStyle();
    ImDrawList* s_DrawList = ImGui::GetWindowDrawList();
    const ImVec2 s_Start = ImGui::GetCursorScreenPos();
    const float s_Width = ImGui::GetContentRegionAvail().x;
    const float s_PadX = s_Style.FramePadding.x + kCalloutBar;
    const float s_PadY = s_Style.FramePadding.y;

    // The content first (channel 1), then the box behind it (channel 0) once its height is known.
    s_DrawList->ChannelsSplit(2);
    s_DrawList->ChannelsSetCurrent(1);
    ImGui::Dummy(ImVec2(0.0f, s_PadY));
    ImGui::Indent(s_PadX);
    ImGui::BeginGroup();
    p_Draw(std::max(s_Width - 2.0f * s_PadX, 1.0f));
    ImGui::EndGroup();
    ImGui::Unindent(s_PadX);
    const float s_Bottom = ImGui::GetItemRectMax().y + s_PadY;
    ImGui::Dummy(ImVec2(0.0f, s_PadY));

    s_DrawList->ChannelsSetCurrent(0);
    const ImVec2 s_End(s_Start.x + s_Width, s_Bottom);
    ImVec4 s_Tint = p_Color;
    s_Tint.w = kCalloutTint;
    s_DrawList->AddRectFilled(s_Start, s_End, ImGui::GetColorU32(s_Tint));
    s_DrawList->AddRectFilled(s_Start, ImVec2(s_Start.x + kCalloutBar, s_End.y), ImGui::GetColorU32(p_Color));
    s_DrawList->ChannelsMerge();
}

// An icon and a heading in p_Color, wrapped to p_Width.
void CalloutHeading(const ImVec4& p_Color, const char* p_Icon, std::string_view p_Text, float p_Width) {
    ImGui::TextColored(p_Color, "%s", p_Icon);
    const float s_Used = ImGui::GetItemRectSize().x + ImGui::GetStyle().ItemSpacing.x;
    ImGui::SameLine();
    np::WrappedText(p_Text, std::max(p_Width - s_Used, 1.0f), &p_Color);
}

std::string Megabytes(uint64_t p_Bytes) {
    return fmt::format("{:.1f} MB", static_cast<double>(p_Bytes) / (1024.0 * 1024.0));
}

} // namespace

// Rows are drawn in this order, so each heading's rows stay together.
const std::array<NoPenalty::NpSetting, 17> NoPenalty::kNpSettings {{
    // The Updates section's: the top of Settings, with no heading.
    {"check_for_updates",
     nullptr,
     "Check for updates",
     "Each time the game starts (and when you turn this on), NoPenalty asks GitHub whether a newer version is out. "
     "If one is, it tells you on your first safehouse visit and at the top of this window, where you can install "
     "it. Nothing is downloaded unless you choose to update or turn on \"Install updates automatically\".",
     true,
     true,
     13,
     &NoPenalty::m_CheckForUpdates,
     {},
     NpSection::Updates},
    {"update_channel",
     nullptr,
     "Update channel",
     "Stable: only full releases, which have had time to be tested. Beta: every change as soon as it's made, for "
     "fixes and features sooner, with a little more risk.",
     false,
     true,
     14,
     nullptr,
     {},
     NpSection::Updates,
     "check_for_updates",
     np::kUpdateChannels,
     &NoPenalty::m_UpdateChannel},
    {"auto_update",
     nullptr,
     "Install updates automatically",
     "When the game starts and a newer version is out, NoPenalty downloads and installs it. The new version runs "
     "from the next time you start the game. Turning this on installs an update that's waiting.",
     false,
     true,
     15,
     &NoPenalty::m_AutoUpdate,
     {},
     NpSection::Updates,
     "check_for_updates"},
    {"freelancer_straight_to_safehouse", "Main menu", "Freelancer goes straight to the safehouse",
     "Choosing Freelancer on the main menu takes you straight to the safehouse, without the Freelancer page (the "
     "planning screen shows for a moment and starts by itself). Freelancer under Game Modes still opens the "
     "Freelancer page, with its challenges and mastery.",
     true, false, 1, &NoPenalty::m_QuickStart},
    // As the game's pause menu lists them: Restart above Exit.
    {"pause_restart", "Pause menu", "Show Restart",
     "Adds the main game's Restart to the pause menu in Freelancer missions. It restarts the mission with no "
     "penalty, and you keep the gear you carried in.",
     true, false, 0, &NoPenalty::m_PauseRestart},
    {"auto_arm_exit", "Pause menu", "Exit is penalty-free",
     "Choosing Exit in a Freelancer mission's pause menu leaves without the usual penalty. You keep your merces "
     "and the gear you carried. A regular mission you leave this way stays playable: on your next safehouse visit "
     "it is no longer marked as failed, it doesn't count as a failure, and you can play it again. That visit, the "
     "game can't alert another of your missions or fail the campaign over this exit. If this mission's location "
     "was alerted, it is taken off alert. Diana doesn't comment on the failure. The protection lasts for that one "
     "safehouse visit. If you quit the game before it saves (it saves when you leave for a mission), the "
     "protection carries over to your next game start. If a death ever triggers the same exit, that death is "
     "penalty-free too. Warning: on an alerted mission, if taking the location off alert fails, the failure can "
     "still end the whole campaign. Doesn't work in showdowns. Turned off, Exit works as in the base game.",
     true, true, 2, &NoPenalty::m_AutoArmExit},
    {"keep_tools_on_hardcore_toggle", "Hardcore", "Keep your tools when you switch",
     "Turning hardcore on or off at the safehouse no longer takes away your Freelancer tools. Aborting a campaign "
     "still does, unless \"Keep tools and merces when aborting\" is on.",
     true, true, 3, &NoPenalty::m_KeepToolsOnToggle},
    {"auto_restart_on_hardcore_prestige_fail", "Hardcore", "Restart when the prestige objective fails",
     "On hardcore, failing the prestige objective ends your campaign. With this on, the mission restarts instead, "
     "so you can try again. Normal campaigns are not affected. Doesn't work in showdowns.",
     true, true, 5, &NoPenalty::m_AutoRestartPrestige},
    {"auto_restart_on_death", "Mission", "Restart when 47 dies",
     "When 47 dies in a Freelancer mission, the mission restarts right away so you can try again, and you keep "
     "your gear and merces: the death doesn't count as a failure or use up a mission, and no other mission gets "
     "alerted. The failed mark the game saves is cleared on your next safehouse visit, where Diana doesn't "
     "comment on the failure and 47 doesn't wake up in the infirmary. It does nothing in the safehouse, or once "
     "you have chosen the penalty-free exit. Doesn't work in showdowns.",
     true, true, 6, &NoPenalty::m_AutoRestartDeath},
    {"showdown_reminder", "Mission", "Remind me at a showdown",
     "When a showdown mission starts, shows a reminder on the right of the screen for a few seconds: dying or "
     "exiting early results in a campaign loss.",
     true, true, 7, &NoPenalty::m_ShowdownReminder},
    {"keep_on_abort_campaign", "Campaign", "Keep tools and merces when aborting",
     "Aborting a Freelancer campaign at the safehouse no longer takes away your Freelancer tools or merces, so "
     "aborting is free. The campaign still ends, and you can start a new one.",
     true, true, 4, &NoPenalty::m_KeepOnAbort},
    // The log switches: np::LogTopicKey's keys (NpLogTopics.h). The Logs section's, in alphabetical order of label.
    {"log_quick_start", nullptr, "Log: Freelancer shortcut",
     "Writes how \"Freelancer goes straight to the safehouse\" was set up to the log file, for troubleshooting: "
     "the menu file it changes, where the game loads that file from, and whether the server sends its own copy.",
     true, true, 16, nullptr, np::LogTopic::QuickStart, NpSection::Logs},
    {"log_restart", nullptr, "Log: mission restarts",
     "Writes what happens when you use the pause menu's Restart, the restart after a failed "
     "hardcore prestige objective, or the restart when 47 dies to the log file, for troubleshooting.",
     true, true, 10, nullptr, np::LogTopic::Restart, NpSection::Logs},
    {"log_exit", nullptr, "Log: penalty-free exit",
     "Writes each step of the penalty-free exit to the log file, for troubleshooting: arming it, the penalties it "
     "stops, the protection on your next safehouse visit, the alert it clears and the tools it keeps.",
     true, true, 8, nullptr, np::LogTopic::Exit, NpSection::Logs},
    {"log_kept_items", nullptr, "Log: tools and merces kept",
     "Writes how the hardcore switch and Abort Campaign keep your tools and merces to the log file, for "
     "troubleshooting.",
     true, true, 9, nullptr, np::LogTopic::KeptItems, NpSection::Logs},
    // The Testing tools section's, in alphabetical order of label; their ini keys are log_* like the others.
    {"log_game_events", nullptr, "Record game events",
     "Writes the game signals, events, saves and menu pages NoPenalty watches to the log file. Most of the log's "
     "lines come from this.",
     false, true, 11, nullptr, np::LogTopic::GameEvents, NpSection::Testing},
    {"log_tools", nullptr, "Record your Freelancer tool lists",
     "Writes your Freelancer tool lists to the log file, for troubleshooting missing tools: as the server hands "
     "them to the game at start, what each save adds or removes, and what the safehouse holds. Tools are named "
     "once the game has named them in this session.",
     false, true, 12, nullptr, np::LogTopic::Tools, NpSection::Testing},
}};

void NoPenalty::OnDrawMenu() {
    if (ImGui::Button(ICON_MD_REPLAY " NoPenalty") && m_MenuButtonDebounce.Accept(ImGui::GetTime()))
        m_ShowWindow = !m_ShowWindow;
}

void NoPenalty::OnDrawUI(bool p_HasFocus) {
    CheckRestartWatchdog();
    CheckExitGuardTimers();
    CheckEndScreen();
    CheckUpdateNotice();
    DrawShowdownNotice();
    DrawUpdateNotice();

    if (!p_HasFocus || !m_ShowWindow)
        return;

    OverlaySnapshot s_Snapshot;
    {
        std::lock_guard s_Lock(m_SnapshotMutex);
        s_Snapshot = m_Snapshot;
    }

    // Without a size ImGui opens the window narrow and the wrapped text makes it
    // very tall; the minimum width also corrects a narrow size saved earlier.
    const ImVec2 s_Viewport = ImGui::GetMainViewport()->Size;
    ImGui::SetNextWindowSize(ImVec2(s_Viewport.x * 0.5f, s_Viewport.y * 0.8f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints(ImVec2(s_Viewport.x * 0.35f, 0.0f), s_Viewport);

    // Touch-friendly: drag the body to scroll, with a wide scrollbar (np::TouchScroll).
    if (m_Window.Begin(ICON_MD_REPLAY " NoPenalty###nopenalty", &m_ShowWindow)) {
        // No action buttons: the pause menu's Exit and Restart do the work.
        np::WrappedTextAvail("This mod is fan-made and not affiliated with or endorsed by IO Interactive. By using it, "
                             "you agree that you are doing so of your own free will and at your own risk.");
        ImGui::Spacing();
        // On the Steam Deck one tap reaches ImGui as two clicks a few milliseconds apart. A dropdown list open
        // last frame and closed now (by a choice, or a tap outside it): the rest of that tap must not reach the
        // row the list covered. Once per frame, before any section draws.
        if (m_ComboOpen && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup))
            m_SettingsGuard.Arm(ImGui::GetTime());

        m_ComboOpen = false;
        DrawUpdateSection();
        DrawSettingsSection();
        // A heading like Settings, over the folds most players never open.
        ImGui::SeparatorText("Advanced");
        np::WrappedTextAvail("For troubleshooting and testing: most players never need these.");
        DrawLogsSection();
        DrawTestingSection();
        DrawDetailsSection(s_Snapshot);
    }

    m_Window.End();
}

// Drawn whether or not the window is open.
void NoPenalty::DrawShowdownNotice() {
    if (!m_ShowdownReminder.load()) {
        m_ShowdownNotice.Hide();
        return;
    }

    if (m_ShowdownNotice.Visible(ImGui::GetTime()))
        DrawNoticeCard(kAmber, ICON_MD_WARNING, kShowdownTitle, kShowdownBody);
}

// The notice for the first safehouse visit of the session, picked once the updater has settled.
void NoPenalty::CheckUpdateNotice() {
    if (m_UpdateNoticePicked || !m_SafehousePlaying.load())
        return;

    const UpdateShared s_Update = UpdateSnapshot();
    const std::optional<np::UpdateNotice> s_Notice =
        np::PickUpdateNotice(s_Update.status, m_AutoUpdate.load(), m_JustUpdated);

    if (!s_Notice)
        return;

    m_UpdateNoticePicked = true;
    m_UpdateNoticeKind = *s_Notice;
    m_UpdateNoticeVersion = np::VersionText(
        *s_Notice == np::UpdateNotice::Updated || !s_Update.release ? m_Version : s_Update.release->version);

    if (*s_Notice == np::UpdateNotice::None)
        return;

    m_UpdateNotice.Post();

    // Announced once: the next session announces nothing for this version.
    // A failed save only means the notice may show again next session.
    if (*s_Notice == np::UpdateNotice::Updated) {
        try {
            SetSetting(kSettings, kLastVersionKey, np::VersionText(m_Version));
        }
        catch (const std::exception& e) {
            LogError("updates: couldn't save {}: {}", kLastVersionKey, e.what());
        }
        catch (...) {
            LogError("updates: couldn't save {}: unknown exception", kLastVersionKey);
        }
    }

    constexpr std::array<const char*, 5> kNames {"none", "update available", "installed, restart to use it", "updated",
                                                 "needs attention"};
    Log("updates: safehouse notice: {} ({})", kNames[static_cast<size_t>(*s_Notice)], // always: updates
        m_UpdateNoticeVersion);
}

void NoPenalty::DrawUpdateNotice() {
    if (!m_UpdateNotice.Visible(ImGui::GetTime()))
        return;

    const std::string& s_Version = m_UpdateNoticeVersion;

    switch (m_UpdateNoticeKind) {
        case np::UpdateNotice::Available:
            DrawNoticeCard(kAmber, ICON_MD_SYSTEM_UPDATE, fmt::format("NoPenalty {} is available", s_Version),
                           "Press ~ and open NoPenalty to update.");
            break;
        case np::UpdateNotice::Installed:
            DrawNoticeCard(kGreen, ICON_MD_RESTART_ALT, fmt::format("NoPenalty {} has been installed", s_Version),
                           "Restart the game to start using it.");
            break;
        case np::UpdateNotice::Updated:
            DrawNoticeCard(kGreen, ICON_MD_CHECK_CIRCLE, fmt::format("NoPenalty updated to {}", s_Version),
                           "Press ~ and open NoPenalty to see what's new.");
            break;
        case np::UpdateNotice::Attention:
            DrawNoticeCard(kAmber, ICON_MD_WARNING, "NoPenalty update needs your attention",
                           "Press ~ and open NoPenalty.");
            break;
        case np::UpdateNotice::None: break;
    }
}

// The box at the top of the window while there is an update to offer, under way, done or failed.
void NoPenalty::DrawUpdateSection() {
    const UpdateShared s_Update = UpdateSnapshot();
    const np::UpdateSection s_Section = np::PickUpdateSection(s_Update.status, m_JustUpdated);

    if (s_Section == np::UpdateSection::Hidden)
        return;

    const std::string s_Newest = s_Update.release ? np::VersionText(s_Update.release->version) : std::string();
    const std::string s_Current = np::VersionText(m_Version);
    const ImVec4 s_Disabled = ImGui::GetStyle().Colors[ImGuiCol_TextDisabled];
    const bool s_Good = s_Section == np::UpdateSection::Installed || s_Section == np::UpdateSection::JustUpdated;
    const ImVec4& s_Color = s_Good ? kGreenColor : kAmberColor;

    ImGui::PushID("np-update");
    Callout(s_Color, [&](float p_Width) {
        switch (s_Section) {
            case np::UpdateSection::Available:
                CalloutHeading(s_Color, ICON_MD_SYSTEM_UPDATE, "Update available", p_Width);
                np::WrappedText(
                    fmt::format("NoPenalty {} is out. You have {}.", s_Newest, np::VersionText(m_CheckVersion)),
                    p_Width);

                if (ImGui::Button(fmt::format(ICON_MD_DOWNLOAD " Update to {}", s_Newest).c_str()) &&
                    m_SettingsDebounce.Accept(ImGui::GetTime())) {
                    Log("updates: install {} chosen in the overlay", s_Newest); // always: updates
                    StartUpdateWork(true);
                }

                ImGui::SameLine();
                ImGui::AlignTextToFramePadding();

                if (ImGui::TextLink("What's new"))
                    OpenUrl(ReleaseUrl(s_Update.release->version));

                np::WrappedText("The game keeps running. The new version starts the next time you open the game.",
                                p_Width, &s_Disabled);
                break;

            case np::UpdateSection::Downloading: {
                const uint64_t s_Received = m_UpdateReceived.load();
                const uint64_t s_Total = std::max<uint64_t>(m_UpdateTotal.load(), 1);
                CalloutHeading(s_Color, ICON_MD_SYSTEM_UPDATE, "Updating", p_Width);
                np::WrappedText(fmt::format("Downloading NoPenalty {}...", s_Newest), p_Width);
                ImGui::ProgressBar(static_cast<float>(std::min(s_Received, s_Total)) / static_cast<float>(s_Total),
                                   ImVec2(p_Width, 0.0f),
                                   fmt::format("{} of {}", Megabytes(s_Received), Megabytes(s_Total)).c_str());
                break;
            }

            case np::UpdateSection::Installed:
                CalloutHeading(s_Color, ICON_MD_CHECK_CIRCLE, "Update installed", p_Width);
                np::WrappedText(
                    fmt::format("NoPenalty {} has been installed. Restart the game to start using it.", s_Newest),
                    p_Width);
                break;

            case np::UpdateSection::NeedsSdk:
                CalloutHeading(s_Color, ICON_MD_WARNING, "Update ZHMModSDK first", p_Width);
                np::WrappedText(fmt::format("NoPenalty {} needs ZHMModSDK {} or newer. You have {}.", s_Newest,
                                            np::VersionText(s_Update.release->minSdk),
                                            m_SdkVersion ? np::VersionText(*m_SdkVersion) : "an unknown version"),
                                p_Width);

                if (ImGui::Button(ICON_MD_OPEN_IN_NEW " ZHMModSDK releases") &&
                    m_SettingsDebounce.Accept(ImGui::GetTime()))
                    OpenUrl(kSdkReleases);

                np::WrappedText("github.com/OrfeasZ/ZHMModSDK/releases. After updating ZHMModSDK, restart the game and "
                                "come back here.",
                                p_Width, &s_Disabled);
                break;

            case np::UpdateSection::Failed:
                CalloutHeading(s_Color, ICON_MD_ERROR_OUTLINE, "Update failed", p_Width);
                np::WrappedText(s_Update.error, p_Width);

                // Not after a failure that left the DLL renamed: the message says how to put it back.
                if (!s_Update.dllMissing && ImGui::Button(ICON_MD_REFRESH " Try again") &&
                    m_SettingsDebounce.Accept(ImGui::GetTime())) {
                    Log("updates: install {} retried in the overlay", s_Newest); // always: updates
                    StartUpdateWork(true);
                }

                break;

            case np::UpdateSection::JustUpdated:
                CalloutHeading(s_Color, ICON_MD_CHECK_CIRCLE, fmt::format("Updated to {}", s_Current), p_Width);

                if (ImGui::TextLink(fmt::format("What's new in {}", s_Current).c_str()))
                    OpenUrl(ReleaseUrl(m_Version));

                break;

            case np::UpdateSection::Hidden: break;
        }
    });
    ImGui::PopID();
    ImGui::Spacing();
}

bool NoPenalty::Fold(const char* p_Label, bool& p_Open) {
    ImGui::SetNextItemOpen(p_Open);
    const bool s_Now = ImGui::CollapsingHeader(p_Label);

    if (s_Now != p_Open && m_FoldDebounce.Accept(ImGui::GetTime()))
        p_Open = s_Now;

    return p_Open;
}

// Checkboxes saved to nopenalty.ini at once. Live settings apply at once; the others (pause_restart,
// freelancer_straight_to_safehouse) at the next game start, since Init reads them before the package is built.
void NoPenalty::DrawSettingsSection() {
    // A heading, not a fold: this is the window's main content.
    ImGui::SeparatorText("Settings");
    np::WrappedTextAvail("Changes save at once. Tap " ICON_MD_HELP_OUTLINE " for what a setting does.");
    np::WrappedTextAvail(fmt::format("You're running NoPenalty {}.", np::VersionText(m_Version)),
                         &ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
    DrawSettingRows(NpSection::Updates);
    // A quiet amber box, so it doesn't read as more boilerplate.
    Callout(kAmberColor, [](float p_Width) {
        ImGui::TextColored(kAmberColor, ICON_MD_WARNING_AMBER);
        const float s_Used = ImGui::GetItemRectSize().x + ImGui::GetStyle().ItemSpacing.x;
        ImGui::SameLine();
        np::WrappedText("Showdowns: dying or exiting early results in a campaign loss.",
                        std::max(p_Width - s_Used, 1.0f));
    });
    DrawSettingRows(NpSection::Settings);
    ImGui::Spacing();
}

void NoPenalty::DrawLogsSection() {
    if (!Fold("Logs###np-logs", m_LogsOpen))
        return;

    np::WrappedTextAvail("These switches decide what goes into the log file, NoPenalty.log, next to the mod; they "
                         "change nothing in the game. A few essential lines are always written: the mod loading, the "
                         "settings it read, level loads, and errors.");
    DrawSettingRows(NpSection::Logs);
    ImGui::Spacing();
}

void NoPenalty::DrawTestingSection() {
    if (!Fold("Testing tools###np-testing", m_TestingOpen))
        return;

    np::WrappedTextAvail("For testing the mod. These record much more and can fill the log file, so leave them off "
                         "when you play.");
    DrawSettingRows(NpSection::Testing);
    ImGui::Spacing();
}

void NoPenalty::DrawSettingRows(NpSection p_Section) {
    const char* s_Group = nullptr;

    // Whether the two start-up settings took (set in Init), shown under their own rows.
    std::string s_PauseRestart;
    std::string s_QuickStart;

    if (p_Section == NpSection::Settings) {
        std::lock_guard s_Lock(m_SnapshotMutex);
        s_PauseRestart = m_Snapshot.pauseRestart;
        s_QuickStart = m_Snapshot.quickStart;
    }

    for (const NpSetting& s_Setting : kNpSettings) {
        if (s_Setting.section != p_Section)
            continue;

        if (s_Setting.group && (!s_Group || std::string_view(s_Group) != s_Setting.group)) {
            s_Group = s_Setting.group;
            ImGui::SeparatorText(s_Group);
        }

        const auto s_It = m_SettingValues.find(s_Setting.key);
        bool s_On = s_It != m_SettingValues.end() ? s_It->second : s_Setting.def;
        // What the running mod uses: live settings follow the checkbox, the others what was read at start.
        const bool s_Running = s_Setting.live || !s_Setting.value ? s_On : (this->*s_Setting.value).load();
        ImGui::PushID(s_Setting.key.data(), s_Setting.key.data() + s_Setting.key.size());

        // A setting that needs another switch sits indented under it, and is disabled while that switch is off.
        const auto s_ParentRow = std::ranges::find(kNpSettings, s_Setting.parent, &NpSetting::key);
        const NpSetting* s_Parent =
            s_Setting.parent.empty() || s_ParentRow == kNpSettings.end() ? nullptr : &*s_ParentRow;
        bool s_ParentOn = true;

        if (s_Parent) {
            const auto s_ParentIt = m_SettingValues.find(s_Parent->key);
            s_ParentOn = s_ParentIt != m_SettingValues.end() ? s_ParentIt->second : s_Parent->def;
            ImGui::Indent();
        }

        ImGui::BeginDisabled(!s_ParentOn);

        const ImGuiStyle& s_Style = ImGui::GetStyle();
        bool s_Hovered = false;

        if (!s_Setting.choices.empty()) {
            s_Hovered = DrawSettingChoice(s_Setting);
        }
        else {
            // The checkbox's own label when it fits on the line with the marks after it; otherwise a separate label,
            // wrapped at spaces, so it is never cut off.
            const float s_Marks =
                s_Style.ItemSpacing.x + ImGui::CalcTextSize(ICON_MD_HELP_OUTLINE).x +
                (s_Setting.live ? 0.0f : s_Style.ItemSpacing.x + ImGui::CalcTextSize(ICON_MD_RESTART_ALT " restart").x);
            const bool s_LabelFits = ImGui::GetFrameHeight() + s_Style.ItemInnerSpacing.x +
                                         ImGui::CalcTextSize(s_Setting.label).x + s_Marks <=
                                     ImGui::GetContentRegionAvail().x;
            bool s_Changed = ImGui::Checkbox(s_LabelFits ? s_Setting.label : "##value", &s_On);
            s_Hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal);

            if (!s_LabelFits) {
                ImGui::SameLine(0.0f, s_Style.ItemInnerSpacing.x);
                const float s_Room = std::max(ImGui::GetContentRegionAvail().x - s_Marks, ImGui::GetFontSize() * 6.0f);
                // Its lines are one item, so a tap on any of them counts.
                np::WrappedText(s_Setting.label, s_Room);
                s_Hovered = s_Hovered || ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal);

                // A tap on the label (pressed and released on it, no drag) toggles it, as the checkbox's own label
                // does.
                const ImGuiIO& s_Io = ImGui::GetIO();
                const ImVec2 s_Press = s_Io.MouseClickedPos[ImGuiMouseButton_Left];
                const ImVec2 s_Min = ImGui::GetItemRectMin();
                const ImVec2 s_Max = ImGui::GetItemRectMax();

                if (!s_Changed && ImGui::IsItemHovered() && ImGui::IsMouseReleased(ImGuiMouseButton_Left) &&
                    s_Io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] <=
                        s_Io.MouseDragThreshold * s_Io.MouseDragThreshold &&
                    s_Press.x >= s_Min.x && s_Press.y >= s_Min.y && s_Press.x <= s_Max.x && s_Press.y <= s_Max.y) {
                    s_On = !s_On;
                    s_Changed = true;
                }
            }

            if (s_Changed && !m_SettingsGuard.Blocked(ImGui::GetTime()) &&
                m_SettingsDebounce.Accept(ImGui::GetTime())) {
                SetSettingBool(kSettings, s_Setting.key, s_On);
                m_SettingValues[std::string(s_Setting.key)] = s_On;

                if (s_Setting.live && s_Setting.value)
                    (this->*s_Setting.value).store(s_On);

                if (s_Setting.topic)
                    np::SetLogTopicOn(*s_Setting.topic, s_On);

                // Turning an update setting on acts now rather than at the next game start: Install updates
                // automatically installs a waiting update (if Check for updates is on), and Check for updates checks.
                const np::UpdateStatus s_UpdateStatus = UpdateSnapshot().status;

                if (s_On && s_Setting.value == &NoPenalty::m_AutoUpdate && m_CheckForUpdates.load() &&
                    s_UpdateStatus == np::UpdateStatus::Available) {
                    if (StartUpdateWork(true))
                        Log("updates: auto_update turned on; installing the waiting update"); // always: updates
                }
                else if (s_On && s_Setting.value == &NoPenalty::m_CheckForUpdates &&
                         s_UpdateStatus == np::UpdateStatus::Off) {
                    StartUpdateWork(false);
                }

                Log("settings: {} = {} (set in the overlay{})", s_Setting.key, s_On, // always: settings
                    s_Setting.live ? "" : "; applies at the next game start");
            }
        }

        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::TextDisabled(ICON_MD_HELP_OUTLINE);

        if (s_Hovered || ImGui::IsItemHovered()) {
            ImGui::BeginTooltip();
            // Wrapped at spaces only (np::WrappedText), never inside a word.
            const float s_Width = np::WrapWidthTo(ImGui::GetFontSize() * 28.0f);
            np::WrappedText(s_Setting.label, s_Width);
            ImGui::Separator();
            np::WrappedText(s_Setting.help, s_Width);

            if (s_Parent)
                np::WrappedText(fmt::format("Only with \"{}\" on.", s_Parent->label), s_Width);

            if (!s_Setting.choices.empty())
                np::WrappedText(fmt::format("Default: {}", s_Setting.choices[0].label), s_Width);
            else
                np::WrappedText(s_Setting.def ? "Default: on" : "Default: off", s_Width);

            np::WrappedText(s_Setting.live ? "A change takes effect at once."
                                           : "A change takes effect after restarting the game.",
                            s_Width);
            np::WrappedTextDisabled(fmt::format("Settings file key: {}", s_Setting.key), s_Width);
            ImGui::EndTooltip();
        }

        if (!s_Setting.live && s_On != s_Running) {
            ImGui::SameLine();
            ImGui::TextColored(kPendingColor, ICON_MD_RESTART_ALT " restart");

            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Saved; the mod uses it after restarting the game.");
        }

        // The start-up status under the label, while the setting is on and in use (a pending change shows the
        // restart mark instead).
        const std::string& s_Took = s_Setting.key == "pause_restart"                      ? s_PauseRestart
                                    : s_Setting.key == "freelancer_straight_to_safehouse" ? s_QuickStart
                                                                                          : kNoStatus;

        if (s_On && s_Running && !s_Took.empty()) {
            const float s_Indent = ImGui::GetFrameHeight() + s_Style.ItemInnerSpacing.x;
            ImGui::Indent(s_Indent);
            np::WrappedTextAvail(s_Took, &s_Style.Colors[ImGuiCol_TextDisabled]);
            ImGui::Unindent(s_Indent);
        }

        if (s_Parent)
            ImGui::Unindent();

        ImGui::PopID();
    }
}

bool NoPenalty::DrawSettingChoice(const NpSetting& p_Setting) {
    const ImGuiStyle& s_Style = ImGui::GetStyle();
    const std::span<const np::SettingChoice> s_Choices = p_Setting.choices;
    const size_t s_Stored = p_Setting.choice ? (this->*p_Setting.choice).load() : 0;
    const size_t s_Current = s_Stored < s_Choices.size() ? s_Stored : 0;

    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(p_Setting.label);
    bool s_Hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal);
    ImGui::SameLine();

    // As wide as the widest choice, with the frame's padding and the arrow.
    float s_Widest = 0.0f;

    for (const np::SettingChoice& s_Choice : s_Choices)
        s_Widest = std::max(s_Widest, ImGui::CalcTextSize(s_Choice.label).x);

    ImGui::SetNextItemWidth(s_Widest + 2.0f * s_Style.FramePadding.x + ImGui::GetFrameHeight());

    const bool s_Open = ImGui::BeginCombo("##value", s_Choices[s_Current].label);
    // The tooltip shows over the closed box too, as it does over a checkbox.
    s_Hovered = s_Hovered || (!s_Open && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal));

    if (!s_Open)
        return s_Hovered;

    m_ComboOpen = true;
    std::optional<size_t> s_Chosen;

    for (size_t i = 0; i < s_Choices.size(); ++i) {
        const bool s_Selected = i == s_Current;

        // The list closes over the rows below it: they ignore the rest of the tap.
        if (ImGui::Selectable(s_Choices[i].label, s_Selected)) {
            m_SettingsGuard.Arm(ImGui::GetTime());

            if (!s_Selected)
                s_Chosen = i;
        }

        if (s_Selected)
            ImGui::SetItemDefaultFocus();
    }

    ImGui::EndCombo();

    if (!s_Chosen)
        return s_Hovered;

    SetSetting(kSettings, p_Setting.key, s_Choices[*s_Chosen].value);

    const bool s_Channel = p_Setting.choice == &NoPenalty::m_UpdateChannel;
    np::UpdateStatus s_Status = np::UpdateStatus::Off;
    bool s_DllMissing = false;

    // The channel is stored and the status read under the lock the update worker decides under (StartUpdateWork),
    // so either this sees the worker done and starts a check, or the worker sees the new channel and checks it.
    if (s_Channel) {
        std::lock_guard s_Lock(m_UpdateMutex);
        m_UpdateChannel.store(static_cast<uint8_t>(*s_Chosen));
        s_Status = m_Update.status;
        s_DllMissing = m_Update.dllMissing;
    }
    else if (p_Setting.choice) {
        (this->*p_Setting.choice).store(static_cast<uint8_t>(*s_Chosen));
    }

    Log("settings: {} = {} (set in the overlay)", p_Setting.key, s_Choices[*s_Chosen].value); // always: settings

    // A new channel is checked now, as turning on Check for updates does, unless the updater is busy or showing
    // something the check would replace (a download, the restart prompt, the steps to put the DLL back).
    if (s_Channel && m_CheckForUpdates.load()) {
        if (np::ChannelChangeChecksNow(s_Status, s_DllMissing)) {
            if (StartUpdateWork(false))
                Log("updates: {} changed; checking again", p_Setting.key); // always: updates
            else
                Log("updates: {} changed; the finishing check or failed install switches to it", // always: updates
                    p_Setting.key);
        }
        else if (s_Status == np::UpdateStatus::Checking)
            Log("updates: {} changed; the running check switches to it", p_Setting.key); // always: updates
        else if (s_Status == np::UpdateStatus::Downloading)
            Log("updates: {} changed; checked if this install fails, else at the next game start", // always: updates
                p_Setting.key);
        else
            Log("updates: {} changed; applies at the next check", p_Setting.key); // always: updates
    }

    return s_Hovered;
}

void NoPenalty::DrawDetailsSection(const OverlaySnapshot& p_Snapshot) {
    if (!Fold("Details###np-details", m_DetailsOpen))
        return;

    const uint64_t s_Events = m_Probe.pinEvents.load(std::memory_order_relaxed);
    const uint64_t s_Lines = std::min(m_Probe.pinLines.load(std::memory_order_relaxed), kMaxPinLines);

    np::WrappedTextAvail(fmt::format("Level: {}", p_Snapshot.scene.empty() ? "(none yet)" : p_Snapshot.scene));
    np::WrappedTextAvail(p_Snapshot.isMission ? "Freelancer mission: yes" : "Freelancer mission: no");

    if (np::LogTopicOn(np::LogTopic::GameEvents))
        np::WrappedTextAvail(
            fmt::format("Game events watched: {} ({} written to the log file; at most {} of each kind, {} in all)",
                        s_Events, s_Lines, kMaxLinesPerPin, kMaxPinLines));
    else
        np::WrappedTextAvail(fmt::format(
            "Game events watched: {} (not written to the log file: \"Record game events\" is off)", s_Events));

    np::WrappedTextAvail(fmt::format("This level so far: {} menu pages shown, {} menu choices, {} exits seen",
                                     m_Probe.sceneExpands.load(std::memory_order_relaxed),
                                     m_Probe.sceneActions.load(std::memory_order_relaxed),
                                     m_Probe.sceneExitPins.load(std::memory_order_relaxed)));
    np::WrappedTextAvail(
        "NoPenalty writes the details to NoPenalty.log. Watching changes nothing in the game; only the "
        "penalty-free exit stops a penalty.");
}
