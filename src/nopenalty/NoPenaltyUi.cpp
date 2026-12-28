// The mod's menu entry and window (update, settings, logs, testing tools and details) and its on-screen notices.
#include "NoPenalty.h"

#include "NoPenaltyInternal.h"
#include "ModLog.h"
#include "NoticeStrip.h"
#include "NpLogTopics.h"
#include "OverlayCallout.h"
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
using np::Callout;
using np::CalloutHeading;
using np::kAmberColor;
using np::kGreenColor;

namespace {

// The on-screen notices (DrawNoticeStrip).
constexpr ImU32 kStripBackground = IM_COL32(14, 18, 25, 237);
constexpr ImU32 kStripWhite = IM_COL32(255, 255, 255, 255);
constexpr ImU32 kStripIcon = IM_COL32(17, 17, 17, 255);
constexpr ImU32 kStripBody = IM_COL32(236, 236, 236, 255);

constexpr const char* kShowdownTitle = "Showdown";
constexpr const char* kShowdownBody =
    "Dying or exiting early fails the campaign and can cost merces and gear. Pause menu Restart still works.";

constexpr const char* kSdkReleases = "https://github.com/OrfeasZ/ZHMModSDK/releases";

// Under a Beta release that is downloading, or installed and waiting for a restart, when the player has picked Stable.
constexpr const char* kStableNext =
    "You picked Stable. If this version is newer than the stable one, the next game start goes back, and the stable "
    "version runs from the start after that.";
// Under an older stable release in the same states, when the player has picked Beta.
constexpr const char* kBetaNext = "You picked Beta. The next game start checks for the newest beta.";

// A setting row with no start-up status line.
const std::string kNoStatus;

// The mark beside a saved setting that takes effect at the next game start.
constexpr ImVec4 kPendingColor = kAmberColor;

// A notice on the right edge of the screen, drawn over everything (no window, so nothing to click): a dark strip with
// the icon in a white tile, the title over the body, both wrapped at spaces, and a barcode cut to p_Remaining, the
// part of the notice's time left (np::ScreenNotice::Remaining).
void DrawNoticeStrip(const char* p_Icon, std::string_view p_Title, std::string_view p_Body, float p_Remaining) {
    ImFont* s_Font = ImGui::GetFont();
    const float s_Base = ImGui::GetFontSize();
    const ImGuiViewport* s_Viewport = ImGui::GetMainViewport();
    const np::NoticeStripLayout s_Strip =
        np::LayoutNoticeStrip(s_Viewport->Pos.x, s_Viewport->Pos.y, s_Viewport->Size.x, s_Viewport->Size.y, s_Base);
    // Broken at spaces only (np::WrapLinesForFont): AddText's own wrap width can split a word.
    const std::vector<std::string_view> s_TitleLines =
        np::WrapLinesForFont(s_Font, s_Strip.titleSize, p_Title, s_Strip.textWidth);
    const std::vector<std::string_view> s_BodyLines =
        np::WrapLinesForFont(s_Font, s_Strip.bodySize, p_Body, s_Strip.textWidth);
    ImDrawList* s_DrawList = ImGui::GetForegroundDrawList();

    s_DrawList->AddRectFilled(
        ImVec2(s_Strip.x, s_Strip.y),
        ImVec2(s_Strip.x + s_Strip.width, np::NoticeStripBottom(s_Strip, s_TitleLines.size(), s_BodyLines.size())),
        kStripBackground);
    s_DrawList->AddRectFilled(ImVec2(s_Strip.tileX, s_Strip.tileY),
                              ImVec2(s_Strip.tileX + s_Strip.tileSize, s_Strip.tileY + s_Strip.tileSize), kStripWhite);

    const ImVec2 s_Icon = s_Font->CalcTextSizeA(s_Strip.iconSize, FLT_MAX, 0.0f, p_Icon);
    s_DrawList->AddText(s_Font, s_Strip.iconSize,
                        ImVec2(std::round(s_Strip.tileX + (s_Strip.tileSize - s_Icon.x) * 0.5f),
                               std::round(s_Strip.tileY + (s_Strip.tileSize - s_Icon.y) * 0.5f)),
                        kStripIcon, p_Icon);

    np::AddTextLines(s_DrawList, s_Font, s_Strip.titleSize, ImVec2(s_Strip.textX, s_Strip.textY), kStripWhite,
                     s_TitleLines);
    np::AddTextLines(s_DrawList, s_Font, s_Strip.bodySize,
                     ImVec2(s_Strip.textX, s_Strip.textY + s_Strip.titleSize * static_cast<float>(s_TitleLines.size()) +
                                               s_Strip.titleGap),
                     kStripBody, s_BodyLines);

    const float s_BarcodeY = np::NoticeBarcodeY(s_Strip, s_TitleLines.size(), s_BodyLines.size());

    for (const np::BarcodeBar& s_Bar : np::BarcodeBars(s_Strip.textWidth, std::round(s_Base / 12.0f), p_Remaining))
        s_DrawList->AddRectFilled(ImVec2(s_Strip.textX + s_Bar.x, s_BarcodeY),
                                  ImVec2(s_Strip.textX + s_Bar.x + s_Bar.width, s_BarcodeY + s_Strip.barcodeHeight),
                                  kStripWhite);
}

std::string Megabytes(uint64_t p_Bytes) {
    return fmt::format("{:.1f} MB", static_cast<double>(p_Bytes) / (1024.0 * 1024.0));
}

} // namespace

// Rows are drawn in this order, so each heading's rows stay together.
const std::array<NoPenalty::NpSetting, 18> NoPenalty::kNpSettings {{
    // The Updates section's: the top of Settings, with no heading.
    {"check_for_updates",
     nullptr,
     "Check for updates",
     "Each time the game starts (and when you turn this on), NoPenalty asks GitHub whether a newer version is out. "
     "If one is, it tells you on your first safehouse visit and at the top of this window, where you can install "
     "it. Nothing is downloaded unless you choose to update, turn on \"Install updates automatically\", or switch "
     "from Beta to Stable.",
     true,
     true,
     13,
     &NoPenalty::m_CheckForUpdates,
     {},
     NpSection::Updates},
    {"update_channel",
     nullptr,
     "Update channel",
     "Stable delivers full releases that have had time to be tested. Beta delivers every change as soon as it's "
     "made: fixes and features arrive sooner, with a little more risk. Switching from Beta to Stable downloads and "
     "installs the newest stable release if your version is newer. It runs from the next game start.",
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
     "Choosing Freelancer on the main menu loads the safehouse directly, skipping the Freelancer page. The "
     "planning screen flashes by on the way. To see your challenges and mastery, open Freelancer from Game Modes "
     "instead.",
     true, false, 1, &NoPenalty::m_QuickStart},
    // As the game's pause menu lists them: Restart, Exit to Safehouse, Exit to Main Menu.
    {"pause_restart", "Pause menu", "Show Restart",
     "Brings the main game's Restart to the pause menu in Freelancer missions. Restarting costs nothing, and you "
     "start over with the gear you brought. It works in showdowns.",
     true, false, 0, &NoPenalty::m_PauseRestart},
    {"exit_to_safehouse", "Pause menu", "Show Exit to Safehouse",
     "Adds Exit to Safehouse to the pause menu in Freelancer missions. It leaves the mission just as Exit to Main "
     "Menu does, with the same warning and the same effect on your merces and gear, then takes you to the safehouse. "
     "The main menu and planning screen flash by on the way.",
     true, false, 17, &NoPenalty::m_SafehouseExit},
    {"auto_arm_exit", "Pause menu", "Exit is penalty-free",
     "Leave a mission from the pause menu and you keep your merces and gear. The mission doesn't count as failed, "
     "so you can play it again, and no other mission goes on alert because you left.\n\n"
     "Some of this happens on your next safehouse visit, even if you quit the game in between. If you left an "
     "alerted mission, that visit also lifts the alert. In the rare case that it can't, you can still lose the "
     "campaign.\n\n"
     "Doesn't work in showdowns.",
     true, true, 2, &NoPenalty::m_AutoArmExit},
    {"keep_tools_on_hardcore_toggle", "Hardcore", "Keep your tools when you switch",
     "Switching hardcore mode on or off normally costs you every Freelancer tool you own. With this on, you keep "
     "them. Aborting a campaign has its own setting: \"Keep tools and merces when aborting\".",
     true, false, 3, &NoPenalty::m_KeepToolsOnToggle},
    {"auto_restart_on_hardcore_prestige_fail", "Hardcore", "Restart when the prestige objective fails",
     "Failing the prestige objective on hardcore normally ends the campaign. With this on, the mission restarts "
     "so you can try again. Doesn't work in showdowns.",
     true, true, 5, &NoPenalty::m_AutoRestartPrestige},
    {"auto_restart_on_death", "Mission", "Restart when 47 dies",
     "When 47 dies, the mission restarts at once, and you keep your merces and gear. The death doesn't count as a "
     "failure, use up a mission, or put another mission on alert. Doesn't work in showdowns.",
     true, true, 6, &NoPenalty::m_AutoRestartDeath},
    {"showdown_reminder", "Mission", "Remind me at a showdown",
     "When a showdown starts, a brief notice reminds you that dying or exiting early fails the campaign and can "
     "cost merces and gear.",
     true, true, 7, &NoPenalty::m_ShowdownReminder},
    {"keep_on_abort_campaign", "Campaign", "Keep tools and merces when aborting",
     "Aborting a campaign at the safehouse normally costs you merces and all of your Freelancer tools. With this "
     "on, you keep both and lose only your progress in that campaign.",
     true, false, 4, &NoPenalty::m_KeepOnAbort},
    // The log switches: np::LogTopicKey's keys (NpLogTopics.h). The Logs section's, in alphabetical order of label.
    {"log_quick_start", nullptr, "Log: Freelancer shortcut",
     "Logs how \"Freelancer goes straight to the safehouse\" was set up: which menu file it changes, where the "
     "game loads that file from, and whether the server sends its own copy.",
     true, true, 16, nullptr, np::LogTopic::QuickStart, NpSection::Logs},
    {"log_restart", nullptr, "Log: mission restarts",
     "Logs every mission restart, whether you chose it from the pause menu, failed a hardcore prestige objective, "
     "or died.",
     true, true, 10, nullptr, np::LogTopic::Restart, NpSection::Logs},
    {"log_exit", nullptr, "Log: penalty-free exit",
     "Logs each step of a penalty-free exit: when it takes hold, which penalties it blocks, how it protects your "
     "next safehouse visit, which alert it lifts, and which tools it keeps. Also logs how Exit to Safehouse was "
     "set up.",
     true, true, 8, nullptr, np::LogTopic::Exit, NpSection::Logs},
    {"log_kept_items", nullptr, "Log: tools and merces kept",
     "Logs how you keep your tools and merces when you switch hardcore mode or abort a campaign.", true, true, 9,
     nullptr, np::LogTopic::KeptItems, NpSection::Logs},
    // The Testing tools section's, in alphabetical order of label; their ini keys are log_* like the others.
    {"log_game_events", nullptr, "Record game events",
     "Logs the game signals, events, saves, and menu pages NoPenalty watches. While this is on, it accounts for "
     "most of the log.",
     false, true, 11, nullptr, np::LogTopic::GameEvents, NpSection::Testing},
    {"log_tools", nullptr, "Record your Freelancer tool lists",
     "Logs your Freelancer tool lists, to help track down missing tools: what the server sends when the game "
     "starts, what each save adds or removes, and what the safehouse holds. A tool is listed by name only once "
     "the game has named it in this session.",
     false, true, 12, nullptr, np::LogTopic::Tools, NpSection::Testing},
}};

void NoPenalty::OnDrawMenu() {
    if (ImGui::Button(ICON_MD_REPLAY " NoPenalty") && m_MenuButtonDebounce.Accept(ImGui::GetTime()))
        m_ShowWindow = !m_ShowWindow;
}

void NoPenalty::OnDrawUI(bool p_HasFocus) {
    // First: what the updater thread settled is saved as soon as it can be.
    SaveGoBack();
    CheckRestartWatchdog();
    CheckExitGuardTimers();
    CheckEndScreen();
    CheckUpdateNotice();
    DrawNotices();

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
        np::WrappedTextAvail("Troubleshooting, bug reports and testing tools.");
        DrawReportSection();
        DrawLogsSection();
        DrawTestingSection();
        DrawDetailsSection(s_Snapshot);
    }

    m_Window.End();
}

// Drawn whether or not the window is open. They share one place, so only the first that shows is drawn; a notice's time
// starts when it is first drawn, so one posted meanwhile waits for its turn.
void NoPenalty::DrawNotices() {
    if (!DrawRestartNotice() && !DrawShowdownNotice())
        DrawUpdateNotice();
}

bool NoPenalty::DrawRestartNotice() {
    const double s_Now = ImGui::GetTime();

    if (!m_RestartNotice.Visible(s_Now))
        return false;

    DrawNoticeStrip(ICON_MD_REPLAY, np::RestartNoticeTitle(m_RestartCause.load()), np::kRestartNoticeBody,
                    m_RestartNotice.Remaining(s_Now));
    return true;
}

bool NoPenalty::DrawShowdownNotice() {
    if (!m_ShowdownReminder.load()) {
        m_ShowdownNotice.Hide();
        return false;
    }

    const double s_Now = ImGui::GetTime();

    if (!m_ShowdownNotice.Visible(s_Now))
        return false;

    DrawNoticeStrip(ICON_MD_WARNING, kShowdownTitle, kShowdownBody, m_ShowdownNotice.Remaining(s_Now));
    return true;
}

void NoPenalty::SaveGoBack() {
    const bool s_GoBack = m_GoBackToStable.load();

    if (s_GoBack == m_SavedGoBack)
        return;

    // First, so a write that fails isn't tried again every frame.
    m_SavedGoBack = s_GoBack;
    GuardedHook("updates: saving go_back_to_stable", [&] { SetSettingBool(kSettings, kGoBackKey, s_GoBack); });
}

bool NoPenalty::ReleaseIsOlder(const UpdateShared& p_Update) const {
    return p_Update.release && p_Update.release->version < m_CheckVersion;
}

// The notice for the first safehouse visit of the session, picked once the updater has settled.
void NoPenalty::CheckUpdateNotice() {
    if (m_UpdateNoticePicked || !m_SafehousePlaying.load())
        return;

    const UpdateShared s_Update = UpdateSnapshot();
    const std::optional<np::UpdateNotice> s_Notice =
        np::PickUpdateNotice(s_Update.status, m_AutoUpdate.load() || ReleaseIsOlder(s_Update), m_JustUpdated);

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
    const double s_Now = ImGui::GetTime();

    if (!m_UpdateNotice.Visible(s_Now))
        return;

    const float s_Remaining = m_UpdateNotice.Remaining(s_Now);
    const std::string& s_Version = m_UpdateNoticeVersion;

    switch (m_UpdateNoticeKind) {
        case np::UpdateNotice::Available:
            DrawNoticeStrip(ICON_MD_SYSTEM_UPDATE, fmt::format("NoPenalty {} is available", s_Version),
                            "Press ~ and open NoPenalty to update.", s_Remaining);
            break;
        case np::UpdateNotice::Installed:
            DrawNoticeStrip(ICON_MD_RESTART_ALT, fmt::format("NoPenalty {} has been installed", s_Version),
                            "Restart the game to start using it.", s_Remaining);
            break;
        case np::UpdateNotice::Updated:
            DrawNoticeStrip(ICON_MD_CHECK_CIRCLE, fmt::format("NoPenalty updated to {}", s_Version),
                            "Press ~ and open NoPenalty to see what's new.", s_Remaining);
            break;
        case np::UpdateNotice::Attention:
            DrawNoticeStrip(ICON_MD_WARNING, "NoPenalty update needs your attention", "Press ~ and open NoPenalty.",
                            s_Remaining);
            break;
        case np::UpdateNotice::None: break;
    }
}

// The box at the top of the window while there is an update to offer, under way, done or failed, a check for going back
// to Stable is running or failed, or this is the first session on a newer version.
void NoPenalty::DrawUpdateSection() {
    const UpdateShared s_Update = UpdateSnapshot();
    const bool s_Checks = m_CheckForUpdates.load();
    // Only with update checks on: GoBackWaiting's button contacts GitHub.
    const bool s_GoBack = m_GoBackToStable.load() && s_Checks;
    const np::UpdateSection s_Section = np::PickUpdateSection(s_Update.status, m_JustUpdated, s_GoBack);

    if (s_Section == np::UpdateSection::Hidden)
        return;

    const std::string s_Newest = s_Update.release ? np::VersionText(s_Update.release->version) : std::string();
    const std::string s_Current = np::VersionText(m_Version);
    const bool s_Older = ReleaseIsOlder(s_Update);
    // The other channel was picked too late to stop this install: what the next game start does. Null when there's
    // nothing to say.
    const char* s_NextStart = nullptr;

    if (s_GoBack && static_cast<np::UpdateChannel>(s_Update.releaseChannel) == np::UpdateChannel::Beta)
        s_NextStart = kStableNext;
    else if (s_Older && s_Checks && static_cast<np::UpdateChannel>(m_UpdateChannel.load()) == np::UpdateChannel::Beta)
        s_NextStart = kBetaNext;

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
                    OpenUrl("updates", "the release notes", ReleaseUrl(s_Update.release->version));

                np::WrappedText("The game keeps running. The new version starts the next time you open the game.",
                                p_Width, &s_Disabled);
                break;

            case np::UpdateSection::Downloading: {
                const uint64_t s_Received = m_UpdateReceived.load();
                const uint64_t s_Total = std::max<uint64_t>(m_UpdateTotal.load(), 1);
                CalloutHeading(s_Color, ICON_MD_SYSTEM_UPDATE, s_Older ? "Going back to Stable" : "Updating", p_Width);
                np::WrappedText(fmt::format("Downloading NoPenalty {}...", s_Newest), p_Width);
                ImGui::ProgressBar(static_cast<float>(std::min(s_Received, s_Total)) / static_cast<float>(s_Total),
                                   ImVec2(p_Width, 0.0f),
                                   fmt::format("{} of {}", Megabytes(s_Received), Megabytes(s_Total)).c_str());

                if (s_NextStart)
                    np::WrappedText(s_NextStart, p_Width);

                break;
            }

            case np::UpdateSection::Installed:
                CalloutHeading(s_Color, ICON_MD_CHECK_CIRCLE, s_Older ? "Stable version installed" : "Update installed",
                               p_Width);
                np::WrappedText(
                    fmt::format("NoPenalty {} has been installed. Restart the game to start using it.", s_Newest),
                    p_Width);

                if (s_NextStart)
                    np::WrappedText(s_NextStart, p_Width);

                break;

            case np::UpdateSection::NeedsSdk:
                CalloutHeading(s_Color, ICON_MD_WARNING, "Update ZHMModSDK first", p_Width);
                np::WrappedText(fmt::format("NoPenalty {} needs ZHMModSDK {} or newer. You have {}.", s_Newest,
                                            np::VersionText(s_Update.release->minSdk),
                                            m_SdkVersion ? np::VersionText(*m_SdkVersion) : "an unknown version"),
                                p_Width);

                if (ImGui::Button(ICON_MD_OPEN_IN_NEW " ZHMModSDK releases") &&
                    m_SettingsDebounce.Accept(ImGui::GetTime()))
                    OpenUrl("updates", "the ZHMModSDK releases", kSdkReleases);

                np::WrappedText("github.com/OrfeasZ/ZHMModSDK/releases. After updating ZHMModSDK, restart the game and "
                                "come back here.",
                                p_Width, &s_Disabled);
                break;

            case np::UpdateSection::Failed:
                CalloutHeading(s_Color, ICON_MD_ERROR_OUTLINE, s_Older ? "Couldn't go back to Stable" : "Update failed",
                               p_Width);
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
                    OpenUrl("updates", "the release notes", ReleaseUrl(m_Version));

                break;

            case np::UpdateSection::GoBackChecking:
                CalloutHeading(s_Color, ICON_MD_SYSTEM_UPDATE, "Going back to Stable", p_Width);
                np::WrappedText("Checking for the newest stable release...", p_Width);
                break;

            case np::UpdateSection::GoBackWaiting:
                CalloutHeading(s_Color, ICON_MD_ERROR_OUTLINE, "Couldn't check for the stable version", p_Width);
                np::WrappedText(fmt::format("You still have NoPenalty {}. Check your connection and try again, or "
                                            "NoPenalty tries again at the next game start.",
                                            np::VersionText(m_CheckVersion)),
                                p_Width);

                if (ImGui::Button(ICON_MD_REFRESH " Try again") && m_SettingsDebounce.Accept(ImGui::GetTime())) {
                    Log("updates: the check of the stable channel retried in the overlay"); // always: updates
                    StartUpdateWork(false);
                }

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

// Checkboxes saved to nopenalty.ini at once. Live settings apply at once; the others, which change the mod's
// packages, at the next game start, since Init reads them before the packages are built.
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
        np::WrappedText("Showdowns: dying or exiting early fails the campaign and can cost merces and gear.",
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

    // Whether Restart, the Freelancer shortcut and Exit to Safehouse took, shown under their own rows.
    std::string s_PauseRestart;
    std::string s_QuickStart;
    std::string s_SafehouseExit;

    if (p_Section == NpSection::Settings) {
        std::lock_guard s_Lock(m_SnapshotMutex);
        s_PauseRestart = m_Snapshot.pauseRestart;
        s_QuickStart = m_Snapshot.quickStart;
        s_SafehouseExit = m_Snapshot.safehouseExit;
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

                // Stored and the updater's status read under the lock its worker decides under (StartUpdateWork), so
                // turning Check for updates on as a check ends is never missed.
                np::UpdateStatus s_UpdateStatus;
                {
                    std::lock_guard s_Lock(m_UpdateMutex);

                    if (s_Setting.live && s_Setting.value)
                        (this->*s_Setting.value).store(s_On);

                    s_UpdateStatus = m_Update.status;
                }

                if (s_Setting.topic)
                    np::SetLogTopicOn(*s_Setting.topic, s_On);

                // Turning an update setting on acts now rather than at the next game start: Install updates
                // automatically installs a waiting update (if Check for updates is on), and Check for updates checks.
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
                                    : s_Setting.key == "exit_to_safehouse"                ? s_SafehouseExit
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

    // Before the channel, so a check that sees the new channel sees the request too. Not stored when unchanged: the
    // updater thread may have settled it since. Saved now, in case the game closes right after the pick.
    if (s_Channel) {
        const bool s_Before = m_GoBackToStable.load();
        const bool s_After =
            np::GoBackAfterChannelPick(s_Before, static_cast<np::UpdateChannel>(m_UpdateChannel.load()),
                                       static_cast<np::UpdateChannel>(*s_Chosen));

        if (s_After != s_Before) {
            m_GoBackToStable.store(s_After);
            SaveGoBack();
        }
    }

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
