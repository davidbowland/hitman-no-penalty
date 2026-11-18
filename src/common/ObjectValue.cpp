#include "ObjectValue.h"

#include "Guard.h"

#include <Glacier/CompileReflection.h>
#include <Glacier/TArray.h>
#include <Glacier/ZObject.h>
#include <Glacier/ZString.h>

#include <fmt/format.h>

#include <algorithm>
#include <bit>
#include <cstring>
#include <string_view>

namespace np {

namespace {

void CopyBytes(const char* p_Text, size_t p_Length, char* p_Out, size_t p_Capacity) {
    const size_t s_Length = p_Text ? std::min(p_Length, p_Capacity - 1) : 0;

    if (s_Length > 0)
        std::memcpy(p_Out, p_Text, s_Length);

    p_Out[s_Length] = '\0';
}

// The worker follows the pattern in Guard.h.

struct ObjectValueArgs {
    const ZObjectRef* object;
    ObjectValue* out;
};

__declspec(noinline) void ObjectValueOf(ObjectValueArgs* p_Args) {
    const ZObjectRef* s_Object = p_Args->object;
    ObjectValue* s_Out = p_Args->out;
    *s_Out = {};
    const STypeID* s_TypeId = s_Object->GetTypeID();
    const IType* s_TypeInfo = s_TypeId ? s_TypeId->GetTypeInfo() : nullptr;
    const char* s_Name = s_TypeInfo ? s_TypeInfo->pszTypeName : nullptr;

    if (!s_Name)
        return;

    CopyBytes(s_Name, std::strlen(s_Name), s_Out->typeName, sizeof(s_Out->typeName));
    const void* s_Data = s_Object->GetData();
    const std::string_view s_Type = s_Out->typeName;

    if (!s_Data)
        return;

    if (s_Type == ZHMTypeName<int32_t>) {
        s_Out->kind = ObjectValue::Kind::Int32;
        std::memcpy(&s_Out->bits, s_Data, sizeof(int32_t));
    }
    else if (s_Type == ZHMTypeName<float>) {
        s_Out->kind = ObjectValue::Kind::Float32;
        std::memcpy(&s_Out->bits, s_Data, sizeof(float));
    }
    else if (s_Type == ZHMTypeName<bool>) {
        s_Out->kind = ObjectValue::Kind::Bool;
        s_Out->bits = *static_cast<const uint8_t*>(s_Data);
    }
}

struct DynamicObjectNameArgs {
    const ZDynamicObject* object;
    DynamicObjectName* out;
};

__declspec(noinline) void DynamicObjectNameOf(DynamicObjectNameArgs* p_Args) {
    DynamicObjectName* s_Out = p_Args->out;
    *s_Out = {};
    const auto* s_Pairs = p_Args->object->As<TArray<SDynamicObjectKeyValuePair>>();

    if (!s_Pairs)
        return;

    // An event has a handful of pairs; past this many the read is given up
    // (not found: the caller falls back to the event's JSON).
    constexpr size_t kMaxPairs = 32;
    size_t s_Seen = 0;

    for (const SDynamicObjectKeyValuePair& s_Pair : *s_Pairs) {
        if (++s_Seen > kMaxPairs)
            return;

        if (s_Pair.sKey.ToStringView() != "Name")
            continue;

        const ZString* s_Name = s_Pair.value.As<ZString>();

        if (s_Name && s_Name->size() < sizeof(s_Out->text)) {
            CopyBytes(s_Name->c_str(), s_Name->size(), s_Out->text, sizeof(s_Out->text));
            s_Out->found = true;
        }

        return;
    }
}

} // namespace

DWORD SafeReadDynamicObjectName(const ZDynamicObject* p_Object, DynamicObjectName* p_Out) {
    DynamicObjectNameArgs s_Args {p_Object, p_Out};
    return Guarded<&DynamicObjectNameOf>(&s_Args);
}

DWORD SafeReadObjectValue(const ZObjectRef* p_Object, ObjectValue* p_Out) {
    ObjectValueArgs s_Args {p_Object, p_Out};
    return Guarded<&ObjectValueOf>(&s_Args);
}

std::string FormatObjectValue(const ObjectValue& p_Value) {
    if (p_Value.typeName[0] == '\0')
        return "<no type>";

    switch (p_Value.kind) {
        case ObjectValue::Kind::Int32:
            return fmt::format("{}={}", p_Value.typeName, std::bit_cast<int32_t>(p_Value.bits));
        case ObjectValue::Kind::Float32:
            return fmt::format("{}={:.9g}", p_Value.typeName, std::bit_cast<float>(p_Value.bits));
        case ObjectValue::Kind::Bool: return fmt::format("{}={}", p_Value.typeName, p_Value.bits != 0);
        case ObjectValue::Kind::Other: break;
    }

    return p_Value.typeName;
}

} // namespace np
