// The pause menu's Restart (setting pause_restart): its overlay status and the
// log-only watch of each restart's events. The patch package and its checks
// are in MenuPackageGlue.cpp; the pure logic is in PauseRestart.h.
#include "NoPenalty.h"

#include "ModLog.h"
#include "NpLogTopics.h"
#include "PauseRestart.h"

#include <string>

void NoPenalty::SetPauseRestartStatus(std::string p_Status) {
    UpdateSnapshot([&](OverlaySnapshot& p_Snapshot) { p_Snapshot.pauseRestart = std::move(p_Status); });
}

// Event hook. A restart's ContractFailed "OnRestartLevel" marks the next scene
// clear as a restart's (m_RestartEventSeen) and starts a log-only watch of the
// events up to the next ContractStart, naming penalty-looking ones
// (np::IsPenaltyLookingEvent). Covers the mod's restarts and the pause menu's.
void NoPenalty::TrackRestartEvent(std::string_view p_Name, std::string_view p_Json) {
    if (np::IsRestartEvent(p_Name, p_Json)) {
        m_RestartEventSeen.store(true);
        const bool s_Ours = m_RestartSentAtMs.load() != 0;
        OverlaySnapshot s_Snapshot;
        {
            std::lock_guard s_Lock(m_SnapshotMutex);
            s_Snapshot = m_Snapshot;
        }
        {
            std::lock_guard s_Lock(m_RestartWatchMutex);
            m_RestartWatch = RestartWatch {true, s_Ours, 0, {}};
        }

        LogTo(np::LogTopic::Restart,
              "restart: {} in {}{}: ContractFailed \"OnRestartLevel\"; watching up to ContractStart",
              s_Ours ? "NoPenalty's restart (death or prestige)" : "the game's own restart (the pause menu's Restart)",
              s_Snapshot.scene.empty() ? "<no scene>" : s_Snapshot.scene,
              s_Snapshot.isMission ? "" : " (not a Freelancer mission)");
        return;
    }

    std::lock_guard s_Lock(m_RestartWatchMutex);

    if (!m_RestartWatch.active)
        return;

    const char* s_Source = m_RestartWatch.ours ? "NoPenalty's restart" : "the game's own restart";

    if (p_Name == "ContractStart") {
        LogTo(np::LogTopic::Restart, "restart: {} reached ContractStart after {} other events; {}", s_Source,
              m_RestartWatch.events,
              m_RestartWatch.flagged.empty() ? std::string("no penalty-looking event in between")
                                             : "penalty-looking events in between: " + m_RestartWatch.flagged);
        m_RestartWatch = {};
        return;
    }

    ++m_RestartWatch.events;

    if (np::IsPenaltyLookingEvent(p_Name)) {
        m_RestartWatch.flagged += (m_RestartWatch.flagged.empty() ? "" : ", ") + std::string(p_Name);
        LogTo(np::LogTopic::Restart, "restart: {} sent after {}, before ContractStart", p_Name, s_Source);
    }
}
