// The mod's menu entry and window: settings, logs and details.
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
#include <string_view>

using np::Log;
using namespace npglue;

namespace {

// The showdown reminder (NoPenalty::DrawShowdownNotice): yellow text with a black outline, no background, larger
// than the UI font. The icon is in the same font, so it is outlined and aligned with the text.
constexpr const char* kShowdownNoticeText =
    ICON_MD_WARNING " Reminder: Dying or exiting early results in a campaign loss.";
constexpr float kShowdownNoticeScale = 1.4f;
constexpr ImU32 kShowdownNoticeColor = IM_COL32(255, 214, 0, 255);
constexpr ImU32 kShowdownNoticeOutline = IM_COL32(0, 0, 0, 255);

// A setting row with no start-up status line.
const std::string kNoStatus;

// The mark beside a saved setting that takes effect at the next game start.
constexpr ImVec4 kPendingColor(1.00f, 0.75f, 0.20f, 1.00f);

} // namespace

// Rows are drawn in this order, so each heading's rows stay together.
const std::array<NoPenalty::NpSetting, 13> NoPenalty::kNpSettings {{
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
     "When a showdown mission starts, shows a reminder at the top of the screen for a few seconds: dying or "
     "exiting early results in a campaign loss.",
     true, true, 7, &NoPenalty::m_ShowdownReminder},
    {"keep_on_abort_campaign", "Campaign", "Keep tools and merces when aborting",
     "Aborting a Freelancer campaign at the safehouse no longer takes away your Freelancer tools or merces, so "
     "aborting is free. The campaign still ends, and you can start a new one.",
     true, true, 4, &NoPenalty::m_KeepOnAbort},
    // The log switches: np::LogTopicKey's keys (NpLogTopics.h), in alphabetical order of label.
    {"log_game_events", nullptr, "Log: level loads and game events",
     "Writes level loads and the game signals, events, saves and menu pages No Penalty watches to the log file, "
     "and how the main menu's Freelancer shortcut was set up, for troubleshooting. Most of the log's lines come "
     "from this.",
     false, true, 11, nullptr, np::LogTopic::GameEvents},
    {"log_restart", nullptr, "Log: mission restarts",
     "Writes what happens when you use the pause menu's Restart, the restart after a failed "
     "hardcore prestige objective, or the restart when 47 dies to the log file, for troubleshooting.",
     true, true, 10, nullptr, np::LogTopic::Restart},
    {"log_exit", nullptr, "Log: penalty-free exit",
     "Writes each step of the penalty-free exit to the log file, for troubleshooting: arming it, the penalties it "
     "stops, the protection on your next safehouse visit, the alert it clears and the tools it keeps.",
     true, true, 8, nullptr, np::LogTopic::Exit},
    {"log_kept_items", nullptr, "Log: tools and merces kept",
     "Writes how the hardcore switch and Abort Campaign keep your tools and merces to the log file, for "
     "troubleshooting.",
     true, true, 9, nullptr, np::LogTopic::KeptItems},
    {"log_tools", nullptr, "Log: your Freelancer tools",
     "Writes your Freelancer tool lists to the log file, for troubleshooting missing tools: as the server hands "
     "them to the game at start, what each save adds or removes, and what the safehouse holds. Tools are named "
     "once the game has named them in this session.",
     false, true, 12, nullptr, np::LogTopic::Tools},
}};

void NoPenalty::OnDrawMenu() {
    if (ImGui::Button(ICON_MD_REPLAY " NO PENALTY") && m_MenuButtonDebounce.Accept(ImGui::GetTime()))
        m_ShowWindow = !m_ShowWindow;
}

void NoPenalty::OnDrawUI(bool p_HasFocus) {
    CheckRestartWatchdog();
    CheckExitGuardTimers();
    CheckEndScreen();
    DrawShowdownNotice();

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
    if (m_Window.Begin(ICON_MD_REPLAY " No Penalty###nopenalty", &m_ShowWindow)) {
        // No action buttons: the pause menu's Exit and Restart do the work.
        np::WrappedTextAvail("This mod is fan-made and not affiliated with or endorsed by IO Interactive. By using it, "
                             "you agree that you are doing so of your own free will and at your own risk.");
        ImGui::Spacing();
        DrawSettingsSection();
        DrawLogsSection();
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

    if (!m_ShowdownNotice.Visible(ImGui::GetTime()))
        return;

    // Drawn straight onto the screen (no window), centred near the top. The outline is the text drawn in black at
    // every offset within its radius, under the yellow; whole-pixel positions keep the glyphs sharp.
    ImFont* s_Font = ImGui::GetFont();
    const float s_Size = ImGui::GetFontSize() * kShowdownNoticeScale;
    const float s_Outline = std::max(1.0f, std::round(s_Size / 12.0f));
    const ImVec2 s_TextSize = s_Font->CalcTextSizeA(s_Size, FLT_MAX, 0.0f, kShowdownNoticeText);
    const ImGuiViewport* s_Viewport = ImGui::GetMainViewport();
    const ImVec2 s_Pos(std::round(s_Viewport->Pos.x + (s_Viewport->Size.x - s_TextSize.x) * 0.5f),
                       std::round(s_Viewport->Pos.y + s_Viewport->Size.y * 0.12f - s_TextSize.y * 0.5f));
    ImDrawList* s_DrawList = ImGui::GetForegroundDrawList();
    const int s_Radius = static_cast<int>(s_Outline);

    for (int s_Dy = -s_Radius; s_Dy <= s_Radius; ++s_Dy)
        for (int s_Dx = -s_Radius; s_Dx <= s_Radius; ++s_Dx)
            if ((s_Dx != 0 || s_Dy != 0) && s_Dx * s_Dx + s_Dy * s_Dy <= s_Radius * s_Radius + 1)
                s_DrawList->AddText(s_Font, s_Size,
                                    ImVec2(s_Pos.x + static_cast<float>(s_Dx), s_Pos.y + static_cast<float>(s_Dy)),
                                    kShowdownNoticeOutline, kShowdownNoticeText);

    s_DrawList->AddText(s_Font, s_Size, s_Pos, kShowdownNoticeColor, kShowdownNoticeText);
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
    // Amber, so it doesn't read as more boilerplate.
    ImGui::PushStyleColor(ImGuiCol_Text, kPendingColor);
    np::WrappedTextAvail(ICON_MD_WARNING_AMBER " In showdowns, dying or exiting early results in a campaign loss.");
    ImGui::PopStyleColor();
    DrawSettingRows(false);
    ImGui::Spacing();
}

void NoPenalty::DrawLogsSection() {
    if (!Fold("Logs (for troubleshooting)###np-logs", m_LogsOpen))
        return;

    np::WrappedTextAvail("These switches decide what goes into the log file, NoPenalty.log, next to the mod; they "
                         "change nothing in the game. A few essential lines are always written: the mod loading, the "
                         "settings it read, and errors.");
    DrawSettingRows(true);
    ImGui::Spacing();
}

void NoPenalty::DrawSettingRows(bool p_Logs) {
    const char* s_Group = nullptr;

    // Whether the two start-up settings took (set in Init), shown under their own rows.
    std::string s_PauseRestart;
    std::string s_QuickStart;

    if (!p_Logs) {
        std::lock_guard s_Lock(m_SnapshotMutex);
        s_PauseRestart = m_Snapshot.pauseRestart;
        s_QuickStart = m_Snapshot.quickStart;
    }

    for (const NpSetting& s_Setting : kNpSettings) {
        if (s_Setting.topic.has_value() != p_Logs)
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

        // The checkbox's own label when it fits on the line with the marks after it; otherwise a separate label,
        // wrapped at spaces, so it is never cut off.
        const ImGuiStyle& s_Style = ImGui::GetStyle();
        const float s_Marks =
            s_Style.ItemSpacing.x + ImGui::CalcTextSize(ICON_MD_HELP_OUTLINE).x +
            (s_Setting.live ? 0.0f : s_Style.ItemSpacing.x + ImGui::CalcTextSize(ICON_MD_RESTART_ALT " restart").x);
        const bool s_LabelFits =
            ImGui::GetFrameHeight() + s_Style.ItemInnerSpacing.x + ImGui::CalcTextSize(s_Setting.label).x + s_Marks <=
            ImGui::GetContentRegionAvail().x;
        bool s_Changed = ImGui::Checkbox(s_LabelFits ? s_Setting.label : "##value", &s_On);
        bool s_Hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal);

        if (!s_LabelFits) {
            ImGui::SameLine(0.0f, s_Style.ItemInnerSpacing.x);
            const float s_Room = std::max(ImGui::GetContentRegionAvail().x - s_Marks, ImGui::GetFontSize() * 6.0f);
            // Its lines are one item, so a tap on any of them counts.
            np::WrappedText(s_Setting.label, s_Room);
            s_Hovered = s_Hovered || ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal);

            // A tap on the label (pressed and released on it, no drag) toggles it, as the checkbox's own label does.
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

        if (s_Changed && m_SettingsDebounce.Accept(ImGui::GetTime())) {
            SetSettingBool(kSettings, s_Setting.key, s_On);
            m_SettingValues[std::string(s_Setting.key)] = s_On;

            if (s_Setting.live && s_Setting.value)
                (this->*s_Setting.value).store(s_On);

            if (s_Setting.topic)
                np::SetLogTopicOn(*s_Setting.topic, s_On);

            Log("settings: {} = {} (set in the overlay{})", s_Setting.key, s_On, // always: settings
                s_Setting.live ? "" : "; applies at the next game start");
        }

        ImGui::SameLine();
        ImGui::TextDisabled(ICON_MD_HELP_OUTLINE);

        if (s_Hovered || ImGui::IsItemHovered()) {
            ImGui::BeginTooltip();
            // Wrapped at spaces only (np::WrappedText), never inside a word.
            const float s_Width = np::WrapWidthTo(ImGui::GetFontSize() * 28.0f);
            np::WrappedText(s_Setting.label, s_Width);
            ImGui::Separator();
            np::WrappedText(s_Setting.help, s_Width);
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

        ImGui::PopID();
    }
}

void NoPenalty::DrawDetailsSection(const OverlaySnapshot& p_Snapshot) {
    if (!Fold("Details (for troubleshooting)###np-details", m_DetailsOpen))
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
        np::WrappedTextAvail(fmt::format("Game events watched: {} (not written to the log file: \"Log: level loads and "
                                         "game events\" is off)",
                                         s_Events));

    np::WrappedTextAvail(fmt::format("This level so far: {} menu pages shown, {} menu choices, {} exits seen",
                                     m_Probe.sceneExpands.load(std::memory_order_relaxed),
                                     m_Probe.sceneActions.load(std::memory_order_relaxed),
                                     m_Probe.sceneExitPins.load(std::memory_order_relaxed)));
    np::WrappedTextAvail(
        "No Penalty writes the details to NoPenalty.log. Watching changes nothing in the game; only the "
        "penalty-free exit stops a penalty.");
}
