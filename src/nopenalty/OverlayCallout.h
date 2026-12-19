#pragma once

// The overlay window's boxed messages (the update box, the showdown warning, the bug report's result): a colored
// bar on the left and a faint tint of the same color, with an icon and a heading in that color (render thread).

#include "WrappedText.h"

#include <imgui.h>

#include <algorithm>
#include <string_view>

namespace np {

// The Callout's bar width, and its tint's alpha.
inline constexpr float kCalloutBar = 3.0f;
inline constexpr float kCalloutTint = 0.07f;
// Amber, #ffbf33: needs attention (an update to install or that failed, the showdown warning, a failed report).
inline constexpr ImVec4 kAmberColor(1.00f, 0.75f, 0.20f, 1.00f);
// Green, #5cd67a: done (an update installed, a report file saved).
inline constexpr ImVec4 kGreenColor(0.36f, 0.84f, 0.48f, 1.00f);

// A box with a p_Color bar down its left edge and a faint tint of it, around what p_Draw draws. p_Draw gets the
// width its text wraps to. Drawn in two channels, not a child window, which would break TouchScroll's drag.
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
    try {
        p_Draw(std::max(s_Width - 2.0f * s_PadX, 1.0f));
    }
    catch (...) {
        // Close what was opened above, innermost first, so a throw from p_Draw leaves nothing open.
        ImGui::EndGroup();
        ImGui::Unindent(s_PadX);
        s_DrawList->ChannelsMerge();
        throw;
    }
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
inline void CalloutHeading(const ImVec4& p_Color, const char* p_Icon, std::string_view p_Text, float p_Width) {
    ImGui::TextColored(p_Color, "%s", p_Icon);
    const float s_Used = ImGui::GetItemRectSize().x + ImGui::GetStyle().ItemSpacing.x;
    ImGui::SameLine();
    WrappedText(p_Text, std::max(p_Width - s_Used, 1.0f), &p_Color);
}

} // namespace np
