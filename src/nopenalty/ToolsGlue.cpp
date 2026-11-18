// The tools safety net.
#include "NoPenalty.h"

#include "CpdWrite.h"
#include "NoPenaltyInternal.h"
#include "EntityRead.h"
#include "Guard.h"
#include "Guid.h"
#include "ModLog.h"
#include "NpLogTopics.h"
#include "Pins.h"

#include <Glacier/ZObject.h>
#include <Glacier/ZTypeRegistry.h>

#include <cstring>
#include <optional>
#include <string_view>
#include <utility>

using namespace npglue;

namespace {

constexpr uint32_t kOnRepositoryIdPin = np::PinId("OnRepositoryId");
constexpr uint32_t kOnDonePin = np::PinId("OnDone");
constexpr uint32_t kNoValuePin = np::PinId("NoValue");
constexpr uint32_t kRemoveRepositoryIdPin = np::PinId("RemoveRepositoryId");
constexpr uint32_t kPushRepositoryIdPin = np::PinId("PushRepositoryId");

struct RepoIdOut {
    uint8_t bytes[16];
    bool copied;
};

struct RepoIdArgs {
    const ZObjectRef* data;
    const void* type;
    RepoIdOut* out;
};

// The pin's ZRepositoryID payload (another type: not copied).
__declspec(noinline) void RepoIdOf(RepoIdArgs* p_Args) {
    p_Args->out->copied = false;
    const void* s_Type = p_Args->data->GetTypeID();

    if (!s_Type || s_Type != p_Args->type)
        return;

    const void* s_Bytes = p_Args->data->GetData();

    if (!s_Bytes)
        return;

    static_assert(sizeof(ZRepositoryID) == sizeof(p_Args->out->bytes), "a ZRepositoryID payload is copied as 16 bytes");
    std::memcpy(p_Args->out->bytes, s_Bytes, sizeof(p_Args->out->bytes));
    p_Args->out->copied = true;
}

DWORD SafeRepoIdOf(const ZObjectRef* p_Data, const void* p_Type, RepoIdOut* p_Out) {
    RepoIdArgs s_Args {p_Data, p_Type, p_Out};
    return np::Guarded<&RepoIdOf>(&s_Args);
}

// The payload as "xxxxxxxx-xxxx-...", or empty when it is not a ZRepositoryID.
std::string RepoIdText(const ZObjectRef& p_Data, const void* p_Type) {
    if (!p_Type)
        return {};

    RepoIdOut s_Out {};

    if (SafeRepoIdOf(&p_Data, p_Type, &s_Out) || !s_Out.copied)
        return {};

    np::Guid s_Id;
    std::memcpy(&s_Id, s_Out.bytes, sizeof(s_Id));
    return np::FormatGuid(s_Id);
}

// Up to p_Max ids, comma separated, with a "(+N more)" note.
std::string IdList(const std::vector<std::string>& p_Ids, size_t p_Max = 64) {
    std::string s_Text;

    for (size_t i = 0; i < p_Ids.size() && i < p_Max; ++i)
        s_Text += (i ? ", " : "") + p_Ids[i];

    if (p_Ids.size() > p_Max)
        s_Text += fmt::format(" (+{} more)", p_Ids.size() - p_Max);

    return s_Text.empty() ? "none" : s_Text;
}

} // namespace

// Pin hook, any thread; "Transient items" pins in a mission or its teardown
// only. The list's load iteration (OnRepositoryId ... OnDone, or NoValue
// when empty) is the departure list; a RemoveRepositoryId input sent by a mod
// is a tool taken.
void NoPenalty::OnToolsPin(bool p_Output, uint32_t p_PinId, const ZObjectRef& p_Data) {
    if (p_Output && p_PinId == kOnRepositoryIdPin) {
        std::string s_Id = RepoIdText(p_Data, m_Tools.repoIdType.load(std::memory_order_relaxed));

        if (s_Id.empty())
            return;

        std::lock_guard s_Lock(m_Tools.mutex);
        m_Tools.list.OnListed(std::move(s_Id));
        return;
    }

    if (p_Output && (p_PinId == kOnDonePin || p_PinId == kNoValuePin)) {
        std::lock_guard s_Lock(m_Tools.mutex);

        if (m_Tools.list.Complete())
            return;

        m_Tools.list.OnListDone();
        LogTo(np::LogTopic::Exit, "tools: \"Transient items\" {:016x} listed {} Freelancer tools at load ({})",
              np::kTransientItemsList, m_Tools.list.Listed().size(), p_PinId == kOnDonePin ? "OnDone" : "NoValue");
        return;
    }

    if (!p_Output && p_PinId == kRemoveRepositoryIdPin) {
        std::string s_Id = RepoIdText(p_Data, m_Tools.repoIdType.load(std::memory_order_relaxed));

        if (s_Id.empty())
            return;

        std::lock_guard s_Lock(m_Tools.mutex);
        LogTo(np::LogTopic::Exit, "tools: {} taken off \"Transient items\" by a mod", s_Id);
        m_Tools.list.OnTaken(std::move(s_Id));
    }
}

// A CpdSet while the armed exit is blocking (the exit's own teardown save):
// the Freelancer tools it dropped from the departure list are queued for the
// next protected safehouse visit.
void NoPenalty::CheckExitTools(uint32_t p_EventIndex, std::string_view p_CpdSet) {
    if (m_ExitGuard.GetStatus().state != np::ExitState::Blocking)
        return;

    const std::optional<std::vector<std::string>> s_Saved = np::JsonStringArray(p_CpdSet, "TransientItems");
    std::lock_guard s_Lock(m_Tools.mutex);

    if (!s_Saved) {
        LogTo(np::LogTopic::Exit,
              "tools: armed exit's CpdSet #{} has no TransientItems: the Freelancer tools are unchanged", p_EventIndex);
        return;
    }

    if (!m_Tools.list.Complete()) {
        LogTo(np::LogTopic::Exit,
              "tools: armed exit's CpdSet #{} saved TransientItems with {} tools; no departure list "
              "seen, nothing to put back",
              p_EventIndex, s_Saved->size());
        return;
    }

    std::vector<std::string> s_Missing = np::ToolsToRestore(m_Tools.list.Listed(), *s_Saved, m_Tools.list.Taken());
    LogTo(np::LogTopic::Exit,
          "tools: armed exit's CpdSet #{} saved TransientItems with {} tools; departure list {}, taken by a mod {}: "
          "{} missing{}",
          p_EventIndex, s_Saved->size(), m_Tools.list.Listed().size(), m_Tools.list.Taken().size(), s_Missing.size(),
          s_Missing.empty() ? "" : " (pushed back in the next safehouse visit): " + IdList(s_Missing));

    // Every teardown CpdSet carries the whole TransientItems list, so the
    // latest one replaces the queue rather than appending to it.
    m_Tools.toRestore = std::move(s_Missing);
}

// A CpdSet after tools were pushed back: whether it saved them.
void NoPenalty::CheckRestoredTools(uint32_t p_EventIndex, std::string_view p_CpdSet) {
    std::lock_guard s_Lock(m_Tools.mutex);

    if (m_Tools.restored.empty())
        return;

    const std::optional<std::vector<std::string>> s_Saved = np::JsonStringArray(p_CpdSet, "TransientItems");

    if (!s_Saved)
        return;

    // Pushed ids the CpdSet lacks (as a multiset).
    const std::vector<std::string> s_Lacking = np::ToolsToRestore(m_Tools.restored, *s_Saved, {});
    LogTo(np::LogTopic::Exit,
          "tools: CpdSet #{} saved TransientItems with {} tools: {} of the {} pushed back are in it{}", p_EventIndex,
          s_Saved->size(), m_Tools.restored.size() - s_Lacking.size(), m_Tools.restored.size(),
          s_Lacking.empty() ? "" : "; missing: " + IdList(s_Lacking));
    m_Tools.restored.clear();
}

// Game thread, every frame. In the protected safehouse visit, kUnalertDelayMs
// after the first call there, pushes the queued tools back onto "Transient
// items" with PushRepositoryId; the next CpdSet should carry them.
void NoPenalty::RestoreTools() {
    std::vector<std::string> s_Ids;
    {
        std::lock_guard s_Lock(m_Tools.mutex);

        if (m_Tools.toRestore.empty())
            return;

        if (!m_IsSafehouse.load() || !m_ExitGuard.InSafehouseVisit()) {
            m_Tools.restoreDueMs = 0;
            return;
        }

        const int64_t s_Now = SteadyNowMs();

        if (m_Tools.restoreDueMs == 0) {
            m_Tools.restoreDueMs = s_Now + np::kUnalertDelayMs;
            return;
        }

        if (s_Now < m_Tools.restoreDueMs)
            return;

        s_Ids = std::move(m_Tools.toRestore);
        m_Tools.toRestore.clear();
        m_Tools.restoreDueMs = 0;
    }

    std::string s_Reason;
    const ZEntityRef s_List = FindBrickEntity(np::kSetupBrick, np::kTransientItemsList, &s_Reason);

    if (!s_List) {
        LogTo(np::LogTopic::Exit,
              "tools: {} tools not put back: \"Transient items\" {:016x} not found in the safehouse ({}): {}",
              s_Ids.size(), np::kTransientItemsList, s_Reason, IdList(s_Ids));
        return;
    }

    std::vector<std::string> s_Pushed;

    for (const std::string& s_Text : s_Ids) {
        const std::optional<np::Guid> s_Id = np::ParseGuid(s_Text);

        if (!s_Id) {
            LogTo(np::LogTopic::Exit, "tools: {} not put back: not a repository id", s_Text);
            continue;
        }

        // PushRepositoryId with a ZRepositoryID payload, as "Add transient item" sends it.
        const PinSignal s_Signal {s_List.m_pObj, kPushRepositoryIdPin, PinPayload::RepositoryId, *s_Id};

        if (const DWORD s_Code = SafeSignalInputPin(&s_Signal)) {
            LogFaultLineOnce(m_Tools.loggedRepositorySignalFault, np::LogTopic::Exit,
                             "tools: PushRepositoryId {} on \"Transient items\" faulted (0x{:08X})", s_Text,
                             static_cast<uint32_t>(s_Code));
            continue;
        }

        s_Pushed.push_back(s_Text);
    }

    LogTo(np::LogTopic::Exit, "tools: pushed {} of {} Freelancer tools back onto \"Transient items\" {:016x}: {}",
          s_Pushed.size(), s_Ids.size(), np::kTransientItemsList, IdList(s_Pushed));
    std::lock_guard s_Lock(m_Tools.mutex);
    m_Tools.restored.insert(m_Tools.restored.end(), s_Pushed.begin(), s_Pushed.end());
}
