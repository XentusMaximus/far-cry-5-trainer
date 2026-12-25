#include "memory.h"

namespace entities {

Game g_game;

#ifdef _MSC_VER
void StartGuard() {}
#else
DWORD g_guard;

void Recover() { __builtin_longjmp(static_cast<void**>(TlsGetValue(g_guard)), 1); }

LONG CALLBACK OnException(EXCEPTION_POINTERS* e) {
    if (e->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || !TlsGetValue(g_guard)) return EXCEPTION_CONTINUE_SEARCH;
    e->ContextRecord->Rip = reinterpret_cast<DWORD64>(&Recover);
    e->ContextRecord->Rsp = (e->ContextRecord->Rsp & ~15ull) - 128 - 8;  // as right after a call
    return EXCEPTION_CONTINUE_EXECUTION;
}

void StartGuard() {
    if (g_guard) return;
    g_guard = TlsAlloc();
    AddVectoredExceptionHandler(0, OnException);
}
#endif

bool IsGuarded() {
#ifdef _MSC_VER
    return false;
#else
    return TlsGetValue(g_guard) != nullptr;  // they do not work inside each other
#endif
}

bool Begins(const Function& f) {
    const uint8_t* code = g_game.base + f.at;
    if (!memcmp(code, f.start, sizeof(f.start))) return true;
    if (!g_game.plus || f.start[0] != 0xe9 || code[0] != 0xe9 || memcmp(code + 5, f.start + 5, 3)) return false;
    auto target = [&f](const uint8_t* from) {
        int32_t jump;
        memcpy(&jump, from + 1, sizeof(jump));
        return int64_t(f.at) + 5 + jump;
    };
    return target(f.start) >= kProtected && target(code) >= kProtected && target(code) < g_game.size;
}

bool Is(const Method& m, int index) { return At<uint8_t*>(g_game.base + m.table, index * 8) == g_game.base + m.function; }

}  // namespace entities
