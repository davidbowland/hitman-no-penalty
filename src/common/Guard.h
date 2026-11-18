#pragma once

#include <Common.h> // Windows.h with NOMINMAX, as the SDK headers need

class ZEntitySceneContext;

namespace np {

// Guarded engine reads and calls. Every raw-pointer step is an unguarded
// worker that performs all its dereferences (vtable loads, virtual calls,
// type lookups) and is run through GuardedCall, the only __try in the mod.
// Workers are noinline and take one pointer to a plain struct of their
// inputs and outputs; a typed Safe* wrapper fills the struct and keeps the
// call site's signature:
//
//     struct ThingArgs { Engine* in; T* out; };
//
//     __declspec(noinline) void ThingOf(ThingArgs* p_Args) { *p_Args->out = p_Args->in->Thing(); }
//
//     DWORD SafeGetThing(Engine* p_In, T* p_Out) {
//         ThingArgs s_Args {p_In, p_Out};
//         return Guarded<&ThingOf>(&s_Args);
//     }
//
// Why the indirection: clang-cl does not fully model asynchronous exceptions,
// even with /EHa (which the whole DLL is compiled with). It catches a fault
// raised inside a called function, but not one raised by an instruction of
// the __try function itself. So GuardedCall's __try body is exactly one call
// and holds no objects with destructors.

// Runs p_Worker(p_Context) and catches a memory fault (access violation,
// in-page error, guard page) raised inside it. Returns 0, or the fault's
// exception code. Any other exception, C++ ones included, passes through.
__declspec(noinline) DWORD GuardedCall(void (*p_Worker)(void*), void* p_Context);

// GuardedCall of a typed worker: Guarded<&ThingOf>(&s_Args) runs ThingOf(&s_Args).
template <auto Worker, class Args>
DWORD Guarded(Args* p_Args) {
    return GuardedCall([](void* p_Context) { Worker(static_cast<Args*>(p_Context)); },
                       const_cast<void*>(static_cast<const void*>(p_Args)));
}

// The engine's current scene context (Hitman5Module->m_pEntitySceneContext),
// read guarded; nullptr when there is none, or (reason logged) when the module
// is unavailable or the read faults.
ZEntitySceneContext* CurrentSceneContext();

} // namespace np
