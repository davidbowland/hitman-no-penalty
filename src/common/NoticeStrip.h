#pragma once

// Pure layout of the on-screen notices: a dark strip on the right edge of the screen with an icon tile, a title, a
// body and a barcode that shortens as the notice's time runs out.
//
// The hitman-freelancer-randomizer mod draws its own card on the same edge with its top at 58% of the screen height,
// so a strip has to end above that.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace np {

// In whole pixels; positions are on the screen.
struct NoticeStripLayout {
    float x, y, width;
    float tileX, tileY, tileSize, iconSize;
    float textX, textY, textWidth;
    float titleSize, bodySize;
    float titleGap;                  // between the title and the body
    float barcodeGap, barcodeHeight; // the barcode is under the text, as wide as it
    float padBottom;
};

// The strip in a viewport at (p_PosX, p_PosY) of size (p_Width, p_Height), with UI font size p_Font.
inline NoticeStripLayout LayoutNoticeStrip(float p_PosX, float p_PosY, float p_Width, float p_Height, float p_Font) {
    const auto s_Fonts = [p_Font](float p_Count) { return std::round(p_Font * p_Count); };
    const float s_Pad = s_Fonts(0.67f);
    const float s_TextLeft = s_Fonts(3.67f);

    NoticeStripLayout s_Layout {};
    s_Layout.width = std::round(std::min(std::max(p_Width * 0.2425f, p_Font * 26.0f), p_Width));
    s_Layout.x = std::round(p_PosX + p_Width) - s_Layout.width;
    s_Layout.y = std::round(p_PosY + p_Height * 0.31f);
    s_Layout.tileX = s_Layout.x + s_Pad;
    s_Layout.tileY = s_Layout.y + s_Pad;
    s_Layout.tileSize = s_Fonts(2.25f);
    s_Layout.iconSize = s_Fonts(1.75f);
    s_Layout.textX = s_Layout.x + s_TextLeft;
    s_Layout.textY = s_Layout.y + s_Pad;
    s_Layout.textWidth = std::max(s_Layout.width - s_TextLeft - s_Fonts(1.17f), 1.0f);
    s_Layout.titleSize = s_Fonts(1.4f);
    s_Layout.bodySize = s_Fonts(1.2f);
    s_Layout.titleGap = s_Fonts(0.25f);
    s_Layout.barcodeGap = s_Fonts(0.6f);
    s_Layout.barcodeHeight = s_Fonts(0.67f);
    s_Layout.padBottom = s_Pad;
    return s_Layout;
}

// The barcode's top, on the screen, under p_TitleLines and p_BodyLines lines of text.
inline float NoticeBarcodeY(const NoticeStripLayout& p_Layout, size_t p_TitleLines, size_t p_BodyLines) {
    return p_Layout.textY + p_Layout.titleSize * static_cast<float>(p_TitleLines) + p_Layout.titleGap +
           p_Layout.bodySize * static_cast<float>(p_BodyLines) + p_Layout.barcodeGap;
}

// The strip's bottom edge, on the screen.
inline float NoticeStripBottom(const NoticeStripLayout& p_Layout, size_t p_TitleLines, size_t p_BodyLines) {
    return NoticeBarcodeY(p_Layout, p_TitleLines, p_BodyLines) + p_Layout.barcodeHeight + p_Layout.padBottom;
}

struct BarcodeBar {
    float x, width; // x from the barcode's left end
};

// The bars of a barcode p_Width wide, cut off at p_Remaining (0 to 1) of that width. p_Unit is the thinnest bar.
inline std::vector<BarcodeBar> BarcodeBars(float p_Width, float p_Unit, float p_Remaining) {
    // Bar, gap, bar, gap, ..., in units.
    constexpr std::array<float, 8> kPattern {2, 3, 4, 2, 1, 4, 3, 4};
    std::vector<BarcodeBar> s_Bars;
    const float s_End = p_Width * std::min(p_Remaining, 1.0f);

    // At least a pixel, so each step moves on.
    const float s_Unit = std::max(p_Unit, 1.0f);
    float s_X = 0.0f;

    for (size_t i = 0; s_X < s_End; i = (i + 1) % kPattern.size()) {
        const float s_Step = kPattern[i] * s_Unit;

        if (i % 2 == 0)
            s_Bars.push_back({s_X, std::min(s_Step, s_End - s_X)});

        s_X += s_Step;
    }

    return s_Bars;
}

} // namespace np
