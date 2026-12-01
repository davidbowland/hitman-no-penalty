#include "EntityRead.h"

#include "EntityIds.h"
#include "Guard.h"
#include "ModLog.h"
#include "NpLogTopics.h"
#include "Watch.h"

#include <Glacier/Hash.h>
#include <Glacier/Reflection.h>
#include <Glacier/ZScene.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>

using np::LogError;

namespace {

// Workers and their Safe* wrappers follow the pattern in Guard.h.

struct ClassNameArgs {
    ZEntityType** entity;
    ClassName* out;
};

__declspec(noinline) void ClassNameOf(ClassNameArgs* p_Args) {
    p_Args->out->text[0] = '\0';
    const ZEntityImpl* s_Entity = ZEntityRef(p_Args->entity).GetEntity();
    const ZEntityType* s_Type = s_Entity ? s_Entity->GetType() : nullptr;
    const TArray<SInterfaceData>* s_Interfaces = s_Type ? s_Type->m_pInterfaceData : nullptr;

    if (!s_Interfaces || s_Interfaces->size() == 0)
        return;

    const STypeID* s_TypeId = (*s_Interfaces)[0].m_Type;
    const IType* s_TypeInfo = s_TypeId ? s_TypeId->GetTypeInfo() : nullptr;
    const char* s_Name = s_TypeInfo ? s_TypeInfo->pszTypeName : nullptr;

    if (s_Name)
        CopyText(s_Name, std::strlen(s_Name), p_Args->out->text, sizeof(p_Args->out->text));
}

struct BlueprintFactoryArgs {
    ZEntityType** entity;
    ZEntityBlueprintFactoryBase** out;
};

__declspec(noinline) void BlueprintFactoryOf(BlueprintFactoryArgs* p_Args) {
    *p_Args->out = ZEntityRef(p_Args->entity).GetBlueprintFactory();
}

DWORD SafeGetBlueprintFactory(ZEntityType** p_Entity, ZEntityBlueprintFactoryBase** p_Out) {
    BlueprintFactoryArgs s_Args {p_Entity, p_Out};
    return np::Guarded<&BlueprintFactoryOf>(&s_Args);
}

struct SubEntityIndexArgs {
    ZEntityBlueprintFactoryBase* factory;
    uint64_t id;
    int* out;
};

__declspec(noinline) void SubEntityIndexOf(SubEntityIndexArgs* p_Args) {
    *p_Args->out = p_Args->factory->GetSubEntityIndex(p_Args->id);
}

DWORD SafeGetSubEntityIndex(ZEntityBlueprintFactoryBase* p_Factory, uint64_t p_Id, int* p_Out) {
    SubEntityIndexArgs s_Args {p_Factory, p_Id, p_Out};
    return np::Guarded<&SubEntityIndexOf>(&s_Args);
}

struct SubEntityArgs {
    ZEntityBlueprintFactoryBase* factory;
    ZEntityType** root;
    int index;
    ZEntityType*** out;
};

__declspec(noinline) void SubEntityOf(SubEntityArgs* p_Args) {
    *p_Args->out = p_Args->factory->GetSubEntity(p_Args->root, p_Args->index);
}

DWORD SafeGetSubEntity(ZEntityBlueprintFactoryBase* p_Factory, ZEntityType** p_Root, int p_Index,
                       ZEntityType*** p_Out) {
    SubEntityArgs s_Args {p_Factory, p_Root, p_Index, p_Out};
    return np::Guarded<&SubEntityOf>(&s_Args);
}

struct SubEntitiesCountArgs {
    ZEntityBlueprintFactoryBase* factory;
    int64_t* out;
};

__declspec(noinline) void SubEntitiesCountOf(SubEntitiesCountArgs* p_Args) {
    *p_Args->out = p_Args->factory->GetSubEntitiesCount();
}

DWORD SafeGetSubEntitiesCount(ZEntityBlueprintFactoryBase* p_Factory, int64_t* p_Out) {
    SubEntitiesCountArgs s_Args {p_Factory, p_Out};
    return np::Guarded<&SubEntitiesCountOf>(&s_Args);
}

// Sub-entity p_Index's own blueprint factory (for a nested template instance,
// the template's) and that factory's runtime resource id (0 without one).
struct SubBlueprintOut {
    ZEntityBlueprintFactoryBase* factory;
    uint64_t rid;
};

struct SubBlueprintArgs {
    ZEntityBlueprintFactoryBase* factory;
    int index;
    SubBlueprintOut* out;
};

__declspec(noinline) void SubBlueprintOf(SubBlueprintArgs* p_Args) {
    p_Args->out->factory = p_Args->factory->GetSubEntityBlueprint(p_Args->index);
    p_Args->out->rid = p_Args->out->factory ? p_Args->out->factory->m_ridResource.GetID() : 0;
}

DWORD SafeGetSubBlueprint(ZEntityBlueprintFactoryBase* p_Factory, int p_Index, SubBlueprintOut* p_Out) {
    *p_Out = {};

    SubBlueprintArgs s_Args {p_Factory, p_Index, p_Out};
    return np::Guarded<&SubBlueprintOf>(&s_Args);
}

// The loaded bricks' root entities (up to kMaxBrickRoots), copied out.
constexpr size_t kMaxBrickRoots = 64;

struct BrickRootsOut {
    size_t brickCount;
    size_t kept;
    ZEntityType** roots[kMaxBrickRoots];
};

struct BrickRootsArgs {
    const ZEntitySceneContext* context;
    BrickRootsOut* out;
};

__declspec(noinline) void BrickRootsOf(BrickRootsArgs* p_Args) {
    const TArray<SBrickAllocationInfo>& s_Bricks = p_Args->context->m_aLoadedBricks;
    p_Args->out->brickCount = s_Bricks.size();
    p_Args->out->kept = 0;

    for (size_t i = 0; i < s_Bricks.size() && p_Args->out->kept < kMaxBrickRoots; ++i)
        p_Args->out->roots[p_Args->out->kept++] = s_Bricks[i].m_EntityRef.m_pObj;
}

DWORD SafeBrickRoots(const ZEntitySceneContext* p_Context, BrickRootsOut* p_Out) {
    BrickRootsArgs s_Args {p_Context, p_Out};
    return np::Guarded<&BrickRootsOf>(&s_Args);
}

// A brick (or template) factory with more sub-entities than this is not
// searched (a bad read).
constexpr int64_t kMaxSubEntities = 1'000'000;

// The first bytes (up to 4) of one property's storage, located as GetProperty
// does: the entity pointer plus the property's m_nPropertyOffset.
struct PropertyOut {
    bool found;
    bool hasGetter; // read through a getter function, so the storage is not the value
    uint16_t typeSize;
    uint32_t bits; // the storage's first min(typeSize, 4) bytes
};

struct PropertyArgs {
    ZEntityType** entity;
    uint32_t propertyId;
    PropertyOut* out;
};

__declspec(noinline) void PropertyOf(PropertyArgs* p_Args) {
    *p_Args->out = {};
    const ZEntityImpl* s_Entity = ZEntityRef(p_Args->entity).GetEntity();
    const ZEntityType* s_Type = s_Entity ? s_Entity->GetType() : nullptr;
    const SPropertyData* s_Property = s_Type ? s_Type->FindProperty(p_Args->propertyId) : nullptr;
    const SPropertyInfo* s_Info = s_Property ? s_Property->m_pPropertyInfo : nullptr;

    if (!s_Info)
        return;

    p_Args->out->found = true;
    p_Args->out->hasGetter = (s_Info->m_Flags & EPropertyInfoFlags::E_HAS_GETTER_SETTER) != 0;
    const IType* s_TypeInfo = s_Info->m_Type ? s_Info->m_Type->GetTypeInfo() : nullptr;

    if (p_Args->out->hasGetter || !s_TypeInfo)
        return;

    p_Args->out->typeSize = s_TypeInfo->m_nTypeSize;
    const auto s_Address = reinterpret_cast<uintptr_t>(p_Args->entity) + s_Property->m_nPropertyOffset;
    std::memcpy(&p_Args->out->bits, reinterpret_cast<const void*>(s_Address),
                std::min<size_t>(p_Args->out->typeSize, 4));
}

DWORD SafeReadProperty(ZEntityType** p_Entity, uint32_t p_PropertyId, PropertyOut* p_Out) {
    PropertyArgs s_Args {p_Entity, p_PropertyId, p_Out};
    return np::Guarded<&PropertyOf>(&s_Args);
}

constexpr std::string_view kBoolValueName = "m_bValue";

// One guarded read of an entity's m_bValue storage.
struct BoolValueRead {
    DWORD code; // the fault's exception code, or 0
    PropertyOut out;

    // The value, or nothing when it cannot be read as a bool.
    std::optional<bool> Value() const {
        if (code != 0 || !out.found || out.hasGetter || out.typeSize != sizeof(bool))
            return std::nullopt;

        return (out.bits & 0xFF) != 0;
    }

    // "m_bValue=<value>", or a note in angle brackets when it cannot be read raw.
    std::string Text() const {
        if (code != 0)
            return fmt::format("{}=<fault 0x{:08X}>", kBoolValueName, static_cast<uint32_t>(code));

        if (!out.found)
            return fmt::format("<no {}>", kBoolValueName);

        if (out.hasGetter)
            return fmt::format("{}=<getter>", kBoolValueName);

        if (out.typeSize == sizeof(bool))
            return fmt::format("{}={}", kBoolValueName, (out.bits & 0xFF) != 0);

        return fmt::format("{}=<unexpected type size {}>", kBoolValueName, out.typeSize);
    }
};

BoolValueRead ReadBoolValue(ZEntityType** p_Entity) {
    BoolValueRead s_Read {};
    s_Read.code = SafeReadProperty(p_Entity, Hash::Crc32(kBoolValueName.data(), kBoolValueName.size()), &s_Read.out);
    return s_Read;
}

// A loaded brick's root entity in the scene context, found by SafeFindBrick.
struct BrickOut {
    bool found;
    size_t brickCount; // as the game reports it, possibly above kMaxSearchedBricks
    ZEntityType** root;
};

// A sanity bound on the game's loaded-brick count (a scene loads a few dozen):
// only this many are searched, so a bad read cannot walk unbounded memory.
constexpr size_t kMaxSearchedBricks = 4096;

struct BrickArgs {
    const ZEntitySceneContext* context;
    uint64_t brickRid;
    BrickOut* out;
};

__declspec(noinline) void BrickOf(BrickArgs* p_Args) {
    *p_Args->out = {};
    const TArray<SBrickAllocationInfo>& s_Bricks = p_Args->context->m_aLoadedBricks;
    p_Args->out->brickCount = s_Bricks.size();
    const size_t s_Searched = std::min(p_Args->out->brickCount, kMaxSearchedBricks);

    for (size_t i = 0; i < s_Searched; ++i) {
        if (s_Bricks[i].m_RuntimeResourceID.GetID() == p_Args->brickRid) {
            p_Args->out->found = true;
            p_Args->out->root = s_Bricks[i].m_EntityRef.m_pObj;
            return;
        }
    }
}

DWORD SafeFindBrick(const ZEntitySceneContext* p_Context, uint64_t p_BrickRid, BrickOut* p_Out) {
    BrickArgs s_Args {p_Context, p_BrickRid, p_Out};
    return np::Guarded<&BrickOf>(&s_Args);
}

// Logs, once per session, a loaded-brick count above kMaxSearchedBricks.
void NoteBrickCount(const BrickOut& p_Brick) {
    static std::atomic<bool> s_Logged = false;

    if (p_Brick.brickCount > kMaxSearchedBricks && !s_Logged.exchange(true))
        LogError("bricks: the scene context reports {} loaded bricks; only the first {} are searched (logged once)",
                 p_Brick.brickCount, kMaxSearchedBricks);
}

// A watched brick's root entity and blueprint factory in the current scene
// context.
struct BrickRoot {
    ZEntityType** root;
    ZEntityBlueprintFactoryBase* factory;
};

// The brick's root and factory, or nothing with *p_Reason set (no scene
// context, the brick not loaded, a fault, ...). Every engine read is guarded.
std::optional<BrickRoot> FindBrickRoot(uint64_t p_BrickRid, std::string* p_Reason) {
    const ZEntitySceneContext* s_Context = np::CurrentSceneContext();

    if (!s_Context) {
        *p_Reason = "no scene context";
        return std::nullopt;
    }

    BrickOut s_Brick;

    if (const DWORD s_Code = SafeFindBrick(s_Context, p_BrickRid, &s_Brick)) {
        *p_Reason = fmt::format("fault reading the loaded bricks (exception 0x{:08X})", static_cast<uint32_t>(s_Code));
        return std::nullopt;
    }

    NoteBrickCount(s_Brick);

    const std::string_view s_Label = np::BrickLabel(p_BrickRid);

    if (!s_Brick.found) {
        *p_Reason = fmt::format("{} not loaded ({} loaded bricks)", s_Label, s_Brick.brickCount);
        return std::nullopt;
    }

    if (!s_Brick.root) {
        *p_Reason = fmt::format("{} has no root entity", s_Label);
        return std::nullopt;
    }

    ZEntityBlueprintFactoryBase* s_Factory = nullptr;

    if (const DWORD s_Code = SafeGetBlueprintFactory(s_Brick.root, &s_Factory)) {
        *p_Reason = fmt::format("fault reading the {} brick's factory (exception 0x{:08X})", s_Label,
                                static_cast<uint32_t>(s_Code));
        return std::nullopt;
    }

    if (!s_Factory) {
        *p_Reason = fmt::format("the {} brick has no blueprint factory", s_Label);
        return std::nullopt;
    }

    return BrickRoot {s_Brick.root, s_Factory};
}

// One property's bytes: its storage, or, for a bool or an entity ref (small
// trivially copyable types), the value its getter writes.
struct RawPropertyOut {
    bool found;
    bool hasGetter;
    bool calledGetter;
    bool hasBytes;
    uint16_t typeSize;
    char typeName[96];
    alignas(16) unsigned char bytes[32];
};

// ZEntityRef or TEntityRef<...>: both start with the referenced ZEntityType**.
bool IsEntityRefType(const char* p_TypeName) {
    return p_TypeName &&
           (std::strcmp(p_TypeName, "ZEntityRef") == 0 || std::strncmp(p_TypeName, "TEntityRef<", 11) == 0);
}

// Types whose getter may be called into RawPropertyOut::bytes: nothing to
// destroy afterwards.
bool GetterAllowed(const char* p_TypeName) {
    return p_TypeName && (std::strcmp(p_TypeName, "bool") == 0 || IsEntityRefType(p_TypeName));
}

struct RawPropertyArgs {
    ZEntityType** entity;
    uint32_t propertyId;
    RawPropertyOut* out;
};

__declspec(noinline) void RawPropertyOf(RawPropertyArgs* p_Args) {
    std::memset(p_Args->out, 0, sizeof(*p_Args->out));
    const ZEntityImpl* s_Entity = ZEntityRef(p_Args->entity).GetEntity();
    const ZEntityType* s_Type = s_Entity ? s_Entity->GetType() : nullptr;
    const SPropertyData* s_Property = s_Type ? s_Type->FindProperty(p_Args->propertyId) : nullptr;
    const SPropertyInfo* s_Info = s_Property ? s_Property->m_pPropertyInfo : nullptr;

    if (!s_Info)
        return;

    p_Args->out->found = true;
    p_Args->out->hasGetter = (s_Info->m_Flags & EPropertyInfoFlags::E_HAS_GETTER_SETTER) != 0;
    const IType* s_TypeInfo = s_Info->m_Type ? s_Info->m_Type->GetTypeInfo() : nullptr;

    if (!s_TypeInfo)
        return;

    p_Args->out->typeSize = s_TypeInfo->m_nTypeSize;

    if (s_TypeInfo->pszTypeName)
        CopyText(s_TypeInfo->pszTypeName, std::strlen(s_TypeInfo->pszTypeName), p_Args->out->typeName,
                 sizeof(p_Args->out->typeName));

    if (p_Args->out->typeSize == 0 || p_Args->out->typeSize > sizeof(p_Args->out->bytes))
        return;

    const auto s_Address = reinterpret_cast<uintptr_t>(p_Args->entity) + s_Property->m_nPropertyOffset;

    if (p_Args->out->hasGetter) {
        if (!GetterAllowed(s_TypeInfo->pszTypeName) || !s_Info->m_PropertyGetter)
            return;

        s_Info->m_PropertyGetter(reinterpret_cast<void*>(s_Address), p_Args->out->bytes, s_Info->m_nExtraData);
        p_Args->out->calledGetter = true;
    }
    else {
        std::memcpy(p_Args->out->bytes, reinterpret_cast<const void*>(s_Address), p_Args->out->typeSize);
    }

    p_Args->out->hasBytes = true;
}

DWORD SafeReadRawProperty(ZEntityType** p_Entity, uint32_t p_PropertyId, RawPropertyOut* p_Out) {
    RawPropertyArgs s_Args {p_Entity, p_PropertyId, p_Out};
    return np::Guarded<&RawPropertyOf>(&s_Args);
}

// The property's bytes, or why there are none (*p_Text).
bool ReadRawProperty(ZEntityRef p_Entity, std::string_view p_Property, RawPropertyOut* p_Out, std::string* p_Text) {
    if (!p_Entity.m_pObj) {
        *p_Text = fmt::format("{}=<no entity>", p_Property);
        return false;
    }

    const uint32_t s_Id = Hash::Crc32(p_Property.data(), p_Property.size());

    if (const DWORD s_Code = SafeReadRawProperty(p_Entity.m_pObj, s_Id, p_Out)) {
        *p_Text = fmt::format("{}=<fault 0x{:08X}>", p_Property, static_cast<uint32_t>(s_Code));
        return false;
    }

    if (!p_Out->found) {
        *p_Text = fmt::format("<no {}>", p_Property);
        return false;
    }

    if (!p_Out->hasBytes) {
        *p_Text = fmt::format("{}=<not read: type \"{}\", size {}{}>", p_Property, p_Out->typeName, p_Out->typeSize,
                              p_Out->hasGetter ? ", getter" : "");
        return false;
    }

    return true;
}

struct EntityIdentArgs {
    ZEntityType** entity;
    EntityIdent* out;
};

__declspec(noinline) void EntityIdentOf(EntityIdentArgs* p_Args) {
    const ZEntityImpl* s_Entity = ZEntityRef(p_Args->entity).GetEntity();
    const ZEntityType* s_Type = s_Entity ? s_Entity->GetType() : nullptr;
    *p_Args->out = {s_Type != nullptr, s_Type ? s_Type->m_nEntityID : 0};
}

// "<name> m_bValue=<value>", or the name and why the value is missing; sets
// *p_Value when the value was read.
std::string MissionFlagText(ZEntityBlueprintFactoryBase* p_Factory, ZEntityType** p_Root, const np::MissionFlag& p_Flag,
                            std::optional<bool>* p_Value) {
    int s_Index = -1;
    ZEntityType** s_Entity = nullptr;

    if (const DWORD s_Code = SafeGetSubEntityIndex(p_Factory, p_Flag.id, &s_Index))
        return fmt::format("{} <fault 0x{:08X} looking it up>", p_Flag.name, static_cast<uint32_t>(s_Code));

    if (s_Index == -1)
        return fmt::format("{} <not in the brick>", p_Flag.name);

    if (const DWORD s_Code = SafeGetSubEntity(p_Factory, p_Root, s_Index, &s_Entity))
        return fmt::format("{} <fault 0x{:08X} reading it>", p_Flag.name, static_cast<uint32_t>(s_Code));

    if (!s_Entity)
        return fmt::format("{} <no entity>", p_Flag.name);

    const BoolValueRead s_Read = ReadBoolValue(s_Entity);
    *p_Value = s_Read.Value();
    return fmt::format("{} {}", p_Flag.name, s_Read.Text());
}

} // namespace

DWORD SafeGetEntityIdent(ZEntityType** p_Entity, EntityIdent* p_Out) {
    EntityIdentArgs s_Args {p_Entity, p_Out};
    return np::Guarded<&EntityIdentOf>(&s_Args);
}

void CopyText(const char* p_Text, size_t p_Length, char* p_Out, size_t p_Capacity) {
    const size_t s_Length = p_Text ? std::min(p_Length, p_Capacity - 1) : 0;

    if (s_Length > 0)
        std::memcpy(p_Out, p_Text, s_Length);

    p_Out[s_Length] = '\0';
}

DWORD SafeReadClassName(ZEntityType** p_Entity, ClassName* p_Out) {
    ClassNameArgs s_Args {p_Entity, p_Out};
    const DWORD s_Code = np::Guarded<&ClassNameOf>(&s_Args);

    if (s_Code)
        p_Out->text[0] = '\0';

    return s_Code;
}

std::optional<bool> LogMissionFlags(std::string_view p_Moment) {
    if (!np::LogTopicOn(np::LogTopic::GameEvents))
        return std::nullopt;

    std::string s_Reason;
    const std::optional<BrickRoot> s_Brick = FindBrickRoot(np::kSetupBrick, &s_Reason);

    if (!s_Brick) {
        LogTo(np::LogTopic::GameEvents, "mission flags ({}): {}", p_Moment, s_Reason);
        return std::nullopt;
    }

    std::string s_Line;
    std::optional<bool> s_MissionFailed;

    for (const np::MissionFlag& s_Flag : np::MissionFlagEntities()) {
        std::optional<bool> s_Value;
        s_Line += (s_Line.empty() ? "" : ", ") + MissionFlagText(s_Brick->factory, s_Brick->root, s_Flag, &s_Value);

        if (s_Flag.id == np::kMissionFailedEntity)
            s_MissionFailed = s_Value;
    }

    LogTo(np::LogTopic::GameEvents, "mission flags ({}): {}", p_Moment, s_Line);
    return s_MissionFailed;
}

void LogMissionBricksListed(std::string_view p_Moment) {
    if (!np::LogTopicOn(np::LogTopic::GameEvents))
        return;

    const ZEntitySceneContext* s_Context = np::CurrentSceneContext();

    if (!s_Context) {
        LogTo(np::LogTopic::GameEvents, "mission flags ({}): not read; no scene context", p_Moment);
        return;
    }

    BrickOut s_Brick;

    if (const DWORD s_Code = SafeFindBrick(s_Context, np::kSetupBrick, &s_Brick)) {
        LogError("mission flags ({}): not read; fault reading the loaded bricks list (exception 0x{:08X})", p_Moment,
                 static_cast<uint32_t>(s_Code));
        return;
    }

    NoteBrickCount(s_Brick);
    LogTo(np::LogTopic::GameEvents,
          "mission flags ({}): not read (the bricks may be freed); {} loaded bricks listed, {} listed: {}", p_Moment,
          s_Brick.brickCount, np::BrickLabel(np::kSetupBrick), s_Brick.found ? "yes" : "no");
}

ZEntityRef FindBrickEntity(uint64_t p_BrickRid, uint64_t p_EntityId, std::string* p_Reason) {
    const std::optional<BrickRoot> s_Brick = FindBrickRoot(p_BrickRid, p_Reason);

    if (!s_Brick)
        return {};

    const std::string_view s_Label = np::BrickLabel(p_BrickRid);
    int s_Index = -1;
    ZEntityType** s_Entity = nullptr;

    if (const DWORD s_Code = SafeGetSubEntityIndex(s_Brick->factory, p_EntityId, &s_Index)) {
        *p_Reason = fmt::format("fault looking up {:016x} in the {} brick (exception 0x{:08X})", p_EntityId, s_Label,
                                static_cast<uint32_t>(s_Code));
        return {};
    }

    if (s_Index == -1) {
        *p_Reason = fmt::format("{:016x} is not in the {} brick", p_EntityId, s_Label);
        return {};
    }

    if (const DWORD s_Code = SafeGetSubEntity(s_Brick->factory, s_Brick->root, s_Index, &s_Entity)) {
        *p_Reason = fmt::format("fault reading {:016x} in the {} brick (exception 0x{:08X})", p_EntityId, s_Label,
                                static_cast<uint32_t>(s_Code));
        return {};
    }

    if (!s_Entity) {
        *p_Reason = fmt::format("{:016x} has index {} in the {} brick but no entity", p_EntityId, s_Index, s_Label);
        return {};
    }

    return ZEntityRef(s_Entity);
}

ZEntityRef FindTemplateSubEntity(uint64_t p_BlueprintRid, uint64_t p_TemplateRid, std::span<const uint64_t> p_Path,
                                 std::string* p_Reason) {
    const ZEntitySceneContext* s_Context = np::CurrentSceneContext();

    if (!s_Context) {
        *p_Reason = "no scene context";
        return {};
    }

    BrickRootsOut s_Bricks {};

    if (const DWORD s_Code = SafeBrickRoots(s_Context, &s_Bricks)) {
        *p_Reason = fmt::format("fault reading the loaded bricks (exception 0x{:08X})", static_cast<uint32_t>(s_Code));
        return {};
    }

    std::string s_Faults;

    for (size_t b = 0; b < s_Bricks.kept; ++b) {
        ZEntityType** s_Root = s_Bricks.roots[b];
        ZEntityBlueprintFactoryBase* s_Factory = nullptr;
        int64_t s_Count = 0;

        if (!s_Root)
            continue;

        if (const DWORD s_Code = SafeGetBlueprintFactory(s_Root, &s_Factory)) {
            s_Faults += fmt::format("{}brick {} factory: fault 0x{:08X}", s_Faults.empty() ? "" : ", ", b,
                                    static_cast<uint32_t>(s_Code));
            continue;
        }

        if (!s_Factory)
            continue;

        if (const DWORD s_Code = SafeGetSubEntitiesCount(s_Factory, &s_Count)) {
            s_Faults += fmt::format("{}brick {} count: fault 0x{:08X}", s_Faults.empty() ? "" : ", ", b,
                                    static_cast<uint32_t>(s_Code));
            continue;
        }

        if (s_Count <= 0 || s_Count > kMaxSubEntities)
            continue;

        // Sub-blueprint faults, summed per brick so a bad factory adds one entry;
        // the brick's scan stops at kMaxSubFaults.
        constexpr uint32_t kMaxSubFaults = 16;
        uint32_t s_SubFaults = 0;
        DWORD s_FirstSubFault = 0;

        for (int i = 0; i < static_cast<int>(s_Count); ++i) {
            SubBlueprintOut s_Sub {};

            if (const DWORD s_Code = SafeGetSubBlueprint(s_Factory, i, &s_Sub)) {
                if (s_SubFaults++ == 0)
                    s_FirstSubFault = s_Code;

                if (s_SubFaults >= kMaxSubFaults)
                    break;

                continue;
            }

            if (!s_Sub.factory || (s_Sub.rid != p_BlueprintRid && s_Sub.rid != p_TemplateRid))
                continue;

            // Found the instance: descend p_Path from it.
            ZEntityType** s_At = nullptr;

            if (const DWORD s_Code = SafeGetSubEntity(s_Factory, s_Root, i, &s_At)) {
                *p_Reason = fmt::format("fault reading brick {} sub-entity {} (exception 0x{:08X})", b, i,
                                        static_cast<uint32_t>(s_Code));
                return {};
            }

            ZEntityBlueprintFactoryBase* s_AtFactory = s_Sub.factory;
            std::string s_Steps = fmt::format("brick {} sub-entity {} (blueprint {:016X})", b, i, s_Sub.rid);

            for (size_t p = 0; p < p_Path.size(); ++p) {
                if (!s_At || !s_AtFactory) {
                    *p_Reason =
                        fmt::format("{}: no {} to look up {:016x} in", s_Steps, s_At ? "factory" : "entity", p_Path[p]);
                    return {};
                }

                int s_Index = -1;

                if (const DWORD s_Code = SafeGetSubEntityIndex(s_AtFactory, p_Path[p], &s_Index)) {
                    *p_Reason = fmt::format("{}: fault looking up {:016x} (exception 0x{:08X})", s_Steps, p_Path[p],
                                            static_cast<uint32_t>(s_Code));
                    return {};
                }

                if (s_Index < 0) {
                    *p_Reason = fmt::format("{}: {:016x} not found", s_Steps, p_Path[p]);
                    return {};
                }

                ZEntityType** s_Next = nullptr;

                if (const DWORD s_Code = SafeGetSubEntity(s_AtFactory, s_At, s_Index, &s_Next)) {
                    *p_Reason = fmt::format("{}: fault reading {:016x} (exception 0x{:08X})", s_Steps, p_Path[p],
                                            static_cast<uint32_t>(s_Code));
                    return {};
                }

                SubBlueprintOut s_NextBlueprint {};

                // Only the next step needs the sub-blueprint, so only then is a fault fatal.
                if (p + 1 < p_Path.size() && SafeGetSubBlueprint(s_AtFactory, s_Index, &s_NextBlueprint) != 0) {
                    *p_Reason = fmt::format("{}: fault reading {:016x}'s factory", s_Steps, p_Path[p]);
                    return {};
                }

                s_At = s_Next;
                s_AtFactory = s_NextBlueprint.factory;
                s_Steps += fmt::format(" > {:016x}", p_Path[p]);
            }

            if (!s_At) {
                *p_Reason = fmt::format("{}: no entity", s_Steps);
                return {};
            }

            return ZEntityRef(s_At);
        }

        if (s_SubFaults != 0)
            s_Faults += fmt::format(
                "{}brick {} sub-blueprints: {} fault(s), first 0x{:08X}{}", s_Faults.empty() ? "" : ", ", b,
                s_SubFaults, static_cast<uint32_t>(s_FirstSubFault),
                s_SubFaults >= kMaxSubFaults ? fmt::format(", stopped after {} faults", kMaxSubFaults) : "");
    }

    *p_Reason = fmt::format("no loaded brick ({} listed, {} searched) has a sub-entity of blueprint {:016X} or "
                            "template {:016X}{}{}",
                            s_Bricks.brickCount, s_Bricks.kept, p_BlueprintRid, p_TemplateRid,
                            s_Faults.empty() ? "" : "; ", s_Faults);
    return {};
}

std::string EntityText(ZEntityRef p_Entity) {
    if (!p_Entity.m_pObj)
        return "<no entity>";

    EntityIdent s_Ident {};
    ClassName s_Class {};

    if (const DWORD s_Code = SafeGetEntityIdent(p_Entity.m_pObj, &s_Ident))
        return fmt::format("<fault 0x{:08X} reading the entity>", static_cast<uint32_t>(s_Code));

    if (!s_Ident.hasType)
        return "<no type>";

    SafeReadClassName(p_Entity.m_pObj, &s_Class);
    return fmt::format("{:016x} {}", s_Ident.id, s_Class.text[0] ? s_Class.text : "<no class>");
}

ZEntityRef ReadEntityRefProperty(ZEntityRef p_Entity, std::string_view p_Property, std::string* p_Text) {
    RawPropertyOut s_Out;

    if (!ReadRawProperty(p_Entity, p_Property, &s_Out, p_Text))
        return {};

    if (!IsEntityRefType(s_Out.typeName) || s_Out.typeSize < sizeof(ZEntityType**)) {
        *p_Text =
            fmt::format("{}=<not an entity ref: type \"{}\", size {}>", p_Property, s_Out.typeName, s_Out.typeSize);
        return {};
    }

    ZEntityType** s_Target = nullptr;
    std::memcpy(&s_Target, s_Out.bytes, sizeof(s_Target));
    const char* s_How = s_Out.calledGetter ? "getter" : "raw";

    if (!s_Target) {
        *p_Text = fmt::format("{}=<null> (type \"{}\", {})", p_Property, s_Out.typeName, s_How);
        return {};
    }

    // A dangling or wrong pointer faults here rather than in the caller.
    EntityIdent s_Ident {};

    if (const DWORD s_Code = SafeGetEntityIdent(s_Target, &s_Ident)) {
        *p_Text = fmt::format("{}=<fault 0x{:08X} reading the referenced entity> (type \"{}\", {})", p_Property,
                              static_cast<uint32_t>(s_Code), s_Out.typeName, s_How);
        return {};
    }

    if (!s_Ident.hasType) {
        *p_Text =
            fmt::format("{}=<referenced entity has no type> (type \"{}\", {})", p_Property, s_Out.typeName, s_How);
        return {};
    }

    *p_Text =
        fmt::format("{}={} (type \"{}\", {})", p_Property, EntityText(ZEntityRef(s_Target)), s_Out.typeName, s_How);
    return ZEntityRef(s_Target);
}

std::optional<bool> ReadBoolProperty(ZEntityRef p_Entity, std::string_view p_Property, std::string* p_Text) {
    RawPropertyOut s_Out;

    if (!ReadRawProperty(p_Entity, p_Property, &s_Out, p_Text))
        return std::nullopt;

    if (std::strcmp(s_Out.typeName, "bool") != 0 || s_Out.typeSize != sizeof(bool)) {
        *p_Text = fmt::format("{}=<not a bool: type \"{}\", size {}>", p_Property, s_Out.typeName, s_Out.typeSize);
        return std::nullopt;
    }

    const bool s_Value = s_Out.bytes[0] != 0;
    *p_Text = fmt::format("{}={} ({})", p_Property, s_Value, s_Out.calledGetter ? "getter" : "raw");
    return s_Value;
}

std::optional<int32_t> ReadInt32Property(ZEntityRef p_Entity, std::string_view p_Property, std::string* p_Text) {
    RawPropertyOut s_Out;

    if (!ReadRawProperty(p_Entity, p_Property, &s_Out, p_Text))
        return std::nullopt;

    if (std::strcmp(s_Out.typeName, "int32") != 0 || s_Out.typeSize != sizeof(int32_t)) {
        *p_Text = fmt::format("{}=<not an int32: type \"{}\", size {}>", p_Property, s_Out.typeName, s_Out.typeSize);
        return std::nullopt;
    }

    int32_t s_Value = 0;
    std::memcpy(&s_Value, s_Out.bytes, sizeof(s_Value));
    *p_Text = fmt::format("{}={} ({})", p_Property, s_Value, s_Out.calledGetter ? "getter" : "raw");
    return s_Value;
}
