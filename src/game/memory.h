#pragma once
#include "addresses.h"

#include <cstring>

#include "log.h"

// Reading and changing the game's memory: values, functions, and the methods in the tables of its classes.
namespace entities {

using Object = uint8_t;
template <typename T>
T At(const void* object, size_t offset) {
    T value;
    memcpy(&value, static_cast<const uint8_t*>(object) + offset, sizeof(T));
    return value;
}

using UpdateFn = void (*)(Object* self, float seconds, uint64_t phase, uint64_t unused);  // some take only the first two
using ClassFn = Object* (*)();
using ClassOfFn = Object* (*)(Object* self);
using RelationshipFn = int (*)(Object* relations, Object** handle);
using BoneIndexFn = int (*)(Object* skeleton, const uint32_t* name);
using BonePositionFn = bool (*)(Object* skeleton, int index, float* out);
using SkeletonFn = Object* (*)(Object* self);

// The functions that reading people needs.
struct Game {
    uint8_t* base;
    uint32_t size;  // of FC_m64.dll in memory
    bool plus;      // the Ubisoft+ build
    RelationshipFn relationship;
    BoneIndexFn boneIndex;
    BonePositionFn bonePosition;
    ClassFn graphicClass, countersClass, agentClass, animalAgentClass;
};
extern Game g_game;

// Runs call(). When it hits a bad address the rest is skipped and false is returned, so a wrong
// guess about the game's data ends this feature and not the game.
#ifdef _MSC_VER
template <typename Call>
bool Guarded(Call& call) {
    __try { call(); return true; } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION) { return false; }
}
#else
extern DWORD g_guard;  // TLS slot
template <typename Call>
__attribute__((noinline)) bool Guarded(Call& call) {
    void* buffer[5];
    void* volatile outer = TlsGetValue(g_guard);  // game code that was called inside of one can come back to us
    if (__builtin_setjmp(buffer)) {
        TlsSetValue(g_guard, outer);
        return false;
    }
    TlsSetValue(g_guard, buffer);
    call();
    TlsSetValue(g_guard, outer);
    return true;
}
#endif
void StartGuard();
bool IsGuarded();  // whether this thread is inside Guarded

// Whether a function begins with the expected bytes. In the Ubisoft+ build jumps into the protected code lead elsewhere in it.
bool Begins(const Function& f);
// Finds a function. False when its first bytes are not the expected ones.
template <typename Fn>
bool Resolve(const Function& f, Fn& out) {
    out = reinterpret_cast<Fn>(g_game.base + f.at);
    return Begins(f);
}

// Whether a slot of a table holds what is expected, and putting our own function there.
bool Is(const Method& m, int index);
template <typename Fn>
bool Swap(const Method& m, int index, Fn detour, Fn& original) {
    void** slot = reinterpret_cast<void**>(g_game.base + m.table) + index;
    original = reinterpret_cast<Fn>(*slot);
    DWORD old;
    if (!VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &old)) {
        Log("Could not hook a method of the game, error %lu", GetLastError());
        return false;
    }
    InterlockedExchangePointer(slot, reinterpret_cast<void*>(detour));
    VirtualProtect(slot, sizeof(*slot), old, &old);
    return true;
}

}  // namespace entities
