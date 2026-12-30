// God mode, and the player's weapons: ammo, spread, recoil, heat and the rate of fire.
#include "internal.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace entities {

volatile LONG g_god, g_ammo, g_noSpread, g_noRecoil, g_noHeat, g_throwables, g_weaponsWork = 1;
volatile LONG g_fireSpeed = 100;  // in percent
volatile LONG g_lastShot;         // when the player last fired, from GetTickCount

using ShootFn = void (*)(Object* weapon, Object* pawn);
using FlameFn = void (*)(Object* strategy, float seconds);
using RemoveItemFn = int (*)(Object* inventory, uint64_t item, int amount, int reason);

ShootFn g_shoot[2];
FlameFn g_flame;
RemoveItemFn g_removeItem;

using CoolDownFn = void (*)(Object* heat);
using FireRateFn = float (*)(Object* weapon);

FindItemFn g_findItem;
CoolDownFn g_coolDown;
FireRateFn g_fireRate;

constexpr int kClip = 0x188, kClipIsEmpty = 0x1D0, kClipChanged = 0xC4;

// The numbers of a weapon are shared by everybody who carries the same model, so they are only
// changed while the player's own shot is worked out, and put back right after it.
class ShotChanges {
public:
    void Make(Object* weapon) {
        m_weapon = weapon;
        m_clip = At<int>(weapon, kClip);
        Object* resource = At<Object*>(weapon, 0x108);
        if (resource) {
            Object* values = resource + 0x18;
            if (g_ammo) Set<uint8_t>(values + 0x1DC0, 1);  // bHasInfiniteAmmo
            // f(Left|Right|Vertical)RecoilPerShot, f(Left|Right)RollPerShot, f(Ironsight)YOffsetPerShot
            if (g_noRecoil) for (int at : {0x21C, 0x220, 0x224, 0x228, 0x22C, 0x234, 0x254}) Set(values + at, 0.0f);
        }
        if (g_noSpread) {
            Set(weapon + 0x408, 0.0f);  // the spread at this moment
            Object* strategy = At<Object*>(weapon, 0x1E0);
            if (strategy && At<uint8_t*>(strategy, 0) == g_game.base + kBulletStrategyTable)
                if (Object* fire = At<Object*>(strategy, 0xC0))  // f(Secondary)Angle(Yaw|Pitch)BulletSpread
                    for (int at : {0x4A0, 0x4A4, 0x4A8, 0x4AC}) Set(fire + at, 0.0f);
        }
    }
    void PutBack() {
        while (m_count) {
            Change& c = m_changes[--m_count];
            memcpy(c.at, &c.before, c.size);
        }
        if (m_clip > 0 && g_ammo) KeepClip(m_weapon, m_clip);
    }
    static void KeepClip(Object* weapon, int before) {
        if (before <= 0 || At<int>(weapon, kClip) >= before) return;
        memcpy(weapon + kClip, &before, sizeof(before));
        weapon[kClipIsEmpty] = 0;
        weapon[kClipChanged] = 1;
    }

private:
    struct Change { uint8_t* at; uint32_t before; int size; };
    template <typename T>
    void Set(uint8_t* at, T value) {
        Change& c = m_changes[m_count];
        c.at = at;
        c.size = sizeof(T);
        memcpy(&c.before, at, sizeof(T));
        memcpy(at, &value, sizeof(T));
        m_count++;
    }
    Object* m_weapon = nullptr;
    int m_clip = 0, m_count = 0;
    Change m_changes[13];
};

void WeaponsFailed() {
    if (InterlockedExchange(&g_weaponsWork, 0)) Log("Cheats: a weapon is not built as expected, so they are left alone until the next start");
}

void KeepCool(Object* weapon) {
    Object* values = At<Object*>(weapon, kHeatValues);
    if (!values || !values[kGetsHot]) return;
    if (weapon[kTooHot]) g_coolDown(weapon + kHeat);  // also ends its sound
    else memset(weapon + kHeat, 0, sizeof(float));
}

// The weapon in the player's hands gets a rate of its own, which the game uses for the pause between shots, the
// animation and the sound. Only used by the player's Hold.
struct { Object* weapon; float before, given; LONG speed; } g_faster;

void SlowDown() {
    if (!g_faster.weapon) return;
    auto putBack = [&] {
        Object* w = g_faster.weapon;
        Object* table = At<Object*>(w, 0);  // it can be gone by now
        for (const Method& m : kFireRates)
            if (table == g_game.base + m.table && At<float>(w, kOwnRate) == g_faster.given) memcpy(w + kOwnRate, &g_faster.before, sizeof(float));
    };
    Guarded(putBack);
    g_faster.weapon = nullptr;
}

void SpeedUp(Object* weapon) {
    LONG speed = g_fireSpeed;
    bool same = weapon && weapon == g_faster.weapon && speed == g_faster.speed && At<float>(weapon, kOwnRate) == g_faster.given;
    if (same) return;
    float before = weapon ? At<float>(weapon, kOwnRate) : 0;
    if (weapon == g_faster.weapon && weapon && before == g_faster.given) before = g_faster.before;
    int which = -1;
    for (int i = 0; weapon && i < 2; i++) if (At<Object*>(weapon, 0) == g_game.base + kFireRates[i].table) which = i;
    if (which < 0 || !IsPlayersHandle(At<Object*>(weapon, 0x70))) return;
    memcpy(weapon + kOwnRate, &before, sizeof(float));
    float rate = g_fireRate(weapon);
    if (!(rate > 0 && rate < 100000)) return;
    float given = std::max(rate, std::min(rate * speed / 100, 3000.0f));
    memcpy(weapon + kOwnRate, &given, sizeof(float));
    g_faster = {weapon, before, given, speed};
    static volatile LONG logged;
    if (InterlockedIncrement(&logged) <= 10) Log("Cheats: a weapon with %.0f shots a minute now has %.0f, follows its animation: %d", rate, given, At<Object*>(weapon, 0x108) ? !At<uint8_t>(At<Object*>(weapon, 0x108), 0x18 + 0x78) : -1);
}

template <int N>
void Shoot(Object* weapon, Object* pawn) {
    if (g_jam) {
        Object* handle = nullptr;
        auto who = [&] { handle = At<Object*>(pawn, 8); };
        if (Guarded(who) && Jammed(handle)) return;
    }
    ShotChanges changes;
    bool players = false;
    if ((g_ammo || g_noSpread || g_noRecoil || g_noHeat || g_noBob || g_noSway || g_stillHands) && g_weaponsWork) {
        auto change = [&] {
            players = IsPlayersHandle(At<Object*>(pawn, 8));
            if (players) {
                changes.Make(weapon);
                InterlockedExchange(&g_lastShot, LONG(GetTickCount()));
            }
        };
        if (!Guarded(change)) WeaponsFailed();
    }
    g_shoot[N](weapon, pawn);
    if (!players) return;
    auto putBack = [&] {
        changes.PutBack();
        if (g_noHeat) KeepCool(weapon);
    };
    if (!Guarded(putBack)) return WeaponsFailed();
    static volatile LONG logged;
    if (!InterlockedExchange(&logged, 1)) Log("Cheats: changed the player's first shot");
}

constexpr ShootFn kShootDetours[2] = {Shoot<0>, Shoot<1>};

void Flame(Object* strategy, float seconds) {
    if (g_jam) {
        Object* handle = nullptr;
        auto who = [&] { if (Object* w = At<Object*>(strategy, 0x50)) handle = At<Object*>(w, 0x70); };
        if (Guarded(who) && Jammed(handle)) return;
    }
    Object* weapon = nullptr;
    int clip = 0;
    if (g_ammo && g_weaponsWork) {
        auto look = [&] {
            Object* w = At<Object*>(strategy, 0x50);
            if (!w || !IsPlayersHandle(At<Object*>(w, 0x70))) return;
            clip = At<int>(w, kClip);
            weapon = w;
        };
        if (!Guarded(look)) WeaponsFailed();
    }
    g_flame(strategy, seconds);
    if (!weapon) return;
    auto keep = [&] { ShotChanges::KeepClip(weapon, clip); };
    if (!Guarded(keep)) WeaponsFailed();
}

// Is this ammo what something thrown is taken from? Walks through the player's items for the thrown ones.
bool IsPouch(Object* entry, uint64_t item, int depth = 0) {
    if (!entry || depth > 40) return false;
    Object* object = At<Object*>(entry, kTreeObject);
    uint8_t* table = object ? At<uint8_t*>(object, 8) : nullptr;
    if (table == g_game.base + kThrowables[0] || table == g_game.base + kThrowables[1]) {
        Object* descriptor = At<Object*>(object, kItemDescriptor);
        if (descriptor && At<uint8_t*>(descriptor, 0) == g_game.base + kDescriptorTable) {
            Object* use = At<Object* (*)(Object*)>(At<Object*>(descriptor, 0), kUseIndex * 8)(descriptor);
            if (use && At<uint64_t>(use, kPouchOfUse) == item) return true;
        }
    }
    return IsPouch(At<Object*>(entry, 0), item, depth + 1) || IsPouch(At<Object*>(entry, 8), item, depth + 1);
}

// Is it the ammo of a thrown weapon that the player holds?
bool IsHeldThrown(Object* inventory, uint64_t item) {
    Object* weapon = g_heldWeapon ? HeldWeapon(inventory) : nullptr;
    Object* strategy = weapon ? At<Object*>(weapon, 0x1E0) : nullptr;
    Object* resource = weapon ? At<Object*>(weapon, 0x108) : nullptr;
    return strategy && resource && At<uint8_t*>(strategy, 0) == g_game.base + kThrowStrategyTable &&
           At<uint64_t>(resource + 0x18, kWeaponAmmoItem) == item;
}

// Writes down the first different things that the player loses, to see what the game does with them.
void LogTaken(Object* inventory, Object* found, uint64_t item, int amount, int reason, bool kept) {
    static SRWLOCK lock = SRWLOCK_INIT;
    static std::vector<std::pair<uint64_t, int>> seen;
    AcquireSRWLockExclusive(&lock);
    std::pair<uint64_t, int> key{item, reason * 2 + kept};
    bool fresh = seen.size() < 30 && std::find(seen.begin(), seen.end(), key) == seen.end();
    if (fresh) seen.push_back(key);
    ReleaseSRWLockExclusive(&lock);
    if (!fresh) return;
    unsigned long long table = found ? At<uint8_t*>(found, 8) - g_game.base : 0;
    bool pouch = IsPouch(At<Object*>(inventory, kItemTree + 0x10), item), held = IsHeldThrown(inventory, item);
    Log("Cheats: %s item %llx, amount %d, reason %d, class %llx, pouch %d, held %d", kept ? "kept" : "the game took", static_cast<unsigned long long>(item), amount, reason, table, pouch, held);
}

int RemoveItem(Object* inventory, uint64_t item, int amount, int reason) {
    if (amount > 0 && StaysInBag(inventory, item, reason)) return amount;
    if (g_ammo && reason == kUsedByWeapon) {
        bool players = false;
        auto look = [&] { players = IsPlayersHandle(At<Object*>(inventory, 8)); };
        if (Guarded(look) && players) return amount;  // as if it had been taken
    }
    if (g_throwables && amount > 0) {
        bool keep = false;
        int given = amount;
        auto look = [&] {
            if (!IsPlayersHandle(At<Object*>(inventory, 8))) return;
            Object* found = g_findItem(inventory, item);
            if (found && std::find(std::begin(kThrown), std::end(kThrown), reason) != std::end(kThrown)) {
                uint8_t* table = At<uint8_t*>(found, 8);  // the class says its type through its second table
                for (uint32_t thrown : kThrowables) keep |= amount == 1 && table == g_game.base + thrown;
                int pieces = table == g_game.base + kAmmoItem ? At<int>(found, kPieces) : 0;
                if (pieces > 0 && (reason == kThrownAway || IsHeldThrown(inventory, item) || IsPouch(At<Object*>(inventory, kItemTree + 0x10), item))) {
                    keep = true;
                    given = std::min(amount, pieces);  // an almost empty pouch gives what it has
                }
            }
            LogTaken(inventory, found, item, amount, reason, keep);
        };
        if (Guarded(look) && keep) return given;
    }
    return g_removeItem(inventory, item, amount, reason);
}

// Rapid fire and no overheat, for the weapon in the player's hands.
void KeepFast(Object* pawn) {
    if (g_faster.weapon && (g_fireSpeed == 100 || !g_weaponsWork || g_state != LONG(State::kRunning))) SlowDown();
    if ((g_noHeat || g_fireSpeed != 100) && g_weaponsWork && g_coolDown && g_fireRate && g_state == LONG(State::kRunning)) {
        Object* weapon = nullptr;
        auto held = [&] { weapon = HeldWeapon(pawn); };
        if (!Guarded(held)) WeaponsFailed();
        if (g_faster.weapon && g_faster.weapon != weapon) SlowDown();
        auto change = [&] {
            if (weapon && g_noHeat) KeepCool(weapon);
            if (weapon && g_fireSpeed != 100) SpeedUp(weapon);
        };
        if (!Guarded(change)) WeaponsFailed();
    }
}

// The switch of the game is only put back when it was this function that turned it on.
void UpdateGodMode() {
    static bool ours;
    if (!g_god && !ours) return;
    auto update = [] {
        Object* game = At<Object*>(g_game.base, kGamePointer);
        Object* world = game ? At<Object*>(game, kWorldInGame) : nullptr;
        Object* rules = world ? At<Object*>(world, kRulesInWorld) : nullptr;
        if (!rules) return;
        volatile uint32_t* mode = reinterpret_cast<uint32_t*>(rules + kGodMode);
        if (g_god && *mode == 0) {
            if (!ours) Log("Cheats: god mode on");
            *mode = 1;
            ours = true;
        } else if (!g_god) {
            if (*mode == 1) *mode = 0;
            ours = false;
            Log("Cheats: god mode off");
        }
    };
    if (!Guarded(update)) {
        InterlockedExchange(&g_god, 0);
        ours = false;
        Log("Cheats: god mode is not where it was expected");
    }
}

void InstallWeapons() {
    uint32_t (*reader)(Object*);
    bool ok = Resolve(kGodModeReader, reader) && Is(kShoots[0], kShootIndex) && Is(kShoots[1], kShootIndex) &&
              Is(kFlame, kFlameIndex) && Is(kRemoveItem, kRemoveItemIndex) &&
              Is(kFireRates[0], kFireRateIndex) && Is(kFireRates[1], kFireRateIndex) && Resolve(kFindItem, g_findItem) && Resolve(kCoolDown, g_coolDown);
    for (int i = 0; i < 2; i++) ok = ok && Swap(kShoots[i], kShootIndex, kShootDetours[i], g_shoot[i]);
    ok = ok && Swap(kFlame, kFlameIndex, &Flame, g_flame) && Swap(kRemoveItem, kRemoveItemIndex, &RemoveItem, g_removeItem);
    if (ok) g_fireRate = reinterpret_cast<FireRateFn>(g_game.base + kFireRates[0].function);
    if (!ok) InterlockedExchange(&g_weaponsWork, 0);
    Log(ok ? "Cheats: ready" : "Cheats: the game's weapon code is not what was expected");
}

void SetCheats(const Cheats& c) {
    InterlockedExchange(&g_god, c.god);
    InterlockedExchange(&g_ammo, c.ammo);
    InterlockedExchange(&g_noSpread, c.noSpread);
    InterlockedExchange(&g_noRecoil, c.noRecoil);
    InterlockedExchange(&g_noHeat, c.noHeat);
    InterlockedExchange(&g_throwables, c.throwables);
    InterlockedExchange(&g_noBob, c.noBob);
    InterlockedExchange(&g_noSway, c.noSway);
    InterlockedExchange(&g_stillHands, c.stillHands);
    InterlockedExchange(&g_fireSpeed, LONG(std::min(std::max(c.fireSpeed, 1.0f), 10.0f) * 100 + 0.5f));
}

bool WeaponsWork() { return g_weaponsWork != 0; }

}  // namespace entities
