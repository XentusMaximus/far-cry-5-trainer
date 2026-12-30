// One hit kill.
#include "internal.h"

#include <atomic>

namespace entities {

volatile LONG g_oneHit;
volatile LONG g_oneHitFailed;
volatile LONG g_watchHits;
std::atomic<ULONGLONG> g_lastHit;
volatile LONG g_hitCount[2];  // see HitCount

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

bool IsEnemy(Object* victim) {
    Object* entity = At<Object*>(victim, 0x10);
    if (!entity) return false;
    const uint64_t id = At<uint64_t>(entity, 8);
    AcquireSRWLockShared(&g_lock);
    const auto it = g_people.find(id);
    const bool enemy = it != g_people.end() && (it->second.person.relation == kHostile || it->second.person.relation == kSuspicious);
    ReleaseSRWLockShared(&g_lock);
    return enemy;
}

float Damage(Object* service, Object* hit, Object** victim, const float* where, Object** other, float most) {
    bool kills = false, ours = false, enemy = false, harmless = false, dummy = false;
    uint64_t id = 0;
    Object* theirs = *victim;
    float health = 0;
    if ((g_oneHit || g_watchHits || g_dummyOn || g_killsOn) && !g_oneHitFailed) {
        auto look = [&] {
            Object* from = At<Object*>(hit, kDamageFrom);
            ours = *victim && IsPlayersHandle(from) && !IsPlayersHandle(*victim);
            dummy = IsDummysHandle(*victim);
            harmless = IsDummysHandle(from);
            kills = g_oneHit && KillsAtOnce(from, *victim);
            enemy = ours && IsEnemy(*victim);
        };
        if (!Guarded(look)) {
            kills = ours = enemy = harmless = dummy = false;
            if (!InterlockedExchange(&g_oneHitFailed, 1)) Log("Damage: a hit is not built as expected, so one hit kill, the hitmarker and the hit sound are off until the next start");
        }
    }
    auto alive = [&] {
        Object* entity = At<Object*>(*victim, 0x10);
        Object* counters = entity ? Component(entity, g_game.countersClass()) : nullptr;
        Object* counter = counters ? At<Object*>(counters, 0x48) : nullptr;
        if (!counter) return;
        id = At<uint64_t>(entity, 8);
        health = At<float>(counter, 0x18);  // 0 for who is dead already
    };
    if (g_killsOn && ours && !Guarded(alive)) health = 0;
    // The reference to the victim is used up by the game's function, so there has to be another one until the hit is noted.
    if (health > 0) InterlockedIncrement(reinterpret_cast<volatile LONG*>(theirs + 8));
    float change = g_damage(service, hit, victim, where, other, most);
    if (health > 0) {
        if (change < 0) NoteHurt(id, theirs, kills ? 0 : health + change);
        InterlockedDecrement(reinterpret_cast<volatile LONG*>(theirs + 8));
    }
    if (!(change < 0)) return change;  // no damage, or it heals
    if (ours) InterlockedIncrement(&g_hitCount[!enemy]);
    if (ours && !g_lastHit.exchange(GetTickCount64())) Log("Damage: the player's first hit, for %.1f", -change);
    if (harmless) return 0;
    if (dummy) return HurtDummy(change, ours);
    if (!kills) return change;
    static volatile LONG logged;
    if (InterlockedIncrement(&logged) <= 5) Log("Damage: a hit of the player for %.1f kills at once", -change);
    return kDeadly;
}

void InstallDamage() {
    if (Is(kDamage, kDamageIndex) && Swap(kDamage, kDamageIndex, &Damage, g_damage)) return;
    InterlockedExchange(&g_oneHitFailed, 1);
    Log("Damage: what works out the damage was not found, so one hit kill, the hitmarker and the hit sound do nothing");
}

void SetOneHit(bool on) { InterlockedExchange(&g_oneHit, on); }
void WatchHits(bool wanted) { InterlockedExchange(&g_watchHits, wanted); }
long HitCount(bool others) { return g_hitCount[others]; }
float SinceHit() {
    const ULONGLONG last = g_lastHit;
    return last ? float(GetTickCount64() - last) / 1000 : 1e9f;
}
bool OneHitWorks() { return !g_oneHitFailed; }

}  // namespace entities
