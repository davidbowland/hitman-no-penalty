// The safehouse arrival blocks and the requested wounded clear.
#include "NoPenalty.h"

#include "CpdWrite.h"
#include "NoPenaltyInternal.h"
#include "ModLog.h"
#include "NpLogTopics.h"

#include <algorithm>
#include <exception>
#include <optional>
#include <string_view>

using np::LogError;
using namespace npglue;

namespace {

// OnArrivalPin's catch handlers: a failure to log the failure is swallowed, so
// OnArrivalPin never throws (OnPin's block depends on it).
void LogArrivalLogFailure(const char* p_What) noexcept {
    try {
        LogError("arrival: logging failed: {}", p_What);
    }
    catch (...) {
        // Nothing is left to report it with.
    }
}

} // namespace

// An arrival pin (np::ArrivalBlock) in the protected safehouse visit. When
// p_Blocked, sends its replacement input (p_Target) in its place and requests
// the HeroWounded write-back where it applies. Otherwise the replacement's
// target was not found (p_Missing) and the pin runs as in vanilla. Pin hook,
// any thread; rare (once per arrival); never throws.
void NoPenalty::OnArrivalPin(uint64_t p_EntityId, np::ArrivalBlock p_Block, bool p_Blocked, const ZEntityRef& p_Target,
                             std::string_view p_Missing) {
    const auto s_Replacement = np::ArrivalReplacementOf(p_Block);

    // Outside the try below: a log line that throws must not fall through to
    // the HeroWounded request of a pin that was not blocked.
    if (!p_Blocked) {
        try {
            LogTo(np::LogTopic::Exit, "arrival: not blocked {:016x} {}: {} not found ({})", p_EntityId,
                  np::ArrivalBlockText(p_Block), s_Replacement ? s_Replacement->name : std::string_view(), p_Missing);
        }
        catch (const std::exception& e) {
            LogArrivalLogFailure(e.what());
        }
        catch (...) {
            LogArrivalLogFailure("unknown exception");
        }

        return;
    }

    try {
        LogTo(np::LogTopic::Exit, "arrival: blocked {:016x} {}{}", p_EntityId, np::ArrivalBlockText(p_Block),
              s_Replacement
                  ? fmt::format("; sending {:016x} {} in its place", s_Replacement->entity, s_Replacement->name)
                  : std::string("; nothing sent in its place"));
    }
    catch (const std::exception& e) {
        LogArrivalLogFailure(e.what());
    }
    catch (...) {
        LogArrivalLogFailure("unknown exception");
    }

    if (np::ArrivalClearsWounded(p_Block))
        m_Exit.heroWoundedClearRequested.store(true);

    if (!s_Replacement || !p_Target)
        return;

    // Tags this input's pin line; cleared even if the call throws.
    struct SendingArrival {
        explicit SendingArrival(uint64_t p_Entity) { t_SendingArrival = p_Entity; }
        ~SendingArrival() { t_SendingArrival = 0; }
    };

    const char* s_Failure = nullptr;

    try {
        const SendingArrival s_Tag(s_Replacement->entity);
        const PinSignal s_Signal {p_Target.m_pObj, s_Replacement->pinId, PinPayload::None, {}};

        if (const DWORD s_Code = SafeSignalInputPin(&s_Signal)) {
            LogFaultOnce(m_Exit.loggedArrivalSignalFault, "arrival: signaling the replacement's input pin", s_Code);
            s_Failure = "a fault";
        }
    }
    catch (...) {
        s_Failure = "an exception";
    }

    try {
        LogTo(np::LogTopic::Exit, "arrival: sent {:016x} {} (0x{:08X}){}", s_Replacement->entity, s_Replacement->name,
              s_Replacement->pinId, s_Failure ? fmt::format(": failed with {}", s_Failure) : std::string());
    }
    catch (const std::exception& e) {
        LogArrivalLogFailure(e.what());
    }
    catch (...) {
        LogArrivalLogFailure("unknown exception");
    }
}

// Game thread, each frame update: once the protected safehouse visit reached
// playing, runs the HeroWounded write-back OnArrivalPin requested. Writes the
// CPD bool "Wounded" (saved as HeroWounded) false, as the death restart does,
// so the save no longer sends 47 to the infirmary. Dropped when the safehouse
// scene ends first.
void NoPenalty::RunRequestedWoundedClear() {
    if (!m_Exit.heroWoundedClearRequested.load())
        return;

    if (!m_IsSafehouse.load()) {
        if (m_Exit.heroWoundedClearRequested.exchange(false))
            LogTo(np::LogTopic::Exit, "arrival: HeroWounded not written false: the safehouse scene ended first");
        return;
    }

    if (!m_ExitGuard.InSafehouseVisit())
        return;

    if (!m_Exit.heroWoundedClearRequested.exchange(false))
        return;

    const auto s_Values = np::DeathCpdValues();
    const auto s_Found = std::ranges::find(s_Values, std::string_view("HeroWounded"), &np::DeathCpdValue::cpdKey);

    if (s_Found == s_Values.end())
        return;

    const np::DeathCpdValue& s_Value = *s_Found;
    ZEntityRef s_Entity;
    std::string s_Text;
    const std::optional<int32_t> s_Now = ReadCpd(s_Value, &s_Entity, &s_Text);

    if (!s_Now) {
        LogTo(np::LogTopic::Exit, "arrival: {} ({}) not read: {}; left alone", s_Value.name, s_Value.cpdKey, s_Text);
        return;
    }

    if (*s_Now == 0) {
        LogTo(np::LogTopic::Exit, "arrival: {} ({}) already false; nothing written", s_Value.name, s_Value.cpdKey);
        return;
    }

    CpdWriteArgs s_Write {s_Entity.m_pObj, s_Value.kind, 0, false};
    const DWORD s_Fault = SafeSetCpdValue(&s_Write);
    std::string s_AfterText;
    ZEntityRef s_Again;
    const std::optional<int32_t> s_After = ReadCpd(s_Value, &s_Again, &s_AfterText);
    LogTo(np::LogTopic::Exit, "arrival: {} ({}) true -> false (setter returned {}{}); read back {}: {}", s_Value.name,
          s_Value.cpdKey, s_Write.ok ? "true" : "false",
          s_Fault ? fmt::format(", fault 0x{:08X}", static_cast<uint32_t>(s_Fault)) : std::string(),
          s_After ? CpdNumberText(s_Value.kind, *s_After) : fmt::format("<not read: {}>", s_AfterText),
          s_After == std::optional<int32_t>(0) ? "took effect" : "no effect");
    m_Exit.heroWoundedWritten.store(s_After == std::optional<int32_t>(0));
}
