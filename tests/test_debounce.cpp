#include "doctest.h"

#include "Debounce.h"

TEST_CASE("debounce: a tap is accepted once per window") {
    np::Debounce s_Tap(0.25);
    CHECK(s_Tap.Accept(0.0));
    CHECK_FALSE(s_Tap.Accept(0.01));
    CHECK_FALSE(s_Tap.Accept(0.24));
    CHECK(s_Tap.Accept(0.25));
}

TEST_CASE("debounce: a clock reset accepts the next tap") {
    np::Debounce s_Tap(0.25);
    CHECK(s_Tap.Accept(1000.0));
    // A new ImGui context restarts its clock at 0: the tap is accepted.
    CHECK(s_Tap.Accept(0.0));
    CHECK_FALSE(s_Tap.Accept(0.1));
    CHECK(s_Tap.Accept(0.3));
}
