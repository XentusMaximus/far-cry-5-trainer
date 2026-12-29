// Teleports, and fast travel when the game does not allow it.
#include "internal.h"
#include "vehicle.h"
#include "travel.h"

#include <atomic>

namespace entities {

volatile LONG g_travelOn;  // something of this is wanted

namespace {

using DefaultsFn = void (*)(uint8_t* job);
using RunTravelFn = void (*)(uint8_t* job);
using AllocatorFn = uint8_t (*)(uint8_t* out);
using PlayerNumberFn = int* (*)(int* out, Object** handle);
using PlayersMarkerFn = Object* (*)(int player);
using TerrainFn = float (*)(void*, float x, float y);

DefaultsFn g_travelDefaults;
RunTravelFn g_travel;
AllocatorFn g_textAllocator;
PlayerNumberFn g_playerNumber;
PlayersMarkerFn g_playersMarker;
ClassFn g_outpostClass;
TerrainFn g_terrainAt;

constexpr float kNear = 200;          // meters. Up to here nothing has to be loaded
constexpr ULONGLONG kLooksAgain = 1500, kStillAsked = 3000, kArrives = 60000;

volatile LONG g_travelWorks = 1, g_alwaysTravel;
std::atomic<int> g_travelWhere{kNoTravel};
std::atomic<uint64_t> g_travelGoal{0};
std::atomic<const char*> g_travelNote{""};
std::atomic<ULONGLONG> g_travelAsked{0}, g_goalsAsked{0}, g_goalsRead{0};
SRWLOCK g_goalsLock = SRWLOCK_INIT;
std::vector<Goal> g_outposts, g_objectives;  // guarded by g_goalsLock

// Somebody can arrive below the ground when the height was not known before the place was loaded. Only used in the player's update.
struct { Vector to; ULONGLONG until, there; } g_arrival;

struct { Vector at; } g_mapPlace;  // the place that was picked on the map

bool FindTravelFunctions() {
    static int found = -1;
    if (found < 0) {
        found = Resolve(kTravelDefaults, g_travelDefaults) && Resolve(kTravel, g_travel) && Resolve(kTextAllocator, g_textAllocator) &&
                Resolve(kPlayerNumber, g_playerNumber) && Resolve(kPlayersMarker, g_playersMarker) && Resolve(kOutpostClass, g_outpostClass) &&
                Resolve(kPlaceEntity, g_place);
        if (!Resolve(kTerrainHeight, g_terrainAt)) g_terrainAt = nullptr;
    }
    return found > 0;
}

// Of the ground, or below 0 when that is not known.
float Terrain(const Vector& at) {
    return g_terrainAt && At<Object*>(g_game.base, kTerrain) ? g_terrainAt(nullptr, at.x, at.y) : -1;
}

using MarkerMap = std::unordered_map<uint64_t, Object*>;
MarkerMap AllMarkers(Object* manager) {
    MarkerMap all;
    Object* places = At<Object*>(manager, kMarkerPlaces);
    const uint64_t count = At<uint64_t>(manager, kMarkerPlaceCount);
    for (uint64_t i = 0; places && i < count && i < 200000; i++) {
        Object* entry = At<Object*>(places, i * 8);
        for (int k = 0; entry && k < 10000; k++, entry = At<Object*>(entry, 0))
            if (Object* marker = At<Object*>(entry, 0x10)) all[At<uint64_t>(entry, 8)] = marker;
    }
    return all;
}

bool PlaceOfMarker(const MarkerMap& all, uint64_t id, Vector& at) {
    const auto it = all.find(id);
    if (it == all.end()) return false;
    at = At<Vector>(it->second, kMarkerAt);
    return at.x != 0 || at.y != 0;
}

void AddObjectives(Object* node, const MarkerMap& all, std::vector<Goal>& out, int depth) {
    if (!node || depth > 40 || out.size() >= 200) return;
    AddObjectives(At<Object*>(node, 0), all, out, depth + 1);
    Vector at;
    const uint64_t id = At<uint64_t>(node, kTreeKey);
    if (PlaceOfMarker(all, id, at)) out.push_back({id, {at.x, at.y, at.z}, 0});
    AddObjectives(At<Object*>(node, 8), all, out, depth + 1);
}

void AddOutposts(const MarkerMap& all, std::vector<Goal>& out) {
    Object* world = At<Object*>(g_game.base, kOpenWorld);
    Object* list = world ? At<Object*>(world, kOutposts) : nullptr;
    const uint32_t count = world ? At<uint32_t>(world, kOutposts + kListCount) & 0x7fffffff : 0;
    int known = 0;
    for (uint32_t i = 0; list && i < count && i < 1000; i++) {
        Object* handle = At<Object*>(list, i * 8);
        Object* entity = handle ? At<Object*>(handle, 0x10) : nullptr;
        Object* outpost = entity ? Component(entity, g_outpostClass()) : nullptr;
        if (!outpost) continue;
        known++;
        if (At<int>(outpost, kOutpostState) != kOutpostHostile) continue;
        Vector at;
        if (!PlaceOfMarker(all, At<uint64_t>(outpost, kOutpostMarker), at)) at = At<Vector>(entity, 0x60);
        out.push_back({At<uint64_t>(entity, 8), {at.x, at.y, at.z}, 0});
    }
    static volatile LONG logged;
    if (!InterlockedExchange(&logged, 1)) Log("Travel: %u outposts, %d of them known here, %d not freed yet", count, known, int(out.size()));
}

void ReadGoals(const Vector& player) {
    std::vector<Goal> outposts, objectives;
    Object* manager = At<Object*>(g_game.base, kMarkers);
    MarkerMap all;
    if (manager) all = AllMarkers(manager);
    if (manager) AddObjectives(At<Object*>(manager, kObjectiveTree + kTreeRoot), all, objectives, 0);
    AddOutposts(all, outposts);
    for (std::vector<Goal>* list : {&outposts, &objectives}) {
        for (Goal& g : *list) g.distance = Length({g.at[0], g.at[1], 0}, {player.x, player.y, 0});
        std::sort(list->begin(), list->end(), [](const Goal& a, const Goal& b) { return a.distance < b.distance; });
    }
    static volatile LONG logged;
    if (!InterlockedExchange(&logged, 1)) Log("Travel: %d markers on the map, %d of them objectives", int(all.size()), int(objectives.size()));
    AcquireSRWLockExclusive(&g_goalsLock);
    g_outposts.swap(outposts);
    g_objectives.swap(objectives);
    ReleaseSRWLockExclusive(&g_goalsLock);
    g_goalsRead = GetTickCount64();
}

// sure: the height is known.
void Go(Object* entity, Vector to, bool sure) {
    const Vector from = At<Vector>(entity, 0x60);
    const float ground = Terrain(to);
    if (!sure && ground > -1) to.z = ground + 0.3f;
    SoftLanding();
    const float away = Length(from, to);
    Log("Travel: %.0f m, to %.1f %.1f %.1f, the ground is at %.1f%s", away, to.x, to.y, to.z, ground, sure ? "" : " (height not sure)");
    if (away < kNear && !InVehicle() && (sure || ground > -1)) {
        MoveNoclip(to);
        g_place(entity, &to, 0);
        g_travelNote = "Done.";
        return;
    }
    // The game's own way for each jump, with the loading of the place.
    alignas(16) static uint8_t job[kTravelSize + 0x80];
    memset(job, 0, sizeof(job));
    const uint64_t nobody = ~0ull, id = At<uint64_t>(entity, 8);
    for (int at : {8, 0x10, 0x18}) memcpy(job + at, &nobody, 8);
    uint8_t scratch = 0;
    job[kTravelText] = g_textAllocator(&scratch);
    g_travelDefaults(job);
    memcpy(job, &id, 8);
    memcpy(job + kTravelTo, &to, sizeof(to));
    job[kTravelLoads] = 1;
    job[kTravelFindsGround] = !sure;
    g_travel(job);
    MoveNoclip(to);
    if (!sure) g_arrival = {to, GetTickCount64() + kArrives, 0};
    g_travelNote = "On the way.";
}

void Arrive(Object* entity) {
    if (!g_arrival.until) return;
    const ULONGLONG now = GetTickCount64();
    if (now > g_arrival.until) { g_arrival.until = 0; return; }
    const Vector at = At<Vector>(entity, 0x60);
    if (Length({at.x, at.y, 0}, {g_arrival.to.x, g_arrival.to.y, 0}) > 40) return;
    if (!g_arrival.there) g_arrival.there = now;
    if (now - g_arrival.there < 300) return;
    const float ground = Terrain(at);
    if (ground <= -1) return;
    if (now - g_arrival.there > 8000) g_arrival.until = 0;
    if (at.z > ground - 1) return;
    const Vector to = {at.x, at.y, ground + 0.5f};
    Log("Travel: %.1f m below the ground after the jump, so up", ground - at.z);
    MoveNoclip(to);
    g_place(entity, &to, 0);
}

bool FindMarker(Object* pawn, Vector& at, bool& sure) {
    Object* handle = At<Object*>(pawn, 8);
    int number = -1;
    g_playerNumber(&number, &handle);
    Object* mark = g_playersMarker(number);
    if (!mark || (At<int>(mark, kMarkState) & ~2) == 0) return false;
    at = At<Vector>(mark, kMarkAt);
    sure = false;
    Object* manager = At<Object*>(g_game.base, kMarkers);
    const uint64_t on = At<uint64_t>(mark, kMarkOn);
    if (manager && on && on != ~0ull && PlaceOfMarker(AllMarkers(manager), on, at)) sure = at.z != 0;
    return at.x != 0 || at.y != 0;
}

// The first thing that the crosshair is on, and a bit back from it.
bool FindCrosshair(Object* pawn, Vector& at) {
    const Sight sight = CurrentSight();
    Object* world = At<Object*>(g_game.base, kPhysicsWorld);
    if (sight.pawn != pawn || !world || !g_castRay || !g_makeFilter || !g_physicsOf || !g_dropHits || !g_dropFilter) return false;
    const Vector along = sight.forward * 1000;
    Object* physics = g_physicsOf(pawn, 0);
    alignas(16) uint8_t filter[128] = {};
    Hits hits = {};
    void* made = g_makeFilter(filter, kCameraRays, 0);
    g_castRay(world, &sight.from, &along, &hits, made, physics ? g_bodiesOf(physics) : nullptr, kAllHits);
    const uint32_t count = hits.first ? hits.count & 0x7fffffff : 0;
    float best = 1e9f;
    for (uint32_t i = 0; i < count && i < 512; i++) {
        const float away = Length(At<Vector>(hits.first, i * kHitSize), sight.from);
        if (away < best && away > 0.5f) best = away;
    }
    g_dropHits(&hits);
    g_dropFilter(filter);
    if (best > 1e8f) return false;
    at = sight.from + sight.forward * std::max(best - 0.6f, 0.0f);
    if (sight.forward.z > 0) at.z -= std::min(1.8f, at.z - sight.from.z + 1.7f);  // the head stays below what is above
    const float ground = Terrain(at);
    if (ground > at.z && ground < at.z + 2) at.z = ground + 0.1f;
    return true;
}

}  // namespace

void FollowTravel(Object* pawn) {
    if (!g_travelOn && !g_arrival.until) return;
    if (!g_travelWorks) return;
    auto follow = [&] {
        Object* handle = At<Object*>(pawn, 8);
        Object* entity = handle ? At<Object*>(handle, 0x10) : nullptr;
        if (!entity) return;
        if (!FindTravelFunctions()) {
            if (InterlockedExchange(&g_travelWorks, 0)) Log("Travel: the game's functions for it were not found");
            return;
        }
        if (g_alwaysTravel) {
            if (Object* pause = At<Object*>(g_game.base, kPauseService)) {
                for (int at : kTravelAllowed) {
                    if (pause[at] != 0) continue;
                    pause[at] = 1;
                    static volatile LONG logged;
                    if (InterlockedIncrement(&logged) <= 5) Log("Travel: the game had switched fast travel off");
                }
            }
        }
        if (g_alwaysTravel) InstallMapPick();
        const ULONGLONG now = GetTickCount64();
        if (now - g_goalsAsked < kStillAsked && now - g_goalsRead > kLooksAgain) ReadGoals(At<Vector>(entity, 0x60));
        Arrive(entity);
        const int where = g_travelWhere.exchange(kNoTravel);
        if (where == kNoTravel) return;
        if (where >= kToMapPlace && MapIsOpen()) {  // it closes first
            if (now - g_travelAsked < 10000) g_travelWhere = where;
            else Log("Travel: the map did not close");
            return;
        }
        Vector to = {};
        bool sure = true;
        if (where == kToMarker) {
            if (!FindMarker(pawn, to, sure)) { g_travelNote = "There is no marker of yours on the map."; return; }
        } else if (where >= kToMapPlace) {
            to = g_mapPlace.at;
            sure = where == kAboveMapPlace;
            if (sure) to.z = std::max(to.z, Terrain(to)) + 250;
        } else if (where == kToCrosshair) {
            // Where the player looks is only known a moment after it is asked for.
            if (CurrentSight().pawn != pawn && now - g_travelAsked < 2000) { g_travelWhere = where; return; }
            if (!FindCrosshair(pawn, to)) { g_travelNote = "There is nothing within reach where you look."; return; }
        } else {
            const uint64_t id = g_travelGoal;
            bool found = false;
            AcquireSRWLockShared(&g_goalsLock);
            for (const auto* list : {&g_outposts, &g_objectives})
                for (const Goal& g : *list) if (!found && g.id == id) to = {g.at[0], g.at[1], g.at[2]}, found = true;
            ReleaseSRWLockShared(&g_goalsLock);
            if (!found) { g_travelNote = "That place is not there any more."; return; }
            to.z += 0.3f;
            sure = to.z > 1;
        }
        Go(entity, to, sure);
    };
    if (Guarded(follow)) return;
    if (InterlockedExchange(&g_travelWorks, 0)) Log("Travel: the game's places are not built as expected, so this is off until the next start");
}

static void WantTravel() {
    InterlockedExchange(&g_travelOn, 1);
}

void TravelTo(Travel where, uint64_t goal) {
    g_travelNote = "";
    g_travelGoal = goal;
    g_travelAsked = GetTickCount64();
    g_travelWhere = where;
    WantTravel();
}
const char* TravelNote() { return g_travelNote; }

void TravelToMapPlace(const Vector& at, bool above) {
    g_mapPlace.at = at;
    TravelTo(above ? kAboveMapPlace : kToMapPlace);
}
bool PicksOnMap() { return g_alwaysTravel != 0; }

static std::vector<Goal> Goals(const std::vector<Goal>& list) {
    g_goalsAsked = GetTickCount64();
    WantTravel();
    AcquireSRWLockShared(&g_goalsLock);
    std::vector<Goal> copy = list;
    ReleaseSRWLockShared(&g_goalsLock);
    return copy;
}
std::vector<Goal> Outposts() { return Goals(g_outposts); }
std::vector<Goal> Objectives() { return Goals(g_objectives); }
bool GoalsKnown() { return g_goalsRead != 0 && GetTickCount64() - g_goalsRead < 20000; }

void AllowFastTravel(bool always) {
    InterlockedExchange(&g_alwaysTravel, always);
    if (always) WantTravel();
}
bool TravelWorks() { return g_travelWorks != 0; }

}  // namespace entities
