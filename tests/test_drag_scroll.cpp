#include "doctest.h"

#include "DragScroll.h"

TEST_CASE("drag scroll: a tap never scrolls") {
    np::DragScroll s_Drag(10.0f);
    s_Drag.Press(100.0f, 50.0f);
    CHECK(s_Drag.Pressed());
    CHECK_FALSE(s_Drag.Move(108.0f, 500.0f).has_value());
    CHECK_FALSE(s_Drag.Move(90.0f, 500.0f).has_value());
    CHECK_FALSE(s_Drag.Release());
    CHECK_FALSE(s_Drag.Pressed());
}

TEST_CASE("drag scroll: the content follows the finger from the threshold") {
    np::DragScroll s_Drag(10.0f);
    s_Drag.Press(100.0f, 50.0f);

    // Up 15 px: 5 past the threshold, so the content moves up 5 (scrolls down).
    CHECK(s_Drag.Move(85.0f, 500.0f) == doctest::Approx(55.0f));
    CHECK(s_Drag.Move(60.0f, 500.0f) == doctest::Approx(80.0f));
    CHECK(s_Drag.Move(100.0f, 500.0f) == doctest::Approx(40.0f));
    CHECK_FALSE(s_Drag.Move(100.0f, 500.0f).has_value());
    CHECK(s_Drag.Release());
    CHECK_FALSE(s_Drag.Pressed());
}

TEST_CASE("drag scroll: the scroll clamps at both ends without a dead zone") {
    np::DragScroll s_Drag(10.0f);
    s_Drag.Press(100.0f, 20.0f);

    // Down far past the top: clamped at 0.
    CHECK(s_Drag.Move(200.0f, 500.0f) == doctest::Approx(0.0f));
    CHECK_FALSE(s_Drag.Move(300.0f, 500.0f).has_value());
    // The way back scrolls at once.
    CHECK(s_Drag.Move(290.0f, 500.0f) == doctest::Approx(10.0f));

    // And at the bottom.
    s_Drag.Press(100.0f, 480.0f);
    CHECK(s_Drag.Move(0.0f, 500.0f) == doctest::Approx(500.0f));
    CHECK(s_Drag.Move(5.0f, 500.0f) == doctest::Approx(495.0f));

    // Content that fits: nothing to scroll.
    s_Drag.Press(100.0f, 0.0f);
    CHECK_FALSE(s_Drag.Move(0.0f, 0.0f).has_value());
    CHECK_FALSE(s_Drag.Move(0.0f, -3.0f).has_value());
}
