// A test dummy, made with what the game's scripts spawn and remove things with.
#include "internal.h"
#include "dummy.h"

#include <atomic>
#include <cmath>

namespace entities {

volatile LONG g_dummyOn;

namespace {

constexpr uint64_t kNobody = ~0ull;
constexpr ULONGLONG kLooksFor = 1500;  // how long to look for somebody to copy, in ms
constexpr ULONGLONG kSettles = 1500;   // the game gets this long to set them up before they are held still
constexpr ULONGLONG kHeals = 3000;     // after the last hit
// Some hits, such as takedowns, take as much as the most health. So there is twice of that, again in every frame.
constexpr float kMostHealth = 1e6f, kHealth = 2 * kMostHealth;

using SpawnFn = uint64_t* (*)(uint64_t* id, uint64_t kind, float x, float y, float z, float aroundX, float aroundY, float aroundZ);
using KindOfFn = uint64_t (*)(const uint64_t* id);
using ByIdFn = void (*)(const uint64_t* id);
using GroundFn = float (*)(void* unused, float x, float y);
SpawnFn g_spawnKind;
KindOfFn g_kindOf;
ByIdFn g_removeEntity, g_keepLoaded;
GroundFn g_groundAt;

std::atomic<uint64_t> g_dummy{kNobody}, g_dummyKind{0};
std::atomic<ULONGLONG> g_dummyAsked{0}, g_dummyMade{0}, g_dummySeen{0}, g_dummyHit{0};
std::atomic<float> g_dummyAway{10}, g_dummyLast{0}, g_dummySum{0}, g_dummyMost{100}, g_dummyLeft{100};  // the health that is shown
std::atomic<int> g_dummyHits{0}, g_dummyState{kNoDummy};
volatile LONG g_dummyLeaves;

uint64_t IdOf(Object* handle) {
    Object* entity = handle ? At<Object*>(handle, 0x10) : nullptr;
    return entity ? At<uint64_t>(entity, 8) : kNobody;
}

bool FindDummyFunctions() {
    static const bool ok = Resolve(kSpawnKind, g_spawnKind) && Resolve(kKindOf, g_kindOf) && Resolve(kRemoveEntity, g_removeEntity) && Resolve(kKeepLoaded, g_keepLoaded);
    return ok;
}

// The nearest enemy, or 0.
uint64_t SomebodyToCopy() {
    uint64_t id = 0;
    float best = 1e9f;
    const ULONGLONG now = GetTickCount64();
    AcquireSRWLockShared(&g_lock);
    for (const auto& it : g_people) {
        const Person& p = it.second.person;
        if (now > it.second.time + 1000 || p.kind != kHuman || p.relation != kHostile || p.self || p.id == g_dummy || p.distance >= best) continue;
        best = p.distance;
        id = p.id;
    }
    ReleaseSRWLockShared(&g_lock);
    return id;
}

// The first thing below the place that nobody is made of. It is looked for from a little above the player, so a floor behind
// a wall is found too, or from above the terrain where that is higher.
}  // namespace

float GroundBelow(Object* pawn, const Vector& at) {
    static const bool known = Resolve(kTerrainHeight, g_groundAt);
    const float terrain = known && At<Object*>(g_game.base, kTerrain) ? g_groundAt(nullptr, at.x, at.y) : -1;
    Vector from = at, down = {0, 0, -60};
    from.z += 1.5f;
    if (terrain > from.z && terrain < at.z + 40) from.z = terrain + 1;
    Object* world = At<Object*>(g_game.base, kPhysicsWorld);
    float ground = terrain > -1 && terrain < from.z ? terrain : at.z;
    if (!world || !g_castRay || !g_makeFilter || !g_physicsOf) return ground;
    Object* physics = g_physicsOf(pawn, 0);
    alignas(16) uint8_t filter[128] = {};
    Hits hits = {};
    void* made = g_makeFilter(filter, kCameraRays, 0);
    g_castRay(world, &from, &down, &hits, made, physics ? g_bodiesOf(physics) : nullptr, kAllHits);
    const uint32_t count = hits.first ? hits.count & 0x7fffffff : 0;
    float best = -1e9f;
    for (uint32_t i = 0; i < count && i < 256; i++) {
        Object* hit = hits.first + i * kHitSize;
        const float z = At<Vector>(hit, 0).z;
        if (z <= best) continue;
        Object* body = g_bodyOf(world, At<int>(hit, kHitBody));
        const uint64_t id = body ? IdOf(At<Object*>(body, 8)) : kNobody;
        AcquireSRWLockShared(&g_lock);
        const bool somebody = g_people.count(id) != 0;
        ReleaseSRWLockShared(&g_lock);
        if (!somebody) best = z;
    }
    g_dropHits(&hits);
    g_dropFilter(filter);
    return best > -1e8f ? best : ground;
}

namespace {

void TakeAway() {
    const uint64_t id = g_dummy.exchange(kNobody);
    if (id != kNobody) g_removeEntity(&id);
}

void MakeDummy(Object* pawn, const Sight& sight) {
    const float flat = std::sqrt(sight.forward.x * sight.forward.x + sight.forward.y * sight.forward.y);
    if (flat < 0.01f) return;  // straight up or down: a moment later
    const Vector way = {sight.forward.x / flat, sight.forward.y / flat, 0};
    Vector at;
    AcquireSRWLockShared(&g_lock);
    at = {g_playerPosition[0], g_playerPosition[1], g_playerPosition[2]};
    ReleaseSRWLockShared(&g_lock);
    at = at + way * g_dummyAway.load();
    at.z = GroundBelow(pawn, at);
    TakeAway();
    uint64_t id = kNobody;
    // They look at the player. The angles are in degrees.
    g_spawnKind(&id, g_dummyKind, at.x, at.y, at.z + 0.05f, 0, 0, std::atan2(way.x, -way.y) * 57.29578f);
    g_dummyAsked = 0;
    if (id == kNobody || !id) {
        g_dummyState = kDummyFailed;
        g_dummyKind = 0;  // the next one is copied from somebody else
        Log("Dummy: the game made nobody");
        return;
    }
    g_keepLoaded(&id);
    g_dummyHits = 0;
    g_dummyLast = g_dummySum = 0;
    g_dummyHit = 0;
    g_dummyMade = g_dummySeen = GetTickCount64();
    g_dummyState = kDummyStands;
    g_dummy = id;
    Log("Dummy: stands at %.1f %.1f %.1f", at.x, at.y, at.z);
}

}  // namespace

bool IsDummy(uint64_t id) { return id != kNobody && id == g_dummy; }
bool IsDummysHandle(Object* handle) { return g_dummy != kNobody && handle && IdOf(handle) == g_dummy; }
bool DummyComes() { return g_dummyAsked != 0; }

// In the update of the player, where the scripts' own spawning is safe too.
void FollowDummy(Object* pawn) {
    if (!g_dummyOn) return;
    auto follow = [&] {
        if (!FindDummyFunctions()) {
            if (g_dummyAsked.exchange(0)) Log("Dummy: the game's functions for it were not found");
            g_dummyState = kDummyFailed;
            return;
        }
        if (InterlockedExchange(&g_dummyLeaves, 0)) {
            TakeAway();
            if (!g_dummyAsked) g_dummyState = kNoDummy, InterlockedExchange(&g_dummyOn, 0);
        }
        const ULONGLONG asked = g_dummyAsked, now = GetTickCount64();
        if (!asked) return;
        if (const uint64_t enemy = SomebodyToCopy())
            if (const uint64_t kind = g_kindOf(&enemy); kind && kind != kNobody) g_dummyKind = kind;
        const bool late = now > asked + kLooksFor;
        if (!g_dummyKind && late) {
            g_dummyAsked = 0;
            g_dummyState = kNobodyToCopy;
            return;
        }
        const Sight sight = CurrentSight();
        // Those around are only known a moment after they are asked for.
        if (g_dummyKind && sight.pawn == pawn && now > asked + 300) MakeDummy(pawn, sight);
        else if (now > asked + 4 * kLooksFor) g_dummyAsked = 0, g_dummyState = kDummyFailed, Log("Dummy: where the player looks is not known");
    };
    if (Guarded(follow)) return;
    g_dummyAsked = 0;
    g_dummyState = kDummyFailed;
    Log("Dummy: the game's functions for it failed");
}

// Before the game's own update of a person. True when that is to be left out, so that they neither walk nor shoot.
bool HoldsDummy(Object* self) {
    if (g_dummy == kNobody) return false;
    bool holds = false;
    auto keep = [&] {
        Object* handle = At<Object*>(self, 8);
        if (!IsDummysHandle(handle)) return;
        const ULONGLONG now = GetTickCount64();
        g_dummySeen = now;
        holds = now > g_dummyMade + kSettles;
        Object* counters = Component(At<Object*>(handle, 0x10), g_game.countersClass());
        Object* health = counters ? At<Object*>(counters, 0x48) : nullptr;
        if (!health) return;
        const float most = At<float>(health, 0x1C);
        if (most > 0 && most < kMostHealth) g_dummyMost = g_dummyLeft = most;  // what the game gave them
        if (now > g_dummyHit + kHeals || g_dummyLeft < 1) g_dummyLeft = g_dummyMost.load();
        const auto fill = [](Object* counter) {
            if (!counter || At<uint8_t*>(counter, 0) != g_game.base + kCounterTable) return;
            memcpy(counter + 0x18, &kHealth, 4);
            memcpy(counter + 0x1C, &kMostHealth, 4);
        };
        fill(health);
        if (At<uint8_t*>(counters, 0) == g_game.base + kAiCounters)
            for (int at : kPartCounters) fill(At<Object*>(counters, at));
    };
    return Guarded(keep) && holds;
}

// What a hit takes from the dummy, below 0 for damage. It is far less than the health they are given in every frame.
float HurtDummy(float change, bool byPlayer) {
    if (!(change < 0)) return change;
    if (!byPlayer) return 0;
    g_dummyHit = GetTickCount64();
    g_dummyLast = -change;
    g_dummySum = g_dummySum + -change;
    const int hits = ++g_dummyHits;
    if (hits <= 60) Log("Dummy: hit %d for %.1f", hits, -change);
    g_dummyLeft = std::max(g_dummyLeft + change, 0.0f);
    return std::max(change, -10000.0f);
}

void ShowDummyHealth(Person& p) {
    if (!IsDummy(p.id)) return;
    p.maxHealth = g_dummyMost;
    p.health = std::max(g_dummyLeft.load(), 1.0f);
}

void SpawnDummy(float distance) {
    g_dummyAway = distance;
    g_dummyState = kDummyComes;
    g_dummyAsked = GetTickCount64();
    InterlockedExchange(&g_dummyOn, 1);
}

void RemoveDummy() {
    g_dummyAsked = 0;
    InterlockedExchange(&g_dummyLeaves, 1);
}

Dummy CurrentDummy() {
    Dummy d;
    d.state = g_dummyState;
    if (d.state == kDummyStands && GetTickCount64() > g_dummySeen + 3000) d.state = kDummyAway;
    d.hits = g_dummyHits;
    d.last = g_dummyLast;
    d.sum = g_dummySum;
    return d;
}

void SetDummyKind(uint64_t kind) { g_dummyKind = kind; }
uint64_t DummyKind() { return g_dummyKind; }

}  // namespace entities
