#include "doctest.h"

#include "NoticeStrip.h"

#include <vector>

namespace {

// The top of the hitman-freelancer-randomizer mod's card, as a part of the screen height.
constexpr float kOtherModTop = 0.58f;

} // namespace

TEST_CASE("notice strip: flush with the right edge, with the text inside it") {
    for (const float s_Font : {12.0f, 18.0f, 26.0f}) {
        CAPTURE(s_Font);
        const np::NoticeStripLayout s_Strip = np::LayoutNoticeStrip(100.0f, 50.0f, 1280.0f, 800.0f, s_Font);
        CHECK(s_Strip.x + s_Strip.width == 1380.0f);
        CHECK(s_Strip.x >= 100.0f);
        CHECK(s_Strip.y > 50.0f);
        CHECK(s_Strip.tileX >= s_Strip.x);
        CHECK(s_Strip.textX > s_Strip.tileX + s_Strip.tileSize);
        CHECK(s_Strip.textX + s_Strip.textWidth < s_Strip.x + s_Strip.width);
        CHECK(s_Strip.iconSize < s_Strip.tileSize);
    }
}

// Line counts are assumed (wrapping needs the overlay's font): 1 + 3 is the showdown reminder, 2 + 2 a notice whose
// title wraps.
TEST_CASE("notice strip: ends above the other mod's card on the Deck, up to a 26 px font") {
    for (float s_Font = 12.0f; s_Font <= 26.0f; s_Font += 1.0f) {
        CAPTURE(s_Font);
        const np::NoticeStripLayout s_Strip = np::LayoutNoticeStrip(0.0f, 0.0f, 1280.0f, 800.0f, s_Font);
        CHECK(np::NoticeStripBottom(s_Strip, 1, 3) < 800.0f * kOtherModTop);
        CHECK(np::NoticeStripBottom(s_Strip, 2, 2) < 800.0f * kOtherModTop);
    }
}

TEST_CASE("notice strip: the shortest notice still covers the icon tile") {
    for (float s_Font = 10.0f; s_Font <= 40.0f; s_Font += 1.0f) {
        CAPTURE(s_Font);
        const np::NoticeStripLayout s_Strip = np::LayoutNoticeStrip(0.0f, 0.0f, 1920.0f, 1080.0f, s_Font);
        CHECK(np::NoticeBarcodeY(s_Strip, 1, 1) >= s_Strip.tileY + s_Strip.tileSize);
    }
}

TEST_CASE("notice strip: no wider than a tiny or empty viewport, with a usable text width") {
    for (const float s_Width : {0.0f, 1.0f, 40.0f}) {
        CAPTURE(s_Width);
        const np::NoticeStripLayout s_Strip = np::LayoutNoticeStrip(0.0f, 0.0f, s_Width, 10.0f, 12.0f);
        CHECK(s_Strip.width <= s_Width);
        CHECK(s_Strip.textWidth >= 1.0f);
    }
}

TEST_CASE("notice barcode: bars are apart, in order and end where the time left does") {
    for (const float s_Remaining : {1.0f, 0.73f, 0.5f, 0.02f}) {
        CAPTURE(s_Remaining);
        const std::vector<np::BarcodeBar> s_Bars = np::BarcodeBars(252.0f, 1.0f, s_Remaining);
        REQUIRE_FALSE(s_Bars.empty());
        CHECK(s_Bars.front().x == 0.0f);
        float s_LastEnd = -1.0f;

        for (const np::BarcodeBar& s_Bar : s_Bars) {
            CHECK(s_Bar.width > 0.0f);
            CHECK(s_Bar.x > s_LastEnd);
            s_LastEnd = s_Bar.x + s_Bar.width;
        }

        CHECK(s_LastEnd <= 252.0f * s_Remaining + 0.001f);
        // Within the pattern's widest gap of the cut.
        CHECK(s_LastEnd >= 252.0f * s_Remaining - 4.001f);
    }
}

TEST_CASE("notice barcode: the bars that are left stay in place as it shortens") {
    const std::vector<np::BarcodeBar> s_Full = np::BarcodeBars(252.0f, 1.0f, 1.0f);
    const std::vector<np::BarcodeBar> s_Half = np::BarcodeBars(252.0f, 1.0f, 0.5f);
    REQUIRE(s_Half.size() < s_Full.size());

    for (size_t i = 0; i < s_Half.size(); ++i)
        CHECK(s_Half[i].x == s_Full[i].x);
}

TEST_CASE("notice barcode: no bars with no time or no width, and a zero unit still ends") {
    CHECK(np::BarcodeBars(252.0f, 1.0f, 0.0f).empty());
    CHECK(np::BarcodeBars(252.0f, 1.0f, -1.0f).empty());
    CHECK(np::BarcodeBars(0.0f, 1.0f, 1.0f).empty());
    CHECK_FALSE(np::BarcodeBars(252.0f, 0.0f, 1.0f).empty());
}
