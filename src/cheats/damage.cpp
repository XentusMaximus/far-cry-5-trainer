// One hit kill.
#include "internal.h"

namespace entities {

volatile LONG g_oneHit;
volatile LONG g_oneHitFailed;

// Takes the reference in the victim's handle, so the handle has to be read before the call.
using DamageFn = float (*)(Object* service, Object* hit, Object** victim, const float* where, Object** other, float most);
DamageFn g_damage;

// More than anything in the game has, also after armor.
constexpr float kDeadly = -1e6f;

// Whether a hit by the player should kill. Friends are spared, and so is what the player sits in: a bump would blow it up.
bool KillsAtOnce(Object* from, Object* victim) {
    if (!victim || !IsPlayersHandle(from) || IsPlayersHandle(victim)) return false;
    Object* entity = At<Object*>(victim, 0x10);
    if (!entity) return false;
    uint64_t id = At<uint64_t>(entity, 8);
    AcquireSRWLockShared(&g_lock);
    auto it = g_people.find(id);
    bool kills = it != g_people.end();
    if (kills) {
        const Person& p = it->second.person;
        kills = p.kind == kVehicle ? !Inside(p, g_playerPosition, 0.5f) : p.relation != kFriendly && p.relation != kAllied;
    }
    ReleaseSRWLockShared(&g_lock);
    return kills;
}

float Damage(Object* service, Object* hit, Object** victim, const float* where, Object** other, float most) {
    bool kills = false;
    if (g_oneHit && !g_oneHitFailed) {
        auto look = [&] { kills = KillsAtOnce(At<Object*>(hit, kDamageFrom), *victim); };
        if (!Guarded(look)) {
            kills = false;
            if (!InterlockedExchange(&g_oneHitFailed, 1)) Log("Damage: a hit is not built as expected, so one hit kill is off until the next start");
        }
    }
    float change = g_damage(service, hit, victim, where, other, most);
    if (!kills || !(change < 0)) return change;  // no damage, or it heals
    static volatile LONG logged;
    if (InterlockedIncrement(&logged) <= 5) Log("Damage: a hit of the player for %.1f kills at once", -change);
    return kDeadly;
}

void InstallDamage() {
    if (Is(kDamage, kDamageIndex) && Swap(kDamage, kDamageIndex, &Damage, g_damage)) return;
    InterlockedExchange(&g_oneHitFailed, 1);
    Log("Damage: what works out the damage was not found, so one hit kill does nothing");
}

void SetOneHit(bool on) { InterlockedExchange(&g_oneHit, on); }
bool OneHitWorks() { return !g_oneHitFailed; }

}  // namespace entities
