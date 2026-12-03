#pragma once

// Wrapped text for the overlays, broken at spaces only (WrapWords). Use
// WrappedTextAvail in place of ImGui::TextWrapped, which can break inside a
// word. The lines are one group, so IsItemHovered() covers the whole text.
// For text drawn to a draw list, WrapLinesForFont and AddTextLines stand in
// for AddText's wrap width, which can do the same.

#include "WordWrap.h"

#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <string_view>
#include <vector>

namespace np {

// The room from the cursor to p_LocalX (window-local, as PushTextWrapPos takes it).
inline float WrapWidthTo(float p_LocalX) {
    return std::max(p_LocalX - ImGui::GetCursorPosX(), 1.0f);
}

// p_Text wrapped to p_Width, in p_Color (nullptr: the default text color).
inline void WrappedText(std::string_view p_Text, float p_Width, const ImVec4* p_Color = nullptr) {
    const auto s_Measure = [](std::string_view p_Line) {
        return ImGui::CalcTextSize(p_Line.data(), p_Line.data() + p_Line.size()).x;
    };

    if (p_Color)
        ImGui::PushStyleColor(ImGuiCol_Text, *p_Color);

    // Off for these lines: a wrap position pushed around the call (a tooltip's) would wrap again.
    ImGui::PushTextWrapPos(-1.0f);
    ImGui::BeginGroup();

    // Measured again only when the text, the width or the font changed (render thread only).
    static WrapCache s_Cache;

    for (const WrapCache::Line& s_Line :
         s_Cache.Get(p_Text, p_Width, ImGui::GetFont(), ImGui::GetFontSize(), s_Measure))
        ImGui::TextUnformatted(p_Text.data() + s_Line.start, p_Text.data() + s_Line.start + s_Line.size);

    ImGui::EndGroup();
    ImGui::PopTextWrapPos();

    if (p_Color)
        ImGui::PopStyleColor();
}

// p_Text's lines at p_Width in p_Font at p_Size, for text drawn straight to a draw list: draw them with
// AddTextLines (AddText with no wrap width), p_Size apart. Each line is measured whole with the font that draws it.
inline std::vector<std::string_view> WrapLinesForFont(ImFont* p_Font, float p_Size, std::string_view p_Text,
                                                      float p_Width) {
    return WrapWords(p_Text, p_Width, [&](std::string_view p_Line) {
        return p_Font->CalcTextSizeA(p_Size, FLT_MAX, 0.0f, p_Line.data(), p_Line.data() + p_Line.size()).x;
    });
}

// p_Lines (WrapLinesForFont) drawn one under another from p_Pos, p_Size apart.
inline void AddTextLines(ImDrawList* p_DrawList, ImFont* p_Font, float p_Size, ImVec2 p_Pos, ImU32 p_Color,
                         const std::vector<std::string_view>& p_Lines) {
    for (const std::string_view s_Line : p_Lines) {
        p_DrawList->AddText(p_Font, p_Size, p_Pos, p_Color, s_Line.data(), s_Line.data() + s_Line.size());
        p_Pos.y += p_Size;
    }
}

// Wrapped at the window's (or the column's) right edge.
inline void WrappedTextAvail(std::string_view p_Text, const ImVec4* p_Color = nullptr) {
    WrappedText(p_Text, std::max(ImGui::GetContentRegionAvail().x, 1.0f), p_Color);
}

// In the disabled text color.
inline void WrappedTextDisabled(std::string_view p_Text, float p_Width) {
    const ImVec4 s_Color = ImGui::GetStyle().Colors[ImGuiCol_TextDisabled];
    WrappedText(p_Text, p_Width, &s_Color);
}

} // namespace np
