// Spawning, with the same functions of the game's scripts as the test dummy. They load what is not loaded yet.
#include "internal.h"
#include "spawner.h"

#include <atomic>
#include <cmath>

namespace entities {

volatile LONG g_spawnerOn;

namespace {

constexpr size_t kMostSpawned = 100;
constexpr ULONGLONG kSightTakes = 300, kSightNever = 5000;  // where the player looks is only known a moment after it is asked for, in ms
constexpr float kDropsFrom = 0.7f;

using MakeEntityFn = uint64_t* (*)(uint64_t* id, uint64_t kind, float x, float y, float z, float aroundX, float aroundY, float aroundZ);
using WithEntityFn = void (*)(const uint64_t* id);
MakeEntityFn g_makeEntity;
WithEntityFn g_takeEntity, g_holdEntity;

struct Spawned { uint64_t id; std::string name; Vector at; };
struct Next { uint64_t kind = 0; std::string name; bool drops = false; };

SRWLOCK g_spawnedLock = SRWLOCK_INIT;
std::vector<Spawned> g_spawnedNow;  // these three are guarded by it
Next g_next;
SpawnPlace g_spawnPlace;
std::atomic<ULONGLONG> g_spawnAsked{0};
std::atomic<int> g_takeAsked{-1};
std::atomic<const char*> g_spawnNote{""};
volatile LONG g_spawnerWorks = 1;

void Forget(uint64_t id) {
    AcquireSRWLockExclusive(&g_spawnedLock);
    g_spawnedNow.erase(std::remove_if(g_spawnedNow.begin(), g_spawnedNow.end(), [id](const Spawned& s) { return s.id == id; }), g_spawnedNow.end());
    ReleaseSRWLockExclusive(&g_spawnedLock);
}

std::vector<Spawned> AllSpawned() {
    AcquireSRWLockShared(&g_spawnedLock);
    std::vector<Spawned> all = g_spawnedNow;
    ReleaseSRWLockShared(&g_spawnedLock);
    return all;
}

// Everything on the way of the look, as distance and the entity it belongs to.
struct Seen { float away; uint64_t id; };
std::vector<Seen> LookAhead(Object* pawn, const Sight& sight, float most) {
    std::vector<Seen> seen;
    Object* world = At<Object*>(g_game.base, kPhysicsWorld);
    if (!world || !g_castRay || !g_makeFilter || !g_physicsOf || !g_dropHits || !g_dropFilter || !g_bodyOf) return seen;
    const Vector along = sight.forward * most;
    Object* physics = g_physicsOf(pawn, 0);
    alignas(16) uint8_t filter[128] = {};
    Hits hits = {};
    void* made = g_makeFilter(filter, kCameraRays, 0);
    g_castRay(world, &sight.from, &along, &hits, made, physics ? g_bodiesOf(physics) : nullptr, kAllHits);
    const uint32_t count = hits.first ? hits.count & 0x7fffffff : 0;
    for (uint32_t i = 0; i < count && i < 512; i++) {
        Object* hit = hits.first + i * kHitSize;
        const float away = Length(At<Vector>(hit, 0), sight.from);
        if (away < 0.5f) continue;
        Object* body = g_bodyOf(world, At<int>(hit, kHitBody));
        Object* handle = body ? At<Object*>(body, 8) : nullptr;
        Object* entity = handle ? At<Object*>(handle, 0x10) : nullptr;
        seen.push_back({away, entity ? At<uint64_t>(entity, 8) : ~0ull});
    }
    g_dropHits(&hits);
    g_dropFilter(filter);
    std::sort(seen.begin(), seen.end(), [](const Seen& a, const Seen& b) { return a.away < b.away; });
    return seen;
}

void Make(Object* pawn, const Sight& sight) {
    AcquireSRWLockShared(&g_spawnedLock);
    const Next next = g_next;
    const SpawnPlace place = g_spawnPlace;
    const bool full = g_spawnedNow.size() >= kMostSpawned;
    ReleaseSRWLockShared(&g_spawnedLock);
    if (!next.kind) { g_spawnNote = "Choose something first."; return; }
    if (full) { g_spawnNote = "100 things are the most. Remove some first."; return; }
    const auto seen = LookAhead(pawn, sight, place.most);
    Vector at = sight.from + sight.forward * (seen.empty() ? place.most : seen[0].away);
    if (seen.empty()) at.z = GroundBelow(pawn, at);
    at.z += place.height + (next.drops ? kDropsFrom : 0.02f);
    const float turn = std::atan2(sight.forward.x, -sight.forward.y) * 57.29578f + place.turn;
    // Before the call, so that the log tells what it was if the game doesn't survive it.
    Log("Spawner: %s (%llu) at %.1f %.1f %.1f", next.name.c_str(), static_cast<unsigned long long>(next.kind), at.x, at.y, at.z);
    uint64_t id = ~0ull;
    g_makeEntity(&id, next.kind, at.x, at.y, at.z, 0, 0, turn);
    if (id == ~0ull || !id) {
        g_spawnNote = "The game did not make it. Try another one.";
        Log("Spawner: the game made nothing");
        return;
    }
    g_holdEntity(&id);
    AcquireSRWLockExclusive(&g_spawnedLock);
    g_spawnedNow.push_back({id, next.name, at});
    ReleaseSRWLockExclusive(&g_spawnedLock);
    g_spawnNote = "Done.";
}

// Of ours, what the player looks at: by the ray, or else the one whose place is nearest to the middle of the view.
uint64_t LookedAt(Object* pawn, const Sight& sight, const std::vector<Spawned>& all) {
    for (const Seen& s : LookAhead(pawn, sight, 300)) {
        for (const Spawned& o : all) if (o.id == s.id) return s.id;
        if (s.id != ~0ull) break;  // something else is in front
    }
    uint64_t best = 0;
    float most = 0.985f;  // about 10 degrees
    for (const Spawned& o : all) {
        const Vector way = o.at - sight.from;
        const float away = Length(o.at, sight.from);
        const float middle = away > 0.1f ? (way.x * sight.forward.x + way.y * sight.forward.y + way.z * sight.forward.z) / away : 0;
        if (middle > most) most = middle, best = o.id;
    }
    return best;
}

}  // namespace

void FollowSpawner(Object* pawn) {
    if (!g_spawnerOn || !g_spawnerWorks) return;
    auto follow = [&] {
        const ULONGLONG asked = g_spawnAsked;
        const int take = g_takeAsked;
        if (!asked && take < 0) return;
        static const bool found = Resolve(kSpawnKind, g_makeEntity) && Resolve(kRemoveEntity, g_takeEntity) && Resolve(kKeepLoaded, g_holdEntity);
        if (!found) {
            InterlockedExchange(&g_spawnerWorks, 0);
            g_spawnNote = "The game's functions for this were not found.";
            Log("Spawner: the game's functions for it were not found");
            return;
        }
        if (take == kTakeAll || take == kTakeLast) {
            g_takeAsked = -1;
            g_spawnAsked = 0;
            const auto all = AllSpawned();
            for (size_t i = take == kTakeLast && !all.empty() ? all.size() - 1 : 0; i < all.size(); i++) {
                Forget(all[i].id);
                g_takeEntity(&all[i].id);
            }
            g_spawnNote = all.empty() ? "There is nothing of yours." : "Removed.";
            return;
        }
        const ULONGLONG now = GetTickCount64();
        const Sight sight = CurrentSight();
        if (sight.pawn != pawn || now < asked + kSightTakes) {
            if (now < asked + kSightNever) return;
            g_spawnAsked = 0;
            g_takeAsked = -1;
            g_spawnNote = "Where you look is not known right now.";
            return;
        }
        g_spawnAsked = 0;
        if (take == kTakeLooked) {
            g_takeAsked = -1;
            const uint64_t id = LookedAt(pawn, sight, AllSpawned());
            if (id) Forget(id), g_takeEntity(&id);
            g_spawnNote = id ? "Removed." : "That is none of yours.";
            return;
        }
        Make(pawn, sight);
    };
    if (Guarded(follow)) return;
    g_spawnAsked = 0;
    g_takeAsked = -1;
    if (InterlockedExchange(&g_spawnerWorks, 0)) Log("Spawner: the game's functions for it failed, so it is off until the next start");
    g_spawnNote = "That went wrong, so the spawner is off until the next start.";
}

void SetPlace(const SpawnPlace& place) {
    AcquireSRWLockExclusive(&g_spawnedLock);
    g_spawnPlace = place;
    ReleaseSRWLockExclusive(&g_spawnedLock);
}

void SetNextSpawn(uint64_t kind, const char* name, bool drops) {
    AcquireSRWLockExclusive(&g_spawnedLock);
    g_next.kind = kind;
    g_next.name = name;
    g_next.drops = drops;
    ReleaseSRWLockExclusive(&g_spawnedLock);
}

static void AskSpawner(int take) {
    if (!g_spawnerWorks) return;
    g_spawnNote = "";
    g_takeAsked = take;
    g_spawnAsked = GetTickCount64();
    InterlockedExchange(&g_spawnerOn, 1);
}
void SpawnNext() { AskSpawner(-1); }
void TakeSpawned(Take which) { AskSpawner(which); }

std::vector<std::string> SpawnedNames() {
    std::vector<std::string> names;
    for (const Spawned& s : AllSpawned()) names.push_back(s.name);
    return names;
}
const char* SpawnNote() { return g_spawnNote; }

}  // namespace entities
