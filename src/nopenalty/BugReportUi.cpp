// The Report a bug fold: a description, the "When it happened" range, the Create button and its result box
// (BugReportGlue.cpp does the work; BugReport.h has the text and the state).
#include "NoPenalty.h"

#include "OverlayCallout.h"
#include "WrappedText.h"

#include <IconsMaterialDesign.h>
#include <imgui.h>

#include <cfloat>
#include <iterator>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

using np::Callout;
using np::CalloutHeading;

namespace {

// The description box's height, in lines.
constexpr float kDescriptionLines = 5.0f;

constexpr std::string_view kIntro = "Makes a file to attach to a bug report on GitHub. It holds what you write here, "
                                    "your settings and the part of NoPenalty's log you pick.";
constexpr std::string_view kToolsHint = "If the problem is with your tools, turn on Record your Freelancer tool lists "
                                        "under Testing tools, make it happen again, then come back here.";
constexpr std::string_view kPrivacy =
    "Your user name and account IDs are taken out of the log. What you write above is kept as you wrote it and also "
    "goes into the GitHub form. GitHub issues are public, so read the file before you upload it.";
constexpr std::string_view kReading = "Reading the logs\xE2\x80\xA6";
constexpr std::string_view kScanFailed = "NoPenalty couldn't read its log.";
constexpr std::string_view kScanFailedHelper = "Try again. If it keeps failing, open the bug form and attach "
                                               "NoPenalty.log and NoPenalty.prev.log from the game's Retail/mods "
                                               "folder instead.";
constexpr std::string_view kDescriptionLeftOut = "Your description was too long for the form's link: paste it into "
                                                 "What happened, or write \"see the report file\".";
constexpr std::string_view kDeckFolderHint =
    "On Steam Deck, in Desktop Mode: Steam > HITMAN 3 > Manage > Browse local files, then Retail/mods.";
constexpr std::string_view kOpenFailed = "Couldn't open it. The file is in the folder above.";
constexpr std::string_view kDeckKeyboardHint = "On Steam Deck, press STEAM + X for the keyboard.";

// Steam Deck or another Linux under Proton, where Wine's Explorer opens over the game in gamescope and can trap the
// player there.
bool DeckOrLinux(std::string_view p_Platform) {
    return p_Platform.starts_with("Steam Deck") || p_Platform.starts_with("Linux");
}

// The text after a path's last slash.
std::string_view FileNameOf(std::string_view p_Path) {
    const size_t s_Slash = p_Path.find_last_of("\\/");
    return s_Slash == std::string_view::npos ? p_Path : p_Path.substr(s_Slash + 1);
}

// The text before a path's last slash (empty with none).
std::string_view FolderOf(std::string_view p_Path) {
    const size_t s_Slash = p_Path.find_last_of("\\/");
    return s_Slash == std::string_view::npos ? std::string_view() : p_Path.substr(0, s_Slash);
}

} // namespace

void NoPenalty::DrawReportSection() {
    const bool s_Opened = Fold("Report a bug###np-report", m_ReportOpen) && !m_ReportWasOpen;
    m_ReportWasOpen = m_ReportOpen;

    if (!m_ReportOpen)
        return;

    const double s_Now = ImGui::GetTime();

    // The logs are read when the fold opens and again after a scene load while it is open, never every frame; a
    // Create reads them too.
    if (s_Opened || m_SceneLoads.load() != m_ReportScannedLoads)
        StartReportScan();

    np::ReportState s_State;
    std::optional<np::ReportLogSummary> s_Summary;
    bool s_ScanFailed = false;
    {
        std::lock_guard s_Lock(m_ReportMutex);
        s_State = m_ReportState;
        s_Summary = m_ReportSummary;
        s_ScanFailed = m_ReportScanFailed;
    }

    // The default until the player picks one, and in place of a pick the logs can no longer build.
    if (s_Summary) {
        const np::RangeChoice s_Choice = np::ReconcileRange(m_ReportRange, m_ReportRangePicked, *s_Summary);
        m_ReportRange = s_Choice.range;
        m_ReportRangePicked = s_Choice.picked;
    }

    const bool s_Busy = np::ReportBusy(s_State);
    const ImGuiStyle& s_Style = ImGui::GetStyle();
    const ImVec4& s_Dim = s_Style.Colors[ImGuiCol_TextDisabled];

    np::WrappedTextAvail(kIntro);
    np::WrappedTextAvail(kToolsHint, &s_Dim);
    ImGui::Spacing();

    ImGui::TextUnformatted("What happened");

    if (DeckOrLinux(m_Platform))
        np::WrappedTextAvail(kDeckKeyboardHint, &s_Dim);

    {
        ImGui::BeginDisabled(s_Busy);
        ImGui::InputTextMultiline(
            "##np-report-description", m_ReportDescription.data(), m_ReportDescription.size(),
            ImVec2(-FLT_MIN, ImGui::GetTextLineHeight() * kDescriptionLines + s_Style.FramePadding.y * 2.0f),
            ImGuiInputTextFlags_WordWrap);
        ImGui::EndDisabled();
    }
    ImGui::Spacing();

    ImGui::TextUnformatted("When it happened");
    DrawReportRanges(s_Summary, s_ScanFailed, s_Busy);
    ImGui::Spacing();

    np::WrappedTextAvail(kPrivacy, &s_Dim);
    ImGui::Spacing();

    ImGui::BeginDisabled(s_Busy || !s_Summary || s_ScanFailed);

    // A double tap makes one file: the debounce, then busy until the file is written. A dropdown list closing over
    // the button doesn't press it.
    if (ImGui::Button(ICON_MD_BUG_REPORT " Create report file") && !m_SettingsGuard.Blocked(s_Now) &&
        m_ReportCreateDebounce.Accept(s_Now))
        StartReport();

    ImGui::EndDisabled();

    // After a second of making the file: what it is doing.
    if (const std::string s_Progress = np::ProgressText(s_State, s_Now); !s_Progress.empty())
        np::WrappedTextAvail(s_Progress, &s_Dim);

    DrawReportResult(s_State);
    ImGui::Spacing();
}

void NoPenalty::DrawReportRanges(const std::optional<np::ReportLogSummary>& p_Summary, bool p_ScanFailed, bool p_Busy) {
    const ImGuiStyle& s_Style = ImGui::GetStyle();
    const ImVec4& s_Dim = s_Style.Colors[ImGuiCol_TextDisabled];

    if (p_ScanFailed) {
        np::WrappedTextAvail(kScanFailed);
        np::WrappedTextAvail(kScanFailedHelper, &s_Dim);

        if (ImGui::Button(ICON_MD_REFRESH " Try again###np-report-scan-retry") &&
            m_ReportScanRetryDebounce.Accept(ImGui::GetTime())) {
            {
                std::lock_guard s_Lock(m_ReportMutex);
                m_ReportScanFailed = false;
            }
            StartReportScan();
        }

        ImGui::SameLine();

        // With no report to prefill it from: the blank form, for the logs attached by hand.
        if (ImGui::Button(ICON_MD_OPEN_IN_NEW " Open bug form###np-report-scan-form") &&
            m_ReportScanFormDebounce.Accept(ImGui::GetTime()))
            OpenUrl("bug report", "the GitHub bug form", np::BlankGitHubFormUrl());

        return;
    }

    // Before the first read: the choices, none of them pickable yet, under one "Reading the logs…".
    if (!p_Summary)
        np::WrappedTextAvail(kReading, &s_Dim);

    const np::LocalTime s_LocalNow = ReportNow().time;
    // Where a radio's label starts: its span or reason goes under the label.
    const float s_LabelIndent = ImGui::GetFrameHeight() + s_Style.ItemInnerSpacing.x;

    for (size_t i = 0; i < std::size(np::kReportRanges); ++i) {
        const np::ReportRange s_Range = np::kReportRanges[i];
        const std::string s_Name(np::Label(s_Range));
        const np::RangeAvailability s_Availability =
            p_Summary ? np::Availability(s_Range, *p_Summary) : np::RangeAvailability {};
        const std::string s_Under = !p_Summary                  ? std::string()
                                    : !s_Availability.available ? std::string(s_Availability.reason)
                                                                : np::Span(s_Range, *p_Summary, s_LocalNow);

        ImGui::PushID(static_cast<int>(i));
        ImGui::BeginDisabled(p_Busy || !p_Summary || !s_Availability.available);

        // Picking the same range twice is harmless: no debounce.
        if (ImGui::RadioButton(s_Name.c_str(), m_ReportRange == s_Range)) {
            m_ReportRange = s_Range;
            m_ReportRangePicked = true;
        }

        ImGui::EndDisabled();

        // Outside the disabled block, so the line keeps its color.
        if (!s_Under.empty()) {
            ImGui::Indent(s_LabelIndent);
            np::WrappedTextAvail(s_Under, &s_Dim);
            ImGui::Unindent(s_LabelIndent);
        }

        ImGui::PopID();
    }
}

// Under the Create button until the next Create, through closing the fold or the window.
void NoPenalty::DrawReportResult(const np::ReportState& p_State) {
    if (p_State.kind == np::ReportKind::Created) {
        ImGui::PushID("np-report-created");
        Callout(np::kGreenColor, [&](float p_Width) {
            CalloutHeading(np::kGreenColor, ICON_MD_CHECK_CIRCLE, "Report saved", p_Width);
            np::WrappedText(std::string(FileNameOf(p_State.path)) + ", in the game's Retail/mods folder", p_Width);

            // Selectable, so the player can copy the folder's path when the buttons can't open it.
            std::string s_Folder(FolderOf(p_State.path));
            ImGui::SetNextItemWidth(p_Width);
            ImGui::InputText("##np-report-folder", s_Folder.data(), s_Folder.size() + 1, ImGuiInputTextFlags_ReadOnly);

            // No Open folder there: the path and the Desktop Mode steps instead.
            if (DeckOrLinux(m_Platform)) {
                np::WrappedText(kDeckFolderHint, p_Width, &ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
            }
            else {
                if (ImGui::Button(ICON_MD_FOLDER_OPEN " Open folder") &&
                    m_ReportFolderDebounce.Accept(ImGui::GetTime()))
                    m_ReportOpenFailed = !OpenReportFolder(p_State.path);

                ImGui::SameLine();
            }

            if (ImGui::Button(ICON_MD_OPEN_IN_NEW " Open bug form") && m_ReportFormDebounce.Accept(ImGui::GetTime()) &&
                !p_State.formUrl.empty())
                m_ReportOpenFailed = !OpenUrl("bug report", "the GitHub bug form", p_State.formUrl);

            if (m_ReportOpenFailed)
                np::WrappedText(kOpenFailed, p_Width);

            np::WrappedText("Drag the file into the form's Report file box.", p_Width);

            if (p_State.descriptionLeftOut)
                np::WrappedText(kDescriptionLeftOut, p_Width);

            if (p_State.createdBefore)
                np::WrappedText("Earlier reports are still in the folder.", p_Width,
                                &ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
        });
        ImGui::PopID();
    }
    else if (p_State.kind == np::ReportKind::Failed) {
        const np::FailureMessage s_Message = np::FailureText(p_State.error, p_State.drive);
        ImGui::PushID("np-report-failed");
        Callout(np::kAmberColor, [&](float p_Width) {
            CalloutHeading(np::kAmberColor, ICON_MD_ERROR_OUTLINE, s_Message.reason, p_Width);
            np::WrappedText(s_Message.helper, p_Width);

            // With the description and range as they are now, as Create does.
            if (ImGui::Button(ICON_MD_REFRESH " Try again") && m_ReportRetryDebounce.Accept(ImGui::GetTime()))
                StartReport();
        });
        ImGui::PopID();
    }
}
