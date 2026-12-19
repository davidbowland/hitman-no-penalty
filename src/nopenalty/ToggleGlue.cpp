// The hardcore toggle and abort signals, and the toggle guard's timers.
#include "NoPenalty.h"

#include "NoPenaltyInternal.h"
#include "ModLog.h"
#include "NpLogTopics.h"

#include <string>
#include <string_view>
#include <utility>

using namespace npglue;

// The toggle guard's part of a pin signal: whether to block it
// (np::kAbortItemsTimer Out, or np::kAbortMoneyPipe Out after a kept abort).
// Pin hook, any thread; rare, so it may log. The decision is made before
// logging, and a logging failure does not undo it.
bool NoPenalty::OnToggleSignal(np::ToggleSignal p_Signal, uint32_t p_PinId) {
    // The toggle is ignored with its setting off (the guard runs for the
    // abort settings too).
    if (p_Signal == np::ToggleSignal::Toggle && !m_KeepToolsOnToggle)
        return false;

    if (p_Signal == np::ToggleSignal::MoneyPipe)
        return OnAbortSignal(p_Signal);

    const int64_t s_Now = SteadyNowMs();
    np::HardcoreToggleGuard::TimerDecision s_Decision {};
    np::HardcoreToggleGuard::AbortResult s_Abort {};

    if (p_Signal == np::ToggleSignal::Toggle)
        m_ToggleGuard.OnToggle(p_PinId, s_Now);
    else if (p_Signal == np::ToggleSignal::Abort)
        s_Abort = m_ToggleGuard.OnAbort(m_KeepOnAbort, s_Now);
    else if (p_Signal == np::ToggleSignal::TimerOut)
        s_Decision = m_ToggleGuard.OnTimerOut(s_Now);

    GuardedHook("hardcore toggle: logging", [&] {
        // A block or a pass-through: its line, also kept for the bug report whether or not the topic is on.
        const auto s_Kept = [this](std::string p_Line) {
            LogTo(np::LogTopic::KeptItems, "{}", p_Line);
            NoteKeptItems(std::move(p_Line));
        };

        if (p_Signal == np::ToggleSignal::Abort && (s_Abort.tools || s_Abort.merces)) {
            LogTo(np::LogTopic::KeptItems,
                  "abort campaign: {:016x} AbortCampaign seen{}; blocking {:016x} Out (items) and "
                  "{:016x} Out (merces) for {} s{}",
                  np::kCampaignAborter, m_IsSafehouse.load() ? " in the safehouse" : "", np::kAbortItemsTimer,
                  np::kAbortMoneyPipe, np::kToggleWindowMs / 1000,
                  s_Abort.canceled > 0
                      ? fmt::format(" ({} pending hardcore toggle block(s) canceled)", s_Abort.canceled)
                      : std::string());
        }
        else if (p_Signal == np::ToggleSignal::Toggle) {
            LogTo(np::LogTopic::KeptItems,
                  "hardcore toggle: {:016x} {} seen{}; blocking {:016x} Out for {} s unless "
                  "AbortCampaign comes first ({} pending)",
                  np::kHardcoreToggle, np::TogglePinName(p_PinId), m_IsSafehouse.load() ? " in the safehouse" : "",
                  np::kAbortItemsTimer, np::kToggleWindowMs / 1000, m_ToggleGuard.Pending());
        }
        else if (p_Signal == np::ToggleSignal::Abort) {
            LogTo(np::LogTopic::KeptItems, "hardcore toggle: {:016x} AbortCampaign seen; {}", np::kCampaignAborter,
                  s_Abort.canceled > 0 ? fmt::format("{} pending toggle block(s) canceled", s_Abort.canceled)
                                       : std::string("no toggle block pending"));
        }
        else if (s_Decision.block && s_Decision.abort) {
            s_Kept(fmt::format("abort campaign: blocked {:016x} Out (item removal) {} ms after "
                               "AbortCampaign: tools kept",
                               np::kAbortItemsTimer, s_Decision.sinceToggleMs));
        }
        else if (s_Decision.block) {
            // Only the item reset ("Reset items lost on wounded after one
            // frame") is blocked; the toggle's HardcoreEnabled, seed save and
            // "Campaign selected" SetFalse run as usual.
            s_Kept(fmt::format("hardcore toggle: blocked {:016x} Out (item reset) {} ms after {}: tools kept",
                               np::kAbortItemsTimer, s_Decision.sinceToggleMs,
                               np::TogglePinName(s_Decision.togglePin)));
        }
        else if (s_Decision.expired > 0) {
            s_Kept(fmt::format("hardcore toggle: {:016x} Out not blocked: {} pending block(s) were past the {} s "
                               "window",
                               np::kAbortItemsTimer, s_Decision.expired, np::kToggleWindowMs / 1000));
        }
        else {
            // Not kept for the report: a routine safehouse timer fires this, and would replace the decision before it.
            LogTo(np::LogTopic::KeptItems, "hardcore toggle: {:016x} Out not blocked: no toggle pending",
                  np::kAbortItemsTimer);
        }
    });

    return s_Decision.block;
}

// The abort's merces signal: blocked once after a kept abort. Otherwise it
// passes silently, because the same pipe runs on every mission exit, where
// the exit guard decides.
bool NoPenalty::OnAbortSignal(np::ToggleSignal p_Signal) {
    const np::HardcoreToggleGuard::AbortDecision s_Decision = m_ToggleGuard.OnAbortSignal(p_Signal, SteadyNowMs());

    GuardedHook("abort campaign: logging", [&] {
        // A block or a pass-through: its line, also kept for the bug report whether or not the topic is on.
        const auto s_Kept = [this](std::string p_Line) {
            LogTo(np::LogTopic::KeptItems, "{}", p_Line);
            NoteKeptItems(std::move(p_Line));
        };

        if (s_Decision.block) {
            s_Kept(fmt::format("abort campaign: blocked {:016x} Out (merces penalty) {} ms after "
                               "AbortCampaign: merces kept",
                               np::kAbortMoneyPipe, s_Decision.sinceAbortMs));
        }
        else if (s_Decision.expired) {
            s_Kept(fmt::format("abort campaign: {:016x} Out not blocked: more than {} s after AbortCampaign",
                               np::kAbortMoneyPipe, np::kToggleWindowMs / 1000));
        }
    });

    return s_Decision.block;
}

// Frame update and overlay draw (CheckExitGuardTimers): drops toggle and abort blocks past their window.
void NoPenalty::CheckToggleGuardTimers() {
    const int64_t s_Now = SteadyNowMs();

    if (const uint32_t s_Expired = m_ToggleGuard.Expire(s_Now))
        LogTo(np::LogTopic::KeptItems, "hardcore toggle: no {:016x} Out within {} s; {} pending block(s) dropped",
              np::kAbortItemsTimer, np::kToggleWindowMs / 1000, s_Expired);

    if (m_ToggleGuard.ExpireAbort(s_Now))
        LogTo(np::LogTopic::KeptItems,
              "abort campaign: no {:016x} Out within {} s of AbortCampaign; nothing blocked for "
              "merces",
              np::kAbortMoneyPipe, np::kToggleWindowMs / 1000);
}

// Scene load and clear: no pending block carries into another scene.
void NoPenalty::ResetToggleGuard(std::string_view p_Why) {
    if (const uint32_t s_Dropped = m_ToggleGuard.Reset())
        LogTo(np::LogTopic::KeptItems, "hardcore toggle: {} pending block(s) dropped: {}", s_Dropped, p_Why);
}
