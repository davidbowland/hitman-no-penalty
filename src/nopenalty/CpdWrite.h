#pragma once

// The guarded property reads and writes shared by the death restart, the
// arrival blocks, the un-alert and keeping a mission playable, and the guarded
// input pin signal.

#include "DeathRestart.h"
#include "Guard.h"
#include "Guid.h"

#include <Glacier/Hash.h>
#include <Glacier/ZEntity.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace npglue {

// The value properties the CPD reads and writes use, by name and CRC32 id.
inline constexpr std::string_view kValueEntityProperty = "m_rValueEntity";
inline constexpr std::string_view kBoolValueName = "m_bValue";
inline constexpr uint32_t kBoolValueId = Hash::Crc32("m_bValue");

inline constexpr std::string_view kIntValueName = "m_nValue";
inline constexpr uint32_t kIntValueId = Hash::Crc32("m_nValue");

// An input pin signal into a game entity, for SafeSignalInputPin. Plain data
// only, so the guarded frame holds nothing with a destructor; the worker
// builds the ZObjectRef payload itself.
enum class PinPayload : uint8_t {
    None,
    RepositoryId, // repoId as a ZRepositoryID
};

struct PinSignal {
    ZEntityType** entity;
    uint32_t pinId;
    PinPayload payload;
    np::Guid repoId; // PinPayload::RepositoryId only
};

struct CpdWriteArgs {
    ZEntityType** entity;
    np::CpdKind kind;
    int32_t value;
    bool ok;
};

// 0, or the exception code of a memory fault inside the signal (the game's
// handlers of the pin run within it). C++ exceptions pass through.
DWORD SafeSignalInputPin(const PinSignal* p_Signal);

// Guarded (see Guard.h): 0, or the structured-exception code of a fault.
DWORD SafeSetCpdValue(CpdWriteArgs* p_Args);

// A CPD value's entity: a death value (np::DeathCpdValues) in the loaded
// evergreen_setup.brick, a mission value (np::MissionCpdValues) in the mission
// generator's helper_evergreen_cpd_mildmission. Empty, with *p_Reason set, when
// it is not found. Game thread.
ZEntityRef FindCpdEntity(const np::DeathCpdValue& p_Value, std::string* p_Reason);
ZEntityRef FindCpdEntity(const np::MissionCpdValue& p_Value, std::string* p_Reason);

// A CPD entity's m_bValue (as 0 or 1) or m_nValue; empty, with *p_Text saying
// why, when it is not readable. Game thread.
std::optional<int32_t> ReadCpdNumber(np::CpdKind p_Kind, ZEntityRef p_Entity, std::string* p_Text);

// A death or mission CPD value (a bool as 0 or 1), and the entity; empty, with
// *p_Text saying why, when it is not found or not readable. Game thread.
template <class V>
std::optional<int32_t> ReadCpd(const V& p_Value, ZEntityRef* p_Entity, std::string* p_Text) {
    std::string s_Reason;
    *p_Entity = FindCpdEntity(p_Value, &s_Reason);

    if (!*p_Entity) {
        *p_Text = s_Reason;
        return std::nullopt;
    }

    return ReadCpdNumber(p_Value.kind, *p_Entity, p_Text);
}

std::string CpdNumberText(np::CpdKind p_Kind, int32_t p_Number);

struct UnalertCapture;

// A proxy in the safehouse brick ("<Code> Is Alerted" or "<Code> Is Failed")
// and the CPD bool it reads (its m_rValueEntity), each read for the log.
struct CpdBool {
    ZEntityRef proxy;  // empty: not found (reason says why)
    ZEntityRef target; // the CPD bool; empty: no reference (refText says why)
    std::string reason;
    std::string refText;       // the reference as read
    std::string targetText;    // the CPD bool's m_bValue as read
    std::string proxyText;     // the proxy's m_bValue as read
    std::optional<bool> value; // the CPD bool's m_bValue (read only with a target)
};

// The proxy p_ProxyId, its CPD bool, and both their m_bValue. Game thread.
CpdBool FindCpdBool(uint64_t p_ProxyId);

struct CpdBoolClear {
    bool ok = false;           // what the property setter returned
    DWORD fault = 0;           // the structured-exception code of a fault, or 0
    std::optional<bool> after; // the CPD bool's m_bValue read back
};

// Sets p_Bool's CPD bool false (SafeSetCpdValue, np::CpdKind::Bool), with
// p_Capture (when given) as the pin hook's capture during the write only, then
// reads both values again into p_Bool. Game thread.
CpdBoolClear ClearCpdBool(CpdBool& p_Bool, UnalertCapture* p_Capture = nullptr);

} // namespace npglue
