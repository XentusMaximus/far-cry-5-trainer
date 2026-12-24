// The name of the weapon that somebody holds, in the language of the game.
#include "internal.h"

#include <cstdio>
#include <string>

namespace entities {

using FindHeldItemFn = Object* (*)(Object* inventory, uint64_t item);
struct GameText { uint8_t allocator, unused[7]; Object* text; };  // text: length, -, how often it is used, and from kTextStart its characters
using TranslateFn = GameText* (*)(GameText* out, int id);
constexpr int kTextStart = 0xC;

ClassFn g_inventoryClass;
FindHeldItemFn g_findHeldItem;
TranslateFn g_translate;
volatile LONG g_namesWork;
SRWLOCK g_namesLock = SRWLOCK_INIT;
std::unordered_map<int, std::string> g_names;  // by the number of the text

void InstallNames() {
    bool ok = Resolve(kInventoryClass, g_inventoryClass) && Resolve(kFindItem, g_findHeldItem) && Resolve(kTranslate, g_translate);
    InterlockedExchange(&g_namesWork, ok);
    if (!ok) Log("Names: the game's code for items is not what was expected, so weapons have no names");
}

std::string Translate(int id) {
    AcquireSRWLockShared(&g_namesLock);
    auto it = g_names.find(id);
    std::string name = it == g_names.end() ? std::string() : it->second;
    ReleaseSRWLockShared(&g_namesLock);
    if (!name.empty()) return name;
    if (!At<Object*>(g_game.base, kTexts)) return name;
    // The text is not given back, which is a few bytes for each kind of weapon.
    GameText out = {};
    g_translate(&out, id);
    if (!out.text) return name;
    constexpr size_t kMost = sizeof(Person::weapon) - 1;
    auto next = [&] { return At<char>(out.text, kTextStart + name.size()); };
    while (name.size() < kMost && next()) name += next();
    while (!name.empty() && (next() & 0xC0) == 0x80) name.pop_back();  // no half letter at the end
    if (name.empty()) return name;
    AcquireSRWLockExclusive(&g_namesLock);
    g_names[id] = name;
    size_t known = g_names.size();
    ReleaseSRWLockExclusive(&g_namesLock);
    if (known <= 20) Log("Names: weapon %d is \"%s\"", id, name.c_str());
    return name;
}

// self is any component of the person.
void ReadWeapon(Object* self, Person& p) {
    static volatile LONG missing;
    if (!g_namesWork) return;
    auto read = [&] {
        Object* handle = At<Object*>(self, 8);
        Object* entity = handle ? At<Object*>(handle, 0x10) : nullptr;
        Object* inventory = entity ? Component(entity, g_inventoryClass()) : nullptr;
        if (!inventory || At<void*>(At<void*>(inventory, 0), kHeldIndex * 8) != At<void*>(g_game.base + kInventoryTable, kHeldIndex * 8)) {
            if (!InterlockedExchange(&missing, 1)) Log("Names: somebody has no usual inventory (%p)", static_cast<void*>(inventory));
            return;
        }
        uint64_t item = At<uint64_t>(inventory, kHeldItems);
        if (item == 0 || item == ~0ull) return;  // nothing in the hands
        Object* found = g_findHeldItem(inventory, item);
        Object* descriptor = found ? At<Object*>(found, kItemDescriptor) : nullptr;
        if (!descriptor || At<uint8_t*>(descriptor, 0) != g_game.base + kDescriptorTable) return;
        Object* data = At<Object*>(descriptor, kDescriptorData);
        int id = data ? At<int>(data, kDisplayName) : 0;
        if (id == 0 || id == -1) return;
        snprintf(p.weapon, sizeof(p.weapon), "%s", Translate(id).c_str());
    };
    if (Guarded(read)) return;
    p.weapon[0] = 0;
    if (InterlockedExchange(&g_namesWork, 0)) Log("Names: reading a weapon's name failed, so they are left out until the next start");
}

}  // namespace entities
