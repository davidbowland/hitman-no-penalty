#pragma once

// Helpers shared by the files that define NoPenalty's members (NoPenalty.cpp, *Glue.cpp, ProbeLog.cpp,
// NoPenaltyUi.cpp). Not part of any other module's interface.

#include "ModLog.h"
#include "NpLogTopics.h"

#include <Glacier/ZEntity.h>
#include <Glacier/ZObject.h>
#include <Glacier/ZPrimitives.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>

class ZDynamicObject;

namespace pkg {
struct ResourceChainOut;
}

namespace npglue {

using np::LogError;
using np::LogTo;

// The SDK keeps the settings in Retail/mods/nopenalty.ini, under this section.
inline constexpr std::string_view kSettings = "settings";
inline constexpr uint32_t kMaxLinesPerPin = 200; // per (watched entity, pin)
inline constexpr uint64_t kMaxPinLines = 50'000; // per session, all watched pins together

inline constexpr size_t kMaxJsonChars = 2'000;
inline constexpr size_t kLogChunkChars = 4'000; // also menu expand parts

// Set on the game thread while SendRestartLevel signals RestartLevel, so the
// pin hook can tag that signal as the mod's own; the hook clears it at the
// first RestartLevel input it sees on this thread.
extern thread_local bool t_SendingRestart;

// Set on the game thread while SendQueuedIncrements signals Increment, so the
// pin hook can note the counter's echo output (np::SwapPinHalves of the pin)
// in t_IncrementEchoed.
extern thread_local bool t_SendingIncrement;
extern thread_local bool t_IncrementEchoed;

// Set while OnArrivalPin signals a blocked arrival pin's replacement
// (np::ArrivalReplacementOf): the target entity, so the pin hook tags that
// input as the mod's own; 0 otherwise.
extern thread_local uint64_t t_SendingArrival;

// What the pin hook saw on the game thread during one un-alert write: the CPD
// bool's own output pins and the two campaign-fail entities' OnFalse. Set by
// ClearCpdBool around UnalertTerritory's write.
struct UnalertCapture {
    ZEntityType** target = nullptr;
    std::array<uint32_t, 8> targetOutputs {};
    size_t targetOutputCount = 0; // may exceed the array (only the first are kept)
    bool targetOnFalse = false;
    bool conditionOnFalse = false;
    bool checkOnFalse = false;
};

extern thread_local UnalertCapture* t_Unalert;

// The dynamic object as JSON text, in full, into p_Json.
void DynamicObjectText(const ZDynamicObject& p_Object, ZString& p_Json);

// The dynamic object as JSON text, in full.
ZString DynamicObjectText(const ZDynamicObject& p_Object);

void LogFaultOnce(std::atomic<bool>& p_Logged, const char* p_What, DWORD p_Code);

// A fault's line: an error the first time in a session, a p_Topic line after.
template <class... A>
void LogFaultLineOnce(std::atomic<bool>& p_Logged, np::LogTopic p_Topic, fmt::format_string<A...> p_Format,
                      A&&... p_Args) {
    if (!p_Logged.exchange(true))
        LogError("{} (logged as an error once per session)", fmt::format(p_Format, std::forward<A>(p_Args)...));
    else
        LogTo(p_Topic, p_Format, std::forward<A>(p_Args)...);
}

// The mod's packages (MenuPackageGlue.cpp). The file name of the package with
// patch number p_Patch (np::kPauseRestartPatch, np::kSafehouseExitPatch).
std::string OwnFileName(int p_Patch);

// A menu file's resource chain for the log: "<name> <hash>[ (found by scanning
// the resource table)]: <hops>; NoPenalty's package is[ not] in the chain".
// *p_Ours: the package with patch number p_OwnPatch is in the chain.
std::string ResourceChainText(std::string_view p_Name, uint64_t p_Hash, const pkg::ResourceChainOut& p_Out,
                              int p_OwnPatch, bool* p_Ours);

// The SDK's MaxPatchLevel mod is enabled in mods.ini. p_Runtime is the game's
// Runtime folder.
bool MaxPatchLevelEnabled(const std::filesystem::path& p_Runtime);

// Runs p_Body for a hook or other code the game calls into: an exception is
// logged as an error ("<p_Name> failed: ...") and goes no further.
template <class F>
void GuardedHook(const char* p_Name, F&& p_Body) {
    try {
        std::forward<F>(p_Body)();
    }
    catch (const std::exception& e) {
        LogError("{} failed: {}", p_Name, e.what());
    }
    catch (...) {
        LogError("{} failed: unknown exception", p_Name);
    }
}

} // namespace npglue
