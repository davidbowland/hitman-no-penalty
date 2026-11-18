#include "CpdWrite.h"

#include "NoPenaltyInternal.h"
#include "EntityRead.h"
#include "Guard.h"
#include "Guid.h"

#include <Glacier/ZObject.h>

#include <array>
#include <cstring>
#include <optional>

namespace npglue {

namespace {

static_assert(sizeof(ZRepositoryID) == 16, "ZRepositoryID is copied byte for byte from a 16-byte np::Guid");
static_assert(sizeof(np::Guid) == sizeof(ZRepositoryID));

__declspec(noinline) void SignalInputPinOf(const PinSignal* p_Signal) {
    const ZEntityRef s_Entity(p_Signal->entity);

    if (p_Signal->payload == PinPayload::RepositoryId) {
        ZRepositoryID s_Id;
        std::memcpy(static_cast<void*>(&s_Id), &p_Signal->repoId, sizeof(s_Id));
        s_Entity.SignalInputPin(p_Signal->pinId, ZObjectRef::From<ZRepositoryID>(s_Id));
        return;
    }

    s_Entity.SignalInputPin(p_Signal->pinId);
}

// Writes m_bValue or m_nValue through the engine's property setter with change
// handlers, so the CPD entity saves the new value.
__declspec(noinline) void SetCpdValueOf(CpdWriteArgs* p_Args) {
    ZEntityRef s_Entity(p_Args->entity);
    p_Args->ok = p_Args->kind == np::CpdKind::Bool
                     ? s_Entity.SetProperty(kBoolValueId, ZObjectRef::From<bool>(p_Args->value != 0), true)
                     : s_Entity.SetProperty(kIntValueId, ZObjectRef::From<int32_t>(p_Args->value), true);
}

} // namespace

DWORD SafeSignalInputPin(const PinSignal* p_Signal) {
    return np::Guarded<&SignalInputPinOf>(p_Signal);
}

DWORD SafeSetCpdValue(CpdWriteArgs* p_Args) {
    return np::Guarded<&SetCpdValueOf>(p_Args);
}

ZEntityRef FindCpdEntity(const np::DeathCpdValue& p_Value, std::string* p_Reason) {
    return FindBrickEntity(np::kSetupBrick, p_Value.entity, p_Reason);
}

ZEntityRef FindCpdEntity(const np::MissionCpdValue& p_Value, std::string* p_Reason) {
    const std::array<uint64_t, 2> s_Path {np::kMildMissionCpdHelper, p_Value.entity};
    return FindTemplateSubEntity(np::kMissionGeneratorBlueprint, np::kMissionGeneratorTemplate, s_Path, p_Reason);
}

std::optional<int32_t> ReadCpdNumber(np::CpdKind p_Kind, ZEntityRef p_Entity, std::string* p_Text) {
    if (p_Kind == np::CpdKind::Bool) {
        const std::optional<bool> s_Bool = ReadBoolProperty(p_Entity, kBoolValueName, p_Text);
        return s_Bool ? std::optional<int32_t>(*s_Bool ? 1 : 0) : std::nullopt;
    }

    return ReadInt32Property(p_Entity, kIntValueName, p_Text);
}

std::string CpdNumberText(np::CpdKind p_Kind, int32_t p_Number) {
    if (p_Kind == np::CpdKind::Bool)
        return p_Number != 0 ? "true" : "false";

    return fmt::format("{}", p_Number);
}

CpdBool FindCpdBool(uint64_t p_ProxyId) {
    CpdBool s_Bool;
    s_Bool.proxy = FindBrickEntity(np::kSafehouseBrick, p_ProxyId, &s_Bool.reason);

    if (!s_Bool.proxy)
        return s_Bool;

    s_Bool.target = ReadEntityRefProperty(s_Bool.proxy, kValueEntityProperty, &s_Bool.refText);

    if (!s_Bool.target)
        return s_Bool;

    s_Bool.value = ReadBoolProperty(s_Bool.target, kBoolValueName, &s_Bool.targetText);
    ReadBoolProperty(s_Bool.proxy, kBoolValueName, &s_Bool.proxyText);
    return s_Bool;
}

CpdBoolClear ClearCpdBool(CpdBool& p_Bool, UnalertCapture* p_Capture) {
    // Points the pin hook's capture at this write; cleared even if it throws.
    struct Capturing {
        explicit Capturing(UnalertCapture* p_Capture) { t_Unalert = p_Capture; }
        ~Capturing() { t_Unalert = nullptr; }
    };

    CpdBoolClear s_Clear;
    CpdWriteArgs s_Write {p_Bool.target.m_pObj, np::CpdKind::Bool, 0, false};

    if (p_Capture) {
        const Capturing s_Tag(p_Capture);
        s_Clear.fault = SafeSetCpdValue(&s_Write);
    }
    else {
        s_Clear.fault = SafeSetCpdValue(&s_Write);
    }

    s_Clear.ok = s_Write.ok;
    s_Clear.after = ReadBoolProperty(p_Bool.target, kBoolValueName, &p_Bool.targetText);
    ReadBoolProperty(p_Bool.proxy, kBoolValueName, &p_Bool.proxyText);
    return s_Clear;
}

} // namespace npglue
