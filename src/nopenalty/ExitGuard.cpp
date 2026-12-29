#include "ExitGuard.h"

#include "ExitBlocks.h"
#include "Text.h"

#include <algorithm>
#include <mutex>
#include <string>
#include <utility>

namespace np {

namespace {

static_assert(SwapPinHalves(kIncrementPin) == 0xC4EDD779);

// Read without the lock (see ExitGuard).
static_assert(std::atomic<ExitGuard::Status>::is_always_lock_free);
static_assert(std::atomic<uint8_t>::is_always_lock_free);

// A safehouse pair's position in the safehouse bits and marks.
size_t SafehouseIndex(BlockPair p_Pair) {
    return static_cast<size_t>(p_Pair) - static_cast<size_t>(BlockPair::SafehousePick);
}

uint8_t SafehouseBit(BlockPair p_Pair) {
    return static_cast<uint8_t>(1u << SafehouseIndex(p_Pair));
}

constexpr uint8_t kAllSafehouseBits = (1u << kSafehouseBlockPairs) - 1;

} // namespace

BlockPair BlockedPair(uint64_t p_EntityId, uint32_t p_PinId) {
    for (const BlockEntry& s_Block : kBlocks) {
        if (s_Block.entityId == p_EntityId && s_Block.pinId == p_PinId)
            return s_Block.pair;
    }

    return BlockPair::None;
}

bool PickCountsFailure(uint64_t p_EntityId, uint32_t p_PinId) {
    return (p_EntityId == kPickOnce && p_PinId == kOutPin) || (p_EntityId == kPickTwice && p_PinId == PinId("Out01"));
}

bool IsPauseExitSignal(uint64_t p_EntityId, uint32_t p_PinId) {
    return p_EntityId == kPauseExitSender && p_PinId == kEventReceivedPin;
}

bool HoldIncrements(bool p_KeepPlayable, KeepPlayableOutcome p_Outcome) {
    return p_KeepPlayable && p_Outcome == KeepPlayableOutcome::Pending;
}

bool ShouldAutoArm(bool p_Enabled, bool p_InLoadedMission, ExitState p_State, uint64_t p_EntityId, uint32_t p_PinId) {
    return p_Enabled && p_InLoadedMission && p_State != ExitState::Blocking && IsPauseExitSignal(p_EntityId, p_PinId);
}

bool IsMissionPair(BlockPair p_Pair) {
    return p_Pair >= BlockPair::GateOut && p_Pair <= BlockPair::TransientClear;
}

bool IsSafehousePair(BlockPair p_Pair) {
    return p_Pair >= BlockPair::SafehousePick && p_Pair <= BlockPair::SafehouseCampaign;
}

bool IsSafehouseScene(std::string_view p_SceneResource) {
    return ToLower(p_SceneResource).find("/snug/") != std::string::npos;
}

bool IsFrontendScene(std::string_view p_SceneResource) {
    return ToLower(p_SceneResource).find("/frontend/") != std::string::npos;
}

std::string_view DisarmReasonText(DisarmReason p_Reason) {
    switch (p_Reason) {
        case DisarmReason::None: return {};
        case DisarmReason::TimedOut: return "timed out";
        case DisarmReason::SceneChanged: return "scene changed";
        case DisarmReason::MissionLeft: return "mission left after blocking the penalty";
        case DisarmReason::ModUnload: return "mod unload";
        case DisarmReason::Restarted: return "the mission restarted after blocking the penalty";
    }

    return {};
}

PlayingScene PlayingSceneOf(bool p_IsSafehouse, bool p_IsFreelancerMission) {
    if (p_IsSafehouse)
        return PlayingScene::Safehouse;

    return p_IsFreelancerMission ? PlayingScene::FreelancerMission : PlayingScene::Other;
}

bool ExitGuard::Arm(int64_t p_NowMs, bool p_ForRestart) {
    std::lock_guard s_Lock(m_Mutex);

    if (m_Status.load().state == ExitState::Blocking)
        return false;

    m_ArmForRestart = p_ForRestart;
    m_BlockCount = 0;
    m_PairLogged.fill(false);
    m_SafehouseBlocked.fill(false);
    m_DeadlineMs = p_NowMs + kArmWindowMs;
    m_Status.store({ExitState::Armed, DisarmReason::None});
    return true;
}

bool ExitGuard::ForRestart() const {
    std::lock_guard s_Lock(m_Mutex);
    return m_ForRestart;
}

ExitGuard::Status ExitGuard::GetStatus() const {
    return m_Status.load();
}

int64_t ExitGuard::RemainingMs(int64_t p_NowMs) const {
    std::lock_guard s_Lock(m_Mutex);

    if (m_Status.load().state != ExitState::Armed)
        return 0;

    return std::max<int64_t>(m_DeadlineMs - p_NowMs, 0);
}

uint32_t ExitGuard::BlockCount() const {
    std::lock_guard s_Lock(m_Mutex);
    return m_BlockCount;
}

bool ExitGuard::SafehousePending(BlockPair p_Pair) const {
    return IsSafehousePair(p_Pair) && (m_SafehousePending.load() & SafehouseBit(p_Pair)) != 0;
}

bool ExitGuard::AnySafehousePending() const {
    return m_SafehousePending.load() != 0;
}

bool ExitGuard::SafehouseBlocked(BlockPair p_Pair) const {
    if (!IsSafehousePair(p_Pair))
        return false;

    std::lock_guard s_Lock(m_Mutex);
    return m_SafehouseBlocked[SafehouseIndex(p_Pair)];
}

uint32_t ExitGuard::TakeIncrements() {
    std::lock_guard s_Lock(m_Mutex);
    return std::exchange(m_QueuedIncrements, 0u);
}

uint32_t ExitGuard::QueuedIncrements() const {
    std::lock_guard s_Lock(m_Mutex);
    return m_QueuedIncrements;
}

bool ExitGuard::InSafehouseVisit() const {
    std::lock_guard s_Lock(m_Mutex);
    return m_InSafehouseVisit && m_SafehousePending.load() != 0;
}

void ExitGuard::RestoreSafehouse(int p_Unalert, AlertedAtStart p_AlertedAtStart, bool p_KeepPlayable,
                                 bool p_ForRestart) {
    std::lock_guard s_Lock(m_Mutex);
    m_SafehouseBlocked.fill(false);
    m_KeepPlayable = p_KeepPlayable;
    m_ForRestart = p_ForRestart;
    m_InSafehouseVisit = false;
    m_UnalertAlertedAtStart = p_AlertedAtStart;
    m_Unalert = p_Unalert < 0 && p_Unalert != kNoUnalert ? kUnknownTerritory : p_Unalert;
    m_SafehousePending.store(kAllSafehouseBits);
}

bool ExitGuard::ExpireArm(int64_t p_NowMs) {
    std::lock_guard s_Lock(m_Mutex);

    if (m_Status.load().state != ExitState::Armed || p_NowMs < m_DeadlineMs)
        return false;

    m_Status.store({ExitState::Idle, DisarmReason::TimedOut});
    return true;
}

DisarmReason ExitGuard::OnSceneCleared() {
    std::lock_guard s_Lock(m_Mutex);
    return Disarm(DisarmReason::SceneChanged, DisarmReason::None);
}

DisarmReason ExitGuard::OnSceneLoad() {
    std::lock_guard s_Lock(m_Mutex);
    return Disarm(DisarmReason::SceneChanged, DisarmReason::MissionLeft);
}

DisarmReason ExitGuard::OnRestartSceneLoad() {
    std::lock_guard s_Lock(m_Mutex);
    return Disarm(DisarmReason::SceneChanged, DisarmReason::None);
}

DisarmReason ExitGuard::OnMissionPlaying() {
    std::lock_guard s_Lock(m_Mutex);
    return Disarm(DisarmReason::None, DisarmReason::Restarted);
}

DisarmReason ExitGuard::Disarm(DisarmReason p_Armed, DisarmReason p_Blocking) {
    const ExitState s_State = m_Status.load().state;

    if (s_State == ExitState::Idle)
        return DisarmReason::None;

    const DisarmReason s_Reason = s_State == ExitState::Armed ? p_Armed : p_Blocking;

    if (s_Reason != DisarmReason::None)
        m_Status.store({ExitState::Idle, s_Reason});

    return s_Reason;
}

ExitGuard::Decision ExitGuard::OnSignal(BlockPair p_Pair, bool p_InMission, bool p_InSafehouse, int64_t p_NowMs,
                                        bool p_CountsFailure) {
    Decision s_Decision;

    // Decided before the lock: a pair that cannot block here never takes it.
    if (IsSafehousePair(p_Pair)) {
        if (!p_InSafehouse)
            return s_Decision;

        std::lock_guard s_Lock(m_Mutex);

        // Blocked for the whole safehouse scene: the bit is not cleared here.
        if ((m_SafehousePending.load() & SafehouseBit(p_Pair)) == 0)
            return s_Decision;

        s_Decision.block = true;
        s_Decision.firstOfPair = !std::exchange(m_SafehouseBlocked[SafehouseIndex(p_Pair)], true);

        // Vanilla counts the failure once per pick event (PickCountsFailure).
        if (p_Pair == BlockPair::SafehousePick && p_CountsFailure) {
            ++m_QueuedIncrements;
            s_Decision.queuedIncrement = true;
        }

        return s_Decision;
    }

    if (!IsMissionPair(p_Pair) || !p_InMission)
        return s_Decision;

    std::lock_guard s_Lock(m_Mutex);

    // Blocks while Blocking, or moves Armed (in time) to Blocking. The failure
    // receiver and the transient clear never move it to Blocking.
    if (m_Status.load().state != ExitState::Blocking) {
        const bool s_Unguarded = m_Status.load().state == ExitState::Idle || p_NowMs >= m_DeadlineMs;

        if (s_Unguarded || p_Pair == BlockPair::FailureReceiver || p_Pair == BlockPair::TransientClear) {
            // The failure gate runs unblocked: this attempt failed on its own,
            // so a death restart's protection must not cover it.
            if (s_Unguarded && p_Pair == BlockPair::GateOut && m_ForRestart)
                s_Decision.restartProtectionDropped = ClearSafehouseBits();

            return s_Decision;
        }

        s_Decision.firstBlock = true;
        m_InSafehouseVisit = false;
        m_UnalertAlertedAtStart = m_MissionAlertedAtStart;
        m_ForRestart = m_ArmForRestart;
        m_KeepPlayable = m_MissionTerritory >= 0;
        m_Unalert = m_MissionTerritory;
        m_SafehousePending.store(kAllSafehouseBits);
        m_Status.store({ExitState::Blocking, DisarmReason::None});
    }

    s_Decision.block = true;
    s_Decision.count = ++m_BlockCount;
    s_Decision.firstOfPair = !std::exchange(m_PairLogged[static_cast<size_t>(p_Pair) - 1], true);
    return s_Decision;
}

ExitGuard::PlayingEffect ExitGuard::OnScenePlaying(PlayingScene p_Scene, int64_t p_NowMs) {
    std::lock_guard s_Lock(m_Mutex);

    if (m_SafehousePending.load() == 0)
        return PlayingEffect::None;

    if (p_Scene == PlayingScene::Safehouse) {
        if (m_InSafehouseVisit)
            return PlayingEffect::None;

        m_SafehousePlayingMs = p_NowMs;
        m_InSafehouseVisit = true;
        return PlayingEffect::SafehousePlaying;
    }

    if (p_Scene == PlayingScene::Other)
        return PlayingEffect::None;

    // The restarted mission: the death's failure mark is still in the save,
    // so the next safehouse visit must stay protected.
    if (m_ForRestart)
        return PlayingEffect::KeptForRestart;

    return ClearSafehouseBits() ? PlayingEffect::FlagsCleared : PlayingEffect::None;
}

void ExitGuard::SetMissionTerritory(int p_Territory) {
    std::lock_guard s_Lock(m_Mutex);
    m_MissionAlertedAtStart = AlertedAtStart::Unknown;
    m_MissionTerritory = p_Territory < 0 && p_Territory != kNoUnalert ? kUnknownTerritory : p_Territory;
}

void ExitGuard::SetMissionAlertedAtStart(AlertedAtStart p_Value) {
    std::lock_guard s_Lock(m_Mutex);
    m_MissionAlertedAtStart = p_Value;
}

AlertedAtStart ExitGuard::MissionAlertedAtStart() const {
    std::lock_guard s_Lock(m_Mutex);
    return m_MissionAlertedAtStart;
}

bool ExitGuard::KeepPlayable() const {
    std::lock_guard s_Lock(m_Mutex);
    return m_KeepPlayable;
}

int ExitGuard::MissionTerritory() const {
    std::lock_guard s_Lock(m_Mutex);
    return m_MissionTerritory;
}

AlertedAtStart ExitGuard::UnalertAlertedAtStart() const {
    std::lock_guard s_Lock(m_Mutex);
    return m_UnalertAlertedAtStart;
}

int ExitGuard::PendingUnalert() const {
    std::lock_guard s_Lock(m_Mutex);
    return m_Unalert;
}

ExitGuard::FirstBlockRecord ExitGuard::GetFirstBlockRecord() const {
    std::lock_guard s_Lock(m_Mutex);
    return {m_Unalert, m_UnalertAlertedAtStart, m_KeepPlayable, m_ForRestart};
}

int ExitGuard::TakeUnalert(int64_t p_NowMs) {
    std::lock_guard s_Lock(m_Mutex);

    if (m_Unalert == kNoUnalert || !m_InSafehouseVisit ||
        (m_SafehousePending.load() & SafehouseBit(BlockPair::SafehouseCampaign)) == 0 ||
        p_NowMs - m_SafehousePlayingMs < kUnalertDelayMs)
        return kNoUnalert;

    return std::exchange(m_Unalert, kNoUnalert);
}

bool ExitGuard::OnSafehouseCleared() {
    std::lock_guard s_Lock(m_Mutex);
    return ClearSafehouseBits();
}

bool ExitGuard::DropRestartProtection() {
    std::lock_guard s_Lock(m_Mutex);

    if (!m_ForRestart || m_InSafehouseVisit)
        return false;

    return ClearSafehouseBits();
}

ExitGuard::UnloadResult ExitGuard::Unload() {
    std::lock_guard s_Lock(m_Mutex);
    UnloadResult s_Result;
    s_Result.disarmed = Disarm(DisarmReason::ModUnload, DisarmReason::ModUnload) != DisarmReason::None;
    s_Result.safehouseCleared = ClearSafehouseBits();
    return s_Result;
}

// Clears all bits, ForRestart and the pending un-alert; true when a bit was set.
bool ExitGuard::ClearSafehouseBits() {
    m_Unalert = kNoUnalert;
    m_ForRestart = false;

    if (m_SafehousePending.exchange(0) == 0)
        return false;

    m_InSafehouseVisit = false;
    return true;
}

} // namespace np
