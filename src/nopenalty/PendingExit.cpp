#include "PendingExit.h"

#include "EntityIds.h"
#include "Pins.h"
#include "Territory.h"

#include <optional>
#include <string>

namespace np {

bool IsFailedCheckNotHigher(uint64_t p_EntityId, uint32_t p_PinId) {
    return p_EntityId == kFailedCheck && p_PinId == PinId("GetFalse");
}

bool FailedCheckEndsPendingExit(const FailedCheckInputs& p_Inputs) {
    return p_Inputs.filePending && p_Inputs.inProtectedVisit && !p_Inputs.pickBlocked &&
           p_Inputs.queuedIncrements == 0 && !p_Inputs.campaignCheckBlocked && !p_Inputs.unalertPending;
}

FailedRecord NextFailedRecord(FailedRecord p_Current, std::span<const JsonKeyValue> p_Entries, std::string_view p_Key) {
    if (p_Current != FailedRecord::NotYetSaved)
        return p_Current;

    bool s_Found = false;
    bool s_True = false;

    for (const JsonKeyValue& s_Entry : p_Entries) {
        if (!p_Key.empty() && s_Entry.key != p_Key)
            continue;

        s_Found = true;
        s_True |= s_Entry.value == "true";
    }

    if (!s_Found)
        return p_Current;

    return s_True ? FailedRecord::Recorded : FailedRecord::NotRecorded;
}

namespace {

std::string_view TrimLine(std::string_view p_Line) {
    while (!p_Line.empty() && (p_Line.back() == '\r' || p_Line.back() == ' ' || p_Line.back() == '\t'))
        p_Line.remove_suffix(1);

    while (!p_Line.empty() && (p_Line.front() == ' ' || p_Line.front() == '\t'))
        p_Line.remove_prefix(1);

    return p_Line;
}

// A decimal integer (optional leading '-'), the whole text.
std::optional<int64_t> ParseInt(std::string_view p_Text) {
    const bool s_Negative = !p_Text.empty() && p_Text.front() == '-';

    if (s_Negative)
        p_Text.remove_prefix(1);

    if (p_Text.empty() || p_Text.size() > 18)
        return std::nullopt;

    int64_t s_Value = 0;

    for (const char c : p_Text) {
        if (c < '0' || c > '9')
            return std::nullopt;

        s_Value = s_Value * 10 + (c - '0');
    }

    return s_Negative ? -s_Value : s_Value;
}

} // namespace

std::string FormatPendingExit(const PendingExit& p_Exit) {
    std::string s_Scene = p_Exit.scene;
    std::erase_if(s_Scene, [](char c) { return c == '\r' || c == '\n'; });

    std::string s_Unalert = "unknown";

    if (p_Exit.unalert == kNoUnalert)
        s_Unalert = "none";
    else if (p_Exit.unalert >= 0 && static_cast<size_t>(p_Exit.unalert) < kTerritoryCount)
        s_Unalert = std::string(Territories()[p_Exit.unalert].code);

    return "# NoPenalty: safehouse protection pending after a penalty-free exit; deleted once the game saves it\n"
           "version=1\n"
           "written=" +
           std::to_string(p_Exit.writtenUnix) +
           "\n"
           "scene=" +
           s_Scene +
           "\n"
           "unalert=" +
           s_Unalert +
           "\n"
           "alerted_at_start=" +
           std::string(AlertedAtStartLabel(p_Exit.alertedAtStart)) +
           "\n"
           "keep_playable=" +
           std::string(p_Exit.keepPlayable ? "yes" : "no") +
           "\n"
           "death_restart=" +
           std::string(p_Exit.deathRestart ? "yes" : "no") + "\n";
}

std::optional<PendingExit> ParsePendingExit(std::string_view p_Text) {
    PendingExit s_Exit;
    s_Exit.unalert = kUnknownTerritory;
    bool s_Version = false;
    bool s_Written = false;
    bool s_Scene = false;

    while (!p_Text.empty()) {
        const size_t s_End = p_Text.find('\n');
        const std::string_view s_Line = TrimLine(p_Text.substr(0, s_End));
        p_Text.remove_prefix(s_End == std::string_view::npos ? p_Text.size() : s_End + 1);

        const size_t s_Equals = s_Line.find('=');

        if (s_Line.empty() || s_Line.front() == '#' || s_Equals == std::string_view::npos)
            continue;

        const std::string_view s_Key = TrimLine(s_Line.substr(0, s_Equals));
        const std::string_view s_Value = TrimLine(s_Line.substr(s_Equals + 1));

        if (s_Key == "version") {
            s_Version = s_Value == "1";
        }
        else if (s_Key == "written") {
            const std::optional<int64_t> s_Time = ParseInt(s_Value);
            s_Written = s_Time.has_value();
            s_Exit.writtenUnix = s_Time.value_or(0);
        }
        else if (s_Key == "scene") {
            s_Scene = true;
            s_Exit.scene = std::string(s_Value);
        }
        else if (s_Key == "alerted_at_start") {
            s_Exit.alertedAtStart = AlertedAtStart::Unknown;

            for (const AlertedAtStart s_Option : {AlertedAtStart::Yes, AlertedAtStart::No}) {
                if (AlertedAtStartLabel(s_Option) == s_Value)
                    s_Exit.alertedAtStart = s_Option;
            }
        }
        else if (s_Key == "keep_playable") {
            s_Exit.keepPlayable = s_Value == "yes";
        }
        else if (s_Key == "death_restart") {
            s_Exit.deathRestart = s_Value == "yes";
        }
        else if (s_Key == "unalert") {
            s_Exit.unalert = kUnknownTerritory;

            if (s_Value == "none")
                s_Exit.unalert = kNoUnalert;

            for (size_t i = 0; i < Territories().size(); ++i) {
                if (Territories()[i].code == s_Value)
                    s_Exit.unalert = static_cast<int>(i);
            }
        }
    }

    if (!s_Version || !s_Written || !s_Scene)
        return std::nullopt;

    return s_Exit;
}

bool PendingExitStale(int64_t p_WrittenUnix, int64_t p_NowUnix) {
    return p_NowUnix - p_WrittenUnix > kPendingExitMaxAgeSeconds;
}

bool CpdSetSavesPendingExit(const CpdSetSaveInputs& p_Inputs) {
    return p_Inputs.filePending && p_Inputs.hasCampaignTotalFailed && p_Inputs.inOrLeavingProtectedVisit &&
           p_Inputs.queuedIncrements == 0 && !p_Inputs.unalertPending;
}

} // namespace np
