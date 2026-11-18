#include "Guard.h"

#include "ModLog.h"

#include <Glacier/ZModule.h>

#include <Globals.h>

#include <atomic>
#include <cstdint>

namespace np {

namespace {

// The __except filter: handles only memory faults, storing the code in
// *p_Out; any other exception continues to the next handler.
DWORD CaptureCode(DWORD p_Code, DWORD* p_Out) {
    // A guard page (PAGE_GUARD) raises STATUS_GUARD_PAGE_VIOLATION once and the
    // system clears the guard as it does; a raw read must not crash on it.
    // (Stack growth guard pages are handled by the kernel and never get here.)
    if (p_Code != EXCEPTION_ACCESS_VIOLATION && p_Code != EXCEPTION_IN_PAGE_ERROR && p_Code != EXCEPTION_GUARD_PAGE)
        return EXCEPTION_CONTINUE_SEARCH;

    *p_Out = p_Code;
    return EXCEPTION_EXECUTE_HANDLER;
}

struct SceneContextArgs {
    ZHitman5Module* module;
    ZEntitySceneContext** out;
};

__declspec(noinline) void SceneContextOf(SceneContextArgs* p_Args) {
    *p_Args->out = p_Args->module->m_pEntitySceneContext;
}

} // namespace

__declspec(noinline) DWORD GuardedCall(void (*p_Worker)(void*), void* p_Context) {
    DWORD s_Code = 0;

    __try {
        p_Worker(p_Context);
    }
    __except (CaptureCode(GetExceptionCode(), &s_Code)) {
        // CaptureCode has stored the fault code in s_Code.
    }

    return s_Code;
}

ZEntitySceneContext* CurrentSceneContext() {
    if (!Globals::Hitman5Module) {
        static std::atomic<bool> s_Logged = false;

        if (!s_Logged.exchange(true))
            LogError("scene context: Hitman5Module not available (logged once per session)");

        return nullptr;
    }

    ZEntitySceneContext* s_Context = nullptr;
    SceneContextArgs s_Args {Globals::Hitman5Module, &s_Context};

    if (const DWORD s_Code = Guarded<&SceneContextOf>(&s_Args)) {
        LogError("scene context: fault reading it (exception 0x{:08X})", static_cast<uint32_t>(s_Code));
        return nullptr;
    }

    // No context (a menu, between levels) is normal, so it is not logged.
    return s_Context;
}

} // namespace np
