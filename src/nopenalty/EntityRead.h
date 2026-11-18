#pragma once

#include <Common.h> // Windows.h with NOMINMAX, as the SDK headers need

#include <Glacier/ZEntity.h>
#include <Glacier/ZScene.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

// Copies up to p_Capacity - 1 characters, always terminating p_Out (p_Capacity
// must be at least 1); a null p_Text copies nothing. For guard workers (see
// Guard.h), which copy engine text into fixed buffers.
void CopyText(const char* p_Text, size_t p_Length, char* p_Out, size_t p_Capacity);

// A live entity's sub-entity id (ZEntityType::m_nEntityID), read by
// SafeGetEntityIdent.
struct EntityIdent {
    bool hasType; // false when the entity has no type (id is then 0)
    uint64_t id;
};

// Reads p_Entity's sub-entity id, guarded (see Guard.h). Returns 0, or the
// structured-exception code of a fault.
DWORD SafeGetEntityIdent(ZEntityType** p_Entity, EntityIdent* p_Out);

// A live entity's concrete class name (its first interface's type name, as the
// Editor reads it), copied by SafeReadClassName.
struct ClassName {
    char text[96]; // empty when the entity has no type or interface data
};

// Reads p_Entity's class name, guarded (see Guard.h). Returns 0, or the
// structured-exception code of a fault (p_Out is then empty).
DWORD SafeReadClassName(ZEntityType** p_Entity, ClassName* p_Out);

// Logs one line `mission flags (<moment>): Mission_Failed m_bValue=... ...`
// with the m_bValue of each np::MissionFlagEntities() entity in the current
// scene context's evergreen_setup.brick, or why it could not read them (no
// scene context, brick not loaded, a fault). Every engine read is guarded.
// Returns Mission_Failed's value, or nothing when it could not be read. With
// GameEvents off, reads nothing.
std::optional<bool> LogMissionFlags(std::string_view p_Moment);

// Logs one line `mission flags (<moment>): not read ...` with only the loaded
// brick count and whether evergreen_setup.brick is still listed, for moments
// when the bricks may already be freed (eLoading_SceneDeleted): no brick is
// dereferenced. The list read is guarded. With GameEvents off, reads nothing.
void LogMissionBricksListed(std::string_view p_Moment);

// The live sub-entity p_EntityId of the loaded brick p_BrickRid (a watched
// brick, np::BrickLabel) in the current scene context, found as the mission
// flags are; empty, with *p_Reason set, when there is no scene context, the
// brick is not loaded, the entity is not in it, or a read faulted. Every
// engine read is guarded. Game thread.
ZEntityRef FindBrickEntity(uint64_t p_BrickRid, uint64_t p_EntityId, std::string* p_Reason);

// The live entity at the end of p_Path, starting from the first direct
// sub-entity of a loaded brick whose blueprint factory's runtime resource id
// is p_BlueprintRid or p_TemplateRid (a template instance, such as the mild
// mission generator). Each id of p_Path is a sub-entity id in the previous
// step's blueprint factory. Empty, with *p_Reason set, when there is no scene
// context, no brick holds such an instance, a step is missing, or a read
// faulted. Every engine read is guarded. Game thread.
ZEntityRef FindTemplateSubEntity(uint64_t p_BlueprintRid, uint64_t p_TemplateRid, std::span<const uint64_t> p_Path,
                                 std::string* p_Reason);

// "<id> <class name>" of a live entity (for log lines), read guarded;
// "<no entity>", "<no type>" or a fault note when it cannot be read.
std::string EntityText(ZEntityRef p_Entity);

// The entity referenced by p_Entity's entity-ref property (type ZEntityRef or
// TEntityRef<...>, both starting with the ZEntityRef), read guarded: from its
// storage, or through its getter when it has one. Empty when the property is
// missing, of another type, null, or a read faulted; *p_Text says how it was
// read or why it is empty. Game thread.
ZEntityRef ReadEntityRefProperty(ZEntityRef p_Entity, std::string_view p_Property, std::string* p_Text);

// p_Entity's bool property, read guarded (from its storage, or through its
// getter when it has one); empty when it is missing, not a bool, or a read
// faulted. *p_Text is "<name>=<value> (raw|getter)" or why it is empty. Game
// thread.
std::optional<bool> ReadBoolProperty(ZEntityRef p_Entity, std::string_view p_Property, std::string* p_Text);

// p_Entity's int32 property (such as a ZValueInt's m_nValue), read guarded
// from its storage (a property with a getter is not read); empty when it is
// missing, not an int32, or a read faulted. *p_Text as ReadBoolProperty's.
// Game thread.
std::optional<int32_t> ReadInt32Property(ZEntityRef p_Entity, std::string_view p_Property, std::string* p_Text);
