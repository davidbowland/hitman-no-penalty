#include "doctest.h"

#include "ScreenNotice.h"

#include <atomic>
#include <thread>

TEST_CASE("screen notice: not visible before any post") {
    np::ScreenNotice s_Notice(6.0);
    CHECK_FALSE(s_Notice.Visible(0.0));
    CHECK_FALSE(s_Notice.Visible(100.0));
}

TEST_CASE("screen notice: a post shows it until now + seconds") {
    np::ScreenNotice s_Notice(6.0);
    s_Notice.Post();
    CHECK(s_Notice.Visible(10.0));
    CHECK(s_Notice.Visible(15.9));
    CHECK_FALSE(s_Notice.Visible(16.0));
    CHECK_FALSE(s_Notice.Visible(20.0));
}

TEST_CASE("screen notice: a second post restarts the clock from the frame that sees it") {
    np::ScreenNotice s_Notice(6.0);
    s_Notice.Post();
    CHECK(s_Notice.Visible(10.0));
    CHECK_FALSE(s_Notice.Visible(17.0));
    s_Notice.Post();
    CHECK(s_Notice.Visible(17.0));
    CHECK(s_Notice.Visible(22.9));
    CHECK_FALSE(s_Notice.Visible(23.0));
}

TEST_CASE("screen notice: a post while visible extends it") {
    np::ScreenNotice s_Notice(6.0);
    s_Notice.Post();
    CHECK(s_Notice.Visible(10.0));
    s_Notice.Post();
    CHECK(s_Notice.Visible(14.0));
    CHECK(s_Notice.Visible(19.9));
    CHECK_FALSE(s_Notice.Visible(20.0));
}

TEST_CASE("screen notice: two posts before a frame show one notice") {
    np::ScreenNotice s_Notice(6.0);
    s_Notice.Post();
    s_Notice.Post();
    CHECK(s_Notice.Visible(10.0));
    CHECK_FALSE(s_Notice.Visible(16.0));
}

TEST_CASE("screen notice: Hide ends it") {
    np::ScreenNotice s_Notice(6.0);
    s_Notice.Post();
    CHECK(s_Notice.Visible(10.0));
    s_Notice.Hide();
    CHECK_FALSE(s_Notice.Visible(11.0));
    // The next post shows it again.
    s_Notice.Post();
    CHECK(s_Notice.Visible(12.0));
}

// The setting turned off as the game thread posts: the post is dropped, not shown when it is turned back on.
TEST_CASE("screen notice: Hide drops a post not yet seen") {
    np::ScreenNotice s_Notice(6.0);
    s_Notice.Post();
    s_Notice.Hide();
    CHECK_FALSE(s_Notice.Visible(10.0));
}

TEST_CASE("screen notice: a clock that went back ends it") {
    np::ScreenNotice s_Notice(6.0);
    s_Notice.Post();
    CHECK(s_Notice.Visible(1000.0));
    // A new ImGui context restarts its clock at 0.
    CHECK_FALSE(s_Notice.Visible(0.0));
    CHECK_FALSE(s_Notice.Visible(3.0));
    s_Notice.Post();
    CHECK(s_Notice.Visible(4.0));
}

// (0.001 + 6) - 6 rounds above 0.001: the clock-back check must not end a notice just posted.
TEST_CASE("screen notice: a post is shown at a time that rounds against its duration") {
    np::ScreenNotice s_Notice(6.0);
    s_Notice.Post();
    CHECK(s_Notice.Visible(0.001));
    CHECK(s_Notice.Visible(0.001));
}

TEST_CASE("screen notice: the time left runs from 1 to 0 and starts over with a new post") {
    np::ScreenNotice s_Notice(6.0);
    CHECK(s_Notice.Remaining(10.0) == 0.0f);
    s_Notice.Post();
    REQUIRE(s_Notice.Visible(10.0));
    CHECK(s_Notice.Remaining(10.0) == doctest::Approx(1.0f));
    CHECK(s_Notice.Remaining(13.0) == doctest::Approx(0.5f));
    CHECK(s_Notice.Remaining(16.0) == 0.0f);
    s_Notice.Post();
    REQUIRE(s_Notice.Visible(14.0));
    CHECK(s_Notice.Remaining(14.0) == doctest::Approx(1.0f));
    s_Notice.Hide();
    CHECK(s_Notice.Remaining(14.0) == 0.0f);
}

TEST_CASE("screen notice: posts from another thread are seen") {
    np::ScreenNotice s_Notice(6.0);
    std::atomic<bool> s_Posted = false;

    std::thread s_Poster([&] {
        s_Notice.Post();
        s_Posted.store(true);
    });

    double s_Now = 0.0;
    bool s_Seen = false;

    while (!s_Seen) {
        const bool s_Done = s_Posted.load();
        s_Seen = s_Notice.Visible(s_Now);

        if (s_Done)
            REQUIRE(s_Seen);

        s_Now += 0.001;
    }

    s_Poster.join();
    CHECK(s_Notice.Visible(s_Now));
}
