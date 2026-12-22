#include "doctest.h"

#include "RestartResend.h"

TEST_CASE("restart resend: a restart ignored while paused is sent once more after play resumes") {
    np::RestartResend s_Resend;
    s_Resend.OnSend(10'000, 5'000);

    CHECK_FALSE(s_Resend.OnPlayUpdate(60'000)); // resumed: the delay starts here, not at the send
    CHECK_FALSE(s_Resend.OnPlayUpdate(61'000));
    CHECK(s_Resend.OnPlayUpdate(64'000));

    s_Resend.OnSend(64'000, 64'000); // the second send, in play
    CHECK_FALSE(s_Resend.OnPlayUpdate(64'016));
    CHECK_FALSE(s_Resend.OnPlayUpdate(90'000));
}

TEST_CASE("restart resend: a restart sent in play is never sent again") {
    np::RestartResend s_Resend;
    s_Resend.OnSend(10'000, 9'984);

    CHECK_FALSE(s_Resend.OnPlayUpdate(10'016));
    CHECK_FALSE(s_Resend.OnPlayUpdate(60'000));
}

TEST_CASE("restart resend: a reload or an exit cancels it") {
    np::RestartResend s_Resend;
    s_Resend.OnSend(10'000, 5'000);
    CHECK_FALSE(s_Resend.OnPlayUpdate(11'000));
    s_Resend.Reset();

    CHECK_FALSE(s_Resend.OnPlayUpdate(60'000));
    CHECK_FALSE(s_Resend.OnPlayUpdate(90'000));
}
