// The tools safety net, and the tool-list log.
#include "NoPenalty.h"

#include "CpdWrite.h"
#include "NoPenaltyInternal.h"
#include "EntityRead.h"
#include "Guard.h"
#include "Guid.h"
#include "ModLog.h"
#include "NpLogTopics.h"
#include "Pins.h"

#include <Globals.h>

#include <Glacier/ZObject.h>
#include <Glacier/ZTypeRegistry.h>

#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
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

// The pending-tools file in the mods folder; empty when that folder is unknown.
std::filesystem::path PendingToolsPath() {
    const std::filesystem::path s_Directory = np::ModDirectory();
    return s_Directory.empty() ? s_Directory : s_Directory / np::kPendingToolsFileName;
}

int64_t UnixNowSeconds() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
        .count();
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
    {
        std::lock_guard s_Lock(m_Tools.mutex);

        if (!s_Saved) {
            LogTo(np::LogTopic::Exit,
                  "tools: armed exit's CpdSet #{} has no TransientItems: the Freelancer tools are unchanged",
                  p_EventIndex);
            return;
        }

        if (!m_Tools.list.Complete()) {
            LogTo(np::LogTopic::Exit,
                  "tools: armed exit's CpdSet #{} saved TransientItems with {} tools; no departure list "
                  "seen, nothing to put back",
                  p_EventIndex, s_Saved->size());
            return;
        }

        // The armed exit blocks "Clear inventory items", so its save normally
        // has no InventoryItems: a tool a mod handed 47 was carried out only
        // if they hold it.
        const std::optional<std::vector<std::string>> s_Carried = np::JsonStringArray(p_CpdSet, "InventoryItems");
        np::ExitToolsRestore s_Restore = np::ToolsToRestore(m_Tools.list.Listed(), *s_Saved, m_Tools.list.Taken(),
                                                            s_Carried.value_or(std::vector<std::string> {}));
        LogTo(np::LogTopic::Exit,
              "tools: armed exit's CpdSet #{} saved TransientItems with {} tools and {}; departure list {}, taken by "
              "a mod {} ({} pushed back{}): {} missing{}",
              p_EventIndex, s_Saved->size(),
              s_Carried ? fmt::format("InventoryItems with {} items", s_Carried->size()) : "no InventoryItems",
              m_Tools.list.Listed().size(), m_Tools.list.Taken().size(), s_Restore.takenPushedBack,
              s_Restore.takenCarried ? fmt::format(", {} in its InventoryItems", s_Restore.takenCarried) : "",
              s_Restore.tools.size(),
              s_Restore.tools.empty() ? "" : " (pushed back in the next safehouse visit): " + IdList(s_Restore.tools));

        // Every teardown CpdSet carries the whole TransientItems list, so the
        // latest one replaces the queue rather than appending to it.
        m_Tools.toRestore = std::move(s_Restore.tools);
        m_Tools.restoreInAnyVisit = false;
    }

    SyncPendingTools(fmt::format("armed exit's CpdSet #{}", p_EventIndex));
}

// A CpdSet after tools were pushed back: whether it saved them.
void NoPenalty::CheckRestoredTools(uint32_t p_EventIndex, std::string_view p_CpdSet) {
    {
        std::lock_guard s_Lock(m_Tools.mutex);

        if (m_Tools.restored.empty())
            return;

        const std::optional<std::vector<std::string>> s_Saved = np::JsonStringArray(p_CpdSet, "TransientItems");

        if (!s_Saved)
            return;

        // Pushed ids the CpdSet lacks (as a multiset).
        const std::vector<std::string> s_Lacking = np::IdsMinus(m_Tools.restored, *s_Saved);
        LogTo(np::LogTopic::Exit,
              "tools: CpdSet #{} saved TransientItems with {} tools: {} of the {} pushed back are in it{}",
              p_EventIndex, s_Saved->size(), m_Tools.restored.size() - s_Lacking.size(), m_Tools.restored.size(),
              s_Lacking.empty() ? "" : "; missing: " + IdList(s_Lacking));
        m_Tools.restored.clear();
    }

    SyncPendingTools(fmt::format("CpdSet #{} saved the tools pushed back", p_EventIndex));
}

// Game thread, every frame. In the protected safehouse visit (or, for tools
// from the pending-tools file, the first safehouse visit), kUnalertDelayMs
// after the first call there, pushes the queued tools back onto "Transient
// items" with PushRepositoryId; the next CpdSet should carry them.
void NoPenalty::RestoreTools() {
    std::vector<std::string> s_Ids;
    {
        std::lock_guard s_Lock(m_Tools.mutex);

        if (m_Tools.toRestore.empty())
            return;

        if (!m_IsSafehouse.load() || (!m_ExitGuard.InSafehouseVisit() && !m_Tools.restoreInAnyVisit)) {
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
        m_Tools.restoreInAnyVisit = false;
    }

    std::string s_Reason;
    const ZEntityRef s_List = FindBrickEntity(np::kSetupBrick, np::kTransientItemsList, &s_Reason);

    if (!s_List) {
        LogTo(np::LogTopic::Exit,
              "tools: {} tools not put back: \"Transient items\" {:016x} not found in the safehouse ({}): {}",
              s_Ids.size(), np::kTransientItemsList, s_Reason, IdList(s_Ids));
        SyncPendingTools("tools not put back");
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
    {
        std::lock_guard s_Lock(m_Tools.mutex);
        m_Tools.restored.insert(m_Tools.restored.end(), s_Pushed.begin(), s_Pushed.end());
    }

    SyncPendingTools("tools pushed back");
}

// Rewrites the pending-tools file to hold the tools still to be saved (queued
// or pushed back), through a temporary file renamed over the old one, or
// deletes it when there are none. Any thread; never throws. A failure is
// retried (RetryPendingFiles; p_Retry: such a retry, which logs only success).
void NoPenalty::SyncPendingTools(std::string_view p_Why, bool p_Retry) {
    GuardedHook("pending tools: syncing", [&] {
        std::lock_guard s_FileLock(m_Tools.fileMutex);
        std::vector<std::string> s_Ids;
        {
            std::lock_guard s_Lock(m_Tools.mutex);
            s_Ids = m_Tools.toRestore;
            s_Ids.insert(s_Ids.end(), m_Tools.restored.begin(), m_Tools.restored.end());
        }

        if (s_Ids == m_Tools.fileIds) {
            m_Tools.syncRetry.store(false);
            return;
        }

        const std::filesystem::path s_Path = PendingToolsPath();

        if (s_Path.empty()) {
            LogError("pending tools: not saved: the mods folder is unknown");
            return;
        }

        std::error_code s_Error;

        if (s_Ids.empty()) {
            if (!std::filesystem::remove(s_Path, s_Error) && s_Error) {
                // Left behind, the file would push the tools back again at the next game start.
                m_Tools.syncRetry.store(true);

                if (!p_Retry)
                    LogError("pending tools: could not delete {} ({}): {}; retrying", s_Path.string(),
                             s_Error.message(), p_Why);
                return;
            }

            m_Tools.fileIds.clear();
            m_Tools.syncRetry.store(false);
            LogTo(np::LogTopic::Exit, "pending tools: deleted {}: {}", s_Path.string(), p_Why);
            return;
        }

        const std::string s_Text = np::FormatPendingTools({.writtenUnix = UnixNowSeconds(), .tools = s_Ids});
        std::filesystem::path s_Temp = s_Path;
        s_Temp += ".tmp";
        bool s_Written = false;
        {
            std::ofstream s_Out(s_Temp, std::ios::binary | std::ios::trunc);

            if (s_Out) {
                s_Out.write(s_Text.data(), static_cast<std::streamsize>(s_Text.size()));
                s_Out.close();
                s_Written = static_cast<bool>(s_Out);
            }
        }

        if (s_Written)
            std::filesystem::rename(s_Temp, s_Path, s_Error);

        if (!s_Written || s_Error) {
            std::filesystem::remove(s_Temp, s_Error);
            m_Tools.syncRetry.store(true);

            if (!p_Retry)
                LogError("pending tools: could not write {}{}; retrying", s_Path.string(),
                         s_Written ? " (rename failed)" : "");
            return;
        }

        m_Tools.fileIds = std::move(s_Ids);
        m_Tools.syncRetry.store(false);
        LogTo(np::LogTopic::Exit, "pending tools: wrote {} with {} tools: {}: {}", s_Path.string(),
              m_Tools.fileIds.size(), p_Why, IdList(m_Tools.fileIds));
    });
}

// At init, before the scene hooks: queues the tools a pending-tools file left by an
// earlier run holds, however old, for the first safehouse visit. An
// unreadable or empty file is deleted and ignored.
void NoPenalty::RestorePendingTools() {
    GuardedHook("pending tools: restoring", [&] {
        const std::filesystem::path s_Path = PendingToolsPath();
        std::error_code s_Error;

        if (s_Path.empty() || !std::filesystem::exists(s_Path, s_Error)) {
            LogTo(np::LogTopic::Exit, "pending tools: no {}", np::kPendingToolsFileName);
            return;
        }

        std::string s_Text;
        {
            std::ifstream s_In(s_Path, std::ios::binary);
            s_Text.assign(std::istreambuf_iterator<char>(s_In), std::istreambuf_iterator<char>());
        }

        const std::optional<np::PendingTools> s_Tools = np::ParsePendingTools(s_Text);

        if (!s_Tools || s_Tools->tools.empty()) {
            std::filesystem::remove(s_Path, s_Error);
            LogError("pending tools: {} is unreadable or empty ({} bytes); deleted", s_Path.string(), s_Text.size());
            return;
        }

        const int64_t s_Now = UnixNowSeconds();

        std::lock_guard s_FileLock(m_Tools.fileMutex);
        std::lock_guard s_Lock(m_Tools.mutex);
        m_Tools.toRestore = s_Tools->tools;
        m_Tools.restoreInAnyVisit = true;
        m_Tools.fileIds = s_Tools->tools;
        LogTo(np::LogTopic::Exit,
              "pending tools: {} found (written {} min ago): {} tools to push back in the first safehouse visit: {}",
              s_Path.string(), (s_Now - s_Tools->writtenUnix) / 60, s_Tools->tools.size(), IdList(s_Tools->tools));
    });
}

// The tool-list log (ItemLog.h, the Tools topic). Log only: nothing here
// changes what the game does.

// Http hook: the item lists a server response holds (the saved lists the game
// starts from).
void NoPenalty::LogServerItemLists(uint64_t p_Response, std::string_view p_Text) {
    // Cheap check first: most responses hold no item list.
    if (p_Text.find("Items\":[") == std::string_view::npos)
        return;

    std::lock_guard s_Lock(m_ItemLog.mutex);

    for (const std::string& s_Line : m_ItemLog.log.OnLoaded(fmt::format("server response #{}", p_Response), p_Text))
        LogTo(np::LogTopic::Tools, "{}", s_Line);
}

// Event hook: a CpdSet's item lists, compared with the last known ones.
void NoPenalty::LogSavedItemLists(uint32_t p_EventIndex, std::string_view p_CpdSet) {
    if (!np::LogTopicOn(np::LogTopic::Tools))
        return;

    std::lock_guard s_Lock(m_ItemLog.mutex);

    for (const std::string& s_Line : m_ItemLog.log.OnSaved(fmt::format("CpdSet #{}", p_EventIndex), p_CpdSet))
        LogTo(np::LogTopic::Tools, "{}", s_Line);
}

// Event hook: item names an event gives (np::ItemNameEvent), for the lines above.
void NoPenalty::LearnItemNames(std::string_view p_Json) {
    if (!np::LogTopicOn(np::LogTopic::Tools))
        return;

    std::lock_guard s_Lock(m_ItemLog.mutex);
    m_ItemLog.log.LearnNames(p_Json);
}

// Pin hook, any thread; the safehouse's "Transient items" pins. Each complete
// iteration (OnRepositoryId ... OnDone, or NoValue when empty) is logged in
// full the first time in a scene, then only when it changed.
void NoPenalty::OnSafehouseToolsPin(uint32_t p_PinId, const ZObjectRef& p_Data) {
    if (!np::LogTopicOn(np::LogTopic::Tools))
        return;

    if (p_PinId == kOnRepositoryIdPin) {
        std::string s_Id = RepoIdText(p_Data, m_Tools.repoIdType.load(std::memory_order_relaxed));

        if (s_Id.empty())
            return;

        std::lock_guard s_Lock(m_ItemLog.mutex);
        m_ItemLog.listing.push_back(std::move(s_Id));
        return;
    }

    if (p_PinId != kOnDonePin && p_PinId != kNoValuePin)
        return;

    std::lock_guard s_Lock(m_ItemLog.mutex);

    if (const std::optional<std::string> s_Line = m_ItemLog.log.OnSafehouseListed(m_ItemLog.listing))
        LogTo(np::LogTopic::Tools, "{}", *s_Line);

    m_ItemLog.listing.clear();
}

// Scene load: looks up the ZRepositoryID type until it is found (the tools
// pins' payload type), and the next safehouse listing is logged in full again.
void NoPenalty::OnItemLogSceneLoad() {
    if (!m_Tools.repoIdType.load(std::memory_order_relaxed) && Globals::TypeRegistry && *Globals::TypeRegistry)
        m_Tools.repoIdType.store((*Globals::TypeRegistry)->GetTypeID(ZString("ZRepositoryID")));

    std::lock_guard s_Lock(m_ItemLog.mutex);
    m_ItemLog.log.OnSceneLoad();
    m_ItemLog.listing.clear();
}
