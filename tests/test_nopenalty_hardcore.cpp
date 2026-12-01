#include "doctest.h"

#include "HardcoreToggle.h"
#include "PrestigeRestart.h"
#include "Watch.h"

#include <Glacier/Hash.h>

#include <cstdint>
#include <optional>
#include <string_view>

namespace {

constexpr uint32_t Crc(std::string_view p_Name) {
    return Hash::Crc32(p_Name.data(), p_Name.size());
}

const uint32_t kEnable = Crc("enableHardcore");
const uint32_t kDisable = Crc("disableHardcore");

} // namespace

TEST_CASE("hardcore toggle: the pins the guard reacts to") {
    CHECK(np::ToggleSignalOf(np::kHardcoreToggle, kEnable) == np::ToggleSignal::Toggle);
    CHECK(np::ToggleSignalOf(np::kHardcoreToggle, kDisable) == np::ToggleSignal::Toggle);
    CHECK(np::ToggleSignalOf(np::kCampaignAborter, Crc("AbortCampaign")) == np::ToggleSignal::Abort);
    CHECK(np::ToggleSignalOf(np::kAbortItemsTimer, Crc("Out")) == np::ToggleSignal::TimerOut);
    CHECK(np::ToggleSignalOf(np::kAbortMoneyPipe, Crc("Out")) == np::ToggleSignal::MoneyPipe);

    // Other pins of the same entities, and the same pins elsewhere.
    CHECK(np::ToggleSignalOf(np::kAbortItemsTimer, Crc("In")) == np::ToggleSignal::None);
    CHECK(np::ToggleSignalOf(np::kAbortMoneyPipe, Crc("In")) == np::ToggleSignal::None);
    // The campaign reset's abort fork into the player rank is not blocked.
    CHECK(np::ToggleSignalOf(0x1c0f66e39d1a544b, Crc("Out01")) == np::ToggleSignal::None);
    CHECK(np::ToggleSignalOf(np::kAbortItemsTimer, Crc("Out01")) == np::ToggleSignal::None);
    CHECK(np::ToggleSignalOf(np::kHardcoreToggle, Crc("Out")) == np::ToggleSignal::None);
    CHECK(np::ToggleSignalOf(np::kCampaignAborter, kEnable) == np::ToggleSignal::None);
    CHECK(np::ToggleSignalOf(0x95f3f7d39b65e321, Crc("Out")) == np::ToggleSignal::None);

    CHECK(np::TogglePinName(kEnable) == "enableHardcore");
    CHECK(np::TogglePinName(kDisable) == "disableHardcore");
    CHECK(np::TogglePinName(Crc("Out")).empty());
}

TEST_CASE("hardcore toggle: every blocked entity is watched") {
    CHECK(np::WatchedIndex(np::kHardcoreToggle).has_value());
    CHECK(np::WatchedIndex(np::kCampaignAborter).has_value());
    CHECK(np::WatchedIndex(np::kAbortItemsTimer).has_value());
    CHECK(np::WatchedIndex(np::kAbortMoneyPipe).has_value());
    CHECK_FALSE(np::WatchedIndex(0x1c0f66e39d1a544b).has_value());
}

TEST_CASE("hardcore toggle: a kept abort keeps tools and merces") {
    np::HardcoreToggleGuard s_Guard;

    SUBCASE("kept abort: the timer and the merces pipe are blocked once each") {
        const auto s_Abort = s_Guard.OnAbort(true, 1'000);
        CHECK(s_Abort.tools);
        CHECK(s_Abort.merces);
        CHECK(s_Guard.Pending() == 1);

        // In the game the merces pipe fires in the same ms and the timer about 260 ms later.
        const auto s_Merces = s_Guard.OnAbortSignal(np::ToggleSignal::MoneyPipe, 1'000);
        CHECK(s_Merces.block);
        CHECK(s_Merces.sinceAbortMs == 0);
        CHECK_FALSE(s_Guard.OnAbortSignal(np::ToggleSignal::MoneyPipe, 1'010).block);

        const auto s_Timer = s_Guard.OnTimerOut(1'260);
        CHECK(s_Timer.block);
        CHECK(s_Timer.abort);
        CHECK(s_Timer.sinceToggleMs == 260);
        CHECK(s_Timer.togglePin == 0);
        CHECK_FALSE(s_Guard.OnTimerOut(1'280).block);
    }

    SUBCASE("setting off: tools and merces go as in vanilla") {
        const auto s_Abort = s_Guard.OnAbort(false, 1'000);
        CHECK_FALSE(s_Abort.tools);
        CHECK_FALSE(s_Abort.merces);
        CHECK_FALSE(s_Guard.OnAbortSignal(np::ToggleSignal::MoneyPipe, 1'001).block);
        CHECK_FALSE(s_Guard.OnTimerOut(1'260).block);
    }

    SUBCASE("no abort: the merces pipe passes (the exit guard decides the mission's pipe)") {
        CHECK_FALSE(s_Guard.OnAbortSignal(np::ToggleSignal::MoneyPipe, 1'000).block);
        CHECK_FALSE(s_Guard.OnAbortSignal(np::ToggleSignal::TimerOut, 1'000).block);
    }

    SUBCASE("a toggle's pending blocks become the abort's single block") {
        s_Guard.OnToggle(kEnable, 1'000);
        s_Guard.OnToggle(kDisable, 1'100);
        const auto s_Abort = s_Guard.OnAbort(true, 1'200);
        CHECK(s_Abort.canceled == 2);
        CHECK(s_Abort.tools);
        CHECK(s_Guard.Pending() == 1);

        const auto s_Timer = s_Guard.OnTimerOut(1'300);
        CHECK(s_Timer.block);
        CHECK(s_Timer.abort);
        CHECK(s_Timer.sinceToggleMs == 100);
        CHECK_FALSE(s_Guard.OnTimerOut(1'310).block);
    }

    SUBCASE("a toggle after a kept abort is a toggle's block") {
        s_Guard.OnAbort(true, 1'000);
        s_Guard.OnToggle(kEnable, 1'100);
        const auto s_Timer = s_Guard.OnTimerOut(1'200);
        CHECK(s_Timer.block);
        CHECK_FALSE(s_Timer.abort);
        CHECK(s_Timer.togglePin == kEnable);
    }

    SUBCASE("signals past the window are not blocked") {
        s_Guard.OnAbort(true, 1'000);
        const auto s_Late = s_Guard.OnAbortSignal(np::ToggleSignal::MoneyPipe, 1'000 + np::kToggleWindowMs + 1);
        CHECK_FALSE(s_Late.block);
        CHECK(s_Late.expired);

        const auto s_Timer = s_Guard.OnTimerOut(1'000 + np::kToggleWindowMs + 1);
        CHECK_FALSE(s_Timer.block);
        CHECK(s_Timer.expired == 1);
    }

    SUBCASE("expire drops the abort's unused merces block only past the window") {
        s_Guard.OnAbort(true, 1'000);
        CHECK_FALSE(s_Guard.ExpireAbort(1'000 + np::kToggleWindowMs));
        CHECK(s_Guard.ExpireAbort(1'000 + np::kToggleWindowMs + 1));
        CHECK(s_Guard.Expire(1'000 + np::kToggleWindowMs + 1) == 1);
        CHECK_FALSE(s_Guard.ExpireAbort(1'000'000));
    }

    SUBCASE("expire after the merces block was used drops nothing") {
        s_Guard.OnAbort(true, 1'000);
        CHECK(s_Guard.OnAbortSignal(np::ToggleSignal::MoneyPipe, 1'000).block);
        CHECK_FALSE(s_Guard.ExpireAbort(1'000 + np::kToggleWindowMs + 1));
    }

    SUBCASE("reset drops the abort's blocks") {
        s_Guard.OnAbort(true, 1'000);
        CHECK(s_Guard.Reset() == 2);
        CHECK(s_Guard.Reset() == 0);
        CHECK_FALSE(s_Guard.OnTimerOut(1'010).block);
        CHECK_FALSE(s_Guard.OnAbortSignal(np::ToggleSignal::MoneyPipe, 1'010).block);
    }

    SUBCASE("a second abort replaces the first's blocks") {
        s_Guard.OnAbort(true, 1'000);
        const auto s_Second = s_Guard.OnAbort(false, 2'000);
        CHECK_FALSE(s_Second.tools);
        CHECK(s_Second.canceled == 1);
        CHECK_FALSE(s_Guard.OnAbortSignal(np::ToggleSignal::MoneyPipe, 2'000).block);
        CHECK_FALSE(s_Guard.OnTimerOut(2'260).block);
    }
}

TEST_CASE("hardcore toggle: only the toggle's item reset is blocked") {
    np::HardcoreToggleGuard s_Guard;

    SUBCASE("no toggle: the timer passes (Abort Campaign's own reset)") {
        CHECK_FALSE(s_Guard.OnTimerOut(1'000).block);
    }

    SUBCASE("toggle then timer within the window: blocked once") {
        s_Guard.OnToggle(kEnable, 1'000);
        CHECK(s_Guard.Pending() == 1);

        const auto s_Decision = s_Guard.OnTimerOut(1'020);
        CHECK(s_Decision.block);
        CHECK(s_Decision.sinceToggleMs == 20);
        CHECK(s_Decision.togglePin == kEnable);
        CHECK(s_Guard.Pending() == 0);

        // A later reset (an abort's) is not blocked.
        CHECK_FALSE(s_Guard.OnTimerOut(1'040).block);
    }

    SUBCASE("abort after the toggle cancels it") {
        s_Guard.OnToggle(kDisable, 1'000);
        CHECK(s_Guard.OnAbort(false, 1'010).canceled == 1);
        CHECK_FALSE(s_Guard.OnTimerOut(1'020).block);
    }

    SUBCASE("abort with nothing pending") {
        const auto s_Abort = s_Guard.OnAbort(false, 1'000);
        CHECK(s_Abort.canceled == 0);
        CHECK_FALSE(s_Abort.tools);
        CHECK_FALSE(s_Abort.merces);
        CHECK(s_Guard.Pending() == 0);
    }

    SUBCASE("timer at the deadline is blocked, past it is not") {
        s_Guard.OnToggle(kEnable, 1'000);
        CHECK(s_Guard.OnTimerOut(1'000 + np::kToggleWindowMs).block);

        s_Guard.OnToggle(kEnable, 10'000);
        const auto s_Late = s_Guard.OnTimerOut(10'000 + np::kToggleWindowMs + 1);
        CHECK_FALSE(s_Late.block);
        CHECK(s_Late.expired == 1);
        CHECK(s_Guard.Pending() == 0);
    }

    SUBCASE("two toggles in the window: two blocks; the window follows the latest") {
        s_Guard.OnToggle(kEnable, 1'000);
        s_Guard.OnToggle(kDisable, 3'000);
        CHECK(s_Guard.Pending() == 2);

        const auto s_First = s_Guard.OnTimerOut(7'000); // past the first toggle's window, inside the second's
        CHECK(s_First.block);
        CHECK(s_First.sinceToggleMs == 4'000);
        CHECK(s_First.togglePin == kDisable);
        CHECK(s_Guard.OnTimerOut(7'010).block);
        CHECK_FALSE(s_Guard.OnTimerOut(7'020).block);
    }

    SUBCASE("a toggle after an expired window starts over") {
        s_Guard.OnToggle(kEnable, 1'000);
        s_Guard.OnToggle(kEnable, 1'000 + np::kToggleWindowMs + 1);
        CHECK(s_Guard.Pending() == 1);
    }

    SUBCASE("pending blocks are capped") {
        for (int i = 0; i < 20; ++i)
            s_Guard.OnToggle(kEnable, 1'000 + i);

        CHECK(s_Guard.Pending() == np::HardcoreToggleGuard::kMaxPending);
    }

    SUBCASE("expire drops pending blocks only past the window") {
        s_Guard.OnToggle(kEnable, 1'000);
        CHECK(s_Guard.Expire(1'000 + np::kToggleWindowMs) == 0);
        CHECK(s_Guard.Pending() == 1);
        CHECK(s_Guard.Expire(1'000 + np::kToggleWindowMs + 1) == 1);
        CHECK(s_Guard.Pending() == 0);
        CHECK(s_Guard.Expire(1'000'000) == 0);
    }

    SUBCASE("reset drops pending blocks") {
        s_Guard.OnToggle(kEnable, 1'000);
        CHECK(s_Guard.Reset() == 1);
        CHECK(s_Guard.Reset() == 0);
        CHECK_FALSE(s_Guard.OnTimerOut(1'010).block);
    }
}

TEST_CASE("hardcore toggle: the hardcore state read from a pin") {
    constexpr uint64_t kMissionEnabled = 0x0267af13f702b1fe;
    constexpr uint64_t kSafehouseEnabled = 0x8c7dbe5a3a13ff61;
    constexpr uint64_t kIsHC = 0x710f745a3ba993f2;
    constexpr uint64_t kCpdHardcore = 0x81a3d5c73bf7382e;

    CHECK(np::HardcoreFromPin(kMissionEnabled, Crc("OnTrue"), std::nullopt) == true);
    CHECK(np::HardcoreFromPin(kSafehouseEnabled, Crc("OnFalse"), std::nullopt) == false);
    CHECK(np::HardcoreFromPin(kSafehouseEnabled, Crc("OnValue"), true) == true);
    CHECK_FALSE(np::HardcoreFromPin(kMissionEnabled, Crc("OnValue"), std::nullopt).has_value());

    CHECK(np::HardcoreFromPin(kIsHC, Crc("PollTrue"), std::nullopt) == true);
    CHECK(np::HardcoreFromPin(kIsHC, Crc("PollFalse"), std::nullopt) == false);
    CHECK_FALSE(np::HardcoreFromPin(kIsHC, Crc("PollValue"), true).has_value());

    CHECK(np::HardcoreFromPin(np::kHardcoreToggle, kEnable, std::nullopt) == true);
    CHECK(np::HardcoreFromPin(np::kHardcoreToggle, kDisable, std::nullopt) == false);

    CHECK(np::HardcoreFromPin(kCpdHardcore, Crc("OnValue"), false) == false);
    CHECK_FALSE(np::HardcoreFromPin(kCpdHardcore, Crc("OnValue"), std::nullopt).has_value());

    CHECK_FALSE(np::HardcoreFromPin(0xf8e225818a720b04, Crc("OnTrue"), true).has_value());

    CHECK(np::HardcoreText(std::nullopt) == "unknown");
    CHECK(np::HardcoreText(false) == "off");
    CHECK(np::HardcoreText(true) == "on");
}
