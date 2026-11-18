#pragma once

#include "EntityIds.h"

#include <cstdint>
#include <mutex>
#include <string_view>

namespace np {

// Keeps the Freelancer tools on the hardcore toggle (setting
// keep_tools_on_hardcore_toggle), and the tools and merces on Abort Campaign
// (setting keep_on_abort_campaign). Both the toggle and AbortCampaign start
// the safehouse timer kAbortItemsTimer, whose Out strips every
// Evergreen_LoseOnWounded item. Connection-driven input pins bypass the
// SignalInputPin hook, so the guard blocks the timer's Out instead, inside a
// window that the triggering output pin opens. A kept abort also blocks one
// kAbortMoneyPipe Out (the merces penalty). The campaign itself still ends.

enum class ToggleSignal : uint8_t {
    None,
    Toggle,    // kHardcoreToggle enableHardcore or disableHardcore
    Abort,     // kCampaignAborter AbortCampaign
    TimerOut,  // kAbortItemsTimer Out
    MoneyPipe, // kAbortMoneyPipe Out
};

// What an output pin signal is for the toggle guard. Called from the pin hook
// for every signal of a watched entity; allocation-free.
ToggleSignal ToggleSignalOf(uint64_t p_EntityId, uint32_t p_PinId);

// The toggle's pin name ("enableHardcore" or "disableHardcore"), or empty.
std::string_view TogglePinName(uint32_t p_PinId);

// The window between the toggle (or a kept abort) and the timer's Out, and
// the abort's merces window. The timer fires about a frame later, so 5 s is
// generous.
inline constexpr int64_t kToggleWindowMs = 5'000;

// The pending timer blocks and the abort's merces block.
//   OnToggle       adds a pending block (at most kMaxPending) and restarts
//                  the window.
//   OnAbort        drops the pending blocks, since the timer's next Out is
//                  the abort's. With p_Keep it adds one block for that Out
//                  and arms one merces block.
//   OnTimerOut     blocks, using one pending block, inside the window.
//   OnAbortSignal  blocks kAbortMoneyPipe Out once when armed, inside the
//                  abort's window.
//   Expire, ExpireAbort, Reset drop blocks past their window, or all of them.
// Thread-safe: pin hooks on any thread and the frame update.
class HardcoreToggleGuard {
public:
    static constexpr uint32_t kMaxPending = 8;

    struct TimerDecision {
        bool block = false;
        bool abort = false;        // the block is a kept abort's (else a toggle's); valid when block
        int64_t sinceToggleMs = 0; // since the latest toggle or kept abort; valid when block
        uint32_t togglePin = 0;    // the latest toggle's pin; valid when block and not abort
        uint32_t expired = 0;      // pending blocks dropped as past the window
    };

    struct AbortResult {
        uint32_t canceled = 0; // pending toggle blocks dropped
        bool tools = false;    // the timer's next Out will be blocked
        bool merces = false;   // kAbortMoneyPipe Out armed
    };

    struct AbortDecision {
        bool block = false;
        int64_t sinceAbortMs = 0; // valid when block
        bool expired = false;     // it was armed but past the window (now dropped)
    };

    void OnToggle(uint32_t p_PinId, int64_t p_NowMs);

    // p_Keep: setting keep_on_abort_campaign (tools and merces).
    AbortResult OnAbort(bool p_Keep, int64_t p_NowMs);

    TimerDecision OnTimerOut(int64_t p_NowMs);

    // p_Signal is MoneyPipe; anything else never blocks.
    AbortDecision OnAbortSignal(ToggleSignal p_Signal, int64_t p_NowMs);

    // The pending blocks dropped as past the window (0 when inside it).
    uint32_t Expire(int64_t p_NowMs);

    // Whether the abort's unused merces block was dropped as past its window.
    bool ExpireAbort(int64_t p_NowMs);

    // Every pending or armed block dropped (timer, merces).
    uint32_t Reset();

    uint32_t Pending() const;

private:
    mutable std::mutex m_Mutex;
    uint32_t m_Pending = 0;
    int64_t m_ToggleMs = 0;
    int64_t m_DeadlineMs = 0;
    uint32_t m_TogglePin = 0;
    bool m_PendingIsAbort = false; // the latest pending block is a kept abort's

    // The latest kept abort's merces block and its window.
    bool m_MercesArmed = false;
    int64_t m_AbortMs = 0;
    int64_t m_AbortDeadlineMs = 0;
};

} // namespace np
