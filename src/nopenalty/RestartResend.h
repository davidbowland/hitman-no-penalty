#pragma once

#include <cstdint>

namespace np {

// Whether a restart sent while the game was paused is sent once more. The game
// may ignore RestartLevel while paused, so if the mission has not reloaded
// kDelayMs after play resumes, it is sent again. Reset by a scene load or
// clear, which means the restart worked. Game thread only; times are
// steady_clock ms.
class RestartResend {
public:
    // No play-mode update for longer than this: the game is paused.
    static constexpr int64_t kPausedAfterMs = 500;
    // Longer than a working restart takes to reach its scene clear.
    static constexpr int64_t kDelayMs = 3000;

    // RestartLevel is about to be sent. p_LastPlayMs: the last play-mode update (0: none).
    void OnSend(int64_t p_NowMs, int64_t p_LastPlayMs) {
        m_Waiting = p_LastPlayMs == 0 || p_NowMs - p_LastPlayMs > kPausedAfterMs;
        m_ResumedAtMs = 0;
    }

    // A play-mode update. True once, when the restart is due to be sent again.
    bool OnPlayUpdate(int64_t p_NowMs) {
        if (!m_Waiting)
            return false;

        if (m_ResumedAtMs == 0)
            m_ResumedAtMs = p_NowMs;

        if (p_NowMs - m_ResumedAtMs < kDelayMs)
            return false;

        m_Waiting = false;
        return true;
    }

    void Reset() { m_Waiting = false; }

private:
    bool m_Waiting = false;
    int64_t m_ResumedAtMs = 0; // the first play-mode update since the send, 0 before it
};

} // namespace np
