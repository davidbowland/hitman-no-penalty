#include "HardcoreToggle.h"

#include "Pins.h"

#include <algorithm>
#include <utility>

namespace np {

ToggleSignal ToggleSignalOf(uint64_t p_EntityId, uint32_t p_PinId) {
    if (p_EntityId == kHardcoreToggle && (p_PinId == kEnableHardcorePin || p_PinId == kDisableHardcorePin))
        return ToggleSignal::Toggle;

    if (p_EntityId == kCampaignAborter && p_PinId == kAbortCampaignPin)
        return ToggleSignal::Abort;

    if (p_EntityId == kAbortItemsTimer && p_PinId == kOutPin)
        return ToggleSignal::TimerOut;

    if (p_EntityId == kAbortMoneyPipe && p_PinId == kOutPin)
        return ToggleSignal::MoneyPipe;

    return ToggleSignal::None;
}

std::string_view TogglePinName(uint32_t p_PinId) {
    if (p_PinId == kEnableHardcorePin)
        return "enableHardcore";

    if (p_PinId == kDisableHardcorePin)
        return "disableHardcore";

    return {};
}

void HardcoreToggleGuard::OnToggle(uint32_t p_PinId, int64_t p_NowMs) {
    std::lock_guard s_Lock(m_Mutex);

    // A window already past its deadline starts over.
    if (m_Pending > 0 && p_NowMs > m_DeadlineMs)
        m_Pending = 0;

    m_Pending = std::min(m_Pending + 1, kMaxPending);
    m_ToggleMs = p_NowMs;
    m_DeadlineMs = p_NowMs + kToggleWindowMs;
    m_TogglePin = p_PinId;
    m_PendingIsAbort = false;
}

HardcoreToggleGuard::AbortResult HardcoreToggleGuard::OnAbort(bool p_Keep, int64_t p_NowMs) {
    std::lock_guard s_Lock(m_Mutex);
    AbortResult s_Result;

    // The timer's next Out is the abort's (it restarts the timer), so the
    // toggle blocks queued before it never apply.
    s_Result.canceled = std::exchange(m_Pending, 0u);

    if (p_Keep) {
        m_Pending = 1;
        m_ToggleMs = p_NowMs;
        m_DeadlineMs = p_NowMs + kToggleWindowMs;
        m_PendingIsAbort = true;
        s_Result.tools = true;
    }

    // A second abort replaces the first's merces block.
    m_MercesArmed = p_Keep;
    m_AbortMs = p_NowMs;
    m_AbortDeadlineMs = p_NowMs + kToggleWindowMs;
    s_Result.merces = m_MercesArmed;
    return s_Result;
}

HardcoreToggleGuard::TimerDecision HardcoreToggleGuard::OnTimerOut(int64_t p_NowMs) {
    std::lock_guard s_Lock(m_Mutex);
    TimerDecision s_Decision;

    if (m_Pending == 0)
        return s_Decision;

    if (p_NowMs > m_DeadlineMs) {
        s_Decision.expired = std::exchange(m_Pending, 0u);
        return s_Decision;
    }

    --m_Pending;
    s_Decision.block = true;
    s_Decision.abort = m_PendingIsAbort;
    s_Decision.sinceToggleMs = p_NowMs - m_ToggleMs;
    s_Decision.togglePin = m_PendingIsAbort ? 0 : m_TogglePin;
    return s_Decision;
}

HardcoreToggleGuard::AbortDecision HardcoreToggleGuard::OnAbortSignal(ToggleSignal p_Signal, int64_t p_NowMs) {
    std::lock_guard s_Lock(m_Mutex);
    AbortDecision s_Decision;

    if (p_Signal != ToggleSignal::MoneyPipe || !m_MercesArmed)
        return s_Decision;

    // Used up either way: one block per abort.
    m_MercesArmed = false;

    if (p_NowMs > m_AbortDeadlineMs) {
        s_Decision.expired = true;
        return s_Decision;
    }

    s_Decision.block = true;
    s_Decision.sinceAbortMs = p_NowMs - m_AbortMs;
    return s_Decision;
}

uint32_t HardcoreToggleGuard::Expire(int64_t p_NowMs) {
    std::lock_guard s_Lock(m_Mutex);

    if (m_Pending == 0 || p_NowMs <= m_DeadlineMs)
        return 0;

    return std::exchange(m_Pending, 0u);
}

bool HardcoreToggleGuard::ExpireAbort(int64_t p_NowMs) {
    std::lock_guard s_Lock(m_Mutex);

    if (p_NowMs <= m_AbortDeadlineMs)
        return false;

    return std::exchange(m_MercesArmed, false);
}

uint32_t HardcoreToggleGuard::Reset() {
    std::lock_guard s_Lock(m_Mutex);
    const uint32_t s_Armed = std::exchange(m_MercesArmed, false) ? 1u : 0u;
    return std::exchange(m_Pending, 0u) + s_Armed;
}

uint32_t HardcoreToggleGuard::Pending() const {
    std::lock_guard s_Lock(m_Mutex);
    return m_Pending;
}

} // namespace np
