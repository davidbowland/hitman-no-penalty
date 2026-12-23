#pragma once

#include <atomic>
#include <cstdint>

namespace np {

// A notice drawn for a while after each Post. Post from any thread; Visible from the render thread only.
class ScreenNotice {
public:
    explicit ScreenNotice(double p_Seconds) : m_Seconds(p_Seconds) {}

    // Any thread: show it (again) from the next Visible.
    void Post() { m_Serial.fetch_add(1, std::memory_order_release); }

    // Render thread: a new Post starts the clock at p_NowSeconds (ImGui::GetTime()). A clock that went back (a new
    // ImGui context) ends the notice.
    bool Visible(double p_NowSeconds) {
        const uint32_t s_Serial = m_Serial.load(std::memory_order_acquire);

        if (s_Serial != m_Seen) {
            m_Seen = s_Serial;
            m_From = p_NowSeconds;
            m_Until = p_NowSeconds + m_Seconds;
        }

        if (p_NowSeconds < m_From)
            m_Until = 0.0;

        return p_NowSeconds < m_Until;
    }

    // Render thread: the part of its time left, from 1 at its first Visible to 0 at its end (0: not showing).
    float Remaining(double p_NowSeconds) const {
        if (p_NowSeconds < m_From || p_NowSeconds >= m_Until)
            return 0.0f;

        return static_cast<float>((m_Until - p_NowSeconds) / m_Seconds);
    }

    // Render thread: end the one showing now, and drop a post not yet seen.
    void Hide() {
        m_Seen = m_Serial.load(std::memory_order_acquire);
        m_Until = 0.0;
    }

private:
    double m_Seconds;
    std::atomic<uint32_t> m_Serial = 0;
    uint32_t m_Seen = 0;  // render thread
    double m_From = 0.0;  // render thread: when the last Post was seen
    double m_Until = 0.0; // render thread
};

} // namespace np
