#pragma once

namespace np {

// Accepts a control's activation unless one was accepted less than the window
// earlier. On the Steam Deck one touchscreen tap reaches ImGui as two clicks a
// few milliseconds apart; without this a toggle button flips twice.
class Debounce {
public:
    explicit constexpr Debounce(double p_WindowSeconds) : m_Window(p_WindowSeconds) {}

    // p_Now: a monotonic time in seconds (ImGui::GetTime()). A clock that
    // went back (a new ImGui context) accepts.
    bool Accept(double p_Now) {
        if (m_HasAccepted && p_Now >= m_LastAccepted && p_Now - m_LastAccepted < m_Window)
            return false;

        m_HasAccepted = true;
        m_LastAccepted = p_Now;
        return true;
    }

private:
    double m_Window;
    bool m_HasAccepted = false;
    double m_LastAccepted = 0.0;
};

// The window the overlay's buttons use for a tap.
inline constexpr double kTapDebounceSeconds = 0.25;

} // namespace np
